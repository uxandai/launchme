#pragma once
// A plugin's mods for emulated Switch games (SDK 2, "gameFiles"): prepared by the plugin in its own folder, put by Launchme into the
// emulator's folder for that game's mods, beside the player's. Each carries a note of whose it is, so that only a plugin's
// own mods are replaced or taken away. Files only: on a worker.
#include "../library/emulator_mods.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace plugins::game_mods {
inline constexpr const char* note_name = ".launchme-plugin.json";
struct Mod { std::string name, version; bool enabled = true; };
struct Place {
    std::string title_id;          // Upper-case hex; empty when the game's file does not say.
    std::filesystem::path folder;  // Of this game's mods; empty when the emulator's data was not found.
    std::vector<Mod> mods;         // This plugin's.
    bool ready() const { return !folder.empty(); }
};
Place place(const emulator_mods::Profile& profile, const std::string& plugin);
bool safeName(std::string_view name); // One folder: letters, digits, spaces, "-", "_", ".".

enum class Error { none, no_place, taken, empty, disk }; // taken: a mod of that name which is not the plugin's.
// `prepared`: the mod's contents (romfs, exefs). Copied beside the target first; the earlier version goes once the new one is whole.
Error install(const Place& place, const std::string& plugin, const Mod& mod, const std::filesystem::path& prepared);
Error remove(const Place& place, const std::string& plugin, const std::string& name);
} // namespace plugins::game_mods
