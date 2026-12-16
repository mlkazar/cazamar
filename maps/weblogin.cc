// Minimal cpp-httplib web app: Google + Microsoft (Entra ID / Azure AD) login.
// Flow: OpenID Connect authorization-code flow, in-memory cookie sessions.

#include "weblogin.h"

#include <nlohmann/json.hpp>
#include <openssl/rand.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;
using json = nlohmann::json;

// ---------- helpers ----------------------------------------------------------

std::string
WebLogin::randomHex(size_t bytes) {
    std::vector<unsigned char> buf(bytes);
    assert(RAND_bytes(buf.data(), (int) bytes) == 1);
    static const char *hex = "0123456789abcdef";
    std::string out;
    for (auto b : buf) {
        out += hex[b >> 4]; out += hex[b & 15];
    }
    return out;
}

std::string
WebLogin::urlEncode(const std::string &s) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            out += (char)c;
        else {
            out += '%'; out += hex[c >> 4]; out += hex[c & 15];
        }
    }
    return out;
}

std::string
WebLogin::htmlEscape(const std::string &s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c;
        }
    }
    return out;
}

std::string
WebLogin::b64urlDecode(const std::string &in) {
    static const std::string tbl =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    unsigned val = 0;
    int bits = -8;
    for (char c : in) {
        if (c == '=') break;
        if (c == '+') c = '-';
        if (c == '/') c = '_';
        auto pos = tbl.find(c);
        if (pos == std::string::npos) return "";
        val = (val << 6) | (unsigned)pos;
        bits += 6;
        if (bits >= 0) { out += (char)((val >> bits) & 0xFF); bits -= 8; }
    }
    return out;
}

// Look for a cookie in the incoming request and return the cookie
// string for the named cookie.  Format is
//
// Cookie: foo=bar; modes=alpha
//
// so has separator of ';' followed by optional white space.
std::string
WebLogin::getCookie(const httplib::Request &req, const std::string &name) {
    auto hdr = req.get_header_value("Cookie");
    size_t pos = 0;
    while (pos < hdr.size()) {
        // find end of this cookie definition
        auto end = hdr.find(';', pos);
        if (end == std::string::npos)
            end = hdr.size();

        // select whole item including name and value
        auto item = hdr.substr(pos, end - pos);

        auto eq = item.find('=');
        if (eq != std::string::npos) {
            // found an equal sign, remove any leading spaces and
            // check if this is the name we're searching for
            auto k = item.substr(0, eq);
            k.erase(0, k.find_first_not_of(' '));
            if (k == name)
                return item.substr(eq + 1);
        }

        // skip the rest of this cookie item and continue search.
        pos = end + 1;
    }
    return "";
}

// extract the named key from the json object.
std::string
WebLogin::jsonStr(const json &j, const char *key) {
    auto it = j.find(key);
    return (it != j.end() && it->is_string()) ? it->get<std::string>() : "";
}

void
WebLogin::purgeExpired() {  // call with mu held
    auto now = Clock::now();
    for (auto it = _sessions.begin(); it != _sessions.end();)
        it = (it->second._expires < now) ? _sessions.erase(it) : std::next(it);
    for (auto it = _pending.begin(); it != _pending.end();)
        it = (it->second._expires < now) ? _pending.erase(it) : std::next(it);
}

// ---------- pages ------------------------------------------------------------

const char *WebLogin::STYLE =
    "<style>body{font-family:system-ui,sans-serif;max-width:32rem;margin:4rem auto;"
    "padding:0 1rem}a.btn{display:block;margin:.5rem 0;padding:.75rem 1rem;border:1px solid #888;"
    "border-radius:6px;text-decoration:none;color:inherit}a.btn:hover{background:#8881}</style>";

std::string
WebLogin::page(const std::string &body) {
    return std::string("<!doctype html><html><head><meta charset=utf-8><title>Demo</title>")
        + STYLE
        + "</head><body>" + body + "</body></html>";
}

std::string
WebLogin::loginPage(const std::string &msg) {
    std::string b = "<h1>Sign in</h1>";
    if (!msg.empty()) b += "<p style='color:#b00'>" + htmlEscape(msg) + "</p>";
    for (auto &[id, p] : _providers)
        b += "<a class=btn href='/login/" + id + "'>Sign in with " + htmlEscape(p._label) + "</a>";
    return page(b);
}

std::string
WebLogin::welcomePage(const Session &s) {
    return page("<h1>Hello, " + htmlEscape(s._name) + "!</h1><p>Signed in via " +
                htmlEscape(s._provider) + " as " + htmlEscape(s._email) +
                ".</p><p><a href='/logout'>Log out</a></p>");
}

// ---------- main -------------------------------------------------------------

// Create a WebLogin, enable relevant providers and call start.
WebLogin::WebLogin() {
    STATE_TTL = std::chrono::minutes(10);
    SESSION_TTL = std::chrono::minutes(9*60);

    _baseUrl = "http://localhost:7701";
    _port = 7701;

    _secureCookie = _baseUrl.rfind("https://", 0) == 0;
    _tenant = std::string("common");
}

void
WebLogin::enableProvider(std::string provider, std::string clientId, std::string clientSecret) {
    if (provider == "microsoft") {
        _providers["microsoft"] = {"Microsoft",
                                   "https://login.microsoftonline.com/"
                                   + _tenant + "/oauth2/v2.0/authorize",
                                   "https://login.microsoftonline.com",
                                   "/" + _tenant + "/oauth2/v2.0/token",
                                   clientId, clientSecret};
    } else if (provider == "google") {
        _providers["google"] = {"Google",
                                "https://accounts.google.com/o/oauth2/v2/auth",
                                "https://oauth2.googleapis.com", "/token",
                                clientId, clientSecret};
        
    }
}

