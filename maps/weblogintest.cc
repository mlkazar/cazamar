#include "weblogin.h"

// return default or named environment environment variable; treat
// empty string as non-existent.
std::string env(const char *k, const char *def = "") {
    const char *v = std::getenv(k);
    return (v && *v) ? v : def;
}

std::string
welcomePage(WebLogin &login, std::string sid) {
    WebLogin::Session s  = login.getSessionFromCookie(sid);
    return login.page("<h1>Hello, " + login.htmlEscape(s._name) + "!</h1><p>Signed in via " +
                      login.htmlEscape(s._provider) + " as " + login.htmlEscape(s._email) +
                      ".</p><p><a href='/logout'>Log out</a></p>" +
                      "<p><a href='/page2'>Page 2</a>" +
                      "<p><a href='/page3'>Page 3</a>");
}

int main(int argc, char **argv) {
    httplib::Server svr;
    WebLogin login;

    if (!env("GOOGLE_CLIENT_ID").empty()) {
        login.enableProvider("google", env("GOOGLE_CLIENT_ID"), env("GOOGLE_CLIENT_SECRET"));
    }
  

    if (!env("MS_CLIENT_ID").empty()) {
        login.enableProvider("microsoft", env("MS_CLIENT_ID"), env("MS_CLIENT_SECRET"));
    }

    if (login.providerCount() == 0) {
        std::cerr << "Set GOOGLE_CLIENT_ID/SECRET and/or MS_CLIENT_ID/SECRET\n";
        return 1;
    }

    // Home: greet the user by name if logged in, otherwise show login options.
    svr.Get("/", [&](const httplib::Request &req, httplib::Response &res) {
        auto sid = login.getCookie(req, "sid");
        login.purgeExpired();
        if (!sid.empty() && login.hasSessions())
            res.set_content(welcomePage(login, sid), "text/html; charset=utf-8");
        else
            res.set_content(login.loginPage(), "text/html; charset=utf-8");
    });

    svr.Get("/page2", [&](const httplib::Request &req, httplib::Response &res) {
        auto sid = login.getCookie(req, "sid");
        if (!sid.empty()) {
            WebLogin::Session s = login.getSessionFromCookie(sid);
            res.set_content("Session has name " + s._name + "Google test <p>" +
                            "<a href='/'>Back home</a><p>", "text/html; charset=utf-8");
        }
    });

    svr.Get("/getPlaces", [&](const httplib::Request &req, httplib::Response &res) {
        auto sid = login.getCookie(req, "sid");
        res.set_content(std::string(
            R"([{ "id": "a", "name": "Site A", "lat": 40.54, "lng": -80.18 },)") +
                        R"({ "id": "b", "name": "Site B", "lat": 40.60, "lng": -80.10 })" +
                        "]", "application/json");
    });

    svr.Get("/page3", [&](const httplib::Request &req, httplib::Response &res) {
        auto sid = login.getCookie(req, "sid");
        if (!sid.empty()) {
            WebLogin::Session s = login.getSessionFromCookie(sid);
            res.set_file_content("map.html");
        }
    });

    svr.Get("/addPressed", [&](const httplib::Request &req, httplib::Response &res) {
        auto sid = login.getCookie(req, "sid");
        std::string id = req.get_param_value("label");
        printf("in addpressed with %s\n", id.c_str());
        res.set_content(std::string(R"(OK)"), "text/html; charset=utf-8");
    });

    svr.Get("/iconPressed", [&](const httplib::Request &req, httplib::Response &res) {
        auto sid = login.getCookie(req, "sid");
        std::string id = req.get_param_value("id");
        res.set_content(std::string(R"(Received request for text for id )") + id,
                        "application/json");
    });

    login.start(svr, "/");

    return 0;
}
