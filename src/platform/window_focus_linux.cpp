// Another program's window to the front on Linux (process_freeze.hpp): a game after it was resumed.
// X11, and so XWayland, where Proton's games are: the window manager is asked as a taskbar asks it
// (EWMH: _NET_CLIENT_LIST, _NET_WM_PID, _NET_ACTIVE_WINDOW). Wayland lets no program raise another's
// own Wayland window. libX11 is loaded when there is one, never required.
#include "process_freeze.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>

namespace process_freeze {
namespace {
struct X11 {
    void* library = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    template <typename T> T* get(const char* name) const { return library ? reinterpret_cast<T*>(::dlsym(library, name)) : nullptr; }
    decltype(&XOpenDisplay) open = get<decltype(XOpenDisplay)>("XOpenDisplay");
    decltype(&XCloseDisplay) close = get<decltype(XCloseDisplay)>("XCloseDisplay");
    decltype(&XInternAtom) atom = get<decltype(XInternAtom)>("XInternAtom");
    decltype(&XGetWindowProperty) property = get<decltype(XGetWindowProperty)>("XGetWindowProperty");
    decltype(&XGetGeometry) geometry = get<decltype(XGetGeometry)>("XGetGeometry");
    decltype(&XSendEvent) send = get<decltype(XSendEvent)>("XSendEvent");
    decltype(&XSync) sync = get<decltype(XSync)>("XSync");
    decltype(&XFree) release = get<decltype(XFree)>("XFree");
    decltype(&XDefaultRootWindow) root = get<decltype(XDefaultRootWindow)>("XDefaultRootWindow");
    decltype(&XSetErrorHandler) errors = get<decltype(XSetErrorHandler)>("XSetErrorHandler");
    bool ready() const { return open && close && atom && property && geometry && send && sync && release && root && errors; }
};
// A property of 32-bit items, which Xlib hands over as longs.
std::vector<unsigned long> values(const X11& x, Display* display, Window window, Atom name, Atom type) {
    Atom actual = 0; int format = 0; unsigned long count = 0, rest = 0; unsigned char* data = nullptr;
    std::vector<unsigned long> result;
    if (x.property(display, window, name, 0, 4096, False, type, &actual, &format, &count, &rest, &data) == Success && data && format == 32)
        result.assign(reinterpret_cast<unsigned long*>(data), reinterpret_cast<unsigned long*>(data) + count);
    if (data) x.release(data);
    return result;
}
}

bool focus(const std::vector<GameProcess>& processes) {
    static const X11 x;
    if (processes.empty() || !x.ready() || !std::getenv("DISPLAY")) return false;
    Display* display = x.open(nullptr);
    if (!display) return false;
    // A window may go away between the list and the question: that error must not end the launcher.
    const auto previous = x.errors([](Display*, XErrorEvent*) { return 0; });
    const Window root = x.root(display);
    const Atom pid_name = x.atom(display, "_NET_WM_PID", False);
    Window best = 0;
    unsigned long long best_area = 0;
    for (const auto window : values(x, display, root, x.atom(display, "_NET_CLIENT_LIST", False), XA_WINDOW)) {
        const auto pid = values(x, display, window, pid_name, XA_CARDINAL);
        const auto owner = pid.empty() ? processes.end() : std::find_if(processes.begin(), processes.end(), [&](const GameProcess& one) { return one.pid == pid[0]; });
        if (owner == processes.end() || !alive({*owner})) continue;
        Window parent = 0; int left = 0, top = 0; unsigned width = 0, height = 0, border = 0, depth = 0;
        if (!x.geometry(display, window, &parent, &left, &top, &width, &height, &border, &depth)) continue;
        if (const auto area = static_cast<unsigned long long>(width) * height; !best || area > best_area) { best = window; best_area = area; }
    }
    bool sent = false;
    if (best) {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.window = best;
        event.xclient.message_type = x.atom(display, "_NET_ACTIVE_WINDOW", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = 2; // Asked by the user (a pager or a taskbar), not by the program itself.
        sent = x.send(display, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &event) != 0;
    }
    x.sync(display, False);
    x.errors(previous);
    x.close(display);
    return sent;
}
}
