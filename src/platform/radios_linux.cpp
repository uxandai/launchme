// Linux side of radios.hpp: NetworkManager's WirelessEnabled and the Powered of BlueZ's adapters.
#include "radios.hpp"
#include "dbus_property.hpp"
#include "wifi.hpp"

#include <string>
#include <vector>

namespace radios {
namespace {
using dbus_property::Place;
constexpr Place network{G_BUS_TYPE_SYSTEM, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager", "org.freedesktop.NetworkManager"};

bool flag(const Place& at, const char* name, bool otherwise = false) {
    const auto value = dbus_property::get(at, name);
    return dbus_property::isType(value, "b") ? g_variant_get_boolean(value.get()) != FALSE : otherwise;
}
Place adapterAt(const std::string& path) { return {G_BUS_TYPE_SYSTEM, "org.bluez", path.c_str(), "org.bluez.Adapter1"}; }

struct Adapter { std::string path; bool powered = false; };
std::vector<Adapter> adapters() {
    std::vector<Adapter> found;
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
    if (!bus) return found;
    // No auto start: BlueZ that does not run has no adapter to show.
    const dbus_property::Value answer(g_dbus_connection_call_sync(bus, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr,
        G_VARIANT_TYPE("(a{oa{sa{sv}}})"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, nullptr, nullptr));
    g_object_unref(bus);
    if (!answer) return found;
    GVariantIter* objects = nullptr;
    g_variant_get(answer.get(), "(a{oa{sa{sv}}})", &objects);
    const char* path = nullptr;
    GVariant* parts = nullptr;
    while (g_variant_iter_next(objects, "{&o@a{sa{sv}}}", &path, &parts)) {
        if (GVariant* adapter = g_variant_lookup_value(parts, "org.bluez.Adapter1", G_VARIANT_TYPE("a{sv}"))) {
            gboolean powered = FALSE;
            g_variant_lookup(adapter, "Powered", "b", &powered);
            found.push_back({path, powered != FALSE});
            g_variant_unref(adapter);
        }
        g_variant_unref(parts);
    }
    g_variant_iter_free(objects);
    return found;
}

// NetworkManager answers for Wi-Fi on a computer without any too: a device of type 2 (Wi-Fi) tells.
bool wirelessDevice() {
    const auto list = dbus_property::get(network, "AllDevices");
    if (!dbus_property::isType(list, "ao")) return false;
    GVariantIter each;
    g_variant_iter_init(&each, list.get());
    const char* path = nullptr;
    while (g_variant_iter_next(&each, "&o", &path)) {
        const auto type = dbus_property::get({G_BUS_TYPE_SYSTEM, "org.freedesktop.NetworkManager", path, "org.freedesktop.NetworkManager.Device"}, "DeviceType");
        if (dbus_property::isType(type, "u") && g_variant_get_uint32(type.get()) == 2) return true;
    }
    return false;
}
}

Status read() {
    Status status;
    if (wirelessDevice()) {
        status.wifi.present = true;
        status.wifi.on = flag(network, "WirelessEnabled");
        status.wifi.switchable = flag(network, "WirelessHardwareEnabled", true); // Off: a switch on the case.
    }
    for (const auto& adapter : adapters()) {
        status.bluetooth.present = status.bluetooth.switchable = true;
        status.bluetooth.on = status.bluetooth.on || adapter.powered;
    }
    if (!status.wifi.present || status.wifi.on) status.signal = wifiStrength();
    return status;
}

bool set(Kind kind, bool on) {
    if (kind == Kind::wifi) return dbus_property::set(network, "WirelessEnabled", g_variant_new_boolean(on));
    bool done = false;
    for (const auto& adapter : adapters())
        if (adapter.powered == on || dbus_property::set(adapterAt(adapter.path), "Powered", g_variant_new_boolean(on))) done = true;
    return done;
}
}
