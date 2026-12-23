// Linux side of power_plan.hpp, over D-Bus: power-profiles-daemon's interface, which TLP and tuned speak too, and
// SteamOS Manager on the session bus, which also has the TDP. Nothing writes to /sys: that needs an administrator.
#include "power_plan.hpp"
#include "dbus_property.hpp"

#include <algorithm>

namespace power_plan {
namespace {
using dbus_property::Place;
// The daemon's name today, and before its version 0.20.
constexpr Place profiles[] = {
    {G_BUS_TYPE_SYSTEM, "org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles"},
    {G_BUS_TYPE_SYSTEM, "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"}};
constexpr Place steam_profile{G_BUS_TYPE_SESSION, "com.steampowered.SteamOSManager1", "/com/steampowered/SteamOSManager1",
                              "com.steampowered.SteamOSManager1.PerformanceProfile1"};
constexpr Place steam_limit{G_BUS_TYPE_SESSION, "com.steampowered.SteamOSManager1", "/com/steampowered/SteamOSManager1",
                            "com.steampowered.SteamOSManager1.TdpLimit1"};

std::string text(const dbus_property::Value& value) {
    return dbus_property::isType(value, "s") ? std::string(g_variant_get_string(value.get(), nullptr)) : std::string{};
}
std::optional<unsigned> number(const Place& at, const char* name) {
    const auto value = dbus_property::get(at, name);
    if (!dbus_property::isType(value, "u")) return std::nullopt;
    return g_variant_get_uint32(value.get());
}

// Who keeps the modes here, the names it takes for them, and the active one's.
struct Keeper { const Place* place = nullptr; const char* property = nullptr; std::vector<Mode> modes; std::vector<std::string> names; std::string active; };
Keeper keeper() {
    Keeper found;
    for (const auto& place : profiles) {
        found.active = text(dbus_property::get(place, "ActiveProfile"));
        if (found.active.empty()) continue;
        std::vector<std::string> names;
        if (const auto list = dbus_property::get(place, "Profiles"); dbus_property::isType(list, "aa{sv}")) {
            GVariantIter rows;
            g_variant_iter_init(&rows, list.get());
            while (GVariant* row = g_variant_iter_next_value(&rows)) {
                const char* name = nullptr;
                if (g_variant_lookup(row, "Profile", "&s", &name) && name) names.emplace_back(name);
                g_variant_unref(row);
            }
        }
        found.place = &place; found.property = "ActiveProfile";
        found.names = namesByMode(names, found.modes);
        return found;
    }
    found.active = text(dbus_property::get(steam_profile, "PerformanceProfile"));
    if (const auto list = dbus_property::get(steam_profile, "AvailablePerformanceProfiles"); !found.active.empty() && dbus_property::isType(list, "as")) {
        std::vector<std::string> names;
        gsize count = 0;
        const gchar** each = g_variant_get_strv(list.get(), &count);
        for (gsize i = 0; i < count; ++i) names.emplace_back(each[i]);
        g_free(each);
        found.place = &steam_profile; found.property = "PerformanceProfile";
        found.names = namesByMode(names, found.modes);
    }
    return found;
}

std::optional<Limit> limit() {
    const auto minimum = number(steam_limit, "TdpLimitMin"), maximum = number(steam_limit, "TdpLimitMax"), now = number(steam_limit, "TdpLimit");
    if (!minimum || !maximum || !now || *maximum <= *minimum || *maximum > 200) return std::nullopt;
    Limit result{static_cast<int>(*minimum), static_cast<int>(*maximum), {}};
    if (*now >= *minimum && *now < *maximum) result.watts = static_cast<int>(*now); // At its highest: no limit.
    return result;
}
}

Status read() {
    Status status;
    status.battery = batteryStatus();
    readSupply("/sys/class/power_supply", status);
    auto found = keeper();
    status.modes = std::move(found.modes);
    status.mode = modeOf(found.active);
    status.limit = limit();
    return status;
}

bool setMode(Mode mode) {
    const auto found = keeper();
    const auto at = std::find(found.modes.begin(), found.modes.end(), mode);
    if (at == found.modes.end()) return false;
    return dbus_property::set(*found.place, found.property, g_variant_new_string(found.names[static_cast<size_t>(at - found.modes.begin())].c_str()));
}

bool setLimit(std::optional<int> watts) {
    const auto range = limit();
    if (!range) return false;
    const int value = watts ? std::clamp(*watts, range->minimum, range->maximum) : range->maximum;
    return dbus_property::set(steam_limit, "TdpLimit", g_variant_new_uint32(static_cast<guint32>(value)));
}
}
