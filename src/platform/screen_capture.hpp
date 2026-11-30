#pragma once
// Cross-platform screen / game window capture:
// - Windows: DXGI Desktop Duplication (with HDR tone mapping) cropped to the target window,
//   falling back to GDI BitBlt.
// - Linux: Wayland-first via XDG Desktop Portal (org.freedesktop.portal.Screenshot over sd-bus),
//   with CLI fallbacks for wlroots/KDE/GNOME (grim, spectacle, gnome-screenshot) and X11 (maim, scrot).
#include "../artwork/image_codec.hpp"
#ifdef _WIN32
#include <Windows.h>
#endif
#include <string>

namespace screen_capture {

enum class LinuxSession { unknown, wayland, x11 };

struct Request {
#ifdef _WIN32
    HWND target_window = nullptr; // Game window to capture (or monitor containing it); null = primary monitor.
#else
    void* target_window = nullptr;
#endif
    bool crop_to_window = true;
};

struct Result {
    bool ok = false;
    image_codec::Image image; // BGRA8 straight alpha (opaque).
    std::wstring error;
};

// Captures the active game window or monitor synchronously (intended to run on a worker thread).
Result capture(const Request& request = {});

// Reports the active Linux display session (always unknown on Windows).
LinuxSession linuxSession();

} // namespace screen_capture
