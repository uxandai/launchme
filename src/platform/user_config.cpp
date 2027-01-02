#include "user_config.hpp"
#include "../store/epic_identifier.hpp"
#include "settings_owner.hpp"
#include "float_text.hpp"
#include "../dualsense_bridge/dualsense_effects.hpp"
#include "atomic_file.hpp"
#include "file_io.hpp"
#include "protected_file.hpp"
#include "sound_cues.hpp"
#include "music_themes.hpp"
#include "text_encoding.hpp"
#include "system.hpp"
#include "unicode_text.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <ShlObj.h>
#pragma comment(lib, "crypt32.lib") // protected_file: DPAPI.
#endif

#include <fstream>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <locale>
#include <mutex>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>
#include <chrono>
#include <thread>

std::filesystem::path userConfigDirectory() {
    if (const auto override_path = system_info::environment(L"LAUNCHME_CONFIG_DIR", 4095);
        override_path && std::filesystem::path(*override_path).is_absolute()) return *override_path;
#ifndef _WIN32
    // XDG: $XDG_DATA_HOME/launchme, else ~/.local/share/launchme (settings and data stay together, as in LocalAppData).
    if (const auto data = system_info::environment(L"XDG_DATA_HOME"); data && std::filesystem::path(*data).is_absolute())
        return std::filesystem::path(*data) / L"launchme";
    if (const auto home = system_info::environment(L"HOME"); home && std::filesystem::path(*home).is_absolute())
        return std::filesystem::path(*home) / L".local" / L"share" / L"launchme";
#else
    PWSTR folder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder))) {
        std::filesystem::path result = std::filesystem::path(folder) / L"Launchme";
        CoTaskMemFree(folder);
        return result;
    }
#endif
    return std::filesystem::temp_directory_path() / L"Launchme";
}

namespace {
std::mutex profile_mutex;
std::filesystem::path profile_folder;
}
std::filesystem::path profileDirectory() {
    const std::scoped_lock lock(profile_mutex);
    return profile_folder.empty() ? userConfigDirectory() : profile_folder;
}
void setProfileDirectory(std::filesystem::path folder) {
    const std::scoped_lock lock(profile_mutex);
    profile_folder = std::move(folder);
}

namespace {
// A key file's one line: no BOM, no line end, no trailing spaces; empty when it is not a key.
std::string secretLine(std::string bytes) {
    if (const auto end = bytes.find('\n'); end != std::string::npos) bytes.resize(end);
    if (bytes.size() >= 3 && bytes.substr(0, 3) == "\xef\xbb\xbf") bytes.erase(0, 3);
    while (!bytes.empty() && (bytes.back() == '\r' || bytes.back() == ' ')) bytes.pop_back();
    return bytes.size() > 1024 ? std::string{} : bytes;
}
}

std::wstring userSecret(const wchar_t* environment, const wchar_t* filename) {
    if (auto value = system_info::environment(environment, 1023); value && !value->empty()) return *value;
    return userSecretFile(userConfigDirectory() / filename);
}

std::wstring userSecretFile(const std::filesystem::path& file) {
    // Saved by launchme: readable only by this user (DPAPI; AES-GCM on Linux).
    if (const auto stored = protected_file::read(file, 8192)) return text_encoding::wide(secretLine(*stored));
    // A plain one-line file (written by hand, or by launchme up to 0.7.12): used, then encrypted in place.
    // Not an encrypted one that could not be opened now (a locked keyring, another user's DPAPI):
    // read as text it would be garbage, and encrypting that over it would lose the key for good.
    const auto head = file_io::readBytes(file, 8192);
#ifdef _WIN32
    static constexpr uint8_t encrypted[] = {0x01, 0x00, 0x00, 0x00, 0xD0, 0x8C, 0x9D, 0xDF}; // A DPAPI blob's version and provider.
#else
    static constexpr uint8_t encrypted[] = {'L', 'M', 'P', '1'}; // protected_file.cpp's magic.
#endif
    if (head.size() >= sizeof(encrypted) && std::equal(std::begin(encrypted), std::end(encrypted), head.begin())) return {};
    std::string bytes(head.begin(), head.end());
    bytes = secretLine(std::move(bytes));
    if (bytes.empty()) return {};
    auto value = text_encoding::wide(bytes);
    if (!value.empty()) protected_file::write(file, bytes, L"Launchme key");
    return value;
}

bool saveUserSecret(const wchar_t* filename, std::wstring_view value) {
    const auto first = value.find_first_not_of(L" \t\r\n");
    const auto file = userConfigDirectory() / filename;
    if (first == std::wstring_view::npos) { // Empty input removes the key.
        std::error_code ec;
        std::filesystem::remove(file, ec);
        return !ec;
    }
    value = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
    if (value.size() > 1024 || value.find_first_of(L"\r\n") != std::wstring_view::npos) return false;
    const auto bytes = text_encoding::utf8(std::wstring(value));
    return !bytes.empty() && protected_file::write(file, bytes, L"Launchme key");
}

bool storedUserSecret(const wchar_t* filename) {
    std::error_code ec;
    return std::filesystem::file_size(userConfigDirectory() / filename, ec) > 1 && !ec;
}

DrawerStyle parseDrawerStyle(std::string_view text) {
    DrawerStyle style;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        auto line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const size_t split = line.find('=');
        if (split == std::string_view::npos) continue;
        auto key = line.substr(0, split);
        auto value = line.substr(split + 1);
        const auto trim = [](std::string_view& part) {
            while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
            while (!part.empty() && (part.back() == ' ' || part.back() == '\r' || part.back() == '\t')) part.remove_suffix(1);
        };
        trim(key); trim(value);
        float number = 0;
        const auto parsed = float_text::fromChars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite(number)) continue;
        if (key == "drawer_opacity") style.opacity = std::clamp(number, 0.0f, 0.98f);
        else if (key == "drawer_fade_fraction") style.fade_fraction = std::clamp(number, 0.06f, 0.75f);
    }
    return style;
}

