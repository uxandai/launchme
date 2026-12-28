#pragma once
// Emulacja → Konfiguracja (src/app/emulator_setup.cpp): what the wizard knows between its steps.
#include "../library/emulator_setup.hpp"
#include "../ui/recomps_view.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace launcher_state {
struct EmulatorSetup {
    enum class Step { start, systems, bios, running, done };
    enum class Origin { launchme, existing, retrodeck }; // Whose folders are used.
    recomps_ui::State ui; // The installer's card with the steps at its left.
    Step step = Step::start;
    Origin origin = Origin::launchme;
    std::shared_ptr<const emulation_scan::Setup> found; // This computer without any choice of the player's; empty: still read.
    bool looking = false;
    int wanted = -1; // The first step's tile pressed while this computer is still read: taken once it is.
    std::filesystem::path base, roms;
    std::set<std::wstring> chosen;
    bool cores = false;                      // RetroArch is here already and misses some of its cores.
    std::vector<emulation_bios::Owned> bios; // The player's files recognised so far.
    std::vector<std::filesystem::path> firmware;
    bool searching = false, searched = false;
    std::filesystem::path searched_in; // The folder pointed at; empty: the usual ones.
    size_t search_seen = 0;
    std::shared_ptr<std::atomic_bool> search_cancel;
    // The run: one at a time, it goes on with the card closed.
    std::optional<emulator_setup::Plan> plan;
    std::shared_ptr<std::atomic_bool> cancel;
    emulator_setup::Event event;
    std::map<std::wstring, recomp::Error> finished;
    std::optional<emulator_setup::Result> result;
};
}
