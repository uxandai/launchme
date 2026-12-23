#include "emulator_setup.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <fstream>
#include <set>

namespace emulator_setup {
namespace fs = std::filesystem;
using emulator_install::System;

std::vector<Offer> offers(System system) {
    static constexpr Offer table[] = {
        {L"retroarch", trKey(L"NES, SNES, N64, Game Boy, Mega Drive, automaty i inne")},
        {L"duckstation", L"PlayStation"},
        {L"pcsx2", L"PlayStation 2"},
        {L"ppsspp", L"PSP"},
        {L"dolphin", trKey(L"GameCube i Wii")},
        {L"melonds", L"Nintendo DS"},
        {L"azahar", L"Nintendo 3DS"},
        {L"cemu", L"Wii U"},
        {L"rpcs3", trKey(L"PlayStation 3 (mocny komputer)")},
        {L"xemu", L"Xbox", false},
        {L"xenia", trKey(L"Xbox 360 (mocny komputer)"), false},
        {L"vita3k", L"PS Vita", false},
        {L"shadps4", trKey(L"PlayStation 4 (mocny komputer)"), false},
    };
    std::vector<Offer> out;
    for (const auto& offer : table) if (emulator_install::available(offer.emulator, system)) out.push_back(offer);
    return out;
}

std::vector<std::wstring> folders(const std::vector<std::wstring>& emulators, const std::vector<emulation_scan::Rule>& rules) {
    // The same console under another region's name: one folder is enough, the others work when the player makes them.
    static const std::set<std::wstring_view> twins{L"famicom", L"sfc", L"sneshd", L"genesis", L"megacd", L"tg16", L"amiga600", L"amiga1200", L"primehack"};
    std::vector<std::wstring> out;
    for (const auto& rule : rules) {
        if (twins.contains(rule.system) || std::find(out.begin(), out.end(), rule.system) != out.end()) continue;
        if (std::any_of(rule.emulators.begin(), rule.emulators.end(), [&](const auto& id) { return std::find(emulators.begin(), emulators.end(), id) != emulators.end(); })) out.push_back(rule.system);
    }
    return out;
}

std::vector<std::wstring> cores(const std::vector<emulation_scan::Rule>& rules) {
    std::vector<std::wstring> out;
    for (const auto& rule : rules) {
        // A console with an emulator of its own starts there; the big picture of RetroArch is the rest.
        if (rule.core.empty() || (!rule.emulators.empty() && rule.emulators.front() != L"retroarch" && rule.emulators.front() != L"retrodeck")) continue;
        if (std::find(out.begin(), out.end(), rule.core) == out.end()) out.push_back(rule.core);
    }
    return out;
}

fs::path biosFolder(std::wstring_view emulator, const fs::path& program, System system, const emulator_saves::Environment& environment) {
    if (emulator == L"retroarch") {
        // A Mac's RetroArch reads its system folder in Documents, whatever its settings' folder.
        const auto base = system == System::mac ? fs::path{} : emulator_saves::dataFolder(emulator, program, environment);
        return base.empty() ? emulator_install::retroArchSystem(program, environment.home, system) : base / L"system";
    }
    if (emulator != L"duckstation" && emulator != L"pcsx2") return {};
    auto base = emulator_saves::dataFolder(emulator, program, environment);
    if (base.empty()) { // Not started yet: where it will make its folder.
        if (system == System::windows) base = program.parent_path();
        else if (system == System::mac) base = environment.app_data / (emulator == L"pcsx2" ? L"PCSX2" : L"DuckStation");
        else base = emulator == L"pcsx2" ? environment.app_data / L"PCSX2" : environment.local_app_data / L"duckstation";
    }
    return base / L"bios";
}
std::vector<std::string> biosSystems(std::wstring_view emulator) {
    if (emulator == L"duckstation") return {"psx"};
    if (emulator == L"pcsx2") return {"ps2"};
    return {};
}

std::map<std::wstring, fs::path> installed(const fs::path& config) {
    std::map<std::wstring, fs::path> out;
    for (const auto& game : recomp::loadState(config).games)
        if (file_io::isFile(game.program)) out[text_encoding::wideLenient(game.id)] = game.program;
    return out;
}

Result run(const Plan& plan, const MakeServices& make, const std::function<bool()>& cancelled, const std::function<void(const Event&)>& tell) {
    Result result;
    std::error_code ec;
    auto state = recomp::loadState(plan.config);
    auto present = plan.present;
    auto core_folder = plan.core_folder;
    for (size_t i = 0; i < plan.emulators.size(); ++i) {
        if (cancelled()) { result.cancelled = true; return result; }
        const auto& id = plan.emulators[i];
        tell({Part::emulator, i, {}});
        emulator_install::Request request;
        request.id = id; request.system = plan.system; request.root = plan.base / L"emulators"; request.config = plan.config;
        const auto key = text_encoding::utf8Lenient(id);
        if (const auto* before = state.find(key)) request.previous = *before;
        auto outcome = emulator_install::install(request, make(cancelled, [&](const recomp::Progress& progress) { tell({Part::emulator, i, progress}); }));
        result.emulators[id] = outcome.error;
        if (outcome.error == recomp::Error::cancelled) { result.cancelled = true; return result; }
        if (!outcome.ok()) continue;
        const auto program = outcome.game.program;
        if (auto* before = state.find(key)) *before = std::move(outcome.game); else state.games.push_back(std::move(outcome.game));
        recomp::saveState(state, plan.config); // At once: what is installed is known even if the rest is stopped.
        // On Windows these two keep their settings beside them when told so by a file: everything stays in the player's folder.
        if (plan.system == System::windows && (id == L"duckstation" || id == L"pcsx2") && emulator_saves::dataFolder(id, program, plan.environment).empty())
            std::ofstream(program.parent_path() / L"portable.txt", std::ios::app);
        std::erase_if(present, [&](const auto& one) { return one.first == id; });
        present.emplace_back(id, program);
        if (id == L"retroarch") core_folder = emulator_install::retroArchCores(program, plan.environment.home, plan.system);
    }
    if (!core_folder.empty()) {
        const auto services = make(cancelled, [](const recomp::Progress&) {});
        for (size_t i = 0; i < plan.cores.size(); ++i) {
            if (cancelled()) { result.cancelled = true; return result; }
            recomp::Progress progress;
            progress.done = i; progress.total = plan.cores.size();
            tell({Part::cores, i, progress});
            if (!emulator_install::installCore(plan.cores[i], core_folder, plan.system, plan.arm, plan.config / L"downloads", services)) ++result.cores_missing;
        }
    }
    if (cancelled()) { result.cancelled = true; return result; }
    tell({Part::files, 0, {}});
    for (const auto& name : plan.folders) {
        fs::create_directories(plan.roms / name, ec);
        if (!file_io::isFolder(plan.roms / name)) result.folders = false;
    }
    const auto library = plan.base / L"bios";
    fs::create_directories(library, ec);
    std::vector<emulation_bios::Place> places;
    for (const auto& [id, program] : present)
        if (auto folder = biosFolder(id, program, plan.system, plan.environment); !folder.empty()) places.push_back({std::move(folder), biosSystems(id)});
    result.bios = emulation_bios::collect(plan.bios, library, places);
    return result;
}
}
