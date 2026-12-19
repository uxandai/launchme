#include "dualsense_output.hpp"

#ifdef _WIN32
#include <Windows.h>
#else
#include "../platform/text_encoding.hpp"
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {

#ifdef _WIN32
bool writeHidReportWindows(const std::wstring& path, std::span<const uint8_t> report) {
    if (path.empty() || report.empty()) return false;
    HANDLE hid = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (hid == INVALID_HANDLE_VALUE) return false;
    OVERLAPPED io{};
    io.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool ok = false;
    if (io.hEvent) {
        DWORD sent = 0;
        if (WriteFile(hid, report.data(), static_cast<DWORD>(report.size()), &sent, &io)) {
            ok = sent == report.size();
        } else if (GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(io.hEvent, 40) != WAIT_OBJECT_0) CancelIoEx(hid, &io);
            ok = GetOverlappedResult(hid, &io, &sent, TRUE) != FALSE && sent == report.size();
        }
        CloseHandle(io.hEvent);
    }
    CloseHandle(hid);
    return ok;
}
#else
bool writeHidReportLinux(const std::wstring& path, std::span<const uint8_t> report) {
    if (path.empty() || report.empty()) return false;
    const std::string utf8 = text_encoding::utf8Lenient(path);
    const int fd = open(utf8.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    const ssize_t written = write(fd, report.data(), report.size());
    close(fd);
    return written == static_cast<ssize_t>(report.size());
}
#endif

} // namespace

DualSenseOutput::DualSenseOutput(Writer writer)
    : writer_(std::move(writer)), worker_([this] { run(); }) {
    if (!writer_) {
#ifdef _WIN32
        writer_ = &writeHidReportWindows;
#else
        writer_ = &writeHidReportLinux;
#endif
    }
}

DualSenseOutput::~DualSenseOutput() {
    {
        std::lock_guard lock(mutex_);
        closing_ = true;
        queue_.clear();
    }
    wake_.notify_one();
    if (worker_.joinable()) worker_.join();
}

void DualSenseOutput::send(const std::wstring& path, bool bluetooth, const dualsense_effects::PadOutputState& state) {
    if (path.empty()) return;
    {
        std::lock_guard lock(mutex_);
        if (closing_) return;
        // Coalesce latest-wins per device path while preserving flags from an unsent update.
        for (auto& pending : queue_) {
            if (pending.path != path) continue;
            pending.bluetooth = bluetooth;
            if (state.set_right_trigger) { pending.state.set_right_trigger = true; pending.state.right_trigger = state.right_trigger; }
            if (state.set_left_trigger) { pending.state.set_left_trigger = true; pending.state.left_trigger = state.left_trigger; }
            if (state.set_led) { pending.state.set_led = true; pending.state.led_r = state.led_r; pending.state.led_g = state.led_g; pending.state.led_b = state.led_b; }
            if (state.set_player_leds) { pending.state.set_player_leds = true; pending.state.player_leds = state.player_leds; }
            if (state.set_mic_led) { pending.state.set_mic_led = true; pending.state.mic_led = state.mic_led; }
            if (state.set_rumble) { pending.state.set_rumble = true; pending.state.rumble_right = state.rumble_right; pending.state.rumble_left = state.rumble_left; }
            wake_.notify_one();
            return;
        }
        queue_.push_back({path, bluetooth, state});
    }
    wake_.notify_one();
}

void DualSenseOutput::forget(const std::wstring& path) {
    std::lock_guard lock(mutex_);
    sequences_.erase(path);
    std::erase_if(queue_, [&](const Pending& item) { return item.path == path; });
}

void DualSenseOutput::run() {
    std::unique_lock lock(mutex_);
    while (!closing_) {
        wake_.wait(lock, [&] { return closing_ || !queue_.empty(); });
        if (closing_) break;
        Pending item = std::move(queue_.front());
        queue_.pop_front();
        const uint8_t seq = item.bluetooth ? sequences_[item.path]++ : 0;
        const auto writer = writer_;
        lock.unlock();
        if (writer) {
            const auto report = dualsense_effects::buildHidOutputReport(item.bluetooth, item.state, seq);
            writer(item.path, report);
        }
        lock.lock();
    }
}
