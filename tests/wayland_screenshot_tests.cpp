// Launched by dbus-run-session. The test owns a private portal, with no desktop or display.
#include "../src/platform/screen_capture.hpp"
#include <systemd/sd-bus.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <thread>

namespace {
struct Portal {
    uint32_t available = 0, target = 0;
    std::string uri;
    bool cancel = false;
};

int targets(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void* data, sd_bus_error*) {
    return sd_bus_message_append(reply, "u", static_cast<Portal*>(data)->available);
}

int screenshot(sd_bus_message* call, void* data, sd_bus_error*) {
    auto& portal = *static_cast<Portal*>(data);
    const char* token = nullptr;
    sd_bus_message_skip(call, "s");
    sd_bus_message_enter_container(call, 'a', "{sv}");
    while (sd_bus_message_enter_container(call, 'e', "sv") > 0) {
        const char* key = nullptr;
        if (sd_bus_message_read(call, "s", &key) <= 0) return -EINVAL;
        if (std::string_view(key) == "handle_token") sd_bus_message_read(call, "v", "s", &token);
        else if (std::string_view(key) == "target") sd_bus_message_read(call, "v", "u", &portal.target);
        else sd_bus_message_skip(call, "v");
        sd_bus_message_exit_container(call);
    }
    if (!token) return -EINVAL;
    std::string sender = sd_bus_message_get_sender(call) + 1;
    std::replace(sender.begin(), sender.end(), '.', '_');
    const auto path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
    if (sd_bus_reply_method_return(call, "o", path.c_str()) < 0) return -EIO;
    return sd_bus_emit_signal(sd_bus_message_get_bus(call), path.c_str(), "org.freedesktop.portal.Request", "Response",
                              "ua{sv}", portal.cancel ? 1u : 0u, 1, "uri", "s", portal.uri.c_str());
}

const sd_bus_vtable table[]{
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("AvailableTargets", "u", targets, 0, 0),
    SD_BUS_METHOD("Screenshot", "sa{sv}", "o", screenshot, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};
}

int main() {
    setenv("WAYLAND_DISPLAY", "fixture", 1);
    unsetenv("DISPLAY");
    setenv("PATH", "/nonexistent", 1);
    sd_bus* bus = nullptr;
    Portal portal;
    if (sd_bus_open_user(&bus) < 0 || sd_bus_add_object_vtable(bus, nullptr, "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Screenshot", table, &portal) < 0 || sd_bus_request_name(bus, "org.freedesktop.portal.Desktop", 0) < 0) return 1;
    const auto file = std::filesystem::temp_directory_path() / ("launchme-portal-" + std::to_string(getpid()) + ".png");
    const auto png = image_codec::encodePng({image_codec::Format::png, 1, 1, {12, 45, 70, 255}});
    portal.uri = "file://" + file.string();
    const auto run = [&](uint32_t available, bool crop, bool cancel) {
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), png.size());
        portal.available = available;
        portal.target = 0;
        portal.cancel = cancel;
        std::jthread server([&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                const int rc = sd_bus_process(bus, nullptr);
                if (rc < 0) break;
                if (!rc) sd_bus_wait(bus, 10000);
            }
        });
        screen_capture::Request request;
        request.crop_to_window = crop;
        request.processes.push_back({1, 1});
        return screen_capture::capture(request);
    };
    const auto active = run(9, true, false);
    if (!active.ok || active.image.pixels != std::vector<uint8_t>{12, 45, 70, 255} || portal.target != 8) return 2;
    if (!run(1, true, false).ok || portal.target != 0) return 3;
    if (!run(9, false, false).ok || portal.target != 0) return 4;
    if (run(9, true, true).ok || portal.target != 8) return 5;
    sd_bus_flush_close_unref(bus);
    std::filesystem::remove(file);
}
