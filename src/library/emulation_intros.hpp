#pragma once

#include "emulation_platforms.hpp"
#include "../model/game.hpp"
#include "../platform/file_io.hpp"

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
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
    return !effectiveConsolePlatform(game).empty();
}

// Canonical platform slug for an emulated game or a game overridden to a console via "Pokazuj jako"
// ("switch", "switch2", "wii", "wiiu", "gamecube", "ps1", "ps2", "ps3", "xbox", ...). Resolves the
// combined "Wii / GameCube" Dolphin platform from the ROM path or launch arguments when possible.
inline std::wstring slugForGame(const Game& game) {
    const auto console = effectiveConsolePlatform(game);
    if (console.empty()) return {};
    if (console == L"Wii / GameCube") {
        const auto rom = detail::lower(game.rom.wstring());
        const auto args = detail::lower(game.play_action->arguments);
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
    if (const auto* platform = findEmulationPlatform(console)) {
        if (!platform->slug.empty() && platform->slug != L"pc") return std::wstring(platform->slug);
    }
    // Fallback for custom platform names not in the table: compact lowercase ASCII stem.
    auto fallback = detail::lower(console);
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
    else if (slug == L"xboxone") { stems.emplace_back(L"xbox_one"); stems.emplace_back(L"xbox one"); }
    else if (slug == L"xboxseries") { stems.emplace_back(L"xbox_series"); stems.emplace_back(L"xbox series"); }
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

// Opening backdrop tone for each console intro so the 2 s lead-in curtain fades smoothly to black
// (dark intros like GameCube, PS1/2/3, Switch, Xbox) or to light/white (Wii, Wii U, Dreamcast…).
inline LeadColor leadInColor(std::wstring_view slug) {
    if (slug == L"wii") return {0.851f, 0.851f, 0.851f, true};
    if (slug == L"wiiu") return {0.961f, 0.961f, 0.961f, true};
    if (slug == L"gba") return {0.745f, 0.745f, 0.745f, true};
    if (slug == L"gb") return {0.835f, 0.929f, 0.761f, true};
    if (slug == L"dreamcast" || slug == L"nds" || slug == L"gbc")
        return {0.96f, 0.96f, 0.96f, true};
    return {0.0f, 0.0f, 0.0f, false};
}

inline std::filesystem::path userDirectory(const std::filesystem::path& config_dir) {
    return config_dir / L"emulation" / L"intros";
}

inline constexpr std::string_view guide_filename = "HOW_TO_ADD_INTROS.txt";

inline std::string_view guideText() {
    return
        "Launchme - Console Startup Intros for Emulated Games\n"
        "====================================================\n"
        "\n"
        "Launchme does not bundle copyrighted console startup videos.\n"
        "To play a console intro when launching an emulated game, drop your own\n"
        "video files directly into this folder.\n"
        "\n"
        "Recommended format\n"
        "------------------\n"
        "  - .mp4 (H.264 video + AAC stereo audio, 1080p)\n"
        "  - Other supported extensions: .webm, .mkv, .mov, .m4v, .wmv\n"
        "\n"
        "File names (by console slug)\n"
        "----------------------------\n"
        "  Nintendo Switch        -> switch.mp4\n"
        "  Nintendo Switch 2      -> switch2.mp4      (aliases: switch_2.mp4)\n"
        "  Nintendo Wii           -> wii.mp4\n"
        "  Nintendo Wii U         -> wiiu.mp4         (aliases: wii_u.mp4)\n"
        "  Nintendo GameCube      -> gamecube.mp4     (aliases: gc.mp4)\n"
        "  PlayStation (PS1)      -> ps1.mp4          (aliases: psx.mp4)\n"
        "  PlayStation 2          -> ps2.mp4\n"
        "  PlayStation 3          -> ps3.mp4\n"
        "  PlayStation 4 / 5 / PSP-> ps4.mp4, ps5.mp4, psp.mp4, psvita.mp4\n"
        "  Xbox family            -> xbox.mp4, xbox360.mp4, xboxone.mp4, xboxseries.mp4\n"
        "  Other systems          -> <slug>.mp4 (e.g. n64.mp4, snes.mp4, nes.mp4,\n"
        "                            gba.mp4, nds.mp4, 3ds.mp4, dreamcast.mp4,\n"
        "                            saturn.mp4, megadrive.mp4)\n"
        "\n"
        "How playback works\n"
        "------------------\n"
        "  - Toggle in Settings -> Interface / Emulation -> \"Emulation startup intro\".\n"
        "  - When you launch an emulated game, Launchme fades the screen over 2 seconds\n"
        "    (to light for bright intros like Wii / Wii U / Dreamcast, or to black for\n"
        "    dark intros) and plays the matching video on top while the emulator starts.\n"
        "  - Press Esc, Enter, Space, or gamepad A / B / X / Y to skip at any time.\n";
}

// Creates <config_dir>/emulation/intros and writes HOW_TO_ADD_INTROS.txt if it is missing.
inline std::filesystem::path ensureUserDirectoryWithGuide(const std::filesystem::path& config_dir) {
    const auto dir = userDirectory(config_dir);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto guide = dir / guide_filename;
    if (!file_io::isFile(guide)) {
        std::ofstream out(guide, std::ios::binary | std::ios::trunc);
        if (out) {
            const auto text = guideText();
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
    }
    return dir;
}

} // namespace emulation_intros