uint32_t
WebLogin::providerCount() {
    return _providers.size();
}

void
WebLogin::start(httplib::Server &svr) {

  // Home: greet the user by name if logged in, otherwise show login options.
  svr.Get("/", [&](const httplib::Request &req, httplib::Response &res) {
      auto sid = getCookie(req, "sid");
      std::lock_guard<std::mutex> lk(_mu);
      purgeExpired();
      auto it = _sessions.find(sid);
      if (!sid.empty() && it != _sessions.end())
          res.set_content(welcomePage(it->second), "text/html; charset=utf-8");
      else
          res.set_content(loginPage(), "text/html; charset=utf-8");
  });

  // Start login: redirect to the provider's authorization endpoint.
  svr.Get("/login/:provider", [&](const httplib::Request &req, httplib::Response &res) {
      auto id = req.path_params.at("provider");
      auto pit = _providers.find(id);
      if (pit == _providers.end()) {
          res.status = 404;
          return;
      }
      auto &p = pit->second;

      auto state = randomHex();
      {
          std::lock_guard<std::mutex> lk(_mu);
          purgeExpired();
          _pending[state] = {id, Clock::now() + STATE_TTL};
      }

      std::string url = p._authUrl + "?response_type=code" +
          "&client_id=" + urlEncode(p._clientId) +
          "&redirect_uri=" + urlEncode(_baseUrl + "/callback4login") +
          "&scope=" + urlEncode("openid email profile") +
          "&state=" + state;
      res.set_redirect(url);
  });

  // Provider redirects back here with ?code=...&state=...
  svr.Get("/callback4login", [&](const httplib::Request &req, httplib::Response &res) {
      auto fail = [&](const std::string &msg) {
          res.status = 400;
          res.set_content(loginPage(msg), "text/html; charset=utf-8");
    };

      // Validate and consume the CSRF "state".
      auto stateName = req.get_param_value("state");
      std::string providerName;
      {
          std::lock_guard<std::mutex> lk(_mu);
          auto it = _pending.find(stateName);
          if (it == _pending.end() || it->second._expires < Clock::now())
              return fail("Invalid or expired login attempt.");
          providerName = it->second._provider;
          _pending.erase(it);
      }

      auto pit = _providers.find(providerName);
      printf(" in callback for %s\n", providerName.c_str());
      if (pit == _providers.end()) {
          res.status = 404;
          return;
      }
    
    auto &p = pit->second;

    if (req.has_param("error"))
        return fail("Login failed: " + req.get_param_value("error"));

    auto code = req.get_param_value("code");
    if (code.empty()) return fail("Missing authorization code.");

    // Exchange the code for tokens (server-to-server over TLS).
    httplib::Client cli(p._tokenHost);
    cli.set_ca_cert_path("/etc/ssl/certs/ca-certificates.crt");
    cli.set_connection_timeout(10);
    cli.set_read_timeout(10);
    httplib::Params form{{"grant_type", "authorization_code"},
                         {"code", code},
                         {"client_id", p._clientId},
                         {"client_secret", p._clientSecret},
                         {"redirect_uri", _baseUrl + "/callback4login"}};
    auto r = cli.Post(p._tokenPath, form);
    if (!r || r->status != 200)
        return fail("Token exchange failed.");

    auto tok = json::parse(r->body, nullptr, false);
    if (tok.is_discarded())
        return fail("Bad token response.");
    auto idToken = jsonStr(tok, "id_token");

    // idToken = header.payload.signature. Because it came straight from the
    // token endpoint over TLS, OIDC Core 3.1.3.7 lets us skip signature
    // verification; we still check the audience.
    auto d1 = idToken.find('.');
    auto d2 = idToken.find('.', d1 == std::string::npos ? 0 : d1 + 1);
    if (d1 == std::string::npos || d2 == std::string::npos)
        return fail("Malformed id_token.");
    auto claims = json::parse(b64urlDecode(idToken.substr(d1 + 1, d2 - d1 - 1)), nullptr, false);
    if (claims.is_discarded())
        return fail("Malformed id_token claims.");

    auto aud = jsonStr(claims, "aud");
    if (aud != p._clientId) return fail("Token audience mismatch.");

    Session s;
    s._provider = p._label;
    s._email = jsonStr(claims, "email");
    if (s._email.empty())
        s._email = jsonStr(claims, "preferred_username");  // Microsoft
    s._name = jsonStr(claims, "name");
    if (s._name.empty())
        s._name = s._email.empty() ? "friend" : s._email;
    s._expires = Clock::now() + SESSION_TTL;

    auto sid = randomHex();
    {
      std::lock_guard<std::mutex> lk(_mu);
      _sessions[sid] = s;
    }
    res.set_header("Set-Cookie", "sid=" + sid + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=3600" +
                                     (_secureCookie ? "; Secure" : ""));
    res.set_redirect("/");
  });

  svr.Get("/logout", [&](const httplib::Request &req, httplib::Response &res) {
      auto sid = getCookie(req, "sid");
      {
          std::lock_guard<std::mutex> lk(_mu);
          _sessions.erase(sid);
      }
      res.set_header("Set-Cookie", "sid=; Path=/; HttpOnly; Max-Age=0");
      res.set_redirect("/");
  });

  std::cout << "Listening on 0.0.0.0:" << _port << " (_baseUrl=" << _baseUrl << ")\n";
  svr.listen("0.0.0.0", _port);
}
