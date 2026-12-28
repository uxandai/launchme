#pragma once
// What a platform's games came in and on: the package (its size in millimetres' proportions), its style and its
// medium. Półka's shelf, Coverflow and Big Box share it; package_look.hpp has the colours and the print.
#include "media_relief.hpp"
#include "../library/view_options.hpp"
#include "../model/game.hpp"
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>

namespace game_case {
enum class Package { keep_case, switch_case, big_box }; // Plastic for a disc, plastic for a card, cardboard.
enum class Media { disc, cartridge, floppy };
// Whose case it is: its size, plastic and print (package_look.hpp).
enum class Style : uint8_t { plain, big_box, switch1, switch2, xbox, xbox360, xbox_one, xbox_series, ps1, ps2, ps3, ps4, ps5, gamecube, wii, wii_u, psp, vita, ds, n3ds, dvd, blu_ray, cd };
struct Kind {
    Package package = Package::keep_case;
    Media media = Media::disc;
    bool red = false; // Switch 2: a red case and cartridge.
    Style style = Style::plain;
    media_relief::Shape shape = media_relief::Shape::card; // What the cartridge, diskette or UMD looks like.
};
// A bare disc; the rest, a UMD in its shell too, are drawn from media_relief.hpp.
inline bool bareDisc(const Kind& kind) { return kind.media == Media::disc && kind.shape != media_relief::Shape::umd; }
inline Kind kindOf(std::wstring_view platform) {
    if (platform == L"DOS") return {Package::big_box, Media::floppy, false, Style::big_box, media_relief::Shape::floppy525};
    if (platform == L"Amiga") return {Package::big_box, Media::floppy, false, Style::big_box, media_relief::Shape::floppy35};
    // The cartridges came in cardboard boxes with a flap; Sega's in a plastic case.
    const struct { std::wstring_view name; media_relief::Shape shape; } boxed[] = {
        {L"N64", media_relief::Shape::n64}, {L"SNES", media_relief::Shape::snes}, {L"NES", media_relief::Shape::nes}, {L"Game Boy", media_relief::Shape::gameboy},
        {L"Game Boy Color", media_relief::Shape::gbc}, {L"Game Boy Advance", media_relief::Shape::gba}};
    for (const auto& one : boxed) if (platform == one.name) return {Package::big_box, Media::cartridge, false, Style::big_box, one.shape};
    if (platform == L"Mega Drive" || platform == L"Master System") return {Package::switch_case, Media::cartridge, false, Style::plain, media_relief::Shape::mega};
    if (platform == L"Switch") return {Package::switch_case, Media::cartridge, false, Style::switch1};
    if (platform == L"Switch 2") return {Package::switch_case, Media::cartridge, true, Style::switch2};
    if (platform == L"PS Vita") return {Package::switch_case, Media::cartridge, false, Style::vita, media_relief::Shape::vita};
    if (platform == L"DS") return {Package::switch_case, Media::cartridge, false, Style::ds, media_relief::Shape::ds};
    if (platform == L"3DS") return {Package::switch_case, Media::cartridge, false, Style::n3ds, media_relief::Shape::n3ds};
    if (platform == L"Dreamcast") return {Package::keep_case, Media::disc, false, Style::cd};
    if (platform == L"PSP") return {Package::keep_case, Media::disc, false, Style::psp, media_relief::Shape::umd};
    const struct { std::wstring_view name; Style style; } discs[] = {
        {L"Xbox", Style::xbox}, {L"Xbox 360", Style::xbox360}, {L"Xbox One", Style::xbox_one}, {L"Xbox Series", Style::xbox_series},
        {L"PS1", Style::ps1}, {L"PS2", Style::ps2}, {L"PS3", Style::ps3}, {L"PS4", Style::ps4},
        {L"PS5", Style::ps5}, {L"GameCube", Style::gamecube}, {L"Wii", Style::wii}, {L"Wii / GameCube", Style::wii}, {L"Wii U", Style::wii_u}};
    for (const auto& disc : discs) if (platform == disc.name) return {Package::keep_case, Media::disc, false, disc.style};
    return {};
}
// An older machine's game in RetroArch ("Retro"): its machine is known by the file's own extension or by the folder it lies in.
inline Kind retroKind(const std::filesystem::path& rom) {
    using media_relief::Shape;
    const auto plain = [](std::wstring text) {
        std::wstring out;
        for (const wchar_t c : text) if (c >= L'A' && c <= L'Z') out += static_cast<wchar_t>(c - L'A' + L'a'); else if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) out += c;
        return out;
    };
    const struct { std::wstring_view name; Shape shape; } known[] = {
        {L"a26", Shape::atari}, {L"atari2600", Shape::atari}, {L"pce", Shape::hucard}, {L"pcengine", Shape::hucard}, {L"tg16", Shape::hucard}, {L"turbografx16", Shape::hucard},
        {L"neo", Shape::aes}, {L"neogeo", Shape::aes}, {L"aes", Shape::aes}, {L"fds", Shape::fds}, {L"famicom", Shape::famicom}, {L"pegasus", Shape::famicom},
        {L"tap", Shape::cassette}, {L"tzx", Shape::cassette}, {L"t64", Shape::cassette}, {L"cdt", Shape::cassette}, {L"zxspectrum", Shape::cassette},
        {L"c64", Shape::cassette}, {L"commodore64", Shape::cassette}, {L"amstradcpc", Shape::cassette}, {L"gg", Shape::mega}, {L"gamegear", Shape::mega}, {L"sms", Shape::mega}};
    for (const auto& name : {plain(rom.extension().wstring()), plain(rom.parent_path().filename().wstring()), plain(rom.parent_path().parent_path().filename().wstring())})
        for (const auto& one : known) if (name == one.name) return {Package::big_box, Media::cartridge, false, Style::big_box, one.shape};
    return {};
}
inline Kind kindOf(std::wstring_view platform, const std::filesystem::path& rom) { return platform == L"Retro" ? retroKind(rom) : kindOf(platform); }
// An explicit per-game platform also identifies the packaging of a grouped copy.
inline std::wstring platformOf(const Game& game) {
    return hasDisplayPlatform(game) ? game.display_platform.get() : activePlatformName(game);
}
inline library_view::Box boxFor(const Game& game, library_view::Box fallback) {
    return hasDisplayPlatform(game) ? library_view::Box::automatic : fallback;
}
// The kind with the package the player chose (Pudełko in a view's options); what lay in it stays.
inline Kind packed(Kind kind, library_view::Box box) {
    using library_view::Box;
    switch (box) {
    case Box::big_box: kind.package = Package::big_box; kind.style = Style::big_box; break;
    case Box::dvd: kind.package = Package::keep_case; kind.style = Style::dvd; break;
    case Box::blu_ray: kind.package = Package::keep_case; kind.style = Style::blu_ray; break;
    case Box::jewel: kind.package = Package::keep_case; kind.style = Style::cd; break;
    default: break;
    }
    return kind;
}
// Front (width : height) and height (of a DVD case's 190 mm) of each package, the same on Półka's shelf
// and in Big Box. PC games keep the shelf's 2:3 poster.
//   DVD keep case 135 x 190 mm, Blu-ray case 135 x 171.5, CD jewel case 142 x 125, Switch 105 x 170,
//   PSP 99 x 168, PS Vita 105 x 135, DS / 3DS 122 x 135, Amiga big box about 22 x 29 cm (shown DVD-tall).
inline float aspect(const Kind& kind) {
    switch (kind.style) {
    case Style::big_box: return 0.76f;
    case Style::switch1: case Style::switch2: return 0.618f;
    case Style::dvd: case Style::xbox: case Style::xbox360: case Style::ps2: case Style::gamecube: case Style::wii: case Style::wii_u: return 0.711f;
    case Style::blu_ray: case Style::ps3: case Style::ps4: case Style::ps5: case Style::xbox_one: case Style::xbox_series: return 0.787f;
    case Style::cd: case Style::ps1: return 1.136f;
    case Style::psp: return 0.589f;
    case Style::vita: return 0.778f;
    case Style::ds: case Style::n3ds: return 0.904f;
    default: return 2.0f / 3.0f;
    }
}
inline float height(const Kind& kind) {
    switch (kind.style) {
    case Style::switch1: case Style::switch2: return 0.895f;
    case Style::blu_ray: case Style::ps3: case Style::ps4: case Style::ps5: case Style::xbox_one: case Style::xbox_series: return 0.903f;
    case Style::cd: case Style::ps1: return 0.658f;
    case Style::psp: return 0.884f;
    case Style::vita: case Style::ds: case Style::n3ds: return 0.711f;
    default: return 1.0f;
    }
}
// The radius of the disc that lay in it, of the box's height: 12 cm, GameCube's 8; a PC's cardboard box is some 24 cm tall.
inline float discRadius(const Kind& kind) {
    if (kind.style == Style::gamecube) return 40.0f / 190.0f;
    return kind.package == Package::big_box ? 60.0f / 240.0f : 60.0f / (190.0f * height(kind));
}
// Thickness, of the front's width: 14 mm DVD, 12 mm Blu-ray, 10 mm jewel case, 11 mm Switch case, 5 cm big box.
// The plastic cases are drawn slimmer than life: in the shelf's perspective their true thickness reads heavy.
inline float depth(const Kind& kind) {
    constexpr float slim = 0.62f;
    switch (kind.style) {
    case Style::big_box: return 0.23f;
    case Style::blu_ray: case Style::ps3: case Style::ps4: case Style::ps5: case Style::xbox_one: case Style::xbox_series: return 0.09f * slim;
    case Style::cd: case Style::ps1: return 0.07f * slim;
    case Style::psp: return 0.14f * slim;
    case Style::vita: case Style::ds: case Style::n3ds: return 0.11f * slim;
    case Style::plain: return 0.09f * slim;
    default: return 0.104f * slim;
    }
}
// A cardboard box as its scans show it (each width : height, the spine's too; 0: none): tall, square or wide, thick or
// thin. PC games also came in plastic, which such lists do not say: a disc's scans with those proportions are that case.
struct Scanned { Kind kind; float aspect, depth; }; // depth: of its height.
// `art`: the picture printed on a box nobody scanned; it is then as wide as a box's front may be, so none is cut away.
inline Scanned scanned(Kind kind, float usual_depth, float front, float back, float side, bool plastic, float art = 0) {
    if (side > 1) side = 1 / side;
    const float face = front > 0 ? front : back;
    if (plastic && kind.media == Media::disc) {
        if ((face == 0 ? side > 0 : face > 0.66f && face < 0.745f) && side < 0.105f) { // Of the spine alone too.
            kind.package = Package::keep_case; kind.style = Style::plain; return {kind, 0.711f, 0.074f}; }
        // A jewel case's leaflet is square and its back wider; without either a square front may be a box's.
        const bool slim = side > 0 ? side < 0.11f : back > 1.08f && back < 1.34f;
        if (front > 0.94f && front < 1.2f && slim) { kind.package = Package::keep_case; kind.style = Style::cd; return {kind, aspect(kind), 0.08f}; }
    }
    const bool printed = (art > 0.64f && art < 0.80f) || (kind.media == Media::cartridge && art > 1.25f && art < 1.45f);
    return {kind, face > 0 ? std::clamp(face, 0.60f, 1.60f) : printed ? art : aspect(kind), side > 0 && side < 0.45f ? std::clamp(side, 0.05f, 0.30f) : usual_depth};
}
}
