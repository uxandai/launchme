#include "theme_preset.hpp"
#include "dir_walk.hpp"
#include "file_io.hpp"
#include "atomic_file.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <system_error>
#include <type_traits>

namespace theme_preset {
namespace {
#define LAUNCHME_LOOK_AUDIO(X) \
    X(ui_sound) X(ui_sound_pack) X(ui_volume) X(ui_muted) X(ui_sound_moves) X(ui_sound_menus) \
    X(ui_sound_launch) X(ui_sound_keys) X(ui_sound_jingles) X(toast_sound) X(music_theme) X(music_file) X(music_path)

void copyAudio(const AppSettings& from, AppSettings& to) {
#define COPY_AUDIO(field) to.field = from.field;
    LAUNCHME_LOOK_AUDIO(COPY_AUDIO)
#undef COPY_AUDIO
    to.music_volume = from.music_volume;
}

#define LAUNCHME_LOOK_FIELDS(X) \
    X(home_layout) X(font_family) X(cover_accent_rgb) X(ui_accent_rgb) X(button_rgb) X(button_idle) \
    X(glow_level) X(glow_pulse) X(glow_trace) X(cover_art_glow) X(glass_sweep) X(focus_spring) X(focus_gap) X(background_grid) \
    X(background_grid_style) X(tile_shape) X(tile_entrance) X(console_colors) X(panel_borders) \
    X(screen_transitions) X(screen_bend) X(glass) X(glass_rgb) X(glass_rgb_level) X(panel_combined) X(details_window) X(settings_icons_top) X(hint_style) X(hint_size) X(hint_colors) X(hint_glyphs) X(input_hints) X(hints_clean) X(tv_scheme) X(tv_square) X(menu_dialog) X(menu_side) X(search_art) X(search_look) X(home_tiles) X(home_top) X(home_inside) X(add_game_tile) X(stores_tile) \
    X(show_categories) X(shelves_posters) X(shelves_steam) X(shelves_category_all) X(shelves_achievements) X(shelves_hero_facts) X(shelves_size) X(shelves_lift) X(shelves_logo_center) \
    X(mist_top) X(mist_expand) X(mist_text) X(mist_compact) X(mist_summary) X(xmb_text) X(xmb_lower) X(xmb_compact) X(xmb_hide_meta) X(psfive_text) X(psfive_lower) X(psfive_compact) X(psfive_hide_meta) X(blade_shape) X(blades_art) X(blades_categories) X(blades_library) X(blades_stores) X(blades_downloads) X(blades_shots) X(blades_glance) X(blades_assistant) X(blades_music) X(blades_achievements) X(blades_longest) X(blades_gallery) X(blades_phone) X(strips_slanted) X(album_slanted) X(psfive_summary) \
    X(xmb_posters) X(xmb_landscape) X(xmb_recent_icon) X(xmb_favorites_icon) X(xmb_title_glow) X(xmb_icons_only) X(xmb_size) \
    X(flix_fields) X(flix_summary) X(flix_size) X(flix_category_all) X(flix_category_tabs) X(flix_rail) \
    X(metro_category_tabs) X(xmb_achievements) X(xmb_platform_badge) X(metro_title_corner) X(metro_3d) X(metro_light) X(snitch_colour_icons) \
    X(showcase_ground) X(showcase_letters) X(showcase_colour) X(showcase_order) X(showcase_across) X(showcase_timeline) X(glassy_dim) X(glassy_tint) X(glassy_large_tiles) X(glassy_title) X(glassy_list_meta) X(glassy_visualizer) X(glassy_video) X(glassy_clock) X(psfive_size) X(psfive_clock) X(psfive_dim) X(psfive_details) \
    X(psfive_category_tabs) X(home_tab_icons) X(wallpaper) X(wallpaper_file) X(wallpaper_id) \
    X(wallpaper_menus) X(wallpaper_artwork) X(wallpaper_tiles) X(wallpaper_upscale) \
    X(hide_home_game_background) X(hide_details_game_background) X(artwork_fit) X(artwork_zoom) X(artwork_clarity) X(backdrop_fade) \
    X(boot_video_file) X(boot_video_id) X(boot_video_title) X(boot_video_random) X(boot_video_fill) \
    X(exit_animation) X(exit_style) X(exit_color_rgb) X(boot_logo) X(overlay_style) \
    X(crt) X(crt_mask) X(crt_warp_x) X(crt_warp_y) X(crt_mask_level) X(crt_scanlines) X(crt_glow) X(crt_phosphor)
} // namespace

void copyLook(const AppSettings& from, AppSettings& to) {
#define LAUNCHME_COPY(field) to.field = from.field;
    LAUNCHME_LOOK_FIELDS(LAUNCHME_COPY)
#undef LAUNCHME_COPY
    copyAudio(from, to);
    to.drawer = from.drawer;
}

bool sameLook(const AppSettings& a, const AppSettings& b) {
#define LAUNCHME_COMPARE(field) if (!(a.field == b.field)) return false;
    LAUNCHME_LOOK_FIELDS(LAUNCHME_COMPARE)
    LAUNCHME_LOOK_AUDIO(LAUNCHME_COMPARE)
#undef LAUNCHME_COMPARE
    if (std::abs(a.music_volume - b.music_volume) >= 0.0005f) return false;
    // Saved with six digits: close is the same.
    return std::abs(a.drawer.opacity - b.drawer.opacity) < 0.0005f && std::abs(a.drawer.fade_fraction - b.drawer.fade_fraction) < 0.0005f;
}

namespace {
// Launchme: clean signature look — Mist shelves, top tabs, combined side panel, spring focus, frosted glass.
void launchmeDefault(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::shelves;
    s.shelves_steam = false; s.shelves_posters = false; s.mist_top = false; s.mist_text = false;
    s.shelves_size = 110; s.shelves_hero_facts = true; s.mist_summary = true;
    s.home_top = AppSettings::HomeTop::tabs; s.panel_combined = true;
    s.backdrop_fade = AppSettings::BackdropFade::both;
    s.ui_accent_rgb = 0xEEEEEE; s.button_rgb = 0xF5F5F5; s.button_idle = AppSettings::ButtonIdle::gray;
    s.cover_accent_rgb = 0; s.glow_level = 0.7f; s.glow_pulse = false; s.glow_trace = true; s.glass_sweep = true; s.focus_spring = true;
    s.glass = 0.7f; s.tile_shape = AppSettings::TileShape::squircle;
    s.font_family = L"Segoe UI"; s.hint_style = AppSettings::HintStyle::glass; s.hints_clean = true;
    s.crt = false;
}
// Blades 360: smooth arc blades with posters, Xbox green accent and rounded covers.
void blades360(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::blades;
    s.blade_shape = AppSettings::BladeShape::arc; s.blades_art = AppSettings::BladeArt::posters;
    s.ui_accent_rgb = 0x52B043; s.button_rgb = 0x52B043; s.button_idle = AppSettings::ButtonIdle::dark;
    s.cover_accent_rgb = 0x52B043; s.focus_spring = true;
    s.tile_shape = AppSettings::TileShape::rounded;
    s.font_family = L"Segoe UI"; s.hint_style = AppSettings::HintStyle::glass;
    s.crt = false;
}
// Steam-ish: the default home with Steam's look (posters, Ostatnio grane as one row with a wide first tile),
// Steam's blue with a white focus frame, tiles with square corners.
void steamish(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::shelves;
    s.shelves_steam = true; s.shelves_posters = true; s.mist_top = false; s.mist_text = false;
    s.ui_accent_rgb = 0x1A9FFF; s.button_rgb = 0x1A9FFF; s.button_idle = AppSettings::ButtonIdle::gray;
    s.cover_accent_rgb = 0xFFFFFF; // A white focus frame, Steam's blue on switches and buttons.
    s.tile_shape = AppSettings::TileShape::square;
    s.font_family = L"Segoe UI";
    s.hint_style = AppSettings::HintStyle::glass;
    s.crt = false;
}
// Xbox-ish: Metro's pages of tiles under its own lower-case tabs, Xbox green, square tiles, Segoe UI.
void xboxish(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::metro;
    s.metro_category_tabs = false; s.metro_title_corner = false; s.metro_3d = true; s.metro_light = false;
    s.ui_accent_rgb = 0x107C10; s.button_rgb = 0x107C10; s.button_idle = AppSettings::ButtonIdle::dark;
    s.cover_accent_rgb = 0x107C10;
    s.tile_shape = AppSettings::TileShape::square;
    s.font_family = L"Segoe UI";
    s.hint_style = AppSettings::HintStyle::glass;
    s.crt = false;
}
// PS5-ish: PSfive's row of games over a full-screen picture under its own tabs (not the category strip), white
// focus and buttons with PlayStation blue as the accent, rounded tiles, the SST font.
void ps5ish(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::psfive;
    s.psfive_category_tabs = false; s.psfive_clock = true; s.psfive_lower = false; s.psfive_text = false;
    s.ui_accent_rgb = 0x0072CE; s.button_rgb = 0xF5F5F5; s.button_idle = AppSettings::ButtonIdle::gray;
    s.cover_accent_rgb = 0xFFFFFF;
    s.tile_shape = AppSettings::TileShape::rounded;
    s.font_family = L"SST";
    s.hint_style = AppSettings::HintStyle::white;
    s.crt = false;
}
// PS3-ish: the XMB with landscape game icons (as PS3 games have), the unfocused icons translucent and the
// focused title glowing; white focus, square tiles, SST.
void ps3ish(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::xmb;
    s.xmb_landscape = true; s.xmb_posters = false; s.xmb_icons_only = true; s.xmb_title_glow = true;
    s.xmb_recent_icon = true; s.xmb_favorites_icon = true; s.xmb_platform_badge = false;
    s.xmb_text = false; s.xmb_lower = false; s.xmb_compact = false; s.xmb_hide_meta = false;
    s.ui_accent_rgb = 0xEEEEEE; s.button_rgb = 0xF5F5F5; s.button_idle = AppSettings::ButtonIdle::gray;
    s.cover_accent_rgb = 0xFFFFFF;
    s.tile_shape = AppSettings::TileShape::square;
    s.font_family = L"SST";
    s.hint_style = AppSettings::HintStyle::glass;
    s.crt = false;
}
// Switch-ish: Snitch's one row of games and its dock with the discs in colour, the pulsing cyan focus
// frame, rounded tiles, white buttons and hints.
void switchish(AppSettings& s) {
    s.home_layout = AppSettings::HomeLayout::snitch;
    s.snitch_colour_icons = true;
    s.ui_accent_rgb = 0x00C3E3; s.button_rgb = 0xF5F5F5; s.button_idle = AppSettings::ButtonIdle::gray;
    s.cover_accent_rgb = 0x00C3E3;
    s.glow_pulse = true; s.glow_trace = false;
    s.tile_shape = AppSettings::TileShape::rounded;
    s.font_family = L"Segoe UI";
    s.hint_style = AppSettings::HintStyle::white;
    s.crt = false;
}
constexpr Builtin ready_made[] = {{L"Launchme", launchmeDefault}, {L"PS5-ish", ps5ish}, {L"Steam-ish", steamish},
                                  {L"Xbox-ish", xboxish}, {L"Blades 360", blades360}, {L"PS3-ish", ps3ish}, {L"Switch-ish", switchish}};
} // namespace

std::span<const Builtin> builtins() { return ready_made; }

const Builtin* builtin(std::wstring_view name) {
    for (const auto& look : ready_made) {
        if (look.name.size() != name.size()) continue;
        if (std::equal(look.name.begin(), look.name.end(), name.begin(), [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); }))
            return &look;
    }
    return nullptr;
}

