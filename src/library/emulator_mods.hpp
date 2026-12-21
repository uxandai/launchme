#pragma once
#include "emulator_saves.hpp"

namespace emulator_mods {
enum class Format { none, yuzu, ryujinx, dolphin, cemu };
struct Option {
    std::wstring name;
    std::string group;
    bool enabled = false;
    std::filesystem::path source; // Mod directory or pack definition when supplied by the emulator.
    bool shared = false;         // A Cemu pack can apply to multiple games.
};
struct Profile {
    std::wstring serial;
    std::filesystem::path file, folder;
    std::string snapshot; // Digest only. Global configuration never goes to the UI.
    std::vector<Option> options;
    Format format = Format::none;
    bool writable = true;
};
Profile read(const emulator_saves::GameQuery& game, const emulator_saves::Environment& environment,
             bool load_options = true);
bool toggle(const Profile& profile, size_t index);
}
