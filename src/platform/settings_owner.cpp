#include "settings_owner.hpp"

#include <algorithm>
#include <iterator>

namespace settings_owner {
namespace {
// One answer for the whole computer: its hardware, folders, stores, helpers, updates, and what plays before anyone signs in.
constexpr std::string_view computer_keys[] = {
    "amazon_install_folder", "artwork_sources_off", "aurelia", "aurelia_auto_cloud", "aurelia_cloud", "aurelia_cloud_pending", "aurelia_cloud_skip", "aurelia_default",
    "aurelia_intro_done", "aurelia_stand_in", "aurelia_standalone", "aurelia_steam", "aurelia_windows_builds", "autostart", "background_yield",
    "backgrounds_4k", "boot_file", "boot_logo", "boot_logo_offered", "boot_sound", "boot_video_file", "boot_video_fill", "boot_video_id", "boot_video_random", "boot_video_title",
    "clips", "close_to_tray", "close_to_tray_told", "companion_ollama_host", "companion_remote", "companion_remote_key", "companion_remote_port",
    "compat_auto_update", "cpu_temp_source", "desktop_maximized", "desktop_window", "discord_program", "download_limit", "dualsense_bt_bridge", "dualsense_bt_haptics",
    "dualsense_bt_mic", "dualsense_bt_prompt_dismissed", "dualsense_bt_speaker", "dualsense_dsx_udp", "dualsense_game_light", "emulation_names", "emulation_rom_art",
    "emulation_roms", "emulation_roms_extra", "emulation_source", "epic_account", "epic_free_games", "epic_install_folder", "file_browser_folder", "fps_game_limit", "fps_limit", "fps_limit_mode",
    "fps_limit_precise", "fps_limiter", "fullscreen_layer", "fullscreen_told", "gacha_folder", "gacha_hoyo", "gacha_kuro", "game_music_space_mb", "gog_comet", "gog_galaxy_service",
    "gog_install_folder", "gog_overlay", "guide_home", "guide_menu", "guide_open_widgets", "guide_overlay", "handheld_detected", "handheld_mode", "hide_while_playing", "hq_effects",
    "identify_in_background", "itch_install_folder", "launch_tv_mode", "low_memory", "low_memory_bc1",
    "moonlight_audio", "moonlight_audio_on_host", "moonlight_bitrate", "moonlight_button", "moonlight_codec",
    "moonlight_display", "moonlight_fps", "moonlight_hdr", "moonlight_height", "moonlight_host", "moonlight_host_mac",
    "moonlight_override", "moonlight_path", "moonlight_virtual_display", "moonlight_width",
    "multimc_path", "openbnet_enabled", "openbnet_folder", "overlay_compat", "overlay_keeps_focus", "overlay_key",
    "overlay_pad", "overlay_pauses_game", "pad_cursor", "pc_platforms", "pc_sources_detected", "pcgw_enabled", "plugin_companion", "plugin_launch", "protondb", "quick_resume", "reshade_key",
    "save_backup_after_game", "save_backup_before_game", "save_backup_game", "save_backup_keep", "save_backup_limit_gb", "screenshot_custom_mods", "screenshot_custom_pad",
    "screenshot_custom_pad_lt", "screenshot_custom_vk", "screenshot_key", "screenshot_pad", "screenshots_extra", "screenshots_folder", "screenshots_jpeg",
    "screenshots_outside_games", "screenshots_steam", "shortcuts_direct", "sound_folder", "start_done", "start_hidden", "startup_monitor", "steam_account",
    "steam_account_switch", "steam_collection_fallback", "steam_controller", "steam_controller_prompt_dismissed", "steam_enabled", "steam_hide_launch_window", "steam_install_dialog", "steam_owned_live_refresh",
    "steam_silent_launch", "steam_windows_mode", "store_cloud", "store_cloud_skip", "store_hub", "sunshine_enabled", "sunshine_game", "sunshine_url", "sunshine_user", "suspended_on_exit", "suspended_ram_gb", "suspended_to_disk", "texture_compression",
    "tour_done", "trailer_space_mb", "tv_monitor", "ubisoft_install_folder", "ubisoft_method", "update_channel", "update_check", "update_skipped", "video_folder", "wallpaper_upscale", "windowed", "xbox_install_folder", "xbox_own_install",
};
// Each person's own: how Launchme looks and sounds, what stands on its screens, the assistant.
constexpr std::string_view personal_keys[] = {
    "accent_color", "achievement_aurelia", "achievement_cards", "achievement_epic", "achievement_gog", "achievement_local", "achievement_place", "achievement_recomp", "achievement_retro", "achievement_sound", "achievement_trophies", "achievement_xbox",
    "add_game_tile", "album_slanted", "artwork_clarity", "artwork_fit", "artwork_full", "artwork_zoom", "backdrop_fade", "background_grid", "background_grid_style", "blade_shape", "blades_achievements", "blades_art", "blades_assistant", "blades_categories", "blades_downloads", "blades_gallery", "blades_glance", "blades_library", "blades_longest", "blades_music", "blades_phone", "blades_shots", "blades_stores", "box_scans", "browser_search", "button_color", "button_fill", "button_idle", "collection_order", "companion",
    "companion_brief", "companion_city", "companion_claude_model", "companion_debug", "companion_feed_folder", "companion_gamification", "companion_guests",
    "companion_import_folder", "companion_look", "companion_memory", "companion_model", "companion_model_in_game", "companion_model_info", "companion_notes",
    "companion_ollama_model", "companion_photo_folder", "companion_photos", "companion_provider", "companion_reply_length", "companion_semantic_memory",
    "companion_translates", "companion_typing", "companion_user_gender", "companion_user_name", "companion_voice", "companion_voice_model",
    "companion_weather", "companion_xai_model", "console_colors", "cover_art_glow", "crt", "crt_glow", "crt_mask", "crt_mask_level", "crt_phosphor",
    "crt_scanlines", "crt_warp_x", "crt_warp_y", "default_view_all", "default_view_collection", "default_view_console", "default_view_pc",
    "default_view_studio", "desktop_accent", "desktop_button", "desktop_collapsed", "desktop_columns", "desktop_expanded", "desktop_filters",
    "desktop_game", "desktop_glass", "desktop_gray_uninstalled", "desktop_installed", "desktop_narrow", "desktop_pane",
    "desktop_pane_description_folded", "desktop_pane_info_folded", "desktop_platform_badges", "desktop_poster", "desktop_poster_glow", "desktop_scheme",
    "desktop_section", "desktop_sidebar_music", "desktop_sidebar_platforms", "desktop_sidebar_store", "desktop_sidebar_studios", "desktop_sort",
    "desktop_square", "desktop_star", "desktop_theme", "desktop_view", "details_media", "details_window", "device_menu", "discord_channel", "discord_presence", "discord_web", "discord_web_start", "drawer_fade_fraction", "drawer_opacity", "drmfree_background",
    "emulation_launch_intro", "exit_animation", "exit_color", "exit_style", "flix_category_all", "flix_category_tabs", "flix_fields", "flix_rail", "flix_size", "flix_summary", "flix_top_icons",
    "focus_gap", "focus_spring", "font_family", "fps_badges", "fps_frametime", "fps_frametime_spike", "fps_graph", "friends_bar", "gacha_pin",
    "game_action", "game_fps", "game_fps_low", "game_music", "game_music_normalize", "game_music_volume", "game_videos", "glance", "glance_tile", "glass", "glass_color", "glass_color_level", "glass_sweep",
    "glassy_clock", "glassy_dim", "glassy_large_tiles", "glassy_list_meta", "glassy_tint", "glassy_title", "glassy_video", "glassy_visualizer",
    "glow_level", "glow_pulse", "glow_trace", "handheld_panel", "hidden_band", "hidden_collections", "hidden_home_sections", "hidden_library_tabs", "hidden_sidebar",
    "hidden_studios", "hide_details_game_background", "hide_home_game_background", "hint_colors", "hint_glyphs", "hint_size", "hint_style", "hints_clean", "home_inside", "home_layout", "home_row_order",
    "home_rows_migrated", "home_tab_icons", "home_tiles", "home_top", "hud_background", "hud_corner", "hud_cpu_load", "hud_enabled", "hud_font", "hud_gpu_load", "hud_label_colors", "hud_layout", "hud_level", "hud_pins", "hud_size", "hud_text_color", "input_hints",
    "keep_achievements", "language", "launch_centre", "launch_status", "less_motion", "menu_dialog", "menu_side", "merge_versions", "metro_3d", "metro_category_tabs", "metro_light", "metro_title_corner", "mist_compact", "mist_expand",
    "mist_summary", "mist_text", "mist_top", "mod_badges", "music_bar", "music_file", "music_mute_on_game", "music_path", "music_player_volume", "music_resume_desktop",
    "music_resume_tv", "music_theme", "music_tile", "music_track", "music_volume", "notifications_dnd", "overlay_style", "panel_borders", "panel_combined", "pcgw_badges",
    "phone", "phone_friends", "phone_games", "phone_keyboard", "phone_live_port", "phone_port", "phone_remote", "phone_shots", "plugin_notices", "psfive_category_tabs", "psfive_clock", "psfive_compact", "psfive_details", "psfive_dim", "psfive_hide_meta", "psfive_lower", "psfive_size",
    "psfive_summary", "psfive_text", "qe_categories", "quick_bar_fold", "quick_bar_mask", "recent_uninstalled", "save_resume", "save_resume_ai", "screen_bend", "screen_transitions",
    "screensaver", "screensaver_minutes", "screensaver_style", "screenshots_bar", "screenshots_tile", "search_art", "search_look", "settings_icons_top", "shelves_achievements",
    "shelves_category_all", "shelves_hero_facts", "shelves_lift", "shelves_logo_center", "shelves_posters", "shelves_size", "shelves_steam", "show_battery", "show_categories", "show_companies", "show_developers", "show_discovery_row",
    "show_emulation", "show_launchers", "show_private", "show_publishers", "show_store", "show_uninstalled", "show_updated_row", "show_wifi", "showcase_across", "showcase_colour", "showcase_consoles", "showcase_ground", "showcase_letters", "showcase_order", "showcase_timeline", "sidebar_order",
    "snitch_colour_icons", "split_game", "stage_dim", "steam_achievement_toasts", "steam_trailers", "stores_tile", "strips_slanted", "studio_libraries", "studio_min_games", "studio_order", "tile_backgrounds",
    "tile_entrance", "tile_logos", "tile_shape", "toast_sound", "trailer_sound", "trailer_volume", "translate_descriptions", "translate_language",
    "tv_scheme", "tv_square", "tv_text", "two_pads_category", "two_pads_library", "ui_accent_color", "ui_muted", "ui_sound", "ui_sound_jingles", "ui_sound_keys", "ui_sound_launch", "ui_sound_menus", "ui_sound_moves", "ui_sound_pack",
    "ui_volume", "video_delay", "video_volume", "wallpaper", "wallpaper_artwork", "wallpaper_file", "wallpaper_id", "wallpaper_menus", "wallpaper_recent",
    "wallpaper_tiles", "web_page", "web_pages_own", "widget_layout", "xmb_achievements", "xmb_compact", "xmb_favorites_icon", "xmb_hide_meta", "xmb_icons_only", "xmb_landscape",
    "xmb_lower", "xmb_platform_badge", "xmb_posters", "xmb_recent_icon", "xmb_size", "xmb_text", "xmb_title_glow",
};
static_assert(std::is_sorted(std::begin(computer_keys), std::end(computer_keys)));
static_assert(std::is_sorted(std::begin(personal_keys), std::end(personal_keys)));

std::string_view keyOf(std::string_view line) {
    const auto equals = line.find('=');
    return equals == std::string_view::npos ? std::string_view{} : line.substr(0, equals);
}
template <class Take> void eachLine(std::string_view text, Take&& take) {
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) take(line);
    }
}
std::string kept(std::string_view text, Owner owner) {
    std::string out;
    eachLine(text, [&](std::string_view line) {
        const bool personal = of(keyOf(line)) == Owner::person;
        if (personal == (owner == Owner::person)) { out += line; out += '\n'; }
    });
    return out;
}
}

Owner of(std::string_view key) {
    if (key.starts_with("dualsense_color_")) return Owner::computer; // One line for each pad.
    for (const std::string_view family : {"companion_costume_", "companion_voice_id_", "companion_city_"}) if (key.starts_with(family)) return Owner::person; // One for each character.
    if (std::binary_search(std::begin(personal_keys), std::end(personal_keys), key)) return Owner::person;
    if (std::binary_search(std::begin(computer_keys), std::end(computer_keys), key)) return Owner::computer;
    return Owner::unknown; // A newer Launchme's: stays in the computer's file.
}

Split split(std::string_view whole, std::string_view computers_file) {
    return {kept(computers_file, Owner::person) + kept(whole, Owner::computer), kept(whole, Owner::person)};
}

std::string join(std::string_view computers_file, std::string_view persons_file) {
    return kept(computers_file, Owner::computer) + kept(persons_file, Owner::person);
}
}
