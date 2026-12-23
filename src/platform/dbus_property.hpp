#pragma once
// Linux only: one property of a D-Bus service, read or written with GDBus (power_plan_linux.cpp, radios_linux.cpp).
// A service that is not there, or refuses, is an empty answer: it is never started nor waited for long.
#include <gio/gio.h>

#include <memory>

namespace dbus_property {
struct Release { void operator()(GVariant* value) const { g_variant_unref(value); } };
using Value = std::unique_ptr<GVariant, Release>;

struct Place { GBusType bus; const char* service; const char* path; const char* interface_name; };

inline Value call(const Place& at, const char* method, GVariant* arguments, const GVariantType* reply, int timeout_ms) {
    GDBusConnection* bus = g_bus_get_sync(at.bus, nullptr, nullptr);
    if (!bus) { g_variant_unref(g_variant_ref_sink(arguments)); return {}; }
    GVariant* answer = g_dbus_connection_call_sync(bus, at.service, at.path, "org.freedesktop.DBus.Properties", method, arguments, reply,
                                                   G_DBUS_CALL_FLAGS_NONE, timeout_ms, nullptr, nullptr);
    g_object_unref(bus);
    return Value(answer);
}
inline Value get(const Place& at, const char* name) {
    const auto answer = call(at, "Get", g_variant_new("(ss)", at.interface_name, name), G_VARIANT_TYPE("(v)"), 1500);
    if (!answer) return {};
    GVariant* inside = nullptr;
    g_variant_get(answer.get(), "(v)", &inside);
    return Value(inside);
}
inline bool isType(const Value& value, const char* type) { return value && g_variant_is_of_type(value.get(), G_VARIANT_TYPE(type)); }
// polkit may ask for a password: long enough to type it.
inline bool set(const Place& at, const char* name, GVariant* value) {
    return static_cast<bool>(call(at, "Set", g_variant_new("(ssv)", at.interface_name, name, value), nullptr, 60000));
}
}
