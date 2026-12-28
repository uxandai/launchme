#include "../src/platform/theme_preset.hpp"

#include <cmath>
#include <iostream>
#include <Windows.h>

int main() {
    const auto base = std::filesystem::temp_directory_path() / L"launchme-theme-test";
    std::error_code error;
    std::filesystem::remove_all(base, error);

    if (theme_preset::cleanName(L"  My: look?/\\ ") != L"My look" || !theme_preset::cleanName(L"...").empty() ||
        !theme_preset::cleanName(L"con").empty() || theme_preset::cleanName(std::wstring(80, L'a')).size() != 40) return 1;
    if (!theme_preset::list(base).empty()) return 2; // No folder yet.

    AppSettings neon;
    neon.home_layout = AppSettings::HomeLayout::flix;
    neon.font_family = L"Consolas";
    neon.ui_accent_rgb = 0xE60012;
    neon.tile_shape = AppSettings::TileShape::square;
    neon.glass = 0.2f;
    neon.metro_light = true;
    neon.drawer.opacity = 0.5f;
    neon.windowed = true; // Not a look.
    neon.ui_sound_pack = L"Arcade";
    neon.ui_volume = 37;
    neon.ui_sound_keys = false;
    neon.music_volume = 0.13f;
    neon.music_path = L"Music/theme.flac";
    if (!theme_preset::save(L"Neon", neon, base) || !theme_preset::save(L"alpha", AppSettings{}, base)) return 3;
    if (theme_preset::save(L"???", neon, base) || theme_preset::list(base) != std::vector<std::wstring>{L"alpha", L"Neon"}) return 4;

    AppSettings mine;
    mine.windowed = false; mine.autostart = true;
    if (!theme_preset::load(L"Neon", mine, base)) return 5;
    if (!theme_preset::sameLook(mine, neon) || mine.windowed || !mine.autostart) return 6; // The look came, the rest stayed.
    if (mine.ui_sound_pack != neon.ui_sound_pack || mine.ui_volume != 37 || mine.ui_sound_keys ||
        mine.music_path != neon.music_path || mine.music_volume != neon.music_volume) return 101;
    if (!saveAppSettings(AppSettings{}, base / L"alpha.ini") || !theme_preset::load(L"alpha", mine, base) ||
        mine.ui_sound_pack != neon.ui_sound_pack || mine.music_volume != neon.music_volume) return 102;
    if (theme_preset::sameLook(mine, AppSettings{}) || theme_preset::load(L"missing", mine, base)) return 7;
    if (!theme_preset::remove(L"Neon", base) || theme_preset::remove(L"Neon", base) || theme_preset::list(base).size() != 1) return 8;

    // The ready-made looks: Launchme first; found by name in any case; each sets its own look and nothing else.
    const auto ready = theme_preset::builtins();
    if (ready.size() != 7 || ready[0].name != L"Launchme" || ready[4].name != L"Blades 360" || ready[2].name != L"Steam-ish" || ready[3].name != L"Xbox-ish" || ready[1].name != L"PS5-ish" ||
        ready[5].name != L"PS3-ish" || ready[6].name != L"Switch-ish") return 9;
    if (theme_preset::builtin(L"xbox-ISH") != &ready[3] || theme_preset::builtin(L"Xbox") || theme_preset::builtin(L"")) return 10;
    AppSettings base_look;
    base_look.home_layout = AppSettings::HomeLayout::flix; base_look.wallpaper = AppSettings::WallpaperKind::none; base_look.glass = 0.33f; base_look.windowed = true;
    for (const auto& look : ready) {
        AppSettings applied = base_look;
        if (theme_preset::matches(look, applied)) return 11; // The defaults are none of them.
        look.apply(applied);
        if (!theme_preset::matches(look, applied) || applied.glass != (look.name == L"Launchme" ? 0.7f : 0.33f) || !applied.windowed) return 12; // Only what makes the look.
        for (const auto& other : ready) if (&other != &look && theme_preset::matches(other, applied)) return 13; // All three differ.
    }
    AppSettings steam = base_look; ready[2].apply(steam);
    // Steam: posters with square corners, the first one wide.
    if (steam.home_layout != AppSettings::HomeLayout::shelves || !steam.shelves_steam || !steam.shelves_posters ||
        steam.tile_shape != AppSettings::TileShape::square || steam.ui_accent_rgb != 0x1A9FFF) return 14;
    AppSettings xbox = base_look; ready[3].apply(xbox);
    // Xbox-ish and PS5-ish: their layouts' own tabs, not the library's category strip.
    if (xbox.home_layout != AppSettings::HomeLayout::metro || xbox.tile_shape != AppSettings::TileShape::square || xbox.ui_accent_rgb != 0x107C10 ||
        xbox.metro_category_tabs) return 15;
    AppSettings ps5 = base_look; ready[1].apply(ps5);
    if (ps5.home_layout != AppSettings::HomeLayout::psfive || ps5.font_family != L"SST" || ps5.psfive_category_tabs) return 16;
    AppSettings ps3 = base_look; ready[5].apply(ps3);
    if (ps3.home_layout != AppSettings::HomeLayout::xmb || !ps3.xmb_landscape || ps3.xmb_posters || !ps3.xmb_icons_only || !ps3.xmb_title_glow) return 18;
    AppSettings console = base_look; ready[6].apply(console);
    if (console.home_layout != AppSettings::HomeLayout::snitch || !console.snitch_colour_icons || console.ui_accent_rgb != 0x00C3E3) return 19;
    // The ready-made looks turn the CRT filter off.
    AppSettings glassy = base_look; glassy.home_layout = AppSettings::HomeLayout::glassy; glassy.crt = true;
    for (size_t i = 0; i < ready.size(); ++i) { AppSettings other = glassy; ready[i].apply(other); if (other.crt) return 22; }
    // A saved look keeps the layout, its options and the CRT filter with its sliders.
    glassy.glassy_dim = 0.7f; glassy.crt_glow = 0.8f; glassy.crt_mask = 2;
    AppSettings loaded_glassy;
    if (!theme_preset::save(L"Moje szkło", glassy, base) || !theme_preset::load(L"Moje szkło", loaded_glassy, base) ||
        !theme_preset::sameLook(loaded_glassy, glassy) || loaded_glassy.home_layout != AppSettings::HomeLayout::glassy ||
        std::abs(loaded_glassy.glassy_dim - 0.7f) > 0.001f || !loaded_glassy.crt || loaded_glassy.crt_mask != 2 || std::abs(loaded_glassy.crt_glow - 0.8f) > 0.001f) return 23;
    if (!theme_preset::remove(L"Moje szkło", base)) return 24;
    // A changed ready-made look saved under its own name loads back as it was saved.
    xbox.glass = 0.9f;
    AppSettings loaded;
    if (!theme_preset::save(L"Moje Xbox", xbox, base) || !theme_preset::load(L"Moje Xbox", loaded, base) || !theme_preset::sameLook(loaded, xbox) ||
        theme_preset::matches(ready[3], AppSettings{})) return 17;

    std::filesystem::remove_all(base, error);
    std::cout << "Theme presets passed\n";
    return 0;
}
