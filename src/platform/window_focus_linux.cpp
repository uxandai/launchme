// Another program's window to the front on Linux (process_freeze.hpp): a game after it was resumed.
// X11, and so XWayland, where Proton's games are: the window manager is asked as a taskbar asks it
// (EWMH: _NET_CLIENT_LIST, _NET_WM_PID, _NET_ACTIVE_WINDOW). Wayland lets no program raise another's
// own Wayland window. libX11 is loaded when there is one, never required.
#include "process_freeze.hpp"
#include "screen_capture.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <memory>

namespace {
struct X11 {
    void* library = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    template <typename T> T* get(const char* name) const { return library ? reinterpret_cast<T*>(::dlsym(library, name)) : nullptr; }
    decltype(&XOpenDisplay) open = get<decltype(XOpenDisplay)>("XOpenDisplay");
    decltype(&XCloseDisplay) close = get<decltype(XCloseDisplay)>("XCloseDisplay");
    decltype(&XInternAtom) atom = get<decltype(XInternAtom)>("XInternAtom");
    decltype(&XGetWindowProperty) property = get<decltype(XGetWindowProperty)>("XGetWindowProperty");
    decltype(&XQueryTree) tree = get<decltype(XQueryTree)>("XQueryTree");
    decltype(&XGetGeometry) geometry = get<decltype(XGetGeometry)>("XGetGeometry");
    decltype(&XGetImage) image = get<decltype(XGetImage)>("XGetImage");
    decltype(&XGetWindowAttributes) attributes = get<decltype(XGetWindowAttributes)>("XGetWindowAttributes");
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

std::mutex display_mutex; // XSetErrorHandler is process-wide. Serialize focus and capture.
template<class Action>
bool withGameWindow(const std::vector<GameProcess>& processes, bool visible, Action action) {
    static const X11 x;
    if (processes.empty() || !x.ready() || !std::getenv("DISPLAY")) return false;
    std::lock_guard lock(display_mutex);
    Display* display = x.open(nullptr);
    if (!display) return false;
    // A window may go away between the list and the question: that error must not end the launcher.
    const auto previous = x.errors([](Display*, XErrorEvent*) { return 0; });
    const Window root = x.root(display);
    const Atom pid_name = x.atom(display, "_NET_WM_PID", False);
    Window best = 0;
    unsigned long long best_area = 0;
    auto windows = values(x, display, root, x.atom(display, "_NET_CLIENT_LIST", False), XA_WINDOW);
    // A minimal compositor may not publish the EWMH list. Only direct children identifying a
    // process of this game are eligible, just as on a desktop with a window manager.
    if (windows.empty() && x.tree) {
        Window base = 0, parent = 0;
        Window* children = nullptr;
        unsigned count = 0;
        if (x.tree(display, root, &base, &parent, &children, &count) && children)
            windows.assign(children, children + count);
        if (children) x.release(children);
    }
    for (const auto window : windows) {
        const auto pid = values(x, display, window, pid_name, XA_CARDINAL);
        const auto owner = pid.empty() ? processes.end() : std::find_if(processes.begin(), processes.end(), [&](const GameProcess& one) { return one.pid == pid[0]; });
        if (owner == processes.end() || !process_freeze::alive({*owner})) continue;
        XWindowAttributes attr{};
        if (visible && (!x.attributes || !x.attributes(display, window, &attr) || attr.map_state != IsViewable)) continue;
        Window parent = 0; int left = 0, top = 0; unsigned width = 0, height = 0, border = 0, depth = 0;
        if (!x.geometry(display, window, &parent, &left, &top, &width, &height, &border, &depth)) continue;
        if (const auto area = static_cast<unsigned long long>(width) * height; !best || area > best_area) { best = window; best_area = area; }
    }
    const bool success = best && action(x, display, root, best);
    x.sync(display, False);
    x.errors(previous);
    x.close(display);
    return success;
}
} // namespace

bool process_freeze::focus(const std::vector<GameProcess>& processes) {
    return withGameWindow(processes, false, [](const X11& x, Display* display, Window root, Window best) {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.window = best;
        event.xclient.message_type = x.atom(display, "_NET_ACTIVE_WINDOW", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = 2; // Asked by the user (a pager or a taskbar), not by the program itself.
        return x.send(display, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &event) != 0;
    });
}

// Read the client area itself: the root image and a portal screenshot need not have the same
// coordinates or even the same scale on a mixed-DPI XWayland desktop.
screen_capture::Result screen_capture::captureX11(const std::vector<GameProcess>& processes) {
    Result out;
    out.ok = withGameWindow(processes, true, [&](const X11& x, Display* display, Window, Window window) {
        XWindowAttributes attr{};
        if (!x.image || !x.attributes(display, window, &attr) || attr.map_state != IsViewable ||
            attr.width <= 0 || attr.height <= 0 || attr.width > 16384 || attr.height > 16384 ||
            int64_t{attr.width} * attr.height > 64 * 1024 * 1024) return false;
        const auto destroy = [](XImage* image) { XDestroyImage(image); };
        std::unique_ptr<XImage, decltype(destroy)> image(
            x.image(display, window, 0, 0, attr.width, attr.height, AllPlanes, ZPixmap), destroy);
        if (!image || !image->red_mask || !image->green_mask || !image->blue_mask) return false;
        const auto channel = [](unsigned long pixel, unsigned long mask) {
            return static_cast<uint8_t>((pixel & mask) * 255 / mask);
        };
        auto& frame = out.image;
        frame.width = static_cast<uint32_t>(attr.width);
        frame.height = static_cast<uint32_t>(attr.height);
        frame.pixels.resize(size_t{frame.width} * frame.height * 4);
        auto* dst = frame.pixels.data();
        for (int row = 0; row < attr.height; ++row) {
            for (int col = 0; col < attr.width; ++col) {
                const auto pixel = XGetPixel(image.get(), col, row);
                *dst++ = channel(pixel, image->blue_mask);
                *dst++ = channel(pixel, image->green_mask);
                *dst++ = channel(pixel, image->red_mask);
                *dst++ = 255;
            }
        }
        return true;
    });
    return out;
}