bool matches(const Builtin& look, const AppSettings& settings) {
    AppSettings applied = settings;
    look.apply(applied);
    return sameLook(applied, settings);
}

std::wstring cleanName(std::wstring_view name) {
    std::wstring clean;
    for (const wchar_t ch : name) {
        if (ch < 32 || std::wstring_view(L"<>:\"/\\|?*").find(ch) != std::wstring_view::npos) continue;
        clean.push_back(ch);
    }
    const auto first = clean.find_first_not_of(L" .");
    if (first == std::wstring::npos) return {};
    clean = clean.substr(first, clean.find_last_not_of(L" .") - first + 1);
    if (clean.size() > 40) clean.resize(40);
    // Windows device names are not file names.
    std::wstring upper = clean;
    for (auto& ch : upper) ch = static_cast<wchar_t>(std::towupper(ch));
    for (const auto* reserved : {L"CON", L"PRN", L"AUX", L"NUL", L"COM1", L"COM2", L"COM3", L"LPT1", L"LPT2", L"LPT3"})
        if (upper == reserved) return {};
    return clean;
}

std::filesystem::path folder() { return userConfigDirectory() / L"themes"; }

std::filesystem::path fileFor(std::wstring_view name, const std::filesystem::path& base) {
    const auto clean = cleanName(name);
    return clean.empty() ? std::filesystem::path{} : base / (clean + L".ini");
}

