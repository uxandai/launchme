// Settings persistence (saveAppSettings); loading and parsing live in user_config.cpp.
#include "user_config.hpp"
#include "../dualsense_bridge/dualsense_effects.hpp"
#include "atomic_file.hpp"
#include "sound_cues.hpp"
#include "music_themes.hpp"
#include "text_encoding.hpp"

#include <algorithm>
#include <filesystem>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
bool emulatorKey(std::string_view value) {
    return !value.empty() && value.size() <= 32 && std::all_of(value.begin(), value.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'; });
}
}

bool saveAppSettings(const AppSettings& settings) {
    const auto computers = userConfigDirectory() / L"settings.ini", persons = profileDirectory() / L"settings.ini";
    return computers == persons ? saveAppSettings(settings, computers) : savePersonSettings(settings, computers, persons);
}

std::string settingsText(const AppSettings& settings) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "drawer_opacity=" << settings.drawer.opacity << '\n'
           << "windowed=" << settings.windowed << '\n'
           << "launch_tv_mode=" << settings.launch_tv_mode << '\n'
           << "handheld_mode=" << settings.handheld_mode << '\n'
           << "handheld_detected=" << settings.handheld_detected << '\n'
           << "handheld_panel=" << settings.handheld_panel << '\n'
           << "pad_cursor=" << settings.pad_cursor << '\n'
           << "pc_sources_detected=" << settings.pc_sources_detected << '\n'
           << "autostart=" << settings.autostart << '\n'
           << "low_memory=" << settings.low_memory << '\n'
           << "background_yield=" << settings.background_yield << '\n'
           << "texture_compression=" << settings.texture_compression << '\n'
           << "hq_effects=" << settings.hq_effects << '\n'
           << "desktop_pane_description_folded=" << settings.desktop_pane_description_folded << '\n'
           << "desktop_pane_info_folded=" << settings.desktop_pane_info_folded << '\n'
           << "tv_monitor=" << (settings.tv_monitor.find_first_of(L"\r\n") == std::wstring::npos ? text_encoding::utf8(settings.tv_monitor) : std::string()) << '\n'
           << "startup_monitor=" << (settings.startup_monitor.find_first_of(L"\r\n") == std::wstring::npos ? text_encoding::utf8(settings.startup_monitor) : std::string()) << '\n'
         << "desktop_platform_badges=" << settings.desktop_platform_badges << '\n'
         << "desktop_gray_uninstalled=" << settings.desktop_gray_uninstalled << '\n'
         << "desktop_sidebar_store=" << settings.desktop_sidebar_store << '\n'
         << "desktop_sidebar_platforms=" << settings.desktop_sidebar_platforms << '\n'
         << "desktop_sidebar_studios=" << settings.desktop_sidebar_studios << '\n'
         << "desktop_sidebar_music=" << settings.desktop_sidebar_music << '\n'
         << "desktop_poster_glow=" << settings.desktop_poster_glow << '\n'
         << "desktop_glass=" << settings.desktop_glass << '\n'
         << "desktop_theme=" << std::clamp(settings.desktop_theme, 0, 16) << '\n'
           << "desktop_maximized=" << settings.desktop_maximized << '\n'
           << "desktop_poster=" << std::clamp(settings.desktop_poster, 112, 240) << '\n'
           << "stage_dim=" << std::clamp(settings.stage_dim, 0, 80) << '\n'
           << "desktop_view=" << std::clamp(settings.desktop_view, 0, 4) << '\n'
           << "desktop_sort=" << std::clamp(settings.desktop_sort, 1, 10) << '\n'
           << "desktop_installed=" << settings.desktop_installed << '\n'
           << "desktop_filters=" << (settings.desktop_filters & 0x3FFu) << '\n'
           << "desktop_narrow=" << settings.desktop_narrow << '\n'
           << "desktop_pane=" << (settings.desktop_pane <= 0 ? 0 : std::clamp(settings.desktop_pane, 300, 4000)) << '\n'
           << "desktop_section=" << (settings.desktop_section.find_first_of("\r\n") == std::string::npos ? settings.desktop_section : std::string("all")) << '\n'
           << "desktop_game=" << (settings.desktop_game.find_first_of("\r\n") == std::string::npos ? settings.desktop_game : std::string()) << '\n'
           << "drawer_fade_fraction=" << settings.drawer.fade_fraction << '\n'
           << "show_uninstalled=" << settings.show_uninstalled << '\n'
           << "merge_versions=" << settings.merge_versions << '\n'
           << "recent_uninstalled=" << settings.recent_uninstalled << '\n'
           << "save_backup_after_game=" << settings.save_backup_after_game << '\n'
           << "save_backup_before_game=" << settings.save_backup_before_game << '\n'
           << "save_backup_keep=" << settings.save_backup_keep << '\n'
           << "save_backup_limit_gb=" << settings.save_backup_limit_gb << '\n'
           << "default_view_console=" << std::clamp(settings.default_view_console, 0, 12) << '\n'
           << "default_view_collection=" << std::clamp(settings.default_view_collection, 0, 12) << '\n'
           << "default_view_studio=" << std::clamp(settings.default_view_studio, 0, 12) << '\n'
           << "default_view_pc=" << std::clamp(settings.default_view_pc, 0, 12) << '\n'
           << "default_view_all=" << std::clamp(settings.default_view_all, 0, 12) << '\n';
    for (const auto& [kind, grid] : settings.default_grids)
        output << "default_grid_" << kind << '=' << grid.art << ',' << grid.columns << '\n';
    output << "show_emulation=" << settings.show_emulation << '\n'
           << "home_rows_migrated=" << settings.home_rows_migrated << '\n'
           << "show_private=" << settings.show_private << '\n'
           << "show_store=" << settings.show_store << '\n'
           << "quick_resume=" << settings.quick_resume << '\n'
           << "suspended_to_disk=" << settings.suspended_to_disk << '\n'
           << "suspended_on_exit=" << settings.suspended_on_exit << '\n'
           << "suspended_ram_gb=" << settings.suspended_ram_gb << '\n'
           << "guide_home=" << settings.guide_home << '\n'
           << "overlay_pauses_game=" << settings.overlay_pauses_game << '\n'
           << "overlay_compat=" << settings.overlay_compat << '\n'
           << "guide_overlay=" << settings.guide_overlay << '\n'
           << "overlay_key=" << (settings.overlay_key == AppSettings::OverlayKey::ctrl_tab ? "ctrl_tab" :
                                 settings.overlay_key == AppSettings::OverlayKey::shift_f1 ? "shift_f1" :
                                 settings.overlay_key == AppSettings::OverlayKey::ctrl_shift_o ? "ctrl_shift_o" :
                                 settings.overlay_key == AppSettings::OverlayKey::none ? "none" : "shift_tab") << '\n'
           << "overlay_pad=" << (settings.overlay_pad == AppSettings::OverlayPad::view_menu ? "view_menu" :
                                 settings.overlay_pad == AppSettings::OverlayPad::sticks ? "sticks" : "guide") << '\n'
           << "overlay_style=" << (settings.overlay_style == AppSettings::OverlayStyle::glass ? "glass" : "circles") << '\n'
           << "device_menu=" << (settings.device_menu == AppSettings::DeviceMenu::full ? "full" : "compact") << '\n'
           << "game_fps=" << settings.game_fps << '\n'
           << "game_fps_low=" << settings.game_fps_low << '\n'
           << "steam_controller=" << settings.steam_controller << '\n'
           << "dualsense_bt_bridge=" << settings.dualsense_bt_bridge << '\n'
           << "dualsense_bt_speaker=" << settings.dualsense_bt_speaker << '\n'
           << "dualsense_bt_mic=" << settings.dualsense_bt_mic << '\n'
           << "dualsense_bt_prompt_dismissed=" << settings.dualsense_bt_prompt_dismissed << '\n'
           << "steam_controller_prompt_dismissed=" << settings.steam_controller_prompt_dismissed << '\n'
           << "dualsense_bt_haptics=" << settings.dualsense_bt_haptics << '\n'
           << "dualsense_dsx_udp=" << settings.dualsense_dsx_udp << '\n'
           << "dualsense_game_light=" << settings.dualsense_game_light << '\n'
           << "focus_spring=" << settings.focus_spring << '\n'
           << "focus_gap=" << (settings.focus_gap == AppSettings::FocusGap::outside ? "outside" :
                               settings.focus_gap == AppSettings::FocusGap::inside ? "inside" : "none") << '\n'
           << "tile_entrance=" << (settings.tile_entrance == AppSettings::TileEntrance::rise ? "rise" :
                                   settings.tile_entrance == AppSettings::TileEntrance::none ? "none" : "grow") << '\n'
           << "glow_level=" << std::clamp(settings.glow_level, 0.0f, 2.0f) << '\n'
           << "glow_pulse=" << (settings.glow_pulse && !settings.glow_trace) << '\n'
           << "glow_trace=" << settings.glow_trace << '\n'
           << "cover_art_glow=" << settings.cover_art_glow << '\n'
           << "glass_sweep=" << settings.glass_sweep << '\n'
           << "tv_square=" << settings.tv_square << '\n'
           << "desktop_square=" << settings.desktop_square << '\n'
           << "background_grid=" << std::clamp(settings.background_grid, 0.0f, 1.0f) << '\n'
           << "background_grid_style=" << (settings.background_grid_style == AppSettings::GridStyle::lines ? "lines" :
                                           settings.background_grid_style == AppSettings::GridStyle::mesh ? "mesh" : "dots") << '\n'
           << "screensaver=" << settings.screensaver << '\n'
           << "drmfree_background=" << settings.drm_background << '\n'
           << "tour_done=" << settings.tour_done << '\n'
           << "start_hidden=" << settings.start_hidden << '\n'
           << "start_done=" << settings.start_done << '\n'
           << "update_check=" << settings.update_check << '\n'
           << "update_channel=" << (settings.update_channel == AppSettings::UpdateChannel::beta ? "beta" : settings.update_channel == AppSettings::UpdateChannel::stable ? "stable" : "auto") << '\n'
           << "update_skipped=" << text_encoding::utf8Lenient(settings.update_skipped) << '\n'
           << "screensaver_style=" << (settings.screensaver_style == AppSettings::ScreensaverStyle::visualizer ? "visualizer" : "backgrounds") << '\n'
           << "qe_categories=" << settings.qe_categories << '\n'
           << "screensaver_minutes=" << (settings.screensaver_minutes == 3 || settings.screensaver_minutes == 5 ||
                                         settings.screensaver_minutes == 10 ? settings.screensaver_minutes : 1) << '\n'
           << "music_volume=" << settings.music_volume << '\n'
           << "music_track=" << music_themes[static_cast<size_t>(std::clamp(settings.music_theme, 0, static_cast<int>(music_themes.size()) - 1))].id << '\n'
           << "ui_sound=" << std::clamp(settings.ui_sound, 0, static_cast<int>(ui_sounds.size()) - 1) << '\n'
           << "toast_sound=" << std::clamp(settings.toast_sound, 0, static_cast<int>(toast_sounds.size()) - 1) << '\n'
           << "boot_sound=" << std::clamp(settings.boot_sound, 0, static_cast<int>(boot_sounds.size()) - 1) << '\n'
           << "sound_folder=" << text_encoding::utf8Lenient(settings.sound_folder.wstring()) << '\n'
           << "file_browser_folder=" << text_encoding::utf8Lenient(settings.file_browser_folder.wstring()) << '\n'
           << "gacha_folder=" << text_encoding::utf8Lenient(settings.gacha_folder.wstring()) << '\n'
           << "gacha_hoyo=" << text_encoding::utf8Lenient(settings.gacha_hoyo.wstring()) << '\n'
           << "gacha_kuro=" << text_encoding::utf8Lenient(settings.gacha_kuro.wstring()) << '\n'
           << "multimc_path=" << text_encoding::utf8Lenient(settings.multimc_path.wstring()) << '\n'
           << "openbnet_enabled=" << settings.openbnet_enabled << '\n'
           << "openbnet_folder=" << text_encoding::utf8Lenient(settings.openbnet_folder.wstring()) << '\n'
           << "gog_install_folder=" << text_encoding::utf8Lenient(settings.gog_install_folder.wstring()) << '\n'
           << "epic_install_folder=" << text_encoding::utf8Lenient(settings.epic_install_folder.wstring()) << '\n'
           << "amazon_install_folder=" << text_encoding::utf8Lenient(settings.amazon_install_folder.wstring()) << '\n'
           << "xbox_install_folder=" << text_encoding::utf8Lenient(settings.xbox_install_folder.wstring()) << '\n'
           << "itch_install_folder=" << text_encoding::utf8Lenient(settings.itch_install_folder.wstring()) << '\n'
           << "ubisoft_install_folder=" << text_encoding::utf8Lenient(settings.ubisoft_install_folder.wstring()) << '\n'
           << "ubisoft_method=" << (settings.ubisoft_method == AppSettings::UbisoftMethod::direct ? "direct" :
            settings.ubisoft_method == AppSettings::UbisoftMethod::connect ? "connect" : "ask") << '\n'
           << "music_file=" << text_encoding::utf8Lenient(settings.music_file) << '\n'
           << "boot_file=" << text_encoding::utf8Lenient(settings.boot_file) << '\n'
           << "ui_sound_pack=" << text_encoding::utf8Lenient(settings.ui_sound_pack) << '\n'
           << "font_family=";
    for (wchar_t ch : settings.font_family) output << static_cast<char>(ch); // Supported font names are ASCII.
    output << '\n';
    const auto hex_color = [&](uint32_t rgb) {
        constexpr char hex[] = "0123456789ABCDEF";
        output << '#';
        for (int shift = 20; shift >= 0; shift -= 4) output << hex[(rgb >> shift) & 15];
        output << '\n';
    };
    output << "accent_color=";
    if (settings.cover_accent_rgb) hex_color(settings.cover_accent_rgb); else output << "auto\n";
    output << "ui_accent_color=";
    hex_color(settings.ui_accent_rgb ? settings.ui_accent_rgb : AppSettings{}.ui_accent_rgb);
    output << "button_fill=";
    if (settings.button_rgb) hex_color(settings.button_rgb); else output << "accent\n";
    output << "glass_color=";
    if (settings.glass_rgb) hex_color(settings.glass_rgb); else output << "none\n";
    output << "desktop_accent=";
    hex_color(settings.desktop_accent_rgb ? settings.desktop_accent_rgb : AppSettings{}.desktop_accent_rgb);
    output << "desktop_button=";
    if (settings.desktop_button_rgb) hex_color(settings.desktop_button_rgb); else output << "accent\n";
    output << "button_idle=" << (settings.button_idle == AppSettings::ButtonIdle::tinted ? "tinted" :
                                 settings.button_idle == AppSettings::ButtonIdle::dark ? "dark" : "gray") << '\n';
    output << "home_layout=" << (settings.home_layout == AppSettings::HomeLayout::xmb ? "xmb" :
                                 settings.home_layout == AppSettings::HomeLayout::flix ? "flix" :
                                 settings.home_layout == AppSettings::HomeLayout::metro ? "metro" :
                                 settings.home_layout == AppSettings::HomeLayout::psfive ? "psfive" :
                                 settings.home_layout == AppSettings::HomeLayout::snitch ? "snitch" :
                                 settings.home_layout == AppSettings::HomeLayout::glassy ? "glassy" :
                                 settings.home_layout == AppSettings::HomeLayout::strips ? "strips" :
                                 settings.home_layout == AppSettings::HomeLayout::blades ? "blades" :
                                 settings.home_layout == AppSettings::HomeLayout::showcase ? "showcase" : "default") << '\n';
    output << "psfive_size=" << settings.psfive_size << '\n';
    output << "psfive_clock=" << settings.psfive_clock << '\n';
    output << "psfive_dim=" << std::clamp(settings.psfive_dim, 0.0f, 1.0f) << '\n';
    output << "show_categories=" << settings.show_categories << '\n';
    output << "xmb_posters=" << (settings.xmb_posters && !settings.xmb_landscape) << '\n';
    output << "xmb_landscape=" << settings.xmb_landscape << '\n';
    output << "xmb_recent_icon=" << settings.xmb_recent_icon << '\n';
    output << "xmb_favorites_icon=" << settings.xmb_favorites_icon << '\n';
    output << "xmb_title_glow=" << settings.xmb_title_glow << '\n';
    output << "xmb_icons_only=" << settings.xmb_icons_only << '\n';
    output << "shelves_posters=" << settings.shelves_posters << '\n';
    output << "shelves_steam=" << settings.shelves_steam << '\n';
    output << "shelves_category_all=" << settings.shelves_category_all << '\n';
    output << "xmb_size=" << settings.xmb_size << '\n';
    output << "flix_size=" << settings.flix_size << '\n';
    output << "shelves_achievements=" << settings.shelves_achievements << '\n'
           << "xmb_achievements=" << settings.xmb_achievements << '\n'
           << "flix_summary=" << settings.flix_summary << '\n' << "flix_fields=";
    for (int field : settings.flix_fields) output << field;
    output << '\n' << "desktop_columns=" << settings.desktop_columns << '\n';
    for (const auto& [key, stars] : settings.desktop_stars)
        if (key.find_first_of("\r\n") == std::string::npos) output << "desktop_star=" << stars << ':' << key << '\n';
    output << "flix_category_all=" << settings.flix_category_all << '\n';
    for (const auto& path : settings.gacha_pins)
        output << "gacha_pin=" << text_encoding::utf8Lenient(path.wstring()) << '\n';
    output << "mist_top=" << settings.mist_top << '\n';
    output << "mist_expand=" << settings.mist_expand << '\n';
    output << "mist_text=" << settings.mist_text << '\n';
    output << "mist_compact=" << settings.mist_compact << '\n';
    output << "mist_summary=" << settings.mist_summary << '\n';
    output << "xmb_text=" << settings.xmb_text << '\n';
    output << "xmb_lower=" << settings.xmb_lower << '\n';
    output << "xmb_compact=" << settings.xmb_compact << '\n';
    output << "xmb_hide_meta=" << settings.xmb_hide_meta << '\n';
    {
        static constexpr const char* blade_shapes[]{"classic", "arc", "straight"};
        static constexpr const char* blade_arts[]{"posters", "squares", "landscape"};
        output << "blade_shape=" << blade_shapes[std::clamp(static_cast<int>(settings.blade_shape), 0, 2)] << '\n';
        output << "blades_art=" << blade_arts[std::clamp(static_cast<int>(settings.blades_art), 0, 2)] << '\n';
    }
    output << "blades_categories=" << settings.blades_categories << '\n';
    output << "blades_library=" << settings.blades_library << '\n';
    output << "blades_stores=" << settings.blades_stores << '\n';
    output << "blades_downloads=" << settings.blades_downloads << '\n';
    output << "blades_shots=" << settings.blades_shots << '\n';
    output << "blades_glance=" << settings.blades_glance << '\n';
    output << "blades_assistant=" << settings.blades_assistant << '\n';
    output << "blades_music=" << settings.blades_music << '\n';
    output << "blades_achievements=" << settings.blades_achievements << '\n';
    output << "blades_longest=" << settings.blades_longest << '\n';
    output << "blades_gallery=" << settings.blades_gallery << '\n';
    output << "blades_phone=" << settings.blades_phone << '\n';
    output << "panel_combined=" << settings.panel_combined << '\n';
    output << "settings_icons_top=" << settings.settings_icons_top << '\n';
    output << "box_scans=" << settings.box_scans << '\n';
    output << "hint_colors=" << settings.hint_colors << '\n';
    output << "hints_clean=" << settings.hints_clean << '\n';
    output << "strips_slanted=" << settings.strips_slanted << '\n';
    {
        static constexpr const char* grounds[]{"night", "colour", "paper", "wallpaper", "game", "solid"};
        static constexpr const char* colours[]{"box", "museum", "sand", "navy", "graphite", "accent"};
        static constexpr const char* orders[]{"usual", "oldest", "newest"};
        output << "showcase_ground=" << grounds[std::clamp(static_cast<int>(settings.showcase_ground), 0, 5)] << '\n';
        output << "showcase_letters=" << (settings.showcase_letters == AppSettings::ShowcaseLetters::bold ? "bold" : "thin") << '\n';
        output << "showcase_colour=" << colours[std::clamp(static_cast<int>(settings.showcase_colour), 0, 5)] << '\n';
        output << "showcase_order=" << orders[std::clamp(static_cast<int>(settings.showcase_order), 0, 2)] << '\n';
        output << "showcase_across=" << settings.showcase_across << '\n';
        output << "showcase_timeline=" << settings.showcase_timeline << '\n';
        output << "showcase_consoles=" << settings.showcase_consoles << '\n';
    }
    output << "album_slanted=" << settings.album_slanted << '\n';
    output << "psfive_text=" << settings.psfive_text << '\n';
    output << "psfive_lower=" << settings.psfive_lower << '\n';
    output << "psfive_compact=" << settings.psfive_compact << '\n';
    output << "psfive_hide_meta=" << settings.psfive_hide_meta << '\n';
    output << "shelves_hero_facts=" << settings.shelves_hero_facts << '\n';
    output << "shelves_logo_center=" << settings.shelves_logo_center << '\n';
    output << "shelves_size=" << settings.shelves_size << '\n';
    output << "shelves_lift=" << settings.shelves_lift << '\n';
    output << "search_look=" << (settings.search_look == AppSettings::SearchLook::covers ? "covers" : "list") << '\n';
    output << "search_art=" << (settings.search_art == AppSettings::SearchArt::poster ? "poster" :
                                settings.search_art == AppSettings::SearchArt::landscape ? "landscape" : "square") << '\n';
    {
        std::vector<std::string> off(settings.artwork_sources_off.begin(), settings.artwork_sources_off.end());
        std::sort(off.begin(), off.end());
        output << "artwork_sources_off=";
        for (size_t i = 0; i < off.size(); ++i) output << (i ? "," : "") << off[i];
        output << '\n';
    }
    output << "wallpaper=" << (settings.wallpaper == AppSettings::WallpaperKind::picture ? "picture" :
                               settings.wallpaper == AppSettings::WallpaperKind::video ? "video" : "none") << '\n';
    output << "wallpaper_file=" << text_encoding::utf8Lenient(settings.wallpaper_file.wstring()) << '\n';
    output << "wallpaper_id=" << settings.wallpaper_id << '\n';
    for (const auto& used : settings.recent_wallpapers) // "kind id title|path": a path has no bar, a title loses its own.
        output << "wallpaper_recent=" << (used.video ? "video " : "picture ") << used.id << ' ' << text_encoding::utf8Lenient(used.title) << '|'
               << text_encoding::utf8Lenient(used.file.wstring()) << '\n';
    output << "wallpaper_menus=" << settings.wallpaper_menus << '\n';
    output << "wallpaper_artwork=" << settings.wallpaper_artwork << '\n';
    output << "wallpaper_tiles=" << settings.wallpaper_tiles << '\n';
    output << "hide_home_game_background=" << settings.hide_home_game_background << '\n';
    output << "hide_details_game_background=" << settings.hide_details_game_background << '\n';
    output << "boot_video_file=" << text_encoding::utf8Lenient(settings.boot_video_file.wstring()) << '\n';
    output << "music_path=" << text_encoding::utf8Lenient(settings.music_path.wstring()) << '\n';
    output << "boot_video_id=" << settings.boot_video_id << '\n';
    {
        std::wstring title = settings.boot_video_title;
        std::erase_if(title, [](wchar_t ch) { return ch == L'\r' || ch == L'\n'; });
        output << "boot_video_title=" << text_encoding::utf8Lenient(title) << '\n';
    }
    output << "boot_video_random=" << settings.boot_video_random << '\n';
    output << "boot_video_fill=" << settings.boot_video_fill << '\n';
    output << "emulation_launch_intro=" << settings.emulation_launch_intro << '\n';
    output << "exit_animation=" << settings.exit_animation << '\n';
    output << "exit_style=" << exit_style_names[static_cast<size_t>(settings.exit_style)] << '\n';
    output << "boot_logo=" << settings.boot_logo << "\nboot_logo_offered=1\n";
    output << "less_motion=" << settings.less_motion << "\nquick_bar_fold=" << settings.quick_bar_fold << '\n';
    output << "tv_text=" << std::clamp(settings.tv_text, 0, 2) << '\n';
    output << "launch_centre=" << launch_centre_names[static_cast<size_t>(settings.launch_centre)] << '\n';
    output << "launch_status=" << settings.launch_status << '\n';
    output << "exit_color=";
    if (settings.exit_color_rgb) hex_color(settings.exit_color_rgb); else output << "accent\n";
    output << "home_tiles=" << (settings.home_tiles == AppSettings::HomeTiles::first ? "first" :
                                settings.home_tiles == AppSettings::HomeTiles::last ? "last" : "layout") << '\n';
    output << "add_game_tile=" << settings.add_game_tile << '\n';
    output << "stores_tile=" << settings.stores_tile << '\n';
    output << "psfive_details=" << settings.psfive_details << '\n';
    output << "psfive_summary=" << settings.psfive_summary << '\n';
    output << "details_media=" << settings.details_media << '\n';
    output << "details_window=" << settings.details_window << '\n';
    output << "menu_dialog=" << settings.menu_dialog << '\n';
    output << "menu_side=" << settings.menu_side << '\n';
    output << "metro_light=" << settings.metro_light << '\n';
    output << "snitch_colour_icons=" << settings.snitch_colour_icons << '\n';
    output << "glassy_dim=" << std::clamp(settings.glassy_dim, 0.0f, 1.0f) << '\n';
    output << "glassy_tint=" << (settings.glassy_tint == AppSettings::GlassyTint::neutral ? "neutral" :
                                 settings.glassy_tint == AppSettings::GlassyTint::cover ? "cover" : "dark") << '\n';
    output << "glassy_large_tiles=" << settings.glassy_large_tiles << '\n';
    output << "glassy_title=" << settings.glassy_title << '\n';
    output << "glassy_list_meta=" << settings.glassy_list_meta << '\n';
    output << "glassy_visualizer=" << settings.glassy_visualizer << '\n';
    output << "glassy_video=" << settings.glassy_video << '\n';
    output << "glassy_clock=" << settings.glassy_clock << '\n';
    output << "screenshots_folder=" << text_encoding::utf8Lenient(settings.screenshots_folder.wstring()) << '\n'
           << "screenshots_steam=" << settings.screenshots_steam << '\n'
           << "screenshots_tile=" << settings.screenshots_tile << '\n'
           << "glance_tile=" << settings.glance_tile << '\n'
           << "screenshots_bar=" << settings.screenshots_bar << '\n'
           << "shortcuts_direct=" << settings.shortcuts_direct << '\n'
           << "music_tile=" << settings.music_tile << '\n'
           << "music_bar=" << settings.music_bar << '\n'
           << "friends_bar=" << settings.friends_bar << '\n'
           << "music_mute_on_game=" << settings.music_mute_on_game << '\n'
           << "music_resume_tv=" << settings.music_resume_tv << '\n'
           << "music_resume_desktop=" << settings.music_resume_desktop << '\n'
           << "music_player_volume=" << settings.music_player_volume << '\n'
           << "quick_bar_mask=" << (settings.quick_bar_mask & 0x7Fu) << '\n'
           << "screenshots_jpeg=" << settings.screenshots_jpeg << '\n'
           << "clips=" << settings.clips << '\n'
           << "screenshots_outside_games=" << settings.screenshots_outside_games << '\n'
           << "screenshot_key=" << (settings.screenshot_key == AppSettings::ScreenshotKey::f12 ? "f12" :
                                    settings.screenshot_key == AppSettings::ScreenshotKey::ctrl_shift_s ? "ctrl_shift_s" :
                                    settings.screenshot_key == AppSettings::ScreenshotKey::alt_s ? "alt_s" :
                                    settings.screenshot_key == AppSettings::ScreenshotKey::print_screen ? "print_screen" :
                                    settings.screenshot_key == AppSettings::ScreenshotKey::none ? "none" : "alt_f12") << '\n'
           << "screenshot_pad=" << (settings.screenshot_pad == AppSettings::ScreenshotPad::guide_rt ? "guide_rt" :
                                    settings.screenshot_pad == AppSettings::ScreenshotPad::view_rb ? "view_rb" :
                                    settings.screenshot_pad == AppSettings::ScreenshotPad::lb_rb_view ? "lb_rb_view" :
                                    settings.screenshot_pad == AppSettings::ScreenshotPad::none ? "none" : "guide_rb") << '\n'
           << "screenshot_custom_vk=" << settings.screenshot_custom_vk << '\n'
           << "screenshot_custom_mods=" << settings.screenshot_custom_mods << '\n'
           << "screenshot_custom_pad=" << settings.screenshot_custom_pad << '\n'
           << "screenshot_custom_pad_lt=" << settings.screenshot_custom_pad_lt << '\n';
    output << "emulation_source=" << (settings.emulation_source == AppSettings::EmulationSource::steam ? "steam" : "roms") << '\n';
    output << "emulation_roms=" << text_encoding::utf8Lenient(settings.emulation_roms.wstring()) << '\n';
    for (const auto& folder : settings.screenshots_extra) output << "screenshots_extra=" << text_encoding::utf8Lenient(folder.wstring()) << '\n';
    for (const auto& folder : settings.emulation_roms_extra) output << "emulation_roms_extra=" << text_encoding::utf8Lenient(folder.wstring()) << '\n';
    for (const auto& [system, folder] : settings.system_roms)
        if (emulatorKey(system) && folder.is_absolute() && folder.wstring().find_first_of(L"\r\n") == std::wstring::npos)
            output << "system_roms." << system << '=' << text_encoding::utf8Lenient(folder.wstring()) << '\n';
    for (const auto& [id, chosen] : settings.emulator_overrides) {
        if (!emulatorKey(id) || (chosen.program.empty() && chosen.arguments.empty())) continue;
        if (!chosen.program.empty()) output << "emulator." << id << ".program=" << text_encoding::utf8Lenient(chosen.program.wstring()) << '\n';
        if (!chosen.arguments.empty()) output << "emulator." << id << ".arguments=" << text_encoding::utf8Lenient(chosen.arguments) << '\n';
    }
    for (const auto& [system, id] : settings.system_emulator)
        if (emulatorKey(system) && emulatorKey(id)) output << "system_emulator." << system << '=' << id << '\n';
    output << "language=" << (settings.language == AppSettings::LanguageChoice::pl ? "pl" :
                              settings.language == AppSettings::LanguageChoice::en ? "en" :
                              settings.language == AppSettings::LanguageChoice::pt_br ? "pt-BR" :
                              settings.language == AppSettings::LanguageChoice::es ? "es" :
                              settings.language == AppSettings::LanguageChoice::de ? "de" :
                              settings.language == AppSettings::LanguageChoice::fr ? "fr" : "system") << '\n';
    output << "tile_shape=" << (settings.tile_shape == AppSettings::TileShape::rounded ? "rounded" :
                                settings.tile_shape == AppSettings::TileShape::square ? "square" : "squircle") << '\n';
    output << "panel_borders=" << settings.panel_borders << '\n';
    output << "ui_sound_moves=" << settings.ui_sound_moves << '\n';
    output << "ui_sound_menus=" << settings.ui_sound_menus << '\n';
    output << "ui_sound_keys=" << settings.ui_sound_keys << '\n';
    output << "ui_sound_jingles=" << settings.ui_sound_jingles << '\n';
    output << "ui_sound_launch=" << settings.ui_sound_launch << '\n';
    output << "ui_muted=" << settings.ui_muted << '\n';
    output << "ui_volume=" << std::clamp(settings.ui_volume, 0, 100) << '\n';
    output << "screen_transitions=" << settings.screen_transitions << '\n';
    output << "screen_bend=" << settings.screen_bend << '\n';
    output << "glass=" << std::clamp(settings.glass, 0.0f, 1.0f) << '\n'
           << "glass_color_level=" << std::clamp(settings.glass_rgb_level, 0.0f, 1.0f) << '\n';
    output << "wallpaper_upscale=" << settings.wallpaper_upscale << '\n';
    output << "artwork_fit=" << (settings.artwork_fit == AppSettings::ArtworkFit::whole ? "whole" :
                                 settings.artwork_fit == AppSettings::ArtworkFit::fill ? "fill" : "smart") << '\n';
    output << "artwork_clarity=" << std::clamp(settings.artwork_clarity, 0.0f, 1.0f) << '\n';
    output << "artwork_zoom=" << std::clamp(settings.artwork_zoom, 100, 150) << '\n';
    output << "backdrop_fade=" << (settings.backdrop_fade == AppSettings::BackdropFade::left ? "left" :
                                   settings.backdrop_fade == AppSettings::BackdropFade::diagonal ? "diagonal" :
                                   settings.backdrop_fade == AppSettings::BackdropFade::both ? "both" : "bottom") << '\n';
    output << "backgrounds_4k=" << settings.backgrounds_4k << '\n';
    output << "crt=" << settings.crt << "\ncrt_mask=" << std::clamp(settings.crt_mask, 0, 4)
           << "\ncrt_warp_x=" << settings.crt_warp_x << "\ncrt_warp_y=" << settings.crt_warp_y
           << "\ncrt_mask_level=" << settings.crt_mask_level << "\ncrt_scanlines=" << settings.crt_scanlines
           << "\ncrt_glow=" << settings.crt_glow << "\ncrt_phosphor=" << settings.crt_phosphor << '\n';
    output << "input_hints=" << settings.input_hints << '\n';
    output << "glance=" << settings.glance << '\n';
    output << "discord_web=" << settings.discord_web << '\n' << "discord_web_start=" << settings.discord_web_start << '\n'
           << "discord_presence=" << settings.discord_presence << '\n'
           << "browser_search=" << settings.browser_search << '\n' << "web_pages_own=" << settings.web_pages_own << '\n';
    for (const auto& one : settings.discord_channels) { // "server channel icon|name|place": a name loses its own bars.
        const auto plain = [](std::wstring text) { std::replace(text.begin(), text.end(), L'|', L'/'); return text_encoding::utf8Lenient(text); };
        output << "discord_channel=" << one.server << ' ' << one.id << ' ' << text_encoding::utf8Lenient(one.icon) << '|' << plain(one.name) << '|' << plain(one.place) << '\n';
    }
    for (const auto& page : settings.web_pages) output << "web_page=" << text_encoding::utf8Lenient(page.url) << ' ' << text_encoding::utf8Lenient(page.name) << '\n';
    output << "store_hub=" << settings.store_hub << '\n';
    output << "save_resume=" << settings.save_resume << '\n';
    output << "save_resume_ai=" << settings.save_resume_ai << '\n';
    output << "compat_auto_update=" << settings.compat_auto_update << '\n';
    output << "show_launchers=" << settings.show_launchers << '\n';
    output << "companion=" << settings.companion << '\n';
    output << "companion_look=" << settings.companion_look << '\n';
    output << "companion_guests=" << settings.companion_guests << '\n';
    output << "companion_gamification=" << settings.companion_gamification << '\n';
    output << "companion_user_name=" << text_encoding::utf8Lenient(settings.companion_user_name) << '\n';
    output << "companion_user_gender=" << (settings.companion_user_gender == AppSettings::CompanionUserGender::male ? "male" :
                                           settings.companion_user_gender == AppSettings::CompanionUserGender::female ? "female" : "auto") << '\n';
    for (const auto& [look, costume] : settings.companion_costumes)
        if (!costume.empty()) output << "companion_costume_" << look << '=' << costume << '\n';
    output << "companion_debug=" << settings.companion_debug << '\n';
    output << "companion_model=" << settings.companion_model << '\n';
    output << "companion_xai_model=" << settings.companion_xai_model << '\n';
    output << "companion_voice=" << (settings.companion_voice == AppSettings::CompanionVoice::chat ? "chat" :
                                     settings.companion_voice == AppSettings::CompanionVoice::everywhere ? "all" : "off") << '\n';
    output << "companion_voice_model=" << settings.companion_voice_model << '\n';
    for (const auto& [look, voice] : settings.companion_voice_ids)
        if (!voice.empty()) output << "companion_voice_id_" << look << '=' << voice << '\n';
    output << "companion_city=" << settings.companion_city << '\n';
    for (const auto& [look, city] : settings.companion_cities)
        if (!city.empty()) output << "companion_city_" << look << '=' << city << '\n';
    output << "companion_provider=" << AppSettings::companion_provider_keys[static_cast<size_t>(settings.companion_provider)] << '\n';
    output << "companion_claude_model=" << settings.companion_claude_model << '\n';
    output << "companion_ollama_model=" << settings.companion_ollama_model << '\n';
    output << "companion_ollama_host=" << text_encoding::utf8Lenient(settings.companion_ollama_host) << '\n';
    output << "companion_model_in_game=" << AppSettings::companion_model_in_game_keys[static_cast<size_t>(settings.companion_model_in_game)] << '\n';
    output << "companion_brief=" << settings.companion_brief << '\n';
    output << "companion_model_info=" << settings.companion_model_info << '\n';
    output << "companion_typing=" << settings.companion_typing << '\n';
    output << "companion_weather=" << settings.companion_weather << '\n';
    output << "show_battery=" << settings.show_battery << '\n';
    output << "show_wifi=" << settings.show_wifi << '\n';
    output << "home_top=" << (settings.home_top == AppSettings::HomeTop::tabs ? "tabs" : settings.home_top == AppSettings::HomeTop::hidden ? "hidden" : "categories") << '\n';
    output << "home_inside=" << settings.home_inside << '\n';
    output << "phone=" << settings.phone << '\n';
    output << "phone_remote=" << settings.phone_remote << '\n';
    output << "phone_keyboard=" << settings.phone_keyboard << '\n';
    output << "phone_games=" << settings.phone_games << '\n';
    output << "phone_friends=" << settings.phone_friends << '\n';
    output << "phone_shots=" << settings.phone_shots << '\n';
    output << "phone_live_port=" << settings.phone_live_port << '\n';
    output << "phone_port=" << settings.phone_port << '\n';
    output << "companion_remote=" << settings.companion_remote << '\n';
    output << "companion_remote_port=" << settings.companion_remote_port << '\n';
    // companion_remote_key: not written any more (an older file's is read once and moved to the
    // encrypted companion_remote.key, src/app/companion_remote.cpp).
    output << "companion_photos=" << (settings.companion_photos == AppSettings::CompanionPhotos::folder ? "folder" : "off") << '\n';
    output << "companion_photo_folder=" << text_encoding::utf8Lenient(settings.companion_photo_folder) << '\n';
    output << "companion_reply_length=" << companion::replyStyle(settings.companion_reply_length).key << '\n';
    output << "companion_feed_folder=" << text_encoding::utf8Lenient(settings.companion_feed_folder) << '\n';
    output << "companion_import_folder=" << text_encoding::utf8Lenient(settings.companion_import_folder) << '\n';
    output << "companion_memory=" << settings.companion_memory << '\n';
    output << "companion_notes=" << settings.companion_notes << '\n';
    output << "companion_semantic_memory=" << settings.companion_semantic_memory << '\n';
    output << "hint_glyphs=" << (settings.hint_glyphs == AppSettings::HintGlyphs::xbox ? "xbox" :
                                 settings.hint_glyphs == AppSettings::HintGlyphs::playstation ? "playstation" :
                                 settings.hint_glyphs == AppSettings::HintGlyphs::nintendo ? "nintendo" : "auto") << '\n';
    output << "steam_silent_launch=" << settings.steam_silent_launch << '\n';
    output << "steam_hide_launch_window=" << settings.steam_hide_launch_window << '\n';
    output << "xbox_own_install=" << settings.xbox_own_install << '\n';
    output << "hide_while_playing=" << settings.hide_while_playing << '\n';
    output << "notifications_dnd=" << settings.notifications_dnd << '\n';
    output << "steam_achievement_toasts=" << settings.steam_achievement_toasts << '\n';
    output << "achievement_cards=" << settings.achievement_cards << '\n';
    output << "achievement_sound=" << achievement_sounds[static_cast<size_t>(settings.achievement_sound)] << '\n';
    output << "achievement_local=" << settings.achievement_local << '\n';
    output << "achievement_recomp=" << settings.achievement_recomp << '\n';
    output << "achievement_gog=" << settings.achievement_gog << '\n';
    output << "achievement_epic=" << settings.achievement_epic << '\n';
    output << "achievement_aurelia=" << settings.achievement_aurelia << '\n';
    output << "achievement_xbox=" << settings.achievement_xbox << '\n';
    output << "achievement_retro=" << settings.achievement_retro << '\n';
    output << "achievement_trophies=" << settings.achievement_trophies << '\n';
    output << "achievement_place=" << achievement_places[static_cast<size_t>(settings.achievement_place)] << '\n';
    output << "keep_achievements=" << settings.keep_achievements << '\n';
    output << "sunshine_enabled=" << settings.sunshine_enabled << '\n';
    if (!settings.sunshine_url.empty()) output << "sunshine_url=" << text_encoding::utf8Lenient(settings.sunshine_url) << '\n';
    if (!settings.sunshine_user.empty()) output << "sunshine_user=" << text_encoding::utf8Lenient(settings.sunshine_user) << '\n';
    for (const auto& key : settings.sunshine_games)
        if (!key.empty()) output << "sunshine_game=" << key << '\n';
    output << "moonlight_button=" << settings.moonlight_button << '\n';
    if (!settings.moonlight_path.empty()) output << "moonlight_path=" << text_encoding::utf8Lenient(settings.moonlight_path) << '\n';
    if (!settings.moonlight_host.empty()) output << "moonlight_host=" << text_encoding::utf8Lenient(settings.moonlight_host) << '\n';
    if (!settings.moonlight_host_mac.empty()) output << "moonlight_host_mac=" << text_encoding::utf8Lenient(settings.moonlight_host_mac) << '\n';
    output << "moonlight_width=" << settings.moonlight_width << '\n';
    output << "moonlight_height=" << settings.moonlight_height << '\n';
    output << "moonlight_fps=" << settings.moonlight_fps << '\n';
    output << "moonlight_bitrate=" << settings.moonlight_bitrate << '\n';
    output << "moonlight_codec=" << settings.moonlight_codec << '\n';
    output << "moonlight_audio=" << settings.moonlight_audio << '\n';
    output << "moonlight_display=" << settings.moonlight_display << '\n';
    output << "moonlight_hdr=" << settings.moonlight_hdr << '\n';
    output << "moonlight_audio_on_host=" << settings.moonlight_audio_on_host << '\n';
    output << "moonlight_virtual_display=" << settings.moonlight_virtual_display << '\n';
    for (const auto& [game, spec] : settings.moonlight_game_overrides)
        if (!game.empty() && !spec.empty() && game.find_first_of("\r\n=") == std::string::npos)
            output << "moonlight_override=" << game << '=' << spec << '\n';
    for (const auto& [game, ids] : settings.plugin_companions)
        for (const auto& id : ids)
            if (!game.empty() && !id.empty() && game.find_first_of("\r\n|") == std::string::npos)
                output << "plugin_companion=" << id << '|' << game << '\n';
    output << "pcgw_enabled=" << settings.pcgw_enabled << '\n';
    output << "pcgw_badges=" << settings.pcgw_badges << '\n';
    output << "protondb=" << settings.protondb << '\n';
    output << "close_to_tray=" << settings.close_to_tray << '\n';
    output << "close_to_tray_told=" << settings.close_to_tray_told << '\n';
    output << "steam_account_switch=" << settings.steam_account_switch << '\n';
    output << "steam_install_dialog=" << settings.steam_install_dialog << '\n';
    output << "steam_collection_fallback=" << settings.steam_collection_fallback << '\n';
    output << "steam_owned_live_refresh=" << settings.steam_owned_live_refresh << '\n';
    output << "gog_comet=" << settings.gog_comet << '\n';
    output << "store_cloud=" << settings.store_cloud << '\n' << "download_limit=" << settings.download_limit << '\n';
    for (const auto& game : settings.store_cloud_skip) if (game.find_first_of("\r\n") == std::string::npos) output << "store_cloud_skip=" << game << '\n';
    for (const auto& game : settings.split_games) if (game.find_first_of("\r\n") == std::string::npos) output << "split_game=" << game << '\n';
    output << "epic_free_games=" << settings.epic_free_games << '\n';
    output << "gog_galaxy_service=" << settings.gog_galaxy_service << '\n';
    output << "gog_overlay=" << settings.gog_overlay << '\n';
    output << "aurelia=" << settings.aurelia << '\n' << "aurelia_intro_done=" << settings.aurelia_intro_done << '\n';
    for (const auto& id : settings.aurelia_standalone) output << "aurelia_standalone=" << id << '\n';
    for (const auto& [game, on] : settings.save_backup_games)
        if (game.find_first_of("\r\n") == std::string::npos) output << "save_backup_game=" << on << ':' << game << '\n';
    for (const auto& id : settings.aurelia_cloud_skip) output << "aurelia_cloud_skip=" << id << '\n';
    for (const auto& id : settings.aurelia_cloud_pending) output << "aurelia_cloud_pending=" << id << '\n';
    output << "steam_enabled=" << settings.steam_enabled << '\n';
    for (const auto& [app, account] : settings.epic_launch_accounts) output << "epic_account=" << app << ':' << account << '\n';
    for (const auto& [app, steam_id] : settings.steam_launch_accounts) output << "steam_account=" << app << ':' << steam_id << '\n';
    for (const auto& [app, plugin_id] : settings.plugin_launch) output << "plugin_launch=" << app << ':' << plugin_id << '\n';
    output << "aurelia_stand_in=" << settings.aurelia_stand_in << '\n' << "aurelia_default=" << settings.aurelia_default << '\n' << "steam_windows_mode=" << settings.steam_windows_mode << '\n' << "aurelia_windows_builds=" << settings.aurelia_windows_builds << '\n' << "aurelia_cloud=" << settings.aurelia_cloud << '\n';
    for (const auto& id : settings.aurelia_steam) output << "aurelia_steam=" << id << '\n';
    output << "game_videos=" << settings.game_videos << '\n';
    output << "video_delay=" << settings.video_delay << '\n';
    output << "video_volume=" << settings.video_volume << '\n';
    output << "trailer_sound=" << settings.trailer_sound << '\n';
    output << "trailer_volume=" << settings.trailer_volume << '\n';
    output << "steam_trailers=" << settings.steam_trailers << '\n';
    output << "trailer_space_mb=" << settings.trailer_space_mb << '\n';
    output << "game_music=" << settings.game_music << '\n';
    output << "game_music_volume=" << settings.game_music_volume << '\n';
    output << "game_music_normalize=" << settings.game_music_normalize << '\n';
    output << "game_music_space_mb=" << settings.game_music_space_mb << '\n';
    output << "translate_descriptions=" << settings.translate_descriptions << '\n';
    output << "identify_in_background=" << settings.identify_in_background << '\n';
    output << "translate_language=" << settings.translate_language << '\n';
    output << "companion_translates=" << settings.companion_translates << '\n';
    output << "emulation_names=" << settings.emulation_names << '\n';
    output << "emulation_rom_art=" << settings.emulation_rom_art << '\n';
    output << "video_folder=" << text_encoding::utf8Lenient(settings.video_folder.wstring()) << '\n';
    output << "discord_program=" << text_encoding::utf8Lenient(settings.discord_program.wstring()) << '\n';
    output << "console_colors=" << settings.console_colors << '\n';
    output << "metro_3d=" << settings.metro_3d << '\n';
    output << "metro_category_tabs=" << settings.metro_category_tabs << '\n';
    output << "xmb_platform_badge=" << settings.xmb_platform_badge << '\n';
    output << "metro_title_corner=" << settings.metro_title_corner << '\n';
    output << "flix_category_tabs=" << settings.flix_category_tabs << '\n';
    output << "psfive_category_tabs=" << settings.psfive_category_tabs << '\n';
    output << "show_publishers=" << settings.show_publishers << '\n';
    output << "show_developers=" << settings.show_developers << '\n';
    output << "show_companies=" << settings.show_companies << '\n';
    output << "studio_min_games=" << settings.studio_min_games << '\n';
    output << "two_pads_category=" << settings.two_pads_category << '\n';
    output << "two_pads_library=" << (settings.two_pads_library ? 1 : 0) << '\n';
    output << "show_updated_row=" << settings.show_updated_row << '\n';
    output << "show_discovery_row=" << settings.show_discovery_row << '\n';
    output << "home_tab_icons=" << settings.home_tab_icons << '\n';
    output << "flix_rail=" << settings.flix_rail << '\n';
    const auto scheme = [](AppSettings::Scheme value) { return value == AppSettings::Scheme::system ? "system" : value == AppSettings::Scheme::light ? "light" : "dark"; };
    output << "tv_scheme=" << scheme(settings.tv_scheme) << '\n' << "desktop_scheme=" << scheme(settings.desktop_scheme) << '\n';
    static constexpr const char* hint_styles[] = {"glass", "white", "solid", "outline", "museum"};
    output << "hint_style=" << hint_styles[std::clamp(static_cast<int>(settings.hint_style), 0, 4)] << '\n';
    output << "hint_size=" << std::clamp(settings.hint_size, 0, 2) << '\n';
    output << "game_action=" << (settings.accept_action == AppSettings::AcceptAction::details ? "details" : "launch") << '\n';
    output << "hidden_collections=";
    bool first = true;
    std::vector<std::string> hidden(settings.hidden_collections.begin(), settings.hidden_collections.end());
    std::sort(hidden.begin(), hidden.end());
    for (const auto& id : hidden) {
        if (!first) output << ',';
        output << id;
        first = false;
    }
    output << "\ncollection_order=";
    first = true;
    for (const auto& id : settings.collection_order) {
        if (!first) output << ',';
        output << id;
        first = false;
    }
    output << "\nhome_row_order=";
    for (size_t i = 0; i < settings.home_row_order.size(); ++i) output << (i ? "," : "") << settings.home_row_order[i];
    output << "\nhidden_studios=";
    std::vector<std::string> hidden_studios(settings.hidden_studios.begin(), settings.hidden_studios.end());
    std::sort(hidden_studios.begin(), hidden_studios.end());
    for (size_t i = 0; i < hidden_studios.size(); ++i) output << (i ? "," : "") << hidden_studios[i];
    for (const auto& [name, set] : {std::pair{"hidden_home_sections", &settings.hidden_home_sections}, std::pair{"hidden_library_tabs", &settings.hidden_library_tabs},
                                   std::pair{"hidden_sidebar", &settings.hidden_sidebar},
                                   std::pair{"hidden_band", &settings.hidden_band},
                                   std::pair{"tile_logos", &settings.tile_logos},
                                   std::pair{"tile_backgrounds", &settings.tile_backgrounds}}) {
        std::vector<std::string> ids(set->begin(), set->end());
        std::sort(ids.begin(), ids.end());
        output << '\n' << name << '=';
        for (size_t i = 0; i < ids.size(); ++i) output << (i ? "," : "") << ids[i];
    }
    output << "\nstudio_order=";
    for (size_t i = 0; i < settings.studio_order.size(); ++i) output << (i ? "," : "") << settings.studio_order[i];
    output << "\nsidebar_order=";
    for (size_t i = 0; i < settings.sidebar_order.size(); ++i) output << (i ? "," : "") << settings.sidebar_order[i];
    output << '\n';
    if (settings.desktop_window[2] > 0 && settings.desktop_window[3] > 0)
        output << "desktop_window=" << settings.desktop_window[0] << ',' << settings.desktop_window[1] << ','
               << settings.desktop_window[2] << ',' << settings.desktop_window[3] << '\n';
    output << "desktop_collapsed=";
    first = true;
    // Every group in both lists: which of them starts folded is desktop_ui::foldedByDefault's choice.
    for (const auto* group : {"library", "recent", "platforms", "emulation", "collections", "publishers", "developers"}) if (settings.desktop_collapsed.contains(group)) {
        if (!first) output << ',';
        output << group;
        first = false;
    }
    output << "\ndesktop_expanded=";
    first = true;
    for (const auto* group : {"library", "recent", "platforms", "emulation", "collections", "publishers", "developers"}) if (settings.desktop_expanded.contains(group)) {
        if (!first) output << ',';
        output << group;
        first = false;
    }
    output << '\n';
    output << "pc_platforms=";
    bool first_platform = true;
    for (const auto* source : {"drmfree", "gog", "battlenet", "ea", "ubisoft", "epic", "xbox", "multimc", "amazon", "itch", "gacha", "app"}) if (settings.enabled_pc_sources.contains(source)) {
        if (!first_platform) output << ',';
        output << source;
        first_platform = false;
    }
    output << '\n';
    output << "hud_pins=";
    for (size_t i = 0; i < settings.hud_pins.size(); ++i) output << (i ? "," : "") << settings.hud_pins[i];
    output << '\n';
    output << "fps_graph=" << settings.fps_graph << '\n'
           << "fps_frametime=" << settings.fps_frametime << '\n'
           << "fps_frametime_spike=" << settings.fps_frametime_spike << '\n'
           << "fps_limiter=" << settings.fps_limiter << '\n'
           << "fps_limit=" << settings.fps_limit << '\n'
           << "fps_limit_precise=" << settings.fps_limit_precise << '\n'
           << "fps_limit_mode=" << settings.fps_limit_mode << '\n'
           << "fps_badges=" << settings.fps_badges << '\n'
           << "hud_enabled=" << settings.hud_enabled << '\n'
           << "hud_layout=" << settings.hud_layout << '\n'
           << "hud_label_colors=" << settings.hud_label_colors << '\n'
           << "hud_cpu_load=" << settings.hud_cpu_load << '\n'
           << "hud_gpu_load=" << settings.hud_gpu_load << '\n'
           << "hud_font=" << hud_font_names[static_cast<size_t>(settings.hud_font)] << '\n'
           << "hud_size=" << settings.hud_size << '\n'
           << "hud_level=" << hud_level_names[static_cast<size_t>(settings.hud_level)] << '\n'
           << "hud_corner=" << hud_corner_names[static_cast<size_t>(settings.hud_corner)] << '\n'
           << "hud_background=" << settings.hud_background << '\n'
           << "cpu_temp_source=" << settings.cpu_temp_source << '\n'
           << "hud_text_color=";
    if (settings.hud_text_rgb) hex_color(settings.hud_text_rgb); else output << "accent\n";
    for (const auto& [pad, color] : settings.dualsense_colors)
        if (!pad.empty() && color != dualsense_effects::color_auto)
            output << "dualsense_color_" << pad << '=' << dualsense_effects::formatColorSetting(color) << '\n';
    for (const auto& [game, limit] : settings.fps_game_limits) output << "fps_game_limit=" << limit << ':' << game << '\n';
    for (const auto& game : settings.overlay_keeps_focus) output << "overlay_keeps_focus=" << game << '\n';
    for (const auto& game : settings.fullscreen_told) output << "fullscreen_told=" << game << '\n';
    for (const auto& [program, before] : settings.fullscreen_layers)
        if (before.find_first_of(L"\r\n") == std::wstring::npos) output << "fullscreen_layer=" << text_encoding::utf8(program) << '|' << text_encoding::utf8(before) << '\n';
    output << "widget_layout=";
    for (size_t i = 0; i < settings.widget_layout.size(); ++i) {
        if (i) output << ',';
        output << settings.widget_layout[i].id << ':' << widgets::name(settings.widget_layout[i].size) << (settings.widget_layout[i].hidden ? ":off" : "");
    }
    output << '\n';
    output << "reshade_key=" << settings.reshade_key << '\n';
    return output.str();
}

bool saveAppSettings(const AppSettings& settings, const std::filesystem::path& file) {
    if (settings.load_failed) {
        // The unreadable file stays for the user (or a later fix) before these settings replace it.
        std::error_code ec;
        if (std::filesystem::exists(file, ec) &&
            !std::filesystem::copy_file(file, file.parent_path() / L"settings.unreadable.ini", std::filesystem::copy_options::overwrite_existing, ec)) return false;
    }
    return atomic_file::writeDurable(file, settingsText(settings));
}
