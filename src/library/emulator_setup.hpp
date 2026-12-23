#pragma once
// Emulacja → Konfiguracja: everything the wizard does to the disk, in one run on a worker. The emulators from
// their projects (emulator_install.hpp), RetroArch's cores, a folder per console named as ES-DE and EmuDeck name
// them, and the player's own BIOS files (emulation_bios.hpp) copied where each emulator looks for them.
#include "emulation_bios.hpp"
#include "emulation_scan.hpp"
#include "emulator_install.hpp"
#include "emulator_saves.hpp"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace emulator_setup {
// One line of the list: an emulator and the consoles it is offered for.
struct Offer {
    std::wstring_view emulator;  // emulators::Info::id.
    const wchar_t* systems;      // Shown; a tr key.
    bool on = true;              // Chosen from the start; not the ones that need a powerful computer.
};
std::vector<Offer> offers(emulator_install::System system);
// The folders to make for the chosen emulators: each console once, by ES-DE's name.
std::vector<std::wstring> folders(const std::vector<std::wstring>& emulators, const std::vector<emulation_scan::Rule>& rules);
// RetroArch's cores the built-in systems start with.
std::vector<std::wstring> cores(const std::vector<emulation_scan::Rule>& rules);
// Where an emulator reads BIOS files, also before its first start; empty: it has no such folder.
std::filesystem::path biosFolder(std::wstring_view emulator, const std::filesystem::path& program, emulator_install::System system, const emulator_saves::Environment& environment);
std::vector<std::string> biosSystems(std::wstring_view emulator); // Empty with a folder: every system (RetroArch).

// What Launchme installed before: ID → program (emulation_scan::Environment::own). `config`: <config>/emulators.
std::map<std::wstring, std::filesystem::path> installed(const std::filesystem::path& config);

struct Plan {
    emulator_install::System system = emulator_install::System::windows;
    bool arm = false;
    std::filesystem::path base, roms, config; // <base>/emulators and <base>/bios; the consoles' folders; <config>/emulators.
    std::vector<std::wstring> emulators, cores, folders;
    std::filesystem::path core_folder;        // Of a RetroArch already here; empty: of the one installed now.
    std::vector<emulation_bios::Owned> bios;
    std::vector<std::pair<std::wstring, std::filesystem::path>> present; // Emulators already here: they get the BIOS files too.
    emulator_saves::Environment environment;
};
enum class Part { emulator, cores, files };
struct Event { Part part = Part::emulator; size_t index = 0; recomp::Progress progress; }; // index: into Plan::emulators; the core.
struct Result {
    std::map<std::wstring, recomp::Error> emulators; // Each one of the plan that was tried.
    size_t cores_missing = 0, bios = 0;
    bool folders = true, cancelled = false;
};
using MakeServices = std::function<recomp::Services(std::function<bool()>, std::function<void(const recomp::Progress&)>)>;
Result run(const Plan& plan, const MakeServices& make, const std::function<bool()>& cancelled, const std::function<void(const Event&)>& tell);
}
