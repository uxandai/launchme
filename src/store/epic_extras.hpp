#pragma once
// The optional parts of a game in the install dialog. An Epic game's: its build's install tags (high-resolution
// textures, voices) and the player's own DLC, read from what Legendary says of the game (`legendary info --json`);
// the names of the tags come from Legendary's published lists, for the games that have one. A GOG game's: its DLC.
#include "gog_install.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace json { struct Value; }

namespace epic {
struct Extra {
    std::string id;                // The list's key, a tag, or a DLC's app name.
    std::wstring name, note;
    std::vector<std::string> tags; // Empty: a DLC.
    uint64_t disk = 0, download = 0; // 0: not known.
    bool dlc = false, language = false;
    bool on = false;
    bool fixed = false;            // Here already and not to be taken away (GOG's DLC): its switch stays on.
};
struct ExtraSizes { uint64_t disk = 0, download = 0; };
struct Extras {
    std::vector<std::string> required;        // Tags of the game itself; "": the files without one. Empty: nothing to choose by tags.
    std::vector<Extra> items;
    std::map<std::string, ExtraSizes> sizes;  // Of each tag's files.
    bool installed = false, outdated = false; // The game is here already; Epic has a newer build of it.
};
// A tag that may stand on a command line and in Legendary's settings.
bool extraTag(std::string_view tag);
// `info`: `legendary info --json`; `names`: the published list, or empty; `installed`: Legendary's installed.json
// (null: none); `language`: "pl", its voices are chosen by default. nullopt: not an answer about a game.
std::optional<Extras> readExtras(std::string_view info, std::string_view names, const json::Value* installed, const std::string& app, std::string_view language);
// Switches one part. A part that holds another one (Fortnite's epic textures hold the high ones) goes with it.
void toggleExtra(Extras&, size_t item);
// Everything chosen, the game itself included.
ExtraSizes chosenSizes(const Extras&);
// The optional parts alone, files they share counted once: the chosen ones, or all there are.
ExtraSizes partSizes(const Extras&, bool all);
// What a DLC takes, from `legendary info --json` of the DLC itself: a game's own answer does not say.
bool readDlcSize(std::string_view info, Extra& dlc);
gog::ExtrasChoice extrasChoice(const Extras&);
// A GOG build's DLC as such a list. `here`: those the game has; `switched`: what the player chose so far. Otherwise
// an installed game keeps to what it has and a new one gets everything. The game's own name goes from theirs.
Extras gogExtras(const gog::InstallerChoice&, std::wstring_view game, const std::vector<std::string>& here, const std::map<std::string, bool>& switched, bool installed);
}
