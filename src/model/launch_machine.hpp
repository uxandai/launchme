#pragma once
// What this computer can make use of among the launch options: a switch for a card, desktop or tool that is not here
// is left out of the lists (src/app/compat_rows.cpp). Pure but for readMachine(), so it is unit-tested.
#include "launch_options_catalog.hpp"

#include <filesystem>
#include <vector>

namespace launch_machine {
struct Gpu { uint16_t vendor = 0, device = 0; bool operator==(const Gpu&) const = default; };
struct Machine {
    std::vector<Gpu> gpus;          // Empty: not known, so nothing is left out for its card.
    bool desktop_known = false, wayland = false, kde = false;
    bool tools_known = false, gamemode = false, mangohud = false, gamescope = false, lsfg = false;
    bool game_performance = false, dlss_swapper = false, bubblewrap = false;

    bool has(uint16_t vendor) const;
};
inline constexpr uint16_t nvidia = 0x10DE, amd = 0x1002, intel = 0x8086;

// The cards of <root>/card*/device ("/sys/class/drm"); connectors (card0-HDMI-A-1) are not cards.
std::vector<Gpu> readGpus(const std::filesystem::path& root);
// Why the option is of no use here; null: it is of use. An option that is already set is shown anyway (it has to be
// possible to turn it off): the caller's part.
const launch_options_catalog::Text* missing(const launch_options_catalog::Option& option, const Machine& machine);
} // namespace launch_machine