std::wstring companionUserName(std::wstring_view text) {
    std::wstring out;
    for (const wchar_t ch : text) {
        if (ch < L' ' || ch == 0x7F || ch == L'\u2039' || ch == L'\u203A' || ch == L'|') continue;
        if (ch == L' ' && (out.empty() || out.back() == L' ')) continue;
        out += ch;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    unicode_text::truncate(out, 40);
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

namespace {
// Plain on/off settings ("0" / "1"): one table, so the parser's if/else chain stays short.
struct FlagSetting { std::string_view key; bool AppSettings::* field; };
constexpr FlagSetting flag_settings[] = {
    {"show_emulation", &AppSettings::show_emulation}, {"home_rows_migrated", &AppSettings::home_rows_migrated},
    {"store_hub", &AppSettings::store_hub}, {"save_resume", &AppSettings::save_resume}, {"save_resume_ai", &AppSettings::save_resume_ai}, {"compat_auto_update", &AppSettings::compat_auto_update}, {"show_launchers", &AppSettings::show_launchers},
    {"hide_while_playing", &AppSettings::hide_while_playing},
    {"notifications_dnd", &AppSettings::notifications_dnd},
    {"steam_achievement_toasts", &AppSettings::steam_achievement_toasts},
    {"achievement_cards", &AppSettings::achievement_cards},
    {"achievement_local", &AppSettings::achievement_local},
    {"achievement_recomp", &AppSettings::achievement_recomp},
    {"achievement_gog", &AppSettings::achievement_gog},
    {"achievement_epic", &AppSettings::achievement_epic},
    {"achievement_aurelia", &AppSettings::achievement_aurelia},
    {"achievement_xbox", &AppSettings::achievement_xbox},
    {"achievement_retro", &AppSettings::achievement_retro},
    {"achievement_trophies", &AppSettings::achievement_trophies},
    {"keep_achievements", &AppSettings::keep_achievements},
    {"close_to_tray", &AppSettings::close_to_tray}, {"close_to_tray_told", &AppSettings::close_to_tray_told},
    {"mod_badges", &AppSettings::mod_badges},
    {"plugin_notices", &AppSettings::plugin_notices},
    {"mist_top", &AppSettings::mist_top},
    {"mist_expand", &AppSettings::mist_expand},
    {"mist_text", &AppSettings::mist_text},
    {"mist_compact", &AppSettings::mist_compact},
    {"mist_summary", &AppSettings::mist_summary},
    {"xmb_text", &AppSettings::xmb_text},
    {"xmb_lower", &AppSettings::xmb_lower},
    {"xmb_compact", &AppSettings::xmb_compact},
    {"xmb_hide_meta", &AppSettings::xmb_hide_meta},
    {"blades_categories", &AppSettings::blades_categories},
    {"blades_library", &AppSettings::blades_library},
    {"blades_stores", &AppSettings::blades_stores},
    {"blades_downloads", &AppSettings::blades_downloads},
    {"blades_shots", &AppSettings::blades_shots},
    {"blades_glance", &AppSettings::blades_glance},
    {"blades_assistant", &AppSettings::blades_assistant},
    {"blades_music", &AppSettings::blades_music},
    {"blades_achievements", &AppSettings::blades_achievements},
    {"blades_longest", &AppSettings::blades_longest},
    {"blades_gallery", &AppSettings::blades_gallery},
    {"blades_phone", &AppSettings::blades_phone},
    {"panel_combined", &AppSettings::panel_combined},
    {"settings_icons_top", &AppSettings::settings_icons_top},
    {"hint_colors", &AppSettings::hint_colors},
    {"hints_clean", &AppSettings::hints_clean},
    {"box_scans", &AppSettings::box_scans},
    {"strips_slanted", &AppSettings::strips_slanted},
    {"showcase_across", &AppSettings::showcase_across},
    {"showcase_timeline", &AppSettings::showcase_timeline},
    {"showcase_consoles", &AppSettings::showcase_consoles},
    {"album_slanted", &AppSettings::album_slanted},
    {"psfive_text", &AppSettings::psfive_text},
    {"psfive_lower", &AppSettings::psfive_lower},
    {"psfive_compact", &AppSettings::psfive_compact},
    {"psfive_hide_meta", &AppSettings::psfive_hide_meta},
    {"shelves_achievements", &AppSettings::shelves_achievements},
    {"xmb_achievements", &AppSettings::xmb_achievements},
    {"shelves_hero_facts", &AppSettings::shelves_hero_facts},
    {"shelves_logo_center", &AppSettings::shelves_logo_center},
    {"wallpaper_menus", &AppSettings::wallpaper_menus},
    {"wallpaper_artwork", &AppSettings::wallpaper_artwork},
    {"wallpaper_tiles", &AppSettings::wallpaper_tiles},
    {"hide_home_game_background", &AppSettings::hide_home_game_background},
    {"hide_details_game_background", &AppSettings::hide_details_game_background},
    {"wallpaper_upscale", &AppSettings::wallpaper_upscale},
    {"backgrounds_4k", &AppSettings::backgrounds_4k},
    {"boot_video_random", &AppSettings::boot_video_random},
    {"boot_video_fill", &AppSettings::boot_video_fill},
    {"emulation_launch_intro", &AppSettings::emulation_launch_intro},
    {"exit_animation", &AppSettings::exit_animation}, {"launch_status", &AppSettings::launch_status},
    {"add_game_tile", &AppSettings::add_game_tile},
    {"stores_tile", &AppSettings::stores_tile},
    {"screenshots_steam", &AppSettings::screenshots_steam},
    {"screenshots_tile", &AppSettings::screenshots_tile},
    {"glance_tile", &AppSettings::glance_tile},
    {"screenshots_bar", &AppSettings::screenshots_bar},
    {"shortcuts_direct", &AppSettings::shortcuts_direct},
    {"music_tile", &AppSettings::music_tile},
    {"music_bar", &AppSettings::music_bar},
    {"friends_bar", &AppSettings::friends_bar},
    {"quick_bar_fold", &AppSettings::quick_bar_fold},
    {"music_mute_on_game", &AppSettings::music_mute_on_game},
    {"music_resume_tv", &AppSettings::music_resume_tv},
    {"music_resume_desktop", &AppSettings::music_resume_desktop},
    {"screenshots_jpeg", &AppSettings::screenshots_jpeg},
    {"screenshots_outside_games", &AppSettings::screenshots_outside_games},
    {"clips", &AppSettings::clips},
    {"screenshot_custom_pad_lt", &AppSettings::screenshot_custom_pad_lt},
    {"psfive_details", &AppSettings::psfive_details},
    {"psfive_summary", &AppSettings::psfive_summary},
    {"details_media", &AppSettings::details_media},
    {"details_window", &AppSettings::details_window},
    {"menu_dialog", &AppSettings::menu_dialog},
    {"menu_side", &AppSettings::menu_side},
    {"metro_light", &AppSettings::metro_light},
    {"snitch_colour_icons", &AppSettings::snitch_colour_icons},
    {"glassy_large_tiles", &AppSettings::glassy_large_tiles},
    {"glassy_title", &AppSettings::glassy_title},
    {"glassy_list_meta", &AppSettings::glassy_list_meta},
    {"glassy_visualizer", &AppSettings::glassy_visualizer},
    {"glassy_video", &AppSettings::glassy_video},
    {"glassy_clock", &AppSettings::glassy_clock},
    {"qe_categories", &AppSettings::qe_categories},
    {"metro_category_tabs", &AppSettings::metro_category_tabs},
    {"xmb_platform_badge", &AppSettings::xmb_platform_badge},
    {"xmb_landscape", &AppSettings::xmb_landscape},
    {"xmb_recent_icon", &AppSettings::xmb_recent_icon},
    {"xmb_favorites_icon", &AppSettings::xmb_favorites_icon},
    {"xmb_title_glow", &AppSettings::xmb_title_glow},
    {"xmb_icons_only", &AppSettings::xmb_icons_only},
    {"metro_title_corner", &AppSettings::metro_title_corner},
    {"flix_category_tabs", &AppSettings::flix_category_tabs},
    {"psfive_category_tabs", &AppSettings::psfive_category_tabs},
    {"show_publishers", &AppSettings::show_publishers},
    {"show_developers", &AppSettings::show_developers},
    {"show_companies", &AppSettings::show_companies},
    {"show_updated_row", &AppSettings::show_updated_row},
    {"show_discovery_row", &AppSettings::show_discovery_row},
    {"home_tab_icons", &AppSettings::home_tab_icons},
    {"flix_rail", &AppSettings::flix_rail},
    {"start_hidden", &AppSettings::start_hidden},
    {"hud_enabled", &AppSettings::hud_enabled},
    {"hud_label_colors", &AppSettings::hud_label_colors},
    {"hud_cpu_load", &AppSettings::hud_cpu_load},
    {"hud_gpu_load", &AppSettings::hud_gpu_load},
    {"fps_graph", &AppSettings::fps_graph},
    {"fps_frametime", &AppSettings::fps_frametime},
    {"fps_frametime_spike", &AppSettings::fps_frametime_spike},
    {"fps_badges", &AppSettings::fps_badges},
    {"fps_limiter", &AppSettings::fps_limiter},
    {"fps_limit_precise", &AppSettings::fps_limit_precise},
    {"xbox_own_install", &AppSettings::xbox_own_install},
    {"texture_compression", &AppSettings::texture_compression},
    {"hq_effects", &AppSettings::hq_effects},
    {"desktop_pane_description_folded", &AppSettings::desktop_pane_description_folded},
    {"desktop_pane_info_folded", &AppSettings::desktop_pane_info_folded},
    {"aurelia", &AppSettings::aurelia},
    {"aurelia_intro_done", &AppSettings::aurelia_intro_done},
    {"steam_enabled", &AppSettings::steam_enabled},
    {"openbnet_enabled", &AppSettings::openbnet_enabled},
    {"aurelia_default", &AppSettings::aurelia_default},
    {"aurelia_windows_builds", &AppSettings::aurelia_windows_builds},
    {"aurelia_stand_in", &AppSettings::aurelia_stand_in},
    {"aurelia_cloud", &AppSettings::aurelia_cloud},
    {"recent_uninstalled", &AppSettings::recent_uninstalled},
    {"save_backup_after_game", &AppSettings::save_backup_after_game},
    {"save_backup_before_game", &AppSettings::save_backup_before_game},
    {"desktop_poster_glow", &AppSettings::desktop_poster_glow},
    {"desktop_glass", &AppSettings::desktop_glass},
    {"pad_cursor", &AppSettings::pad_cursor},
    {"crt", &AppSettings::crt},
    {"show_uninstalled", &AppSettings::show_uninstalled},
    {"merge_versions", &AppSettings::merge_versions},
    {"windowed", &AppSettings::windowed},
    {"launch_tv_mode", &AppSettings::launch_tv_mode},
    {"handheld_mode", &AppSettings::handheld_mode},
    {"handheld_detected", &AppSettings::handheld_detected},
    {"handheld_panel", &AppSettings::handheld_panel},
    {"pc_sources_detected", &AppSettings::pc_sources_detected},
    {"autostart", &AppSettings::autostart},
    {"low_memory", &AppSettings::low_memory},
    {"background_yield", &AppSettings::background_yield},
    {"desktop_platform_badges", &AppSettings::desktop_platform_badges},
    {"desktop_gray_uninstalled", &AppSettings::desktop_gray_uninstalled},
    {"desktop_sidebar_store", &AppSettings::desktop_sidebar_store},
    {"desktop_sidebar_platforms", &AppSettings::desktop_sidebar_platforms},
    {"desktop_sidebar_studios", &AppSettings::desktop_sidebar_studios},
    {"desktop_sidebar_music", &AppSettings::desktop_sidebar_music},
    {"desktop_maximized", &AppSettings::desktop_maximized},
    {"desktop_installed", &AppSettings::desktop_installed},
    {"desktop_narrow", &AppSettings::desktop_narrow},
    {"show_private", &AppSettings::show_private},
    {"show_store", &AppSettings::show_store},
    {"show_categories", &AppSettings::show_categories},
    {"xmb_posters", &AppSettings::xmb_posters},
    {"shelves_posters", &AppSettings::shelves_posters},
    {"shelves_category_all", &AppSettings::shelves_category_all},
    {"panel_borders", &AppSettings::panel_borders},
    {"ui_sound_moves", &AppSettings::ui_sound_moves},
    {"ui_sound_menus", &AppSettings::ui_sound_menus},
    {"ui_sound_keys", &AppSettings::ui_sound_keys},
    {"ui_sound_jingles", &AppSettings::ui_sound_jingles},
    {"boot_logo", &AppSettings::boot_logo},
    {"ui_sound_launch", &AppSettings::ui_sound_launch},
    {"ui_muted", &AppSettings::ui_muted},
    {"screen_transitions", &AppSettings::screen_transitions},
    {"screen_bend", &AppSettings::screen_bend},
    {"input_hints", &AppSettings::input_hints},
    {"glance", &AppSettings::glance},
    {"discord_web", &AppSettings::discord_web},
    {"discord_web_start", &AppSettings::discord_web_start},
    {"discord_presence", &AppSettings::discord_presence},
    {"web_pages_own", &AppSettings::web_pages_own},
    {"companion", &AppSettings::companion},
    {"companion_guests", &AppSettings::companion_guests},
    {"companion_gamification", &AppSettings::companion_gamification},
    {"companion_debug", &AppSettings::companion_debug},
    {"companion_model_info", &AppSettings::companion_model_info},
    {"companion_typing", &AppSettings::companion_typing},
    {"companion_weather", &AppSettings::companion_weather},
    {"companion_brief", &AppSettings::companion_brief},
    {"phone", &AppSettings::phone},
    {"show_battery", &AppSettings::show_battery},
    {"show_wifi", &AppSettings::show_wifi},
    {"home_inside", &AppSettings::home_inside},
    {"companion_remote", &AppSettings::companion_remote},
    {"companion_memory", &AppSettings::companion_memory},
    {"companion_notes", &AppSettings::companion_notes},
    {"companion_semantic_memory", &AppSettings::companion_semantic_memory},
    {"steam_silent_launch", &AppSettings::steam_silent_launch},
    {"steam_hide_launch_window", &AppSettings::steam_hide_launch_window},
    {"steam_account_switch", &AppSettings::steam_account_switch},
    {"steam_install_dialog", &AppSettings::steam_install_dialog},
    {"steam_collection_fallback", &AppSettings::steam_collection_fallback},
    {"steam_owned_live_refresh", &AppSettings::steam_owned_live_refresh},
    {"gog_comet", &AppSettings::gog_comet},
    {"store_cloud", &AppSettings::store_cloud},
    {"epic_free_games", &AppSettings::epic_free_games},
    {"gog_galaxy_service", &AppSettings::gog_galaxy_service},
    {"gog_overlay", &AppSettings::gog_overlay},
    {"game_videos", &AppSettings::game_videos},
    {"steam_trailers", &AppSettings::steam_trailers},
    {"emulation_names", &AppSettings::emulation_names},
    {"emulation_rom_art", &AppSettings::emulation_rom_art},
    {"console_colors", &AppSettings::console_colors},
    {"metro_3d", &AppSettings::metro_3d},
    {"psfive_clock", &AppSettings::psfive_clock},
    {"flix_category_all", &AppSettings::flix_category_all},
    {"quick_resume", &AppSettings::quick_resume},
    {"suspended_to_disk", &AppSettings::suspended_to_disk}, {"guide_home", &AppSettings::guide_home},
    {"overlay_pauses_game", &AppSettings::overlay_pauses_game},
    {"overlay_compat", &AppSettings::overlay_compat},
    {"phone_remote", &AppSettings::phone_remote},
    {"phone_keyboard", &AppSettings::phone_keyboard},
    {"phone_games", &AppSettings::phone_games},
    {"phone_friends", &AppSettings::phone_friends},
    {"phone_shots", &AppSettings::phone_shots},
    {"guide_overlay", &AppSettings::guide_overlay},
    {"game_fps", &AppSettings::game_fps},
    {"game_fps_low", &AppSettings::game_fps_low},
    {"steam_controller", &AppSettings::steam_controller},
    {"dualsense_bt_bridge", &AppSettings::dualsense_bt_bridge},
    {"dualsense_bt_speaker", &AppSettings::dualsense_bt_speaker},
    {"dualsense_bt_mic", &AppSettings::dualsense_bt_mic},
    {"dualsense_bt_prompt_dismissed", &AppSettings::dualsense_bt_prompt_dismissed},
    {"steam_controller_prompt_dismissed", &AppSettings::steam_controller_prompt_dismissed},
    {"dualsense_dsx_udp", &AppSettings::dualsense_dsx_udp},
    {"dualsense_game_light", &AppSettings::dualsense_game_light},
    {"focus_spring", &AppSettings::focus_spring},
    {"glow_pulse", &AppSettings::glow_pulse},
    {"glow_trace", &AppSettings::glow_trace},
    {"cover_art_glow", &AppSettings::cover_art_glow},
    {"glass_sweep", &AppSettings::glass_sweep},
    {"tv_square", &AppSettings::tv_square},
    {"desktop_square", &AppSettings::desktop_square},
    {"screensaver", &AppSettings::screensaver},
    {"drmfree_background", &AppSettings::drm_background},
    {"tour_done", &AppSettings::tour_done},
    {"update_check", &AppSettings::update_check},
};
bool parseFlagSetting(AppSettings& settings, std::string_view key, std::string_view value) {
    for (const auto& flag : flag_settings)
        if (flag.key == key) { if (value == "0" || value == "1") settings.*flag.field = value == "1"; return true; }
    return false;
}
// Interface look and layout options added after the main list (button colours, tile entrance,
// focus gap, search artwork, Flix icons, the default home's facts). True: the key was one of them.
bool parseLookSetting(AppSettings& settings, std::string_view key, std::string_view value) {
    const auto flag = [&](bool& target) { if (value == "0" || value == "1") target = value == "1"; return true; };
    if (key == "flix_top_icons") return true; // Retired: Flix has no icons in the corner any more.
    if (key == "shelves_steam") { flag(settings.shelves_steam); if (settings.shelves_steam) settings.shelves_posters = true; return true; }
    if (key == "focus_gap") {
        // 0 / 1 were the first version's off / outside.
        if (value == "0" || value == "none") settings.focus_gap = AppSettings::FocusGap::none;
        if (value == "1" || value == "outside") settings.focus_gap = AppSettings::FocusGap::outside;
        if (value == "inside") settings.focus_gap = AppSettings::FocusGap::inside;
        return true;
    }
    if (key == "overlay_key") { // The in-game overlay's keyboard shortcut.
        if (value == "shift_tab") settings.overlay_key = AppSettings::OverlayKey::shift_tab;
        if (value == "ctrl_tab") settings.overlay_key = AppSettings::OverlayKey::ctrl_tab;
        if (value == "shift_f1") settings.overlay_key = AppSettings::OverlayKey::shift_f1;
        if (value == "ctrl_shift_o") settings.overlay_key = AppSettings::OverlayKey::ctrl_shift_o;
        if (value == "none") settings.overlay_key = AppSettings::OverlayKey::none;
        return true;
    }
    if (key == "overlay_pad") { // ... and its pad button or pair.
        if (value == "guide") settings.overlay_pad = AppSettings::OverlayPad::guide;
        if (value == "view_menu") settings.overlay_pad = AppSettings::OverlayPad::view_menu;
        if (value == "sticks") settings.overlay_pad = AppSettings::OverlayPad::sticks;
        return true;
    }
    if (key == "overlay_style") { // The overlay's look: circles or the glass game bar.
        settings.overlay_style = value == "glass" ? AppSettings::OverlayStyle::glass : AppSettings::OverlayStyle::circles;
        return true;
    }
    if (key == "device_menu") { // Kontrolery and Dźwięk on the bar: the compact menu or the full-screen panels.
        settings.device_menu = value == "full" ? AppSettings::DeviceMenu::full : AppSettings::DeviceMenu::compact;
        return true;
    }
    if (key == "search_look") settings.search_look = value == "covers" ? AppSettings::SearchLook::covers : AppSettings::SearchLook::list;
    if (key == "search_art") {
        if (value == "square") settings.search_art = AppSettings::SearchArt::square;
        if (value == "poster") settings.search_art = AppSettings::SearchArt::poster;
        if (value == "landscape") settings.search_art = AppSettings::SearchArt::landscape;
        return true;
    }
    if (key == "tile_entrance") {
        if (value == "grow") settings.tile_entrance = AppSettings::TileEntrance::grow;
        if (value == "rise") settings.tile_entrance = AppSettings::TileEntrance::rise;
        if (value == "none") settings.tile_entrance = AppSettings::TileEntrance::none;
        return true;
    }
    if (key == "artwork_full") return true; // Until 1.0.2.
    if (key == "artwork_fit") {
        if (value == "smart") settings.artwork_fit = AppSettings::ArtworkFit::automatic;
        if (value == "whole") settings.artwork_fit = AppSettings::ArtworkFit::whole;
        if (value == "fill") settings.artwork_fit = AppSettings::ArtworkFit::fill;
        return true;
    }
    if (key == "backdrop_fade") {
        if (value == "bottom") settings.backdrop_fade = AppSettings::BackdropFade::bottom;
        if (value == "left") settings.backdrop_fade = AppSettings::BackdropFade::left;
        if (value == "diagonal") settings.backdrop_fade = AppSettings::BackdropFade::diagonal;
        if (value == "both") settings.backdrop_fade = AppSettings::BackdropFade::both;
        return true;
    }
    if (key == "achievement_sound") {
        for (size_t i = 0; i < achievement_sounds.size(); ++i)
            if (value == achievement_sounds[i]) settings.achievement_sound = static_cast<AppSettings::AchievementSound>(i);
        return true;
    }
    if (key == "achievement_place") {
        for (size_t i = 0; i < achievement_places.size(); ++i)
            if (value == achievement_places[i]) settings.achievement_place = static_cast<AppSettings::AchievementPlace>(i);
        return true;
    }
    if (key == "button_idle") {
        if (value == "gray") settings.button_idle = AppSettings::ButtonIdle::gray;
        if (value == "tinted") settings.button_idle = AppSettings::ButtonIdle::tinted;
        if (value == "dark") settings.button_idle = AppSettings::ButtonIdle::dark;
        return true;
    }
    if (key == "glass_color") {
        if (value == "none") settings.glass_rgb = 0;
        else if (value.size() == 7 && value.front() == '#') {
            uint32_t rgb = 0;
            const auto result = std::from_chars(value.data() + 1, value.data() + 7, rgb, 16);
            if (result.ec == std::errc{} && result.ptr == value.data() + 7) settings.glass_rgb = rgb ? rgb : 0x010101;
        }
        return true;
    }
    // Written as button_color up to 1.5.0, always: white was only the default there, now the accent is (a chosen white stays from here on).
    if (key == "button_color" && (value == "#F5F5F5" || value == "#f5f5f5")) return true;
    if (key == "button_fill" || key == "button_color") {
        // "accent": the interface accent; otherwise #RRGGBB (pure black is kept as #010101, 0 means accent).
        if (value == "accent") settings.button_rgb = 0;
        else if (value.size() == 7 && value.front() == '#') {
            uint32_t rgb = 0;
            const auto result = std::from_chars(value.data() + 1, value.data() + 7, rgb, 16);
            if (result.ec == std::errc{} && result.ptr == value.data() + 7) settings.button_rgb = rgb ? rgb : 0x010101;
        }
        return true;
    }
    return false;
}
// An emulator's or a system folder's ID: lower-case letters, digits, '-' and '_'.
bool emulatorKey(std::string_view value) {
    return !value.empty() && value.size() <= 32 && std::all_of(value.begin(), value.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'; });
}
// 0.5.1: emulator.<id>.program / emulator.<id>.arguments and system_emulator.<system>.
bool parseEmulatorSetting(AppSettings& settings, std::string_view key, std::string_view value) {
    if (key.starts_with("system_roms.")) {
        const auto system = key.substr(12);
        const auto text = text_encoding::wideLenient(value);
        if (emulatorKey(system) && text.find_first_of(L"\r\n") == std::wstring::npos) {
            if (text.empty()) settings.system_roms.erase(std::string(system));
            else if (std::filesystem::path(text).is_absolute()) settings.system_roms[std::string(system)] = text;
        }
        return true;
    }
    if (key.starts_with("system_emulator.")) {
        const auto system = key.substr(16);
        if (emulatorKey(system) && (value.empty() || emulatorKey(value))) {
            if (value.empty()) settings.system_emulator.erase(std::string(system));
            else settings.system_emulator[std::string(system)] = std::string(value);
        }
        return true;
    }
    if (!key.starts_with("emulator.")) return false;
    const auto rest = key.substr(9);
    const auto dot = rest.find('.');
    if (dot == std::string_view::npos) return true;
    const auto id = rest.substr(0, dot), field = rest.substr(dot + 1);
    if (!emulatorKey(id)) return true;
    const auto text = text_encoding::wideLenient(value);
    if (field == "program") {
        if (text.empty() || std::filesystem::path(text).is_absolute()) settings.emulator_overrides[std::string(id)].program = text;
    } else if (field == "arguments" && text.size() <= 2000 && text.find_first_of(L"\r\n") == std::wstring::npos) {
        settings.emulator_overrides[std::string(id)].arguments = text;
    }
    if (const auto found = settings.emulator_overrides.find(std::string(id));
        found != settings.emulator_overrides.end() && found->second.program.empty() && found->second.arguments.empty())
        settings.emulator_overrides.erase(found);
    return true;
}
// 0.4.9: artwork sources, the wallpaper, home tiles, PSfive's details, the menu dialog, Metro's light theme.
bool parseExtraSetting(AppSettings& settings, std::string_view key, std::string_view value) {
    if (key == "psfive_dim" || key == "glassy_dim") {
        float level = 0;
        const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
        if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level)) {
            if (key == "glassy_dim") settings.glassy_dim = std::clamp(level, 0.0f, 1.0f);
            else settings.psfive_dim = std::clamp(level, 0.0f, 1.0f);
        }
        return true;
    }
    if (key == "blade_shape") {
        using Shape = AppSettings::BladeShape;
        settings.blade_shape = value == "arc" ? Shape::arc : value == "straight" ? Shape::straight : Shape::classic;
        return true;
    }
    if (key == "blades_art") {
        using Art = AppSettings::BladeArt;
        settings.blades_art = value == "squares" ? Art::squares : value == "landscape" ? Art::landscape : Art::posters;
        return true;
    }
    if (key == "showcase_ground") {
        using Ground = AppSettings::ShowcaseGround;
        settings.showcase_ground = value == "night" ? Ground::night : value == "paper" ? Ground::paper : value == "wallpaper" ? Ground::wallpaper : value == "game" ? Ground::game : value == "solid" ? Ground::solid : Ground::colour;
        return true;
    }
    if (key == "showcase_colour") {
        using Colour = AppSettings::ShowcaseColour;
        settings.showcase_colour = value == "box" ? Colour::box : value == "sand" ? Colour::sand : value == "navy" ? Colour::navy : value == "graphite" ? Colour::graphite : value == "accent" ? Colour::accent : Colour::museum;
        return true;
    }
    if (key == "showcase_order") {
        using Order = AppSettings::ShowcaseOrder;
        settings.showcase_order = value == "oldest" ? Order::oldest : value == "newest" ? Order::newest : Order::usual;
        return true;
    }
    if (key == "showcase_letters") {
        settings.showcase_letters = value == "bold" ? AppSettings::ShowcaseLetters::bold : AppSettings::ShowcaseLetters::thin;
        return true;
    }
    if (key == "glassy_tint") {
        if (value == "neutral") settings.glassy_tint = AppSettings::GlassyTint::neutral;
        else if (value == "cover") settings.glassy_tint = AppSettings::GlassyTint::cover;
        else settings.glassy_tint = AppSettings::GlassyTint::dark;
        return true;
    }
    if (key == "artwork_sources_off") {
        settings.artwork_sources_off.clear();
        while (!value.empty()) {
            const auto comma = value.find(',');
            const auto item = value.substr(0, comma);
            if (!item.empty() && item.size() <= 32) settings.artwork_sources_off.insert(std::string(item));
            value = comma == std::string_view::npos ? std::string_view{} : value.substr(comma + 1);
        }
        return true;
    }
    if (key == "wallpaper") {
        if (value == "none") settings.wallpaper = AppSettings::WallpaperKind::none;
        if (value == "picture") settings.wallpaper = AppSettings::WallpaperKind::picture;
        if (value == "video") settings.wallpaper = AppSettings::WallpaperKind::video;
        return true;
    }
    if (key == "wallpaper_file") { settings.wallpaper_file = std::filesystem::path(text_encoding::wideLenient(value)); return true; }
    if (key == "wallpaper_id") {
        uint32_t id = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), id);
        if (error == std::errc{} && end == value.data() + value.size()) settings.wallpaper_id = id;
        return true;
    }
    if (key == "boot_video_file") { settings.boot_video_file = std::filesystem::path(text_encoding::wideLenient(value)); return true; }
    if (key == "music_path") { settings.music_path = std::filesystem::path(text_encoding::wideLenient(value)); return true; }
    if (key == "boot_video_title") {
        auto title = text_encoding::wideLenient(value);
        if (title.size() > 120) title.resize(120);
        settings.boot_video_title = std::move(title);
        return true;
    }
    if (key == "boot_video_id") {
        uint32_t id = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), id);
        if (error == std::errc{} && end == value.data() + value.size()) settings.boot_video_id = id;
        return true;
    }
    if (key == "exit_color") {
        if (value == "accent") settings.exit_color_rgb = 0;
        else if (value.size() == 7 && value.front() == '#') {
            uint32_t rgb = 0;
            const auto result = std::from_chars(value.data() + 1, value.data() + 7, rgb, 16);
            if (result.ec == std::errc{} && result.ptr == value.data() + 7) settings.exit_color_rgb = rgb ? rgb : 0x010101;
        }
        return true;
    }
    if (key == "home_tiles") {
        if (value == "layout") settings.home_tiles = AppSettings::HomeTiles::layout;
        if (value == "first") settings.home_tiles = AppSettings::HomeTiles::first;
        if (value == "last") settings.home_tiles = AppSettings::HomeTiles::last;
        return true;
    }
    if (key == "save_backup_limit_gb") {
        for (const int gb : {0, 1, 5, 10, 25, 50, 100}) if (value == std::to_string(gb)) settings.save_backup_limit_gb = gb;
        return true;
    }
    if (key == "save_backup_keep") {
        if (value == "1" || value == "3" || value == "5" || value == "10") settings.save_backup_keep = value == "10" ? 10 : value[0] - '0';
        return true;
    }
    if (key == "two_pads_category") {
        if (!value.empty() && value.size() < 120) settings.two_pads_category = std::string(value);
        return true;
    }
    if (key == "two_pads_library") {
        if (value == "0" || value == "1") settings.two_pads_library = value == "1";
        return true;
    }
    if (key == "studio_min_games") {
        if (value == "1" || value == "2" || value == "3" || value == "5") settings.studio_min_games = value[0] - '0';
        return true;
    }
    if (key == "tv_scheme" || key == "desktop_scheme") {
        auto& scheme = key == "tv_scheme" ? settings.tv_scheme : settings.desktop_scheme;
        if (value == "system") scheme = AppSettings::Scheme::system;
        else if (value == "dark") scheme = AppSettings::Scheme::dark;
        else if (value == "light") scheme = AppSettings::Scheme::light;
        return true;
    }
    if (key == "home_top") {
        settings.home_top = value == "tabs" ? AppSettings::HomeTop::tabs : value == "hidden" ? AppSettings::HomeTop::hidden : AppSettings::HomeTop::categories;
        return true;
    }
    if (key == "phone_live_port") {
        int port = 0;
        if (std::from_chars(value.data(), value.data() + value.size(), port).ec == std::errc{} && (port == 0 || (port >= 1024 && port <= 65535))) settings.phone_live_port = port;
        return true;
    }
    if (key == "phone_port") {
        int port = 0;
        if (std::from_chars(value.data(), value.data() + value.size(), port).ec == std::errc{} && port >= 1024 && port <= 65535) settings.phone_port = port;
        return true;
    }
    if (key == "exit_style") {
        for (size_t i = 0; i < exit_style_names.size(); ++i)
            if (value == exit_style_names[i]) settings.exit_style = static_cast<AppSettings::ExitStyle>(i);
        return true;
    }
    if (key == "less_motion") {
        int kept = 0;
        if (std::from_chars(value.data(), value.data() + value.size(), kept).ec == std::errc{}) settings.less_motion = std::clamp(kept, 0, 511);
        return true;
    }
    if (key == "tv_text") {
        if (value.size() == 1 && value[0] >= '0' && value[0] <= '2') settings.tv_text = value[0] - '0';
        return true;
    }
    if (key == "launch_centre") {
        for (size_t i = 0; i < launch_centre_names.size(); ++i)
            if (value == launch_centre_names[i]) settings.launch_centre = static_cast<AppSettings::LaunchCentre>(i);
        return true;
    }
    if (key == "hint_style") {
        if (value == "glass") settings.hint_style = AppSettings::HintStyle::glass;
        else if (value == "white") settings.hint_style = AppSettings::HintStyle::white;
        else if (value == "solid") settings.hint_style = AppSettings::HintStyle::solid;
        else if (value == "outline") settings.hint_style = AppSettings::HintStyle::outline;
        else if (value == "museum") settings.hint_style = AppSettings::HintStyle::museum;
        return true;
    }
    if (key == "hint_size") {
        if (value.size() == 1 && value[0] >= '0' && value[0] <= '2') settings.hint_size = value[0] - '0';
        return true;
    }
    if (key == "emulation_source") { settings.emulation_source = value == "steam" ? AppSettings::EmulationSource::steam : AppSettings::EmulationSource::roms; return true; }
    if (key == "screenshots_folder") {
        const auto text = text_encoding::wideLenient(value);
        if (text.empty() || (std::filesystem::path(text).is_absolute() && text.find_first_of(L"\r\n") == std::wstring::npos))
            settings.screenshots_folder = text;
        return true;
    }
    if (key == "screenshot_key") {
        if (value == "alt_f12") settings.screenshot_key = AppSettings::ScreenshotKey::alt_f12;
        else if (value == "f12") settings.screenshot_key = AppSettings::ScreenshotKey::f12;
        else if (value == "ctrl_shift_s") settings.screenshot_key = AppSettings::ScreenshotKey::ctrl_shift_s;
        else if (value == "alt_s") settings.screenshot_key = AppSettings::ScreenshotKey::alt_s;
        else if (value == "print_screen") settings.screenshot_key = AppSettings::ScreenshotKey::print_screen;
        else if (value == "none") settings.screenshot_key = AppSettings::ScreenshotKey::none;
        return true;
    }
    if (key == "screenshot_pad") {
        if (value == "guide_rb") settings.screenshot_pad = AppSettings::ScreenshotPad::guide_rb;
        else if (value == "guide_rt") settings.screenshot_pad = AppSettings::ScreenshotPad::guide_rt;
        else if (value == "view_rb") settings.screenshot_pad = AppSettings::ScreenshotPad::view_rb;
        else if (value == "lb_rb_view") settings.screenshot_pad = AppSettings::ScreenshotPad::lb_rb_view;
        else if (value == "none") settings.screenshot_pad = AppSettings::ScreenshotPad::none;
        return true;
    }
    if (key == "screenshot_custom_vk" || key == "screenshot_custom_mods" || key == "screenshot_custom_pad") {
        uint32_t v = 0;
        const auto [end, err] = std::from_chars(value.data(), value.data() + value.size(), v);
        if (err == std::errc{} && end == value.data() + value.size()) {
            if (key == "screenshot_custom_vk") settings.screenshot_custom_vk = v;
            else if (key == "screenshot_custom_mods") settings.screenshot_custom_mods = v & 0xFu;
            else settings.screenshot_custom_pad = v & 0xFFFFu;
        }
        return true;
    }
    if (key == "emulation_roms") {
        const auto decoded = text_encoding::wide(value);
        if (std::filesystem::path(decoded).is_absolute()) settings.emulation_roms = decoded;
        return true;
    }
    if (key == "screenshots_extra") {
        const std::filesystem::path decoded = text_encoding::wide(value);
        auto& extra = settings.screenshots_extra;
        if (decoded.is_absolute() && extra.size() < 32 && std::find(extra.begin(), extra.end(), decoded) == extra.end()) extra.push_back(decoded);
        return true;
    }
    if (key == "emulation_roms_extra") {
        const std::filesystem::path decoded = text_encoding::wide(value);
        if (decoded.is_absolute() && settings.emulation_roms_extra.size() < 32 &&
            std::find(settings.emulation_roms_extra.begin(), settings.emulation_roms_extra.end(), decoded) == settings.emulation_roms_extra.end())
            settings.emulation_roms_extra.push_back(decoded);
        return true;
    }
    return parseEmulatorSetting(settings, key, value);
}
}

