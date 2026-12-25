#pragma once
#include "settings_view.hpp"
#include <algorithm>
#include <array>
#include <utility>

// Settings' two modes (AppSettings::settings_basic). Basic leaves out what is set once, the technical and the fine
// tuning; a new row shows in both until it is listed here. "Ustawienia zaawansowane" at the end of a list brings the
// hidden ones back for this visit, and the search finds everything.
namespace settings_ui {
inline constexpr std::array advanced_ids{
    // Library and data.
    Id::merge_versions, Id::recent_uninstalled, Id::identify_in_background, Id::backgrounds_4k, Id::pcgw_enabled, Id::pcgw_badges, Id::protondb_enabled,
    Id::video_folder, Id::video_folder_reset, Id::game_music_normalize, Id::sound_folder,
    // Screenshots and music.
    Id::screenshots_tile, Id::screenshots_bar, Id::screenshots_folder, Id::screenshots_folder_reset, Id::screenshots_extra, Id::screenshots_extra_add,
    Id::screenshots_extra_minecraft, Id::screenshots_jpeg, Id::screenshots_outside_games,
    Id::screenshot_key_custom, Id::screenshot_pad_custom, Id::music_tile, Id::music_bar, Id::music_resume_tv, Id::music_resume_desktop,
    // Sounds, one by one.
    Id::ui_sound_packs, Id::ui_sound_moves, Id::ui_sound_menus, Id::ui_sound_launch, Id::ui_sound_jingles, Id::ui_sound_keys,
    // Measuring and the widget over a game.
    Id::fps_access, Id::fps_frametime, Id::fps_frametime_spike, Id::fps_graph, Id::hud_layout, Id::hud_label_colors, Id::hud_size, Id::hud_pin,
    Id::cpu_temp_source, Id::fps_limit_mode, Id::fps_badges, Id::fps_limit_precise, Id::fps_limiter_status,
    // Controllers and the overlay.
    Id::dualsense_bt_setup, Id::dualsense_dsx_udp, Id::two_pads_library, Id::pad_cursor, Id::overlay_key, Id::overlay_pad, Id::device_menu,
    Id::discord_program, Id::discord_program_reset, Id::steam_controller,
    // The computer.
    Id::low_memory, Id::texture_compression, Id::hq_effects, Id::background_yield, Id::sunshine_enabled, Id::sunshine_url, Id::sunshine_user,
    Id::sunshine_password, Id::close_to_tray, Id::hide_while_playing, Id::store_hub, Id::logs, Id::start_reset,
    Id::phone_live_port, Id::phone_remote, Id::phone_keyboard, Id::phone_games, Id::phone_friends, Id::phone_shots,
    // The look, beyond Dostosuj wygląd.
    Id::desktop_poster_glow, Id::sidebar_music, Id::sidebar_store, Id::sidebar_platforms, Id::sidebar_studios, Id::qe_categories, Id::launch_centre,
    Id::launch_status, Id::emulation_launch_intro, Id::emulation_intros_folder, Id::search_art, Id::search_look, Id::home_tiles, Id::add_game_tile, Id::friends_bar,
    Id::quick_bar_fold, Id::button_idle, Id::panel_borders, Id::console_colors, Id::screen_transitions, Id::tile_entrance, Id::hint_style,
    Id::boot_video_random, Id::boot_video_fill, Id::boot_video_preview, Id::desktop_platform_badges, Id::desktop_gray_uninstalled};
inline constexpr std::array advanced_pages{Page::service_keys, Page::appearance_all, Page::sound_themes, Page::artwork_sources, Page::prefixes, Page::compat_source,
                                           Page::default_grid, Page::tile_visibility, Page::cover_focus, Page::backdrop, Page::layout_options};

inline bool advanced(Id id) { return std::find(advanced_ids.begin(), advanced_ids.end(), id) != advanced_ids.end(); }
inline bool advanced(Page page) { return std::find(advanced_pages.begin(), advanced_pages.end(), page) != advanced_pages.end(); }
inline bool advanced(const Row& row) { return row.id == Id::page ? advanced(row.page) : advanced(row.id); }

// Takes the advanced rows out; a section keeps its heading on the first row left in it. How many went.
inline int keepBasic(std::vector<Row>& rows) {
    std::vector<Row> kept;
    kept.reserve(rows.size());
    std::wstring heading;
    for (auto& row : rows) {
        if (!row.section.empty()) heading = std::move(row.section);
        row.section.clear();
        if (advanced(row)) continue;
        row.section = std::exchange(heading, {});
        kept.push_back(std::move(row));
    }
    const int hidden = static_cast<int>(rows.size() - kept.size());
    rows = std::move(kept);
    return hidden;
}
}
