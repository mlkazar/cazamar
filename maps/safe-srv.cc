// Minimal cpp-httplib web app: Google + Microsoft (Entra ID / Azure AD) login.
// Flow: OpenID Connect authorization-code flow, in-memory cookie sessions.

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"

#include <nlohmann/json.hpp>
#include <openssl/rand.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

// ---------- helpers ----------------------------------------------------------

static std::string env(const char *k, const char *def = "") {
  const char *v = std::getenv(k);
  return (v && *v) ? v : def;
}

static std::string random_hex(size_t bytes = 32) {
  std::vector<unsigned char> buf(bytes);
  if (RAND_bytes(buf.data(), (int)bytes) != 1) throw std::runtime_error("RAND_bytes failed");
  static const char *hex = "0123456789abcdef";
  std::string out;
  for (auto b : buf) { out += hex[b >> 4]; out += hex[b & 15]; }
  return out;
}

static std::string url_encode(const std::string &s) {
  static const char *hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
  }
  return out;
}

static std::string html_escape(const std::string &s) {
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

static std::string b64url_decode(const std::string &in) {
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

static std::string get_cookie(const httplib::Request &req, const std::string &name) {
  auto hdr = req.get_header_value("Cookie");
  size_t pos = 0;
  while (pos < hdr.size()) {
    auto end = hdr.find(';', pos);
    if (end == std::string::npos) end = hdr.size();
    auto item = hdr.substr(pos, end - pos);
    auto eq = item.find('=');
    if (eq != std::string::npos) {
      auto k = item.substr(0, eq);
      k.erase(0, k.find_first_not_of(' '));
      if (k == name) return item.substr(eq + 1);
    }
    pos = end + 1;
  }
  return "";
}

static std::string json_str(const json &j, const char *key) {
  auto it = j.find(key);
  return (it != j.end() && it->is_string()) ? it->get<std::string>() : "";
}

// ---------- config -----------------------------------------------------------

struct Provider {
  std::string label, auth_url, token_host, token_path, client_id, client_secret;
};

static std::string BASE_URL;
static std::map<std::string, Provider> providers;

// ---------- state ------------------------------------------------------------

struct Session {
  std::string name, email, provider;
  Clock::time_point expires;
};
struct Pending {
  std::string provider;
  Clock::time_point expires;
};

static std::mutex mu;
static std::map<std::string, Session> sessions;
static std::map<std::string, Pending> pending;  // OAuth "state" values

static const auto SESSION_TTL = std::chrono::hours(1);
static const auto STATE_TTL = std::chrono::minutes(10);

static void purge_expired() {  // call with mu held
  auto now = Clock::now();
  for (auto it = sessions.begin(); it != sessions.end();)
    it = (it->second.expires < now) ? sessions.erase(it) : std::next(it);
  for (auto it = pending.begin(); it != pending.end();)
    it = (it->second.expires < now) ? pending.erase(it) : std::next(it);
}

// ---------- pages ------------------------------------------------------------

static const char *STYLE =
    "<style>body{font-family:system-ui,sans-serif;max-width:32rem;margin:4rem auto;"
    "padding:0 1rem}a.btn{display:block;margin:.5rem 0;padding:.75rem 1rem;border:1px solid #888;"
    "border-radius:6px;text-decoration:none;color:inherit}a.btn:hover{background:#8881}</style>";

static std::string page(const std::string &body) {
  return std::string("<!doctype html><html><head><meta charset=utf-8><title>Demo</title>") + STYLE +
         "</head><body>" + body + "</body></html>";
}

static std::string login_page(const std::string &msg = "") {
  std::string b = "<h1>Sign in</h1>";
  if (!msg.empty()) b += "<p style='color:#b00'>" + html_escape(msg) + "</p>";
  for (auto &[id, p] : providers)
    b += "<a class=btn href='/login/" + id + "'>Sign in with " + html_escape(p.label) + "</a>";
  return page(b);
}

static std::string welcome_page(const Session &s) {
  return page("<h1>Hello, " + html_escape(s.name) + "!</h1><p>Signed in via " +
              html_escape(s.provider) + " as " + html_escape(s.email) +
              ".</p><p><a href='/logout'>Log out</a></p>");
}

// ---------- main -------------------------------------------------------------

int main() {
  BASE_URL = env("BASE_URL", "http://localhost:7701");
  const int port = std::stoi(env("PORT", "7701"));
  const bool secure_cookie = BASE_URL.rfind("https://", 0) == 0;
  const std::string tenant = env("MS_TENANT", "common");  // or your tenant GUID

  if (!env("GOOGLE_CLIENT_ID").empty())
    providers["google"] = {"Google",
                           "https://accounts.google.com/o/oauth2/v2/auth",
                           "https://oauth2.googleapis.com", "/token",
                           env("GOOGLE_CLIENT_ID"), env("GOOGLE_CLIENT_SECRET")};
  if (!env("MS_CLIENT_ID").empty())
    providers["microsoft"] = {"Microsoft",
                              "https://login.microsoftonline.com/" + tenant + "/oauth2/v2.0/authorize",
                              "https://login.microsoftonline.com",
                              "/" + tenant + "/oauth2/v2.0/token",
                              env("MS_CLIENT_ID"), env("MS_CLIENT_SECRET")};
  if (providers.empty()) {
    std::cerr << "Set GOOGLE_CLIENT_ID/SECRET and/or MS_CLIENT_ID/SECRET\n";
    return 1;
  }

  httplib::Server svr;

  // Home: greet the user by name if logged in, otherwise show login options.
  svr.Get("/", [&](const httplib::Request &req, httplib::Response &res) {
    auto sid = get_cookie(req, "sid");
    std::lock_guard<std::mutex> lk(mu);
    purge_expired();
    auto it = sessions.find(sid);
    if (!sid.empty() && it != sessions.end())
      res.set_content(welcome_page(it->second), "text/html; charset=utf-8");
    else
      res.set_content(login_page(), "text/html; charset=utf-8");
  });

  // Start login: redirect to the provider's authorization endpoint.
  svr.Get("/login/:provider", [&](const httplib::Request &req, httplib::Response &res) {
    auto id = req.path_params.at("provider");
    auto pit = providers.find(id);
    if (pit == providers.end()) { res.status = 404; return; }
    auto &p = pit->second;

    auto state = random_hex();
    {
      std::lock_guard<std::mutex> lk(mu);
      purge_expired();
      pending[state] = {id, Clock::now() + STATE_TTL};
    }
    std::string url = p.auth_url + "?response_type=code" +
        "&client_id=" + url_encode(p.client_id) +
        "&redirect_uri=" + url_encode(BASE_URL + "/callback4login") +
        "&scope=" + url_encode("openid email profile") +
        "&state=" + state;
    res.set_redirect(url);
  });

  // Provider redirects back here with ?code=...&state=...
  svr.Get("/callback4login", [&](const httplib::Request &req, httplib::Response &res) {
    auto fail = [&](const std::string &msg) {
      res.status = 400;
      res.set_content(login_page(msg), "text/html; charset=utf-8");
    };

    // Validate and consume the CSRF "state".
    auto stateName = req.get_param_value("state");
    std::string providerName;
    {
      std::lock_guard<std::mutex> lk(mu);
      auto it = pending.find(stateName);
      if (it == pending.end() || it->second.expires < Clock::now())
        return fail("Invalid or expired login attempt.");
      providerName = it->second.provider;
      pending.erase(it);
    }

    auto pit = providers.find(providerName);
    printf(" in callback for %s\n", providerName.c_str());
    if (pit == providers.end()) { res.status = 404; return; }
    
    auto &p = pit->second;

    if (req.has_param("error")) return fail("Login failed: " + req.get_param_value("error"));

    auto code = req.get_param_value("code");
    if (code.empty()) return fail("Missing authorization code.");

    // Exchange the code for tokens (server-to-server over TLS).
    httplib::Client cli(p.token_host);
    cli.set_ca_cert_path("/etc/ssl/certs/ca-certificates.crt");
    cli.set_connection_timeout(10);
    cli.set_read_timeout(10);
    httplib::Params form{{"grant_type", "authorization_code"},
                         {"code", code},
                         {"client_id", p.client_id},
                         {"client_secret", p.client_secret},
                         {"redirect_uri", BASE_URL + "/callback4login"}};
    auto r = cli.Post(p.token_path, form);
    if (!r || r->status != 200) return fail("Token exchange failed.");

    auto tok = json::parse(r->body, nullptr, false);
    if (tok.is_discarded()) return fail("Bad token response.");
    auto id_token = json_str(tok, "id_token");

    // id_token = header.payload.signature. Because it came straight from the
    // token endpoint over TLS, OIDC Core 3.1.3.7 lets us skip signature
    // verification; we still check the audience.
    auto d1 = id_token.find('.');
    auto d2 = id_token.find('.', d1 == std::string::npos ? 0 : d1 + 1);
    if (d1 == std::string::npos || d2 == std::string::npos) return fail("Malformed id_token.");
    auto claims = json::parse(b64url_decode(id_token.substr(d1 + 1, d2 - d1 - 1)), nullptr, false);
    if (claims.is_discarded()) return fail("Malformed id_token claims.");

    auto aud = json_str(claims, "aud");
    if (aud != p.client_id) return fail("Token audience mismatch.");

    Session s;
    s.provider = p.label;
    s.email = json_str(claims, "email");
    if (s.email.empty()) s.email = json_str(claims, "preferred_username");  // Microsoft
    s.name = json_str(claims, "name");
    if (s.name.empty()) s.name = s.email.empty() ? "friend" : s.email;
    s.expires = Clock::now() + SESSION_TTL;

    auto sid = random_hex();
    {
      std::lock_guard<std::mutex> lk(mu);
      sessions[sid] = s;
    }
    res.set_header("Set-Cookie", "sid=" + sid + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=3600" +
                                     (secure_cookie ? "; Secure" : ""));
    res.set_redirect("/");
  });

  svr.Get("/logout", [&](const httplib::Request &req, httplib::Response &res) {
    auto sid = get_cookie(req, "sid");
    {
      std::lock_guard<std::mutex> lk(mu);
      sessions.erase(sid);
    }
    res.set_header("Set-Cookie", "sid=; Path=/; HttpOnly; Max-Age=0");
    res.set_redirect("/");
  });

  std::cout << "Listening on 0.0.0.0:" << port << " (BASE_URL=" << BASE_URL << ")\n";
  svr.listen("0.0.0.0", port);
}
