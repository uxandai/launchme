#pragma once
// The speed limit (download_limit.hpp) for the stores' own download programs, which have none: Legendary and Nile
// take HTTPS_PROXY, so while a limit is set they download through this tunnel. It listens on this computer only,
// asks for a password made for this one download, opens connections to port 443 only and never sees inside them
// (the TLS stays between the program and the store).
#include <memory>
#include <string>

class LimitTunnel {
public:
    virtual ~LimitTunnel() = default; // Ends every connection.
    virtual std::string proxy() const = 0; // "http://launchme:<password>@127.0.0.1:<port>"
    static std::unique_ptr<LimitTunnel> start(); // Null when it cannot listen.
    // For one download: null without a limit, or where the player's own proxy is set (it stays).
    static std::unique_ptr<LimitTunnel> wanted();
};
