#pragma once
#include "emulator_saves.hpp"

#include <functional>

namespace emulator_mods {
enum class Format { none, yuzu, ryujinx, dolphin, cemu, pcsx2, duckstation, rpcs3, xenia, ppsspp };
struct Option {
    std::wstring name;
    std::string group;
    bool enabled = false;
    std::filesystem::path source; // Mod directory or pack definition when supplied by the emulator.
    bool shared = false;         // A Cemu pack can apply to multiple games.
    std::vector<std::vector<std::string>> keys; // RPCS3: hash, patch, title, serial, version; one for each edition.
};
struct Profile {
    std::wstring serial;
    std::filesystem::path file, folder;
    std::string snapshot; // Digest only. Global configuration never goes to the UI.
    std::vector<Option> options;
    Format format = Format::none;
    bool writable = true;
    bool list_missing = false; // The emulator's own list of patches is not on this computer: fetchPatches can bring it.
};
Profile read(const emulator_saves::GameQuery& game, const emulator_saves::Environment& environment,
             bool load_options = true, const std::filesystem::path& lists = {});
bool toggle(const Profile& profile, size_t index);
// The list from the emulator's own project (never patches for a game that is not there): RPCS3's and Xenia's into their
// folder, where the emulator looks; PCSX2's and DuckStation's, which they carry themselves, into `lists` to choose from.
struct PatchSources {
    std::function<bool(const std::wstring& url, const std::filesystem::path& file)> download;
    std::function<bool(const std::filesystem::path& archive, const std::filesystem::path& folder)> extract;
};
bool fetchPatches(const Profile& profile, const PatchSources& sources, const std::filesystem::path& lists);
bool patches(const Profile& profile); // The emulator's own patches (emulator_patches.cpp), not mods in folders.
}
