#include "weblogin.h"

// return default or named environment environment variable; treat
// empty string as non-existent.
std::string env(const char *k, const char *def = "") {
    const char *v = std::getenv(k);
    return (v && *v) ? v : def;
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

    login.start(svr);

    return 0;
}