AppSettings parseAppSettings(std::string_view text) {
    if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
    AppSettings settings;
    const bool logo_offered = text.find("boot_logo_offered=1") != text.npos;
    bool hud_level_known = false;
    settings.drawer = parseDrawerStyle(text);
    bool music_track = false;
    // A companion's key: her folder under res/companion/ (lowercase letters, digits, _ or -).
    const auto companionKey = [](std::string_view value) {
        return !value.empty() && value.size() <= 32 && std::all_of(value.begin(), value.end(), [](char ch) {
            return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'; });
    };
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const auto equal = line.find('=');
        if (equal == std::string_view::npos) continue;
        const auto trim = [](std::string_view value) {
            const auto begin = value.find_first_not_of(" \t\r");
            if (begin == std::string_view::npos) return std::string_view{};
            return value.substr(begin, value.find_last_not_of(" \t\r") - begin + 1);
        };
        const auto key = trim(line.substr(0, equal));
        auto value = trim(line.substr(equal + 1));
        if (parseFlagSetting(settings, key, value)) continue;
        if (parseLookSetting(settings, key, value)) continue; // Kept apart: MSVC caps one if/else chain's depth (C1061).
        if (parseExtraSetting(settings, key, value)) continue;
        if (key == "sunshine_enabled") { settings.sunshine_enabled = value == "1"; continue; }
        if (key == "sunshine_url") {
            const auto decoded = text_encoding::wideLenient(value);
            if (decoded.size() <= 256) settings.sunshine_url = decoded;
            continue;
        }
        if (key == "sunshine_user") {
            const auto decoded = text_encoding::wideLenient(value);
            if (decoded.size() <= 128) settings.sunshine_user = decoded;
            continue;
        }
        if (key == "sunshine_game") {
            if (!value.empty() && value.size() <= 256 && settings.sunshine_games.size() < 2000)
                settings.sunshine_games.emplace(value);
            continue;
        }
        if (key == "moonlight_button") { settings.moonlight_button = value == "1"; continue; }
        if (key == "moonlight_path") {
            const auto decoded = text_encoding::wideLenient(value);
            if (decoded.size() <= 512) settings.moonlight_path = decoded;
            continue;
        }
        if (key == "moonlight_host") {
            const auto decoded = text_encoding::wideLenient(value);
            if (decoded.size() <= 256) settings.moonlight_host = decoded;
            continue;
        }
        if (key == "moonlight_host_mac") {
            const auto decoded = text_encoding::wideLenient(value);
            if (decoded.size() <= 32) settings.moonlight_host_mac = decoded;
            continue;
        }
        const auto readInt = [](std::string_view sv, int lo, int hi, int& dst) {
            int v = 0;
            const auto [end, err] = std::from_chars(sv.data(), sv.data() + sv.size(), v);
            if (err == std::errc{} && end == sv.data() + sv.size() && v >= lo && v <= hi) dst = v;
        };
        if (key == "moonlight_width") { readInt(value, 0, 7680, settings.moonlight_width); continue; }
        if (key == "moonlight_height") { readInt(value, 0, 4320, settings.moonlight_height); continue; }
        if (key == "moonlight_fps") { readInt(value, 30, 240, settings.moonlight_fps); continue; }
        if (key == "moonlight_bitrate") { readInt(value, 500, 500000, settings.moonlight_bitrate); continue; }
        if (key == "moonlight_codec") { readInt(value, 0, 3, settings.moonlight_codec); continue; }
        if (key == "moonlight_audio") { readInt(value, 0, 2, settings.moonlight_audio); continue; }
        if (key == "moonlight_display") { readInt(value, 0, 2, settings.moonlight_display); continue; }
        if (key == "moonlight_hdr") { settings.moonlight_hdr = value == "1"; continue; }
        if (key == "moonlight_audio_on_host") { settings.moonlight_audio_on_host = value == "1"; continue; }
        if (key == "moonlight_virtual_display") { settings.moonlight_virtual_display = value == "1"; continue; }
        if (key == "moonlight_override") { // <game key>=<serialized settings>
            const auto eq = value.find('=');
            if (eq != std::string_view::npos && eq > 0 && eq <= 256 && value.size() - eq - 1 <= 128 && settings.moonlight_game_overrides.size() < 2000)
                settings.moonlight_game_overrides[std::string(value.substr(0, eq))] = std::string(value.substr(eq + 1));
            continue;
        }
        if (key == "plugin_companion") { // <plugin id>|<game key>
            const auto sep = value.find('|');
            if (sep != std::string_view::npos && sep > 0 && sep <= 80 && value.size() - sep - 1 > 0 && value.size() - sep - 1 <= 256)
                settings.plugin_companions[std::string(value.substr(sep + 1))].emplace(value.substr(0, sep));
            continue;
        }
        if (key == "pcgw_enabled") { settings.pcgw_enabled = value != "0"; continue; }
        if (key == "pcgw_badges") { settings.pcgw_badges = value != "0"; continue; }
        if (key == "protondb") { settings.protondb = value != "0"; continue; }
        if (key == "flix_fields" && (value.size() == 4 || value.size() == 6) && value.find_first_not_of("0123456") == std::string_view::npos) {
            auto& fields = settings.flix_fields;
            fields.fill(0);
            size_t count = 0;
            for (char digit : value) {
                const int fact = digit - '0';
                if (fact && std::find(fields.begin(), fields.end(), fact) == fields.end()) fields[count++] = fact;
            }
            continue;
        }
        if (key == "flix_summary" && value.size() == 1 && value[0] >= '0' && value[0] <= '2') { settings.flix_summary = value[0] - '0'; continue; }
        if (key == "desktop_columns" && value.size() < 256) { settings.desktop_columns = value; continue; }
        if (key == "desktop_star" && value.size() > 2 && value[1] == ':' && value[0] >= '1' && value[0] <= '5') {
            settings.desktop_stars[std::string(value.substr(2))] = value[0] - '0';
            continue;
        }
        if (key == "desktop_view") { if (value.size() == 1 && value[0] >= '0' && value[0] <= '4') settings.desktop_view = value[0] - '0'; continue; }
        if (key == "start_done") {
            if (!value.empty() && value.size() <= 3 && value.find_first_not_of("0123456789") == std::string_view::npos)
                settings.start_done = static_cast<uint32_t>(std::stoul(std::string(value))) & 0xFFu;
            continue;
        }
        if (key == "guide_open_widgets") continue; // Retired option: the pad's Guide over a game always opens on the widgets.
        if (key == "hud_pins") { // Widgets kept on the game's screen, at most the three that exist.
            while (!value.empty() && settings.hud_pins.size() < 5) {
                const auto comma = value.find(',');
                const auto id = trim(value.substr(0, comma));
                if ((id == "fps" || id == "cpu" || id == "gpu" || id == "ram" || id == "vram") &&
                    std::find(settings.hud_pins.begin(), settings.hud_pins.end(), id) == settings.hud_pins.end())
                    settings.hud_pins.emplace_back(id);
                value = comma == value.npos ? std::string_view{} : value.substr(comma + 1);
            }
            continue;
        }
        if (key == "hud_layout") { if (value == "0" || value == "1" || value == "2") settings.hud_layout = value[0] - '0'; continue; }
        if (key == "cpu_temp_source") { if (value == "0" || value == "1") settings.cpu_temp_source = value[0] - '0'; continue; }
        if (key == "ui_volume") {
            if (!value.empty() && value.size() <= 3 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                const int percent = std::stoi(std::string(value));
                if (percent <= 100) settings.ui_volume = percent;
            }
            continue;
        }
        if (key == "hud_size") {
            if (!value.empty() && value.size() <= 3 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                const int percent = std::stoi(std::string(value));
                if (percent >= 50 && percent <= 150) settings.hud_size = percent;
            }
            continue;
        }
        if (key == "hud_level") {
            for (size_t i = 0; i < hud_level_names.size(); ++i)
                if (value == hud_level_names[i]) { settings.hud_level = static_cast<AppSettings::HudLevel>(i); hud_level_known = true; }
            if (value == "graph") { settings.hud_level = AppSettings::HudLevel::full; hud_level_known = true; } // Until 1.4.8: the full one has the graph too.
            continue;
        }
        if (key == "hud_font") {
            for (size_t i = 0; i < hud_font_names.size(); ++i) if (value == hud_font_names[i]) settings.hud_font = static_cast<int>(i);
            continue;
        }
        if (key == "hud_corner") {
            for (size_t i = 0; i < hud_corner_names.size(); ++i) if (value == hud_corner_names[i]) settings.hud_corner = static_cast<AppSettings::HudCorner>(i);
            continue;
        }
        if (key == "hud_background") {
            int percent = -1;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), percent);
            if (error == std::errc{} && end == value.data() + value.size() && percent >= 0 && percent <= 100) settings.hud_background = percent;
            continue;
        }
        if (key == "hud_text_color") { // As button_color: "accent" or #RRGGBB, black kept as #010101.
            uint32_t rgb = 0;
            if (value == "accent") settings.hud_text_rgb = 0;
            else if (value.size() == 7 && value.front() == '#') {
                const auto [end, error] = std::from_chars(value.data() + 1, value.data() + 7, rgb, 16);
                if (error == std::errc{} && end == value.data() + 7) settings.hud_text_rgb = rgb ? rgb : 0x010101;
            }
            continue;
        }
        if (key == "fps_limit_mode") { if (value == "0" || value == "1") settings.fps_limit_mode = value[0] - '0'; continue; }
        if (key == "fps_limit" || key == "fps_game_limit") { // "60", or "60:<game key>" for one game.
            const auto colon = key == "fps_game_limit" ? value.find(':') : std::string_view::npos;
            const auto number = value.substr(0, colon);
            int limit = -1;
            if (!number.empty() && number.size() <= 4 && std::all_of(number.begin(), number.end(), [](char c) { return c >= '0' && c <= '9'; }))
                limit = std::stoi(std::string(number));
            if (limit == 0 || (limit >= 10 && limit <= 1000)) {
                if (key == "fps_limit") settings.fps_limit = limit;
                else if (colon != std::string_view::npos && colon + 1 < value.size() && settings.fps_game_limits.size() < 1000)
                    settings.fps_game_limits[std::string(value.substr(colon + 1))] = limit;
            }
            continue;
        }
        if (key == "overlay_keeps_focus") { if (!value.empty() && settings.overlay_keeps_focus.size() < 1000) settings.overlay_keeps_focus.insert(std::string(value)); continue; }
        if (key == "fullscreen_told") { if (!value.empty() && settings.fullscreen_told.size() < 1000) settings.fullscreen_told.insert(std::string(value)); continue; }
        if (key == "fullscreen_layer") { // "<program>|<the value before>"; no path has a "|".
            const auto bar = value.find('|');
            if (bar == std::string_view::npos || settings.fullscreen_layers.size() >= 1000) continue;
            auto program = text_encoding::wide(value.substr(0, bar)), before = text_encoding::wide(value.substr(bar + 1));
            if (!program.empty() && !before.empty()) settings.fullscreen_layers[std::move(program)] = std::move(before);
            continue;
        }
        // Before 0.4.6 (opt-in under the low memory mode): on stays on; off takes the new default.
        if (key == "low_memory_bc1") { if (value == "1") settings.texture_compression = true; continue; }
        if (key == "epic_account") {
            if (const auto colon = value.find(':'); colon != std::string_view::npos) {
                const auto app = value.substr(0, colon), id = value.substr(colon + 1);
                if (epic::identifier(app) && epic::identifier(id)) settings.epic_launch_accounts[std::string(app)] = std::string(id);
            }
            continue;
        }
        if (key == "steam_account") { // <app id>:<SteamID64>
            const auto colon = value.find(':');
            const auto app = value.substr(0, colon == std::string_view::npos ? 0 : colon), id = colon == std::string_view::npos ? std::string_view{} : value.substr(colon + 1);
            uint64_t steam_id = 0;
            const auto [parsed, error] = std::from_chars(id.data(), id.data() + id.size(), steam_id);
            if (!app.empty() && app.size() <= 10 && std::all_of(app.begin(), app.end(), [](char c) { return c >= '0' && c <= '9'; }) &&
                error == std::errc{} && parsed == id.data() + id.size() && steam_id) settings.steam_launch_accounts[std::string(app)] = steam_id;
            continue;
        }
        if (key == "plugin_launch") { // <app id>:<plugin id>
            const auto colon = value.find(':');
            const auto app = value.substr(0, colon == std::string_view::npos ? 0 : colon), id = colon == std::string_view::npos ? std::string_view{} : value.substr(colon + 1);
            const auto plugin_id = [&] { return !id.empty() && id.size() <= 80 && std::all_of(id.begin(), id.end(), [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-'; }); };
            if (!app.empty() && app.size() <= 10 && std::all_of(app.begin(), app.end(), [](char c) { return c >= '0' && c <= '9'; }) && plugin_id())
                settings.plugin_launch[std::string(app)] = std::string(id);
            continue;
        }
        if (key == "save_backup_game") { // <0|1>:<game key>
            if (value.size() > 2 && value.size() <= 600 && value[1] == ':' && (value[0] == '0' || value[0] == '1'))
                settings.save_backup_games[std::string(value.substr(2))] = value[0] == '1';
            continue;
        }
        if (key == "store_cloud_skip" || key == "split_game") { // Game keys.
            if (!value.empty() && value.size() <= 600) (key == "split_game" ? settings.split_games : settings.store_cloud_skip).insert(std::string(value));
            continue;
        }
        if (key == "ubisoft_method") {
            using Method = AppSettings::UbisoftMethod;
            settings.ubisoft_method = value == "direct" ? Method::direct : value == "connect" ? Method::connect : Method::ask;
            continue;
        }
        if (key == "download_limit") {
            for (const int mb : {0, 1, 2, 5, 10, 25, 50, 100}) if (value == std::to_string(mb)) settings.download_limit = mb;
            continue;
        }
        if (key == "suspended_on_exit") {
            if (value == "0" || value == "1" || value == "2") settings.suspended_on_exit = value[0] - '0';
            continue;
        }
        if (key == "suspended_ram_gb") {
            for (const int gb : {0, 4, 8, 16, 32}) if (value == std::to_string(gb)) settings.suspended_ram_gb = gb;
            continue;
        }
        if (key == "aurelia_auto_cloud") continue; // 0.4.1 and earlier: an opt-in; syncing is on by default now.
        if (key == "aurelia_standalone" || key == "aurelia_cloud_skip" || key == "aurelia_steam" || key == "aurelia_cloud_pending") {
            if (!value.empty() && value.size() <= 10 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; }))
                (key == "aurelia_standalone" ? settings.aurelia_standalone : key == "aurelia_steam" ? settings.aurelia_steam :
                 key == "aurelia_cloud_pending" ? settings.aurelia_cloud_pending : settings.aurelia_cloud_skip).insert(std::string(value));
            continue;
        }
        // Outside the else-if chain below: MSVC refuses one level more of it (C1061).
        if (key == "desktop_theme") {
            if (!value.empty() && value.size() <= 2 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                const int theme = value.size() == 2 ? (value[0] - '0') * 10 + (value[1] - '0') : value[0] - '0';
                if (theme < 17) settings.desktop_theme = theme;
            }
            continue;
        }
        if (key == "desktop_accent" || key == "desktop_button") {
            // #RRGGBB; the button's "accent": the same as the accent (0).
            auto& target = key == "desktop_accent" ? settings.desktop_accent_rgb : settings.desktop_button_rgb;
            if (value == "accent" && key == "desktop_button") target = 0;
            else if (value.size() == 7 && value.front() == '#') {
                uint32_t rgb = 0;
                const auto result = std::from_chars(value.data() + 1, value.data() + 7, rgb, 16);
                if (result.ec == std::errc{} && result.ptr == value.data() + 7) target = rgb ? rgb : 0x010101;
            }
            continue;
        }
        if (key.starts_with("default_grid_")) {
            const std::string kind(key.substr(13));
            if ((kind == "pc" || kind == "console" || kind == "collection" || kind == "studio" || kind == "all") &&
                value.size() >= 3 && value[0] >= '0' && value[0] <= '2' && value[1] == ',') {
                const auto digits = value.substr(2);
                const int columns = digits == "10" ? 10 : digits.size() == 1 && digits[0] >= '0' && digits[0] <= '9' ? digits[0] - '0' : -1;
                const int art = value[0] - '0';
                if (columns == 0 || (columns >= (art == 2 ? 2 : 3) && columns <= (art == 2 ? 6 : 10)))
                    settings.default_grids[kind] = {art, columns};
            }
            continue;
        }
        if (key == "default_view_all" || key == "default_view_console" || key == "default_view_collection" || key == "default_view_studio" || key == "default_view_pc") {
            // library_view::View's saved numbers, 0..16 (library_view::persisted_view_count).
            if (!value.empty() && value.size() <= 2 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                const int view = value.size() == 2 ? (value[0] - '0') * 10 + (value[1] - '0') : value[0] - '0';
                if (view < 16) (key == "default_view_all" ? settings.default_view_all : key == "default_view_console" ? settings.default_view_console :
                                key == "default_view_collection" ? settings.default_view_collection :
                                key == "default_view_pc" ? settings.default_view_pc : settings.default_view_studio) = view;
            }
            continue;
        }
        if (key == "quick_bar_mask") {
            uint32_t mask = 0;
            const auto r = std::from_chars(value.data(), value.data() + value.size(), mask);
            if (r.ec == std::errc{} && r.ptr == value.data() + value.size()) settings.quick_bar_mask = mask & 0x7Fu;
            continue;
        }
        if (key.starts_with("crt")) {
            if (key == "crt_mask" && value.size() == 1 && value[0] >= '0' && value[0] <= '4') settings.crt_mask = value[0] - '0';
            else if (key == "crt_warp_x" || key == "crt_warp_y" || key == "crt_mask_level" || key == "crt_scanlines" || key == "crt_glow" || key == "crt_phosphor") {
                float level = 0;
                const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
                if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level)) {
                    auto& field = key == "crt_warp_x" ? settings.crt_warp_x : key == "crt_warp_y" ? settings.crt_warp_y :
                                  key == "crt_mask_level" ? settings.crt_mask_level : key == "crt_scanlines" ? settings.crt_scanlines :
                                  key == "crt_glow" ? settings.crt_glow : settings.crt_phosphor;
                    field = std::clamp(level, 0.0f, 1.0f);
                }
            }
            continue;
        }
        if (key == "tv_monitor" && value.size() < 64 && value.starts_with("\\\\.\\")) settings.tv_monitor = text_encoding::wideLenient(value);
        else if (key == "startup_monitor" && value.size() < 128 && value.find_first_of("\r\n") == std::string::npos) settings.startup_monitor = text_encoding::wideLenient(value);
        else if (key == "desktop_pane") {
            int width = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), width);
            if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size()) settings.desktop_pane = width <= 0 ? 0 : std::clamp(width, 300, 4000);
        }
        else if (key == "desktop_window") {
            // x,y,width,height in physical pixels; anything else keeps the centred default.
            std::array<int, 4> parts{};
            size_t index = 0;
            bool valid = true;
            auto rest = value;
            while (valid && index < parts.size()) {
                const auto comma = rest.find(',');
                const auto item = trim(rest.substr(0, comma));
                const auto parsed = std::from_chars(item.data(), item.data() + item.size(), parts[index]);
                valid = parsed.ec == std::errc{} && parsed.ptr == item.data() + item.size() && !item.empty();
                ++index;
                if (comma == std::string_view::npos) break;
                rest = rest.substr(comma + 1);
            }
            if (valid && index == parts.size() && parts[2] >= 320 && parts[3] >= 240 && parts[2] <= 32768 && parts[3] <= 32768 &&
                parts[0] >= -65536 && parts[0] <= 65536 && parts[1] >= -65536 && parts[1] <= 65536) settings.desktop_window = parts;
        }
        else if (key == "desktop_poster") {
            int width = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), width);
            if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size()) settings.desktop_poster = std::clamp(width, 112, 240);
        }
        else if (key == "stage_dim") {
            int percent = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), percent);
            if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size()) settings.stage_dim = std::clamp(percent / 10 * 10, 0, 80);
        }
        else if (key == "desktop_sort" && !value.empty() && value.size() <= 2 &&
                 std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            int n = 0;
            if (std::from_chars(value.data(), value.data() + value.size(), n).ec == std::errc{} && n >= 1 && n <= 10)
                settings.desktop_sort = n;
        }
        else if (key == "desktop_filters" && !value.empty() && value.size() <= 4 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            int bits = 0;
            for (const char c : value) bits = bits * 10 + (c - '0');
            if (bits < 1024) settings.desktop_filters = static_cast<uint32_t>(bits); // Ten Filter bits (Game Pass, Kupione included).
        }
        else if (key == "steam_windows_mode" && value.size() < 40 && !value.empty() &&
                 value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string_view::npos) settings.steam_windows_mode = std::string(value);
        else if ((key == "desktop_section" || key == "desktop_game") && value.size() < 400 &&
                 value.find_first_of("\r\n") == std::string_view::npos) (key == "desktop_section" ? settings.desktop_section : settings.desktop_game) = std::string(value);
        else if (key == "desktop_collapsed" || key == "desktop_expanded") {
            while (!value.empty()) {
                const auto comma = value.find(',');
                const auto group = trim(value.substr(0, comma));
                if (group == "library" || group == "recent" || group == "platforms" || group == "emulation" || group == "collections" || group == "publishers" ||
                    group == "developers")
                    (key == "desktop_collapsed" ? settings.desktop_collapsed : settings.desktop_expanded).emplace(group);
                value = comma == std::string_view::npos ? std::string_view{} : value.substr(comma + 1);
            }
        }
        else if (key == "studio_libraries" && (value == "0" || value == "1")) settings.show_publishers = settings.show_developers = value == "1"; // Before 0.5.8: both rows.
        // The first version's two looks were white and red: Yuki and Akane (res/companion/yuki, akane).
        else if (key == "companion_look" && companionKey(value))
            settings.companion_look = value == "white" ? std::string("yuki") : value == "red" ? std::string("akane") : std::string(value);
        else if (key == "companion_user_name") settings.companion_user_name = companionUserName(text_encoding::wideLenient(value));
        else if (key == "companion_user_gender")
            settings.companion_user_gender = value == "male" ? AppSettings::CompanionUserGender::male :
                                             value == "female" ? AppSettings::CompanionUserGender::female : AppSettings::CompanionUserGender::automatic;
        else if (key.starts_with("companion_costume_") && companionKey(key.substr(18))) {
            const bool valid = value.size() <= 64 && value.starts_with("costume_") &&
                std::all_of(value.begin(), value.end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'; });
            if (valid) settings.companion_costumes[std::string(key.substr(18))] = std::string(value);
        }
        else if (key == "companion_model" || key == "companion_xai_model") {
            // A model ID: letters, digits, dots and dashes (a full RID is accepted too).
            if (!value.empty() && value.size() < 120 && std::all_of(value.begin(), value.end(), [](char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' || ch == '_'; }))
                (key == "companion_model" ? settings.companion_model : settings.companion_xai_model) = std::string(value);
        }
        else if (key == "companion_provider") {
            const auto& keys = AppSettings::companion_provider_keys;
            const auto found = std::find(keys.begin(), keys.end(), value);
            if (found != keys.end()) settings.companion_provider = static_cast<AppSettings::CompanionProvider>(found - keys.begin());
        }
        else if (key == "companion_claude_model" || key == "companion_ollama_model") {
            // A model name: letters, digits and . - _ : / (Ollama's "llama3.1:8b", "library/qwen3").
            if (value.size() < 160 && std::all_of(value.begin(), value.end(), [](char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' || ch == '_' || ch == ':' || ch == '/'; }))
                (key == "companion_claude_model" ? settings.companion_claude_model : settings.companion_ollama_model) = std::string(value);
            if (key == "companion_claude_model" && settings.companion_claude_model.empty()) settings.companion_claude_model = "auto-opus";
        }
        else if (key == "companion_model_in_game") {
            const auto& keys = AppSettings::companion_model_in_game_keys;
            const auto found = std::find(keys.begin(), keys.end(), value);
            if (found != keys.end()) settings.companion_model_in_game = static_cast<AppSettings::CompanionModelInGame>(found - keys.begin());
        }
        else if (key == "companion_ollama_host") {
            const auto decoded = text_encoding::wide(value);
            if ((decoded.empty() || decoded.starts_with(L"https://") || decoded.starts_with(L"http://")) && decoded.size() < 300 &&
                decoded.find_first_of(L" \t\"") == std::wstring::npos) settings.companion_ollama_host = decoded;
        }
        else if (key == "companion_remote_port") {
            int port = 0;
            if (std::from_chars(value.data(), value.data() + value.size(), port).ec == std::errc{} && port >= 1024 && port <= 65535) settings.companion_remote_port = port;
        }
        else if (key == "companion_remote_key" && value.size() >= 8 && value.size() <= 64 &&
                 std::all_of(value.begin(), value.end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'); }))
            settings.companion_remote_key = std::string(value);
        else if (key == "companion_reply_length") {
            if (const auto length = companion::replyLengthFromKey(value)) settings.companion_reply_length = *length;
        }
        else if (key == "companion_photos") // ComfyUI's ("comfyui") is gone: off.
            settings.companion_photos = value == "folder" ? AppSettings::CompanionPhotos::folder : AppSettings::CompanionPhotos::off;
        else if (key == "companion_import_folder") {
            const auto decoded = text_encoding::wide(value);
            if (decoded.size() < 1024) settings.companion_import_folder = decoded;
        }
        else if (key == "companion_photo_folder" || key == "companion_feed_folder") {
            const auto decoded = text_encoding::wide(value);
            if (decoded.size() < 1024) (key == "companion_feed_folder" ? settings.companion_feed_folder : settings.companion_photo_folder) = decoded;
        }
        else if (key == "companion_voice") {
            if (value == "off") settings.companion_voice = AppSettings::CompanionVoice::off;
            else if (value == "chat") settings.companion_voice = AppSettings::CompanionVoice::chat;
            else if (value == "all") settings.companion_voice = AppSettings::CompanionVoice::everywhere;
        }
        // VOICEVOX and the local TTS + RVC server are gone: their companion_voice_engine, _style and _path are skipped.
        else if (key == "companion_voice_model") {
            if (value.size() <= 64 && std::all_of(value.begin(), value.end(), [](char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-'; }))
                settings.companion_voice_model = std::string(value);
        }
        else if (key.starts_with("companion_voice_id_") && companionKey(key.substr(19))) {
            if (!value.empty() && value.size() <= 64 && std::all_of(value.begin(), value.end(), [](char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'); }))
                settings.companion_voice_ids[std::string(key.substr(19))] = std::string(value);
        }
        else if (key.starts_with("mod_method.")) { // A mod's slug and a method's ID: file names and words.
            const auto valid = [](std::string_view text) { return !text.empty() && text.size() <= 32 && std::all_of(text.begin(), text.end(), [](char ch) {
                return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_'; }); };
            if (valid(key.substr(11)) && valid(value)) settings.mod_methods[std::string(key.substr(11))] = std::string(value);
        }
        else if (key == "reshade_key" && (value == "home" || value == "insert" || value == "shift_f2" || value == "f12" || value == "end")) {
            settings.reshade_key = std::string(value);
        }
        else if (key == "companion_city" || (key.starts_with("companion_city_") && companionKey(key.substr(15)))) {
            const bool valid = value.size() <= 32 && std::all_of(value.begin(), value.end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || ch == '-'; });
            if (valid && key == "companion_city") settings.companion_city = std::string(value);
            else if (valid && !value.empty()) settings.companion_cities[std::string(key.substr(15))] = std::string(value);
        }
        else if (key == "hint_glyphs") {
            if (value == "auto") settings.hint_glyphs = AppSettings::HintGlyphs::automatic;
            else if (value == "xbox") settings.hint_glyphs = AppSettings::HintGlyphs::xbox;
            else if (value == "playstation") settings.hint_glyphs = AppSettings::HintGlyphs::playstation;
            else if (value == "nintendo") settings.hint_glyphs = AppSettings::HintGlyphs::nintendo;
        }
        else if (key == "glass_color_level") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.glass_rgb_level = std::clamp(level, 0.05f, 1.0f);
        }
        else if (key == "glass") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.glass = std::clamp(level, 0.0f, 1.0f);
        }
        else if (key == "dualsense_bt_haptics" &&
                 (value == "50" || value == "75" || value == "100" || value == "150" || value == "200" || value == "300"))
            settings.dualsense_bt_haptics = std::stoi(std::string(value));
        else if (key.starts_with("dualsense_color_") && key.size() > 16 && key.size() <= 80) {
            uint32_t color = 0;
            if (dualsense_effects::parseColorSetting(value, color)) {
                const std::string id(key.substr(16));
                if (color == dualsense_effects::color_auto) settings.dualsense_colors.erase(id);
                else settings.dualsense_colors[id] = color;
            }
        }
        else if (key == "video_delay" && (value == "1" || value == "3" || value == "5" || value == "10")) settings.video_delay = value == "1" ? 1 : value == "3" ? 3 : value == "5" ? 5 : 10;
        else if (key == "video_volume" && value.size() == 1 && value[0] >= '0' && value[0] <= '3') settings.video_volume = value[0] - '0';
        else if (key == "trailer_sound") settings.trailer_sound = value == "1";
        else if (key == "trailer_volume") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.trailer_volume = std::clamp(level, 0.0f, 1.0f);
        }
        else if (key == "trailer_space_mb" && (value == "100" || value == "250" || value == "500" || value == "1000")) settings.trailer_space_mb = std::stoi(std::string(value));
        else if (key == "game_music") settings.game_music = value == "1";
        else if (key == "game_music_normalize") settings.game_music_normalize = value == "1";
        else if (key == "translate_descriptions") settings.translate_descriptions = value == "1";
        else if (key == "identify_in_background") settings.identify_in_background = value == "1";
        else if (key == "translate_language" && (value.empty() || value == "pl" || value == "en" || value == "de" || value == "es" || value == "fr" || value == "pt-BR"))
            settings.translate_language = std::string(value);
        else if (key == "companion_translates") settings.companion_translates = value == "1";
        else if (key == "game_music_volume") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.game_music_volume = std::clamp(level, 0.0f, 1.0f);
        }
        else if (key == "music_player_volume") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.music_player_volume = std::clamp(level, 0.0f, 1.0f);
        }
        else if (key == "game_music_space_mb" && (value == "100" || value == "250" || value == "500" || value == "1000" || value == "2000"))
            settings.game_music_space_mb = std::stoi(std::string(value));
        // game_action: the earlier key (accept_action) saved its old default for everyone, so the new
        // default (details) applies once and choices made since are kept under this key.
        else if (key == "game_action" && (value == "launch" || value == "details"))
            settings.accept_action = value == "details" ? AppSettings::AcceptAction::details : AppSettings::AcceptAction::launch;
        else if (key == "guide_menu") {} // Retired option: Guide / PS always opens the menu (the in-game overlay setting decides over games).
        else if (key == "glow_level") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.glow_level = std::clamp(level, 0.0f, 2.0f);
        }
        else if (key == "artwork_clarity") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.artwork_clarity = std::clamp(level, 0.0f, 1.0f);
        }
        else if (key == "artwork_zoom") {
            int zoom = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), zoom);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size())
                settings.artwork_zoom = (std::clamp(zoom, 100, 150) + 5) / 10 * 10;
        }
        else if (key == "background_grid") {
            float level = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), level);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(level))
                settings.background_grid = std::clamp(level, 0.0f, 1.0f);
        }
        else if (key == "update_channel")
            settings.update_channel = value == "beta" ? AppSettings::UpdateChannel::beta : value == "stable" ? AppSettings::UpdateChannel::stable : AppSettings::UpdateChannel::automatic;
        else if (key == "update_skipped" && value.size() <= 32 && value.find_first_not_of("0123456789.-abet") == std::string_view::npos)
            settings.update_skipped = text_encoding::wideLenient(value);
        else if (key == "screensaver_style") {
            if (value == "backgrounds") settings.screensaver_style = AppSettings::ScreensaverStyle::backgrounds;
            else if (value == "visualizer" || value == "boxes" || value == "discs")
                settings.screensaver_style = AppSettings::ScreensaverStyle::visualizer;
        } else if (key == "screensaver_minutes") {
            if (value == "1" || value == "3" || value == "5" || value == "10") settings.screensaver_minutes = std::stoi(std::string(value));
        }
        else if (key == "video_folder") {
            const auto decoded = text_encoding::wide(value);
            if (std::filesystem::path(decoded).is_absolute()) settings.video_folder = decoded;
        }
        else if (key == "discord_program") {
            const auto decoded = text_encoding::wide(value);
            if (std::filesystem::path(decoded).is_absolute()) settings.discord_program = decoded;
        }
        else if (key == "browser_search") settings.browser_search = web_address::engine(value).id;
        else if (key == "discord_channel") { // "server channel icon|name|place"
            const auto first = value.find(' '), second = first == value.npos ? first : value.find(' ', first + 1), bar = value.find('|'), last = value.rfind('|');
            if (second != value.npos && bar != value.npos && last > bar && bar > second && settings.discord_channels.size() < AppSettings::discord_channels_kept) {
                discord_page::Channel one{std::string(value.substr(0, first)), std::string(value.substr(first + 1, second - first - 1)), text_encoding::wideLenient(value.substr(bar + 1, last - bar - 1)),
                                          text_encoding::wideLenient(value.substr(last + 1)), text_encoding::wideLenient(value.substr(second + 1, bar - second - 1))};
                if (!discord_page::picture(one.icon)) one.icon.clear();
                if (discord_page::snowflake(one.server) && discord_page::snowflake(one.id) && !one.name.empty()) settings.discord_channels.push_back(std::move(one));
            }
        }
        else if (key == "web_page") { // "address name"
            const auto space = value.find(' ');
            const auto address = value.substr(0, space);
            if (settings.web_pages.size() < 24 && address.size() < 2048 && (address.starts_with("https://") || address.starts_with("http://")))
                settings.web_pages.push_back({text_encoding::wideLenient(address), space == value.npos ? std::wstring{} : text_encoding::wideLenient(value.substr(space + 1))});
        }
        else if (key == "wallpaper_recent") { // "kind id title|path"
            const auto first = value.find(' '), second = first == value.npos ? first : value.find(' ', first + 1), bar = value.rfind('|');
            AppSettings::RecentWallpaper used;
            if (second != value.npos && bar != value.npos && bar >= second && settings.recent_wallpapers.size() < AppSettings::recent_wallpapers_kept) {
                used.video = value.substr(0, first) == "video";
                std::from_chars(value.data() + first + 1, value.data() + second, used.id);
                if (bar > second) used.title = text_encoding::wideLenient(value.substr(second + 1, bar - second - 1));
                used.file = std::filesystem::path(text_encoding::wideLenient(value.substr(bar + 1)));
                if (used.file.is_absolute()) settings.recent_wallpapers.push_back(std::move(used));
            }
        }
        else if (key == "gacha_pin") {
            const std::filesystem::path path(text_encoding::wide(value));
            if (path.is_absolute() && settings.gacha_pins.size() < 128 &&
                std::find(settings.gacha_pins.begin(), settings.gacha_pins.end(), path) == settings.gacha_pins.end())
                settings.gacha_pins.push_back(path);
        }
        else if (key == "sound_folder" || key == "file_browser_folder" || key == "music_file" || key == "boot_file" || key == "ui_sound_pack" || key == "multimc_path" || key == "openbnet_folder" || key == "gacha_folder" || key == "gacha_hoyo" || key == "gacha_kuro" ||
                 key == "gog_install_folder" || key == "epic_install_folder" || key == "amazon_install_folder" || key == "xbox_install_folder" || key == "itch_install_folder" || key == "ubisoft_install_folder") {
            // UTF-8; a folder must be absolute, a file a plain name (no folders, no line breaks).
            const auto decoded = text_encoding::wide(value);
            if (key == "sound_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.sound_folder = decoded; }
            else if (key == "gacha_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.gacha_folder = decoded; }
            else if (key == "gacha_hoyo") { if (std::filesystem::path(decoded).is_absolute()) settings.gacha_hoyo = decoded; }
            else if (key == "gacha_kuro") { if (std::filesystem::path(decoded).is_absolute()) settings.gacha_kuro = decoded; }
            else if (key == "multimc_path") { if (std::filesystem::path(decoded).is_absolute()) settings.multimc_path = decoded; }
            else if (key == "openbnet_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.openbnet_folder = decoded; }
            else if (key == "gog_install_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.gog_install_folder = decoded; }
            else if (key == "epic_install_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.epic_install_folder = decoded; }
            else if (key == "amazon_install_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.amazon_install_folder = decoded; }
            else if (key == "xbox_install_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.xbox_install_folder = decoded; }
            else if (key == "ubisoft_install_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.ubisoft_install_folder = decoded; }
            else if (key == "itch_install_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.itch_install_folder = decoded; }
            else if (key == "file_browser_folder") { if (std::filesystem::path(decoded).is_absolute()) settings.file_browser_folder = decoded; }
            else if (!decoded.empty() && decoded.find_first_of(L"\\/:\r\n") == std::wstring::npos && decoded != L"." && decoded != L"..")
                (key == "music_file" ? settings.music_file : key == "ui_sound_pack" ? settings.ui_sound_pack : settings.boot_file) = decoded;
        }
        else if (key == "music_track") {
            if (const int theme = musicThemeIndex(value); theme >= 0) { settings.music_theme = theme; music_track = true; }
        }
        else if (key == "music_theme") { // The old numbered list; music_track wins wherever it stands.
            try {
                size_t used = 0; const int theme = std::stoi(std::string(value), &used);
                if (used == value.size() && theme >= 0 && theme <= 11 && !music_track) settings.music_theme = legacyMusicTheme(theme);
            } catch (...) {}
        }
        else if (key == "ui_sound" || key == "toast_sound" || key == "boot_sound") {
            try {
                size_t used = 0;
                const int index = std::stoi(std::string(value), &used);
                const int limit = key == "boot_sound" ? static_cast<int>(boot_sounds.size()) :
                                  key == "toast_sound" ? static_cast<int>(toast_sounds.size()) :
                                  static_cast<int>(ui_sounds.size());
                if (used == value.size() && index >= 0 && index < limit) {
                    if (key == "ui_sound") settings.ui_sound = index == 1 ? 0 : index;
                    else if (key == "toast_sound") settings.toast_sound = index;
                    else settings.boot_sound = index;
                }
            } catch (...) {}
        }
        else if (key == "music_volume") {
            float volume = 0;
            const auto result = float_text::fromChars(value.data(), value.data() + value.size(), volume);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && std::isfinite(volume))
                settings.music_volume = std::clamp(volume, 0.0f, 0.4f);
        } else if (key == "font_family") {
            if (value == "SST") settings.font_family = L"SST";
            else if (value == "Segoe UI") settings.font_family = L"Segoe UI";
            else if (value == "Consolas") settings.font_family = L"Consolas";
            else if (value == "Arial") settings.font_family = L"Arial";
            else if (value == "Lexend") settings.font_family = L"Lexend";
        } else if (key == "home_layout") {
            if (value == "xmb") settings.home_layout = AppSettings::HomeLayout::xmb;
            else if (value == "flix") settings.home_layout = AppSettings::HomeLayout::flix;
            else if (value == "metro") settings.home_layout = AppSettings::HomeLayout::metro;
            else if (value == "psfive") settings.home_layout = AppSettings::HomeLayout::psfive;
            else if (value == "snitch") settings.home_layout = AppSettings::HomeLayout::snitch;
            else if (value == "glassy") settings.home_layout = AppSettings::HomeLayout::glassy;
            else if (value == "strips") settings.home_layout = AppSettings::HomeLayout::strips;
            else if (value == "blades") settings.home_layout = AppSettings::HomeLayout::blades;
            else if (value == "showcase") settings.home_layout = AppSettings::HomeLayout::showcase;
            else if (value == "default") settings.home_layout = AppSettings::HomeLayout::shelves;
        } else if (key == "xmb_size" || key == "psfive_size" || key == "flix_size" || key == "shelves_size") {
            using TileSize = AppSettings::TileSize;
            auto& size = key == "xmb_size" ? settings.xmb_size : key == "psfive_size" ? settings.psfive_size : key == "flix_size" ? settings.flix_size : settings.shelves_size;
            int percent = 0;
            // Until 0.9.24 a word: small, default, large (Flix had no small one).
            if (value == "small" && key != "flix_size") size = TileSize::compact;
            else if (value == "default") size = TileSize::normal;
            else if (value == "large") size = TileSize::large;
            else if (const auto read = std::from_chars(value.data(), value.data() + value.size(), percent);
                     read.ec == std::errc{} && read.ptr == value.data() + value.size() && percent >= TileSize::least && percent <= TileSize::most) size = percent;
        } else if (key == "shelves_lift") {
            int percent = 0;
            if (const auto read = std::from_chars(value.data(), value.data() + value.size(), percent);
                read.ec == std::errc{} && read.ptr == value.data() + value.size() && percent >= 0 && percent <= AppSettings::most_lift) settings.shelves_lift = percent;
        } else if (key == "background_grid_style") {
            if (value == "dots") settings.background_grid_style = AppSettings::GridStyle::dots;
            else if (value == "lines") settings.background_grid_style = AppSettings::GridStyle::lines;
            else if (value == "mesh") settings.background_grid_style = AppSettings::GridStyle::mesh;
        } else if (key == "tile_shape") {
            if (value == "squircle") settings.tile_shape = AppSettings::TileShape::squircle;
            else if (value == "rounded") settings.tile_shape = AppSettings::TileShape::rounded;
            else if (value == "square") settings.tile_shape = AppSettings::TileShape::square;
        } else if (key == "language") {
            if (value == "system") settings.language = AppSettings::LanguageChoice::system;
            else if (value == "pl") settings.language = AppSettings::LanguageChoice::pl;
            else if (value == "en") settings.language = AppSettings::LanguageChoice::en;
            else if (value == "pt-BR") settings.language = AppSettings::LanguageChoice::pt_br;
            else if (value == "es") settings.language = AppSettings::LanguageChoice::es;
            else if (value == "de") settings.language = AppSettings::LanguageChoice::de;
            else if (value == "fr") settings.language = AppSettings::LanguageChoice::fr;
        } else if ((key == "accent_color" || key == "ui_accent_color") && value.size() == 7 && value.front() == '#') {
            // accent_color keeps its original meaning (cover highlight) for existing settings files.
            uint32_t rgb = 0;
            const auto result = std::from_chars(value.data() + 1, value.data() + 7, rgb, 16);
            if (result.ec == std::errc{} && result.ptr == value.data() + 7) {
                if (key == "accent_color") settings.cover_accent_rgb = rgb;
                // The former default (sage, always written) gives way to the new white default.
                else if (rgb && rgb != 0xA3D1C7) settings.ui_accent_rgb = rgb;
            }
        } else if (key == "widget_layout") {
            while (!value.empty() && settings.widget_layout.size() < 128) {
                const auto comma = value.find(',');
                const auto item = trim(value.substr(0, comma));
                const auto colon = item.find(':');
                if (colon != item.npos) {
                    auto id = item.substr(0, colon), size = item.substr(colon + 1);
                    const bool hidden = size.ends_with(":off"); // Nieaktywne (src/app/dashboard.cpp).
                    if (hidden) size.remove_suffix(4);
                    // 0.9.5: Procesor, Karta graficzna and FPS gry are one Wydajność widget, in the first one's place.
                    const bool performance = id == "cpu" || id == "gpu" || id == "fps";
                    if (performance) id = "perf";
                    if (widgets::validId(id) && (size == "icon" || size == "square" || size == "wide") &&
                        std::none_of(settings.widget_layout.begin(), settings.widget_layout.end(), [&](const auto& p) { return p.id == id; }))
                        settings.widget_layout.push_back({std::string(id), size == "icon" ? widgets::Size::icon : size == "wide" ? widgets::Size::wide : widgets::Size::square, hidden});
                }
                value = comma == value.npos ? std::string_view{} : value.substr(comma + 1);
            }
        } else if (key == "hidden_collections" || key == "collection_order" || key == "pc_platforms" || key == "hidden_studios" || key == "studio_order" ||
                   key == "sidebar_order" || key == "hidden_home_sections" || key == "hidden_library_tabs" || key == "home_row_order" ||
                   key == "hidden_sidebar" || key == "hidden_band" || key == "tile_logos" || key == "tile_backgrounds") {
            while (!value.empty()) {
                const auto comma = value.find(',');
                const auto id = trim(value.substr(0, comma));
                if (!id.empty() && id.size() < 120) {
                    if (key == "pc_platforms") {
                        if (id == "gog" || id == "battlenet" || id == "ea" || id == "ubisoft" || id == "epic" || id == "xbox" || id == "drmfree" ||
                            id == "multimc" || id == "amazon" || id == "itch" || id == "gacha" || id == "app")
                            settings.enabled_pc_sources.emplace(id);
                    } else if (auto* set = key == "hidden_collections" ? &settings.hidden_collections : key == "hidden_studios" ? &settings.hidden_studios :
                                           key == "hidden_home_sections" ? &settings.hidden_home_sections :
                                           key == "hidden_sidebar" ? &settings.hidden_sidebar :
                                           key == "hidden_band" ? &settings.hidden_band :
                                           key == "tile_logos" ? &settings.tile_logos :
                                           key == "tile_backgrounds" ? &settings.tile_backgrounds :
                                           key == "hidden_library_tabs" ? &settings.hidden_library_tabs : nullptr) set->emplace(id);
                    else if (auto* order = key == "studio_order" ? &settings.studio_order : key == "home_row_order" ? &settings.home_row_order :
                                           key == "sidebar_order" ? &settings.sidebar_order : nullptr) {
                        if (std::find(order->begin(), order->end(), id) == order->end()) order->emplace_back(id);
                    }
                    else settings.collection_order.emplace_back(id);
                }
                value = comma == std::string_view::npos ? std::string_view{} : value.substr(comma + 1);
            }
        }
    }
    // A hand-edited file cannot enable both animations; tracing wins independently of key order.
    if (settings.glow_trace) settings.glow_pulse = false;
    if (settings.xmb_landscape) settings.xmb_posters = false;
    if (!settings.companion_import_folder.empty()) settings.setCompanionImportFolder(settings.companion_import_folder);
    // A file from before the levels: whoever had it, or the limiter's chips, on the screen keeps that picture.
#ifdef __linux__
    // MangoHud temperatures have always included load, even in profiles with both flags off.
    for (const auto& pin : settings.hud_pins) {
        if (pin == "cpu") settings.hud_cpu_load = true;
        if (pin == "gpu") settings.hud_gpu_load = true;
    }
#endif
    if (!hud_level_known && (settings.game_fps || (settings.hud_enabled && (!settings.hud_pins.empty() || (settings.fps_limiter && settings.fps_badges)))))
        settings.hud_level = AppSettings::HudLevel::custom;
    // The logo at the start was off until 1.3.6 and nobody was told of it: on once, unless a video or less motion was chosen.
    if (!logo_offered) settings.boot_logo = settings.boot_video_file.empty() && !settings.boot_video_random && !settings.less_motion;
    return settings;
}

AppSettings loadAppSettings() {
    const auto computers = userConfigDirectory() / L"settings.ini", persons = profileDirectory() / L"settings.ini";
    return computers == persons ? loadAppSettings(computers) : loadPersonSettings(computers, persons);
}

namespace {
enum class SettingsText { missing, whole, damaged, unreadable };
// A file another program holds for a moment (an antivirus scan, a sync client) is tried again.
SettingsText readSettings(const std::filesystem::path& file, std::string& text) {
    std::error_code missing;
    if (!std::filesystem::exists(file, missing) && !missing) return SettingsText::missing;
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(60));
        std::ifstream input(file, std::ios::binary | std::ios::ate);
        if (!input || input.tellg() < 0) continue;
        if (input.tellg() > 1024 * 1024) break;
        text.assign(static_cast<size_t>(input.tellg()), '\0');
        input.seekg(0);
        if (!input.read(text.data(), static_cast<std::streamsize>(text.size()))) continue;
        if (text.empty() || text.find_first_not_of(std::string_view("\0 \t\r\n", 5)) == std::string::npos) break; // Zeroed by a power cut.
        // Launchme never writes a NUL, and its file is all key=value lines: a damaged one (partly
        // zeroed, binary, a sync client's conflict file) keeps what parses.
        return text.find('\0') != std::string::npos || text.find('=') == std::string::npos ? SettingsText::damaged : SettingsText::whole;
    }
    text.clear();
    return SettingsText::unreadable;
}
AppSettings firstSettings() {
    AppSettings first_start; // No settings yet: the walkthrough runs once.
    first_start.tour_done = false;
    first_start.start_hidden = false;
    first_start.first_start = true;
    return first_start;
}
}

AppSettings loadAppSettings(const std::filesystem::path& file) {
    std::string text;
    const auto read = readSettings(file, text);
    if (read == SettingsText::missing) return firstSettings();
    // One that could not be read gives the defaults. It and a damaged one are marked, so the user
    // hears of it and the file is kept as settings.unreadable.ini before a save.
    auto settings = read == SettingsText::unreadable ? AppSettings{} : parseAppSettings(text);
    settings.load_failed = read != SettingsText::whole;
    return settings;
}

AppSettings loadPersonSettings(const std::filesystem::path& computers_file, const std::filesystem::path& persons_file) {
    std::string computers, persons;
    const auto computers_read = readSettings(computers_file, computers), persons_read = readSettings(persons_file, persons);
    if (computers_read == SettingsText::missing && persons_read == SettingsText::missing) return firstSettings();
    auto settings = parseAppSettings(settings_owner::join(computers, persons));
    const auto failed = [](SettingsText read) { return read == SettingsText::damaged || read == SettingsText::unreadable; };
    settings.load_failed = failed(computers_read) || failed(persons_read);
    return settings;
}

bool savePersonSettings(const AppSettings& settings, const std::filesystem::path& computers_file, const std::filesystem::path& persons_file) {
    std::string computers;
    const auto read = readSettings(computers_file, computers);
    const auto parts = settings_owner::split(settingsText(settings), computers);
    std::error_code ec;
    std::filesystem::create_directories(persons_file.parent_path(), ec);
    if (settings.load_failed && std::filesystem::exists(persons_file, ec) &&
        !std::filesystem::copy_file(persons_file, persons_file.parent_path() / L"settings.unreadable.ini", std::filesystem::copy_options::overwrite_existing, ec)) return false;
    if (!atomic_file::writeDurable(persons_file, parts.persons_file)) return false;
    // The owner's file holds their own choices too: one that cannot be read whole is never replaced from here.
    if (read == SettingsText::damaged || read == SettingsText::unreadable) return false;
    return parts.computers_file == computers || atomic_file::writeDurable(computers_file, parts.computers_file);
}