std::vector<std::wstring> list(const std::filesystem::path& base) {
    std::vector<std::wstring> names;
    std::error_code error;
    for (const auto& entry : dir_walk::Entries(base)) {
        if (!entry.is_regular_file(error) || entry.path().extension() != L".ini") continue;
        const auto name = entry.path().stem().wstring();
        if (cleanName(name) == name) names.push_back(name);
    }
    std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                            [](wchar_t x, wchar_t y) { return std::towlower(x) < std::towlower(y); });
    });
    return names;
}

bool save(std::wstring_view name, const AppSettings& settings, const std::filesystem::path& base) {
    const auto file = fileFor(name, base);
    if (file.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(base, error);
    AppSettings look;
    copyLook(settings, look);
    return atomic_file::writeDurable(file, "theme_audio=1\n" + settingsText(look));
}

bool load(std::wstring_view name, AppSettings& settings, const std::filesystem::path& base) {
    const auto file = fileFor(name, base);
    std::error_code error;
    if (file.empty() || !std::filesystem::is_regular_file(file, error)) return false;
    const auto text = file_io::readTextWithoutBom(file, 1024 * 1024);
    if (text.empty() || text.find('\0') != std::string::npos || text.find('=') == std::string::npos) return false;
    auto look = parseAppSettings(text);
    // Legacy files serialized default audio values even though they only captured visuals.
    if (!text.starts_with("theme_audio=1\n") && !text.starts_with("theme_audio=1\r\n")) copyAudio(settings, look);
    copyLook(look, settings);
    return true;
}

bool remove(std::wstring_view name, const std::filesystem::path& base) {
    const auto file = fileFor(name, base);
    std::error_code error;
    return !file.empty() && std::filesystem::remove(file, error);
}

} // namespace theme_preset
