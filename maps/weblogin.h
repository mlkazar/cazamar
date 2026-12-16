#ifndef __WEBLOGIN_H_ENV__
#define __WEBLOGIN_H_ENV__ 1

#define CPPHTTPLIB_OPENSSL_SUPPORT

#include <chrono>
#include <cstdlib>
#include "httplib.h"
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

class WebLogin {
public:
    class  Provider {
    public:
        std::string _label;
        std::string _authUrl;
        std::string _tokenHost;
        std::string _tokenPath;
        std::string _clientId;
        std::string _clientSecret;
    };

    class Session {
    public:
        std::string _name;
        std::string _email;
        std::string _provider;
        std::chrono::steady_clock::time_point _expires;
    };

    class Pending {
    public:
        std::string _provider;
        std::chrono::steady_clock::time_point _expires;
    };

    std::mutex _mu;
    std::string _baseUrl;

    int _port;
    bool _secureCookie;

    std::string _tenant;

    // indexed by provider name
    std::map<std::string, Provider> _providers;

    // indexed by cookie ID representing the authenticated session
    std::map<std::string, Session> _sessions;

    // indexed by random state value generated during authentication
    // handshake.
    std::map<std::string, Pending> _pending;

    // constants for time to live for authentication handshake and
    // authenticated session, respectively.
    std::chrono::minutes STATE_TTL;
    std::chrono::minutes SESSION_TTL;

    // where to resume after authentication completes
    std::string _nextUrl;

    std::string randomHex(size_t bytes = 32);

    std::string urlEncode(const std::string &s);

    std::string htmlEscape(const std::string &s);

    std::string b64urlDecode(const std::string &in);

    std::string getCookie(const httplib::Request &req, const std::string &name);

    std::string jsonStr(const nlohmann::json &j, const char *key);

    uint32_t providerCount();

    void purgeExpired();

    std::string loginPage(const std::string &msg = "");

    std::string page(const std::string &body);

    std::string welcomePage(const Session &s);

    bool hasSessions();

    Session getSessionFromCookie(std::string cookie);

    WebLogin();

    void enableProvider( std::string provider,
                         std::string clientId,
                         std::string clientSecret);

    void start(httplib::Server &server, std::string nextUrl);

    static const char *STYLE;
};
#endif // __WEBLOGIN_H_ENV__
