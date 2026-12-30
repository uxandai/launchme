// Only run by CTest on a private Xvfb display. Stand in for a window manager and a game.
#include "../src/platform/screen_capture.hpp"
#include "../src/platform/proc_fs.hpp"
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <unistd.h>

int main() {
    Display* display = XOpenDisplay(nullptr);
    if (!display) return 77;
    const auto root = DefaultRootWindow(display);
    const auto pid = static_cast<unsigned long>(getpid());
    const auto stat = proc_fs::stat(pid);
    if (!stat) return 1;
    const auto window = [&](int x, unsigned width, unsigned long owner, bool show) {
        Window id = XCreateSimpleWindow(display, root, x, 20, width, 50, 0, 0, 0xCC5500);
        XChangeProperty(display, id, XInternAtom(display, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace,
                        reinterpret_cast<const unsigned char*>(&owner), 1);
        if (show) XMapWindow(display, id);
        return id;
    };
    Window windows[]{window(5, 30, pid, true), window(80, 120, pid, true),
                     window(250, 200, pid + 1, true), window(500, 220, pid, false)};
    XChangeProperty(display, root, XInternAtom(display, "_NET_CLIENT_LIST", False), XA_WINDOW, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(windows), 4);
    XSync(display, False);
    screen_capture::Request request;
    request.processes.push_back({stat->pid, stat->start});
    const auto result = screen_capture::capture(request);
    if (!result.ok || result.image.width != 120 || result.image.height != 50) return 2;
    const auto& pixels = result.image.pixels;
    if (pixels[0] || pixels[1] != 0x55 || pixels[2] != 0xcc || pixels[3] != 255) return 3;
    if (screen_capture::captureX11({{stat->pid, stat->start + 1}}).ok) return 4;
    XDeleteProperty(display, root, XInternAtom(display, "_NET_CLIENT_LIST", False));
    XSync(display, False);
    const auto direct = screen_capture::captureX11(request.processes);
    if (!direct.ok || direct.image.width != 120 || direct.image.height != 50) return 5;
    XCloseDisplay(display);
}
