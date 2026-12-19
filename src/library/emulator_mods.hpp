#pragma once
#include "emulator_saves.hpp"

namespace emulator_mods {
struct Option {
    std::wstring name;
    std::string group;
    bool enabled = false;
};
struct Profile {
    std::wstring serial;
    std::filesystem::path file;
    std::string snapshot;
    std::vector<Option> options;
};
Profile read(const emulator_saves::GameQuery& game, const emulator_saves::Environment& environment);
bool toggle(const Profile& profile, size_t index);
}
