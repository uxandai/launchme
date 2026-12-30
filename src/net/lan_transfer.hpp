#pragma once
// Direct encrypted LAN profile transfer between two Launchme instances (Windows <-> Linux/Steam Deck).
// Receiver opens an on-demand TCP listener for 60 seconds with a 6-digit PIN (max 3 wrong attempts,
// private RFC 1918 LAN IPv4 addresses only). Sender connects, runs an ephemeral P-256 ECDH + PIN
// mutual-authentication handshake, then exports and streams the profile ZIP encrypted with AES-256-GCM.
#include "../platform/profile_transfer.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lan_transfer {
inline constexpr uint16_t default_port = 47832;
inline constexpr int default_timeout_seconds = 60;
inline constexpr int max_pin_attempts = 3;
inline constexpr uint64_t max_transfer_bytes = 2ull << 30; // 2 GiB safety cap.

struct Endpoint {
    std::string ip;
    uint32_t ipv4 = 0; // Host byte order.
    uint16_t port = default_port;
};

// Accepts only RFC 1918 private LAN addresses (192.168.0.0/16, 10.0.0.0/8, 172.16.0.0/12).
// Loopback (127.0.0.0/8) is rejected in production and only accepted when `allow_loopback` is true (tests).
bool isPrivateLanIpv4(uint32_t ipv4_host_order, bool allow_loopback = false);
// Parses "192.168.1.42" or "192.168.1.42:47832"; returns nullopt if invalid or outside private LAN.
std::optional<Endpoint> parseLanEndpoint(std::string_view text, uint16_t fallback_port = default_port,
                                         bool allow_loopback = false);
// Private LAN IPv4 addresses of this machine, preferring 192.168.* first.
std::vector<std::wstring> localLanAddresses();
// Short device label sent during handshake (hostname + OS).
std::string localDeviceName();

struct ReceiveProgress {
    enum class Phase { listening, preparing, receiving };
    Phase phase = Phase::listening;
    std::wstring ip;
    std::vector<std::wstring> extra_ips;
    uint16_t port = 0;
    std::wstring pin;
    int seconds_left = 0;
    int attempts_left = max_pin_attempts;
    std::wstring peer_name;
    uint64_t done = 0;
    uint64_t total = 0;
};

struct ReceiveRequest {
    std::filesystem::path output_zip; // Temp path written on the receiver, inspected before returning.
    uint16_t port = default_port;     // 0: OS picks a free port (tests).
    int timeout_seconds = default_timeout_seconds;
    bool loopback_only = false;       // Tests: bind 127.0.0.1 and accept loopback peers (no firewall prompt).
    std::string device_name;
    std::function<void(const ReceiveProgress&)> on_progress;
    std::function<bool()> cancel;
};

struct ReceiveResult {
    bool ok = false;
    bool cancelled = false;
    bool expired = false;
    bool locked = false;              // 3 wrong PIN attempts exhausted.
    std::filesystem::path zip;
    std::string zip_secret;           // Internal password derived from the handshake for profile_transfer::stageImport.
    std::optional<profile_transfer::Manifest> manifest;
    std::wstring peer_name;
    uint64_t bytes = 0;
    std::wstring error;
};

// Blocking worker call: listens until one transfer completes, times out, fails 3 PIN attempts, or is cancelled.
ReceiveResult receive(const ReceiveRequest& input);

struct SendProgress {
    enum class Phase { connecting, exporting, sending };
    Phase phase = Phase::connecting;
    std::wstring peer_name;
    uint64_t done = 0;
    uint64_t total = 0;
};

struct SendRequest {
    std::string target;               // "192.168.1.42" or "192.168.1.42:47832"
    std::string pin;                  // 6 decimal digits.
    std::filesystem::path config;     // userConfigDirectory()
    std::set<profile_transfer::Part> parts;
    std::optional<AppSettings> settings;
    std::optional<LibraryState> library;
    std::string app_version;
    std::string device_name;
    bool allow_loopback = false;      // Tests only.
    std::function<void(const SendProgress&)> on_progress;
    std::function<bool()> cancel;
};

struct SendResult {
    bool ok = false;
    bool cancelled = false;
    std::wstring peer_name;
    uint64_t bytes = 0;
    std::wstring error;
};

// Blocking worker call: connects, runs ECDH+PIN auth, exports selected parts to a temp ZIP, streams encrypted, cleans up.
SendResult send(const SendRequest& input);
} // namespace lan_transfer
