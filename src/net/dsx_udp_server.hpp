#pragma once
// Loopback-only DSX UDP listener (default 127.0.0.1:6969) for DualSense game mods (ArtOfRallyDSX, etc.).
// Parses DSX JSON packets via dualsense_effects::parseDsxPacket and replies to GetDSXStatus queries.
#include "../dualsense_bridge/dualsense_effects.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace dsx_udp {

struct StatusSnapshot {
    bool connected = false;
    int battery_percent = 100;
    int device_count = 0;
};

class Server {
public:
    using PacketHandler = std::function<void(const dualsense_effects::DsxPacket&)>;
    using StatusProvider = std::function<StatusSnapshot()>;

    Server() = default;
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Binds 127.0.0.1:`port` (pass 0 in tests for an ephemeral port). Returns false if binding failed
    // (check portBusy() to distinguish another DSX process holding the port from other errors).
    bool start(uint16_t port, PacketHandler on_packet, StatusProvider status_provider = {});
    void stop();

    bool running() const { return running_.load(); }
    bool portBusy() const { return port_busy_.load(); }
    uint16_t port() const { return bound_port_.load(); }

private:
    void loop();

    std::atomic_bool running_{false};
    std::atomic_bool stop_{false};
    std::atomic_bool port_busy_{false};
    std::atomic<uint16_t> bound_port_{0};
    intptr_t socket_ = -1;
    PacketHandler on_packet_;
    StatusProvider status_provider_;
    std::thread worker_;
};

}
