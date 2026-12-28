#pragma once
// Gablota's consoles: which model of the pack (src/app/console_pack.cpp) stands for a tile of the home, who made the
// console and when it first went on sale anywhere (the timeline's order and the tile's facts).
#include "../model/game.hpp"

#include <algorithm>
#include <string_view>

namespace console_models {
struct Console {
    std::wstring_view platform; // Game::platform (emulation_platforms.hpp).
    std::string_view model;     // <model>.lmc or <model>.webp in the pack; empty: it has neither, the logo stays.
    int released = 0;           // yyyymmdd.
    std::wstring_view maker;
};
inline constexpr Console all[]{
    {L"NES", "famicom", 19830715, L"Nintendo"}, {L"Game Boy", "gameboy", 19890421, L"Nintendo"}, {L"SNES", "sfc", 19901121, L"Nintendo"},
    {L"N64", "n64", 19960623, L"Nintendo"}, {L"Game Boy Color", "gbc", 19981021, L"Nintendo"}, {L"Game Boy Advance", "gba", 20010321, L"Nintendo"},
    {L"GameCube", "gamecube", 20010914, L"Nintendo"}, {L"DS", "nds", 20041121, L"Nintendo"}, {L"Wii", "wii", 20061119, L"Nintendo"},
    {L"Wii / GameCube", "wii", 20061119, L"Nintendo"}, {L"3DS", "3ds", 20110226, L"Nintendo"}, {L"Wii U", "wiiu", 20121118, L"Nintendo"},
    {L"Switch", "switch", 20170303, L"Nintendo"}, {L"Switch 2", "switch2", 20250605, L"Nintendo"}, {L"PS1", "ps1", 19941203, L"Sony"},
    {L"PS2", "ps2", 20000304, L"Sony"}, {L"PS3", "ps3", 20061111, L"Sony"}, {L"PS4", "ps4", 20131115, L"Sony"}, {L"PS5", "ps5", 20201112, L"Sony"},
    {L"PSP", "psp", 20041212, L"Sony"}, {L"PS Vita", "psv", 20111217, L"Sony"}, {L"Master System", "mastersystem", 19851020, L"Sega"},
    {L"Mega Drive", "megadrive", 19881029, L"Sega"}, {L"Saturn", "saturn", 19941122, L"Sega"}, {L"Dreamcast", "dreamcast", 19981127, L"Sega"},
    {L"Xbox", "xbox", 20011115, L"Microsoft"}, {L"Xbox 360", "xbox360", 20051122, L"Microsoft"}, {L"Xbox One", "xboxone", 20131122, L"Microsoft"},
    {L"Xbox Series", "seriesx", 20201110, L"Microsoft"}, {L"Amiga", "amiga", 19850723, L"Commodore"}, {L"DOS", "dos", 19810812, L"IBM"},
    {L"Retro", "atari2600", 0, {}}, // Many consoles in one tile: the oldest of them stands for it.
};
// The console a home tile stands for; nullptr: none (a store, a studio, a game).
inline const Console* of(const Game& tile) {
    if (tile.kind != GameKind::platform) return nullptr;
    const std::wstring_view name = tile.platform;
    const auto found = std::find_if(std::begin(all), std::end(all), [&](const Console& one) { return one.platform == name; });
    return found == std::end(all) ? nullptr : found;
}
// The model drawn for a tile: its console's. PC stores (Steam, Xbox) are no consoles: they keep their logos.
inline std::string_view modelOf(const Game& tile) {
    const auto* console = of(tile);
    return console ? console->model : std::string_view{};
}
}
