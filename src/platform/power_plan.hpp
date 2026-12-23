#pragma once
// How the computer uses its power, for the drawer's Zasilanie page (src/app/drawer_page.cpp): the battery with what
// it gives and how long it lasts, the system's power mode, and the processor's power limit (TDP) of handhelds whose
// system or maker lets a program without administrator rights set it:
//   Windows  the power mode of Settings → Power (or the three classic plans when "Balanced" is not the active one);
//            TDP: ASUS ROG Ally, through the ASUS System Control Interface driver Armoury Crate uses.
//   Linux    power-profiles-daemon (or TLP and tuned in its place), else SteamOS Manager's performance profile;
//            TDP: SteamOS Manager (Steam Deck, Legion Go and ROG Ally on SteamOS and Bazzite).
//   macOS    the battery and whether Low Power Mode is on; only an administrator can change it.
// Nothing here is guessed for a computer it does not know: no TDP then.
#include "power.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace power_plan {
enum class Mode { saver, balanced, performance, custom }; // custom: the maker's own, whose TDP is the user's.

struct Limit {
    int minimum = 0, maximum = 0;  // Watts.
    std::optional<int> watts;      // Empty: the firmware's own.
    bool operator==(const Limit&) const = default;
};
struct Status {
    std::optional<BatteryStatus> battery;
    bool plugged = false;
    double watts = 0;  // Going out of the battery (or, charging, into it); 0: not known.
    int minutes = 0;   // Until it is empty (or full); 0: not known.
    std::vector<Mode> modes;
    std::optional<Mode> mode;
    std::optional<bool> low_power; // macOS: the system's own switch, only to be shown.
    std::optional<Limit> limit;
    bool operator==(const Status&) const = default;
};

// All three ask the system: call them on a worker.
Status read();
bool setMode(Mode mode);
bool setLimit(std::optional<int> watts); // Empty: back to the firmware's own.

// ---- Pure, for tests ----
// A profile's name as power-profiles-daemon, SteamOS Manager and platform_profile have it ("power-saver",
// "low-power", "quiet", "balanced", "performance", "custom"…); empty: one with no place among the modes.
std::optional<Mode> modeOf(std::string_view name);
// The names offered, one for each mode, in the modes' order.
std::vector<std::string> namesByMode(const std::vector<std::string>& names, std::vector<Mode>& modes);
std::vector<Mode> modesOf(const std::vector<std::string>& names);
const char* key(Mode mode);                    // "saver"…, as library.dat keeps it.
std::optional<Mode> modeOfKey(std::string_view key);

// What an ASUS handheld's firmware accepts, by its model ("ROG Ally X RC72LA_RC72LA"): the sustained limit's
// range, and the least its two short boosts take. The kernel's asus-armoury driver has the same numbers.
struct AllyLimits { int minimum = 0, maximum = 0, slow_minimum = 0, fast_minimum = 0; };
std::optional<AllyLimits> allyLimits(std::string_view model, bool plugged);

// Linux: draw and time of the battery under a /sys/class/power_supply folder.
void readSupply(const std::filesystem::path& power_supply, Status& status);
// "2 h 10 min" from minutes; empty for none.
std::wstring duration(int minutes);
}
