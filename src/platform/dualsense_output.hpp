#pragma once
// Asynchronous HID output writer for direct USB+ and plain Bluetooth DualSense controllers.
// Never blocks the UI thread: latest-wins coalescing per HID device path, with injectable transport for tests.
#include "../dualsense_bridge/dualsense_effects.hpp"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class DualSenseOutput {
public:
    using Writer = std::function<bool(const std::wstring& path, std::span<const uint8_t> report)>;

    explicit DualSenseOutput(Writer writer = {});
    ~DualSenseOutput();

    DualSenseOutput(const DualSenseOutput&) = delete;
    DualSenseOutput& operator=(const DualSenseOutput&) = delete;

    // Enqueues an output report for a direct USB (bluetooth=false) or plain BT (bluetooth=true) DualSense.
    void send(const std::wstring& path, bool bluetooth, const dualsense_effects::PadOutputState& state);
    // Releases any cached state/handle when a pad disconnects.
    void forget(const std::wstring& path);

private:
    struct Pending {
        std::wstring path;
        bool bluetooth = false;
        dualsense_effects::PadOutputState state;
    };

    void run();

    Writer writer_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Pending> queue_;
    std::map<std::wstring, uint8_t> sequences_;
    bool closing_ = false;
    std::thread worker_;
};
