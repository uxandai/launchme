#pragma once
// Scans of a game's real box: its front, back and spine, and of the cartridge or disc that lay in it. Which there are is a list of ours (launchme-plugins, boxes/boxes.zip:
// names only, about 3 MB), downloaded once the player switches "Skany pudełek" on; the pictures come from the LaunchBox
// Games Database's server for the games the player looks at and the two on either side, and are kept. Nintendo's consoles also have
// GameTDB's scans of the whole wrap, cut here into its three parts.
#include "../model/game.hpp"
#include "../net/http.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace box_scans {
using Get = std::function<HttpResponse(const std::wstring&, const std::wstring&, size_t)>;
inline constexpr std::wstring_view list_address = L"https://raw.githubusercontent.com/uxandai/launchme-plugins/main/boxes/boxes.zip";
inline constexpr std::wstring_view picture_address = L"https://images.launchbox-app.com/";

struct Names { std::string front, back, spine, medium; };
struct Scans {
    std::vector<uint8_t> front, back, spine;
    std::vector<uint8_t> medium; // Its cartridge's or card's face, or its disc: the whole scan (medium_scan.hpp).
    bool any() const { return !front.empty() || !back.empty() || !spine.empty() || !medium.empty(); }
};
// The title as the list has it (launchme-plugins, tools/box_index.py): plain letters and digits, no articles, no "(…)".
std::string key(std::wstring_view title);
std::filesystem::path listFile(const std::filesystem::path& config_root);
// The list on disk, downloaded when it is missing or a month old. False: there is none and it could not be had.
bool prepare(const std::filesystem::path& config_root, const Get& get = httpGet);
std::optional<Names> find(const Game& game, const std::filesystem::path& config_root);
// The box's scans, kept ones first (including user custom picks); empty when nobody has scanned it.
Scans scans(const Game& game, const std::filesystem::path& config_root, const Get& get = httpGet);
// Direct catalog lookup (LaunchBox + GameTDB) ignoring any saved custom override, for searching in Artwork Browser.
Scans lookup(const Game& game, const std::filesystem::path& config_root, const Get& get = httpGet);
// Already-downloaded scans on disk only (never touches the network).
Scans cached(const Game& game, const std::filesystem::path& config_root);
// Saves user-picked or custom-matched box scans for this game and its active/overridden platform.
// `whole`: in place of all that was saved before, else only the parts given.
bool saveCustom(const Game& game, const Scans& box, const std::filesystem::path& config_root, bool whole = false);
// The player wants none for this game (and platform): scans() and cached() are empty until another is saved.
bool saveNone(const Game& game, const std::filesystem::path& config_root);
bool none(const Game& game, const std::filesystem::path& config_root);
// A whole wrap (back, spine, front in one picture) cut into three PNGs; `spine_share`: the spine's part of its width.
Scans cut(const std::vector<uint8_t>& wrap, float spine_share);
}
