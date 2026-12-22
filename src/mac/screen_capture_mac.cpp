// Screen captures on macOS: the system's own screencapture, which asks for the Screen Recording permission
// once. Without it the picture shows only the desktop, so that is said instead.
#include "../platform/screen_capture.hpp"
#include "../platform/process_spawn.hpp"
#include "../platform/system.hpp"

#include <CoreGraphics/CoreGraphics.h>

#include <chrono>
#include <filesystem>

namespace screen_capture {
LinuxSession linuxSession() { return LinuxSession::unknown; }

Result capture(const Request&) {
    Result result;
    if (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess()) {
        result.error = L"Screen Recording is not allowed for Launchme (System Settings, Privacy & Security)";
        return result;
    }
    std::error_code ec;
    static std::atomic_uint number{0};
    const auto file = std::filesystem::temp_directory_path(ec) / ("launchme-capture-" + std::to_string(system_info::processId()) + "-" + std::to_string(++number) + ".png");
    pid_t pid = 0;
    if (process_spawn::spawn({"/usr/sbin/screencapture", "-x", "-t", "png", file.string()}, {}, pid) != 0 || pid <= 0) {
        result.error = L"screencapture could not start";
        return result;
    }
    const auto code = process_spawn::waitExit(pid, std::chrono::seconds(10));
    if (code && *code == 0) if (auto image = image_codec::decodeFile(file)) { result.image = std::move(*image); result.ok = true; }
    std::filesystem::remove(file, ec);
    if (!result.ok) result.error = L"The screen could not be captured";
    return result;
}
} // namespace screen_capture
