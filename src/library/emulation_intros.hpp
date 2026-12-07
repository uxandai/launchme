#pragma once

#include "emulation_platforms.hpp"
#include "../model/game.hpp"
#include "../platform/file_io.hpp"

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Console startup intro videos for emulated games (e.g. switch.mp4, ps2.mp4, gamecube.mp4).
// Looked up first in the user's config folder (<config>/emulation/intros), then in the
// application's assets/intros directory, so users can drop or override any console's intro.
namespace emulation_intros {

inline constexpr std::array<std::wstring_view, 6> extensions{
    L".mp4", L".webm", L".mkv", L".mov", L".m4v", L".wmv"
};

namespace detail {
inline std::wstring lower(std::wstring_view text) {
    std::wstring out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return out;
}

inline bool containsAny(std::wstring_view haystack, std::initializer_list<std::wstring_view> needles) {
    for (const auto needle : needles)
        if (haystack.find(needle) != std::wstring_view::npos) return true;
    return false;
}
} // namespace detail

inline bool isEmulatedGame(const Game& game) {
    return isGame(game) && game.kind == GameKind::nonsteam && !game.platform.empty() && game.platform != L"PC";
}

// Canonical platform slug for an emulated game ("switch", "switch2", "wii", "wiiu", "gamecube",
// "ps1", "ps2", "ps3", "xbox", ...). Resolves the combined "Wii / GameCube" Dolphin platform
// from the ROM path or launch arguments when possible.
inline std::wstring slugForGame(const Game& game) {
    if (!isEmulatedGame(game)) return {};
    if (game.platform == L"Wii / GameCube") {
        const auto rom = detail::lower(game.rom.wstring());
        const auto args = detail::lower(game.play_action.arguments);
        const auto ext = detail::lower(game.rom.extension().wstring());
        if (ext == L".gcm" || ext == L".gcz" || ext == L".ciso" ||
            detail::containsAny(rom, {L"\\gc\\", L"/gc/", L"\\gamecube\\", L"/gamecube/", L"\\ngc\\", L"/ngc/"}) ||
            detail::containsAny(args, {L"\\gc\\", L"/gc/", L"\\gamecube\\", L"/gamecube/", L"\\ngc\\", L"/ngc/"}))
            return L"gamecube";
        if (ext == L".wbfs" || ext == L".wad" ||
            detail::containsAny(rom, {L"\\wii\\", L"/wii/"}) ||
            detail::containsAny(args, {L"\\wii\\", L"/wii/"}))
            return L"wii";
        return L"wii";
    }
    if (const auto* platform = findEmulationPlatform(game.platform)) {
        if (!platform->slug.empty() && platform->slug != L"pc") return std::wstring(platform->slug);
    }
    // Fallback for custom platform names not in the table: compact lowercase ASCII stem.
    auto fallback = detail::lower(game.platform);
    std::erase_if(fallback, [](wchar_t ch) { return ch == L' ' || ch == L'-' || ch == L'_' || ch == L'/' || ch == L'\\'; });
    return fallback == L"pc" ? std::wstring{} : fallback;
}

inline std::vector<std::wstring> stemsForSlug(std::wstring_view slug) {
    std::vector<std::wstring> stems;
    if (slug.empty()) return stems;
    stems.emplace_back(slug);
    if (slug == L"gamecube") stems.emplace_back(L"gc");
    else if (slug == L"ps1") stems.emplace_back(L"psx");
    else if (slug == L"switch2") { stems.emplace_back(L"switch_2"); stems.emplace_back(L"switch 2"); }
    else if (slug == L"wiiu") { stems.emplace_back(L"wii_u"); stems.emplace_back(L"wii u"); }
    else if (slug == L"xbox360") stems.emplace_back(L"xbox_360");
    return stems;
}

inline std::filesystem::path find(const Game& game, const std::vector<std::filesystem::path>& roots) {
    const auto slug = slugForGame(game);
    if (slug.empty()) return {};
    const auto stems = stemsForSlug(slug);
    for (const auto& root : roots) {
        if (root.empty()) continue;
        for (const auto& stem : stems) {
            for (const auto ext : extensions) {
                const auto candidate = root / (stem + std::wstring(ext));
                if (file_io::isFile(candidate)) return candidate;
            }
        }
    }
    return {};
}

struct LeadColor {
    float r = 0.0f, g = 0.0f, b = 0.0f;
    bool light = false;
};

// Opening backdrop tone for each console intro so the 3 s lead-in curtain fades smoothly to black
// (dark intros like GameCube, PS1/2/3, Switch, Xbox) or to light/white (Wii, Wii U, Dreamcast…).
inline LeadColor leadInColor(std::wstring_view slug) {
    if (slug == L"wii") return {0.851f, 0.851f, 0.851f, true};
    if (slug == L"wiiu") return {0.961f, 0.961f, 0.961f, true};
    if (slug == L"dreamcast" || slug == L"gba" || slug == L"nds" || slug == L"3ds")
        return {0.96f, 0.96f, 0.96f, true};
    return {0.0f, 0.0f, 0.0f, false};
}

} // namespace emulation_intros
