// Settings choice and toggle handlers (split from settings.cpp).
#include "launcher.hpp"
#include "layout_options.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/image_codec.hpp"
#include "../library/description_translation.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/flac.hpp"
#include "../platform/game_shortcuts.hpp"
#include "../platform/music_themes.hpp"
#include "../platform/sound_cues.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>

using namespace settings_ui;

void Launcher::settingsChoose(const Row& row) {
    if (storageChoose(row)) return;
    if (profileSettingsChoose(row)) return; // Profile (profiles.cpp).
    if (saveCenterChoose(row)) return; // Zapisy (save_center.cpp).
    if (moonlightSettingChoose(row)) return; // Moonlight streaming defaults (moonlight_stream.cpp).
    // Interfejs / Biblioteka → Widoki bibliotek, its choices in the view drawer's order.
    if (row.id == Id::default_grid_art || row.id == Id::default_grid_columns) {
        auto& grid = settings_.default_grids[row.key];
        library_view::Options options;
        if (row.id == Id::default_grid_art) grid.art = std::clamp(settings_state_.choice, 0, 2);
        library_view::setGridArt(options, grid.art);
        if (row.id == Id::default_grid_columns) {
            library_view::setGridColumnsChoice(options, std::clamp(settings_state_.choice, 0, library_view::gridColumnChoices(options) - 1));
            grid.columns = options.grid_columns;
        } else if (grid.columns)
            grid.columns = std::clamp(grid.columns, library_view::gridColumnsMin(options), library_view::gridColumnsMax(options));
        settings_state_.editing = false;
        settingsChanged();
        return;
    }
    if (row.id == Id::default_view_all || row.id == Id::default_view_console || row.id == Id::default_view_collection || row.id == Id::default_view_studio || row.id == Id::default_view_pc) {
        auto& view = row.id == Id::default_view_all ? settings_.default_view_all : row.id == Id::default_view_console ? settings_.default_view_console :
                     row.id == Id::default_view_collection ? settings_.default_view_collection :
                     row.id == Id::default_view_pc ? settings_.default_view_pc : settings_.default_view_studio;
        view = static_cast<int>(library_view::defaultView(settings_state_.choice));
        settings_state_.editing = false;
        settingsChanged();
        return;
    }
    if (settingsExtraChoose(row)) return; // 0.4.9's choices (settings_extras.cpp).
    const auto& choice = row.choices[settings_state_.choice];
    bool relabel = false;
    if (row.id == Id::font) settings_.font_family = choice.label;
    else if (row.id == Id::tile_shape)
        settings_.tile_shape = static_cast<AppSettings::TileShape>(std::clamp(settings_state_.choice, 0, 2));
    else if (row.id == Id::background_grid_style)
        settings_.background_grid_style = static_cast<AppSettings::GridStyle>(std::clamp(settings_state_.choice, 0, 2));
    else if (row.id == Id::accept_action)
        settings_.accept_action = static_cast<AppSettings::AcceptAction>(std::clamp(settings_state_.choice, 0, 1));
    else if (row.id == Id::input_hints) { // Off, or on with these symbols.
        settings_.input_hints = settings_state_.choice > 0;
        if (settings_state_.choice > 0)
            settings_.hint_glyphs = static_cast<AppSettings::HintGlyphs>(std::clamp(settings_state_.choice - 1, 0, static_cast<int>(hint_glyph_styles.size()) - 1));
    }
    else if (row.id == Id::glow_motion) { // Still, pulsing, or the travelling outline: never both.
        settings_.glow_pulse = settings_state_.choice == 1;
        settings_.glow_trace = settings_state_.choice == 2;
    }
    else if (row.id == Id::game_fps) { // Off, the average, or with the 1% low.
        settings_.game_fps = settings_state_.choice > 0;
        if (settings_state_.choice > 0) settings_.game_fps_low = settings_state_.choice == 2;
        auto& pins = settings_.hud_pins; // Turning the widget on shows it over the game at once.
        const auto found = std::find(pins.begin(), pins.end(), "fps");
        if (settings_state_.choice > 0 && found == pins.end()) pins.push_back("fps");
        else if (settings_state_.choice == 0 && found != pins.end()) pins.erase(found);
    }
    else if (row.id == Id::trailer_space)
        settings_.trailer_space_mb = trailer_spaces[std::clamp<size_t>(settings_state_.choice, 0, trailer_spaces.size() - 1)];
    else if (row.id == Id::translate_language) {
        const int pick = std::clamp(settings_state_.choice, 0, static_cast<int>(description_translation::all.size()));
        settings_.translate_language = pick == 0 ? std::string{} : std::string(description_translation::code(description_translation::all[static_cast<size_t>(pick - 1)]));
        descriptionTranslationReset();
    }
    else if (row.id == Id::game_music_space) {
        settings_.game_music_space_mb = game_music_spaces[std::clamp<size_t>(settings_state_.choice, 0, game_music_spaces.size() - 1)];
        const auto folder = game_music::musicFolder(userConfigDirectory());
        const uint64_t limit = uint64_t(std::max(100, settings_.game_music_space_mb)) * 1024 * 1024;
        work_.start([folder, limit] { game_music::trimCache(folder, limit); });
    }
    else if (row.id == Id::dualsense_bt_haptics) {
        settings_.dualsense_bt_haptics =
            dualsense_haptics_gains[std::clamp<size_t>(settings_state_.choice, 0, dualsense_haptics_gains.size() - 1)];
        sendDualSenseConfigure(); // Live, like the speaker.
    }
    else if (row.id == Id::shortcuts_direct) {
        const bool direct = settings_state_.choice == 1;
        if (direct != settings_.shortcuts_direct) { settings_.shortcuts_direct = direct; refreshShortcuts(); }
    }
    else if (row.id == Id::video_delay)
        settings_.video_delay = video_delays[std::clamp<size_t>(settings_state_.choice, 0, video_delays.size() - 1)];
    else if (row.id == Id::video_volume) {
        settings_.video_volume = std::clamp(settings_state_.choice, 0, static_cast<int>(video_volumes.size()) - 1);
        if (!video_silent_) {
            const double level = video_volume_levels[settings_.video_volume];
            video_player_.setVolume(level);
            if (video_player_.active()) audio_.duckMusic(level > 0); // Muted: the menu music comes back.
        tickGameMusic();
        }
    }
    else if (row.id == Id::language) {
        settings_.language = static_cast<AppSettings::LanguageChoice>(std::clamp(settings_state_.choice, 0, 6));
        relabel = applyLanguage();
    }
    else if (row.id == Id::startup_monitor) {
        const auto choices = startupMonitorChoices();
        if (settings_state_.choice >= 0 && static_cast<size_t>(settings_state_.choice) < choices.size()) {
            settings_.startup_monitor = choices[static_cast<size_t>(settings_state_.choice)].first;
            applyStartupMonitor();
        }
    }
    else if (row.id == Id::music_theme) {
        // Built-in themes first, then the sound folder's files, then Własny plik… (a file picked anywhere).
        const int builtin = static_cast<int>(music_themes.size());
        if (static_cast<size_t>(settings_state_.choice - builtin) == sound_files_.size()) { pickMusicFile(); return; }
        if (settings_state_.choice < builtin) { settings_.music_theme = settings_state_.choice; settings_.music_file.clear(); }
        else if (static_cast<size_t>(settings_state_.choice - builtin) < sound_files_.size())
            settings_.music_file = sound_files_[static_cast<size_t>(settings_state_.choice - builtin)];
        settings_.music_path.clear();
        requestMusic();
    }
    else if (row.id == Id::ui_sound) { // Zestaw dźwięków: heard once it is read (Brak: silence).
        const int builtin = static_cast<int>(ui_sound_choices.size());
        if (settings_state_.choice < builtin) { settings_.ui_sound = ui_sound_choices[std::max(0, settings_state_.choice)]; settings_.ui_sound_pack.clear(); }
        else if (static_cast<size_t>(settings_state_.choice - builtin) < ui_sound_packs_.size()) {
            settings_.ui_sound_pack = ui_sound_packs_[static_cast<size_t>(settings_state_.choice - builtin)];
            settings_.ui_sound = 0; // Under it: the built-in set, if its folder goes away.
        }
        applyUiSounds();
        requestSound(SoundCue::navigation, settings_.ui_sound, true);
        requestSound(SoundCue::toast, settings_.toast_sound, false);
    }
    else if (row.id == Id::boot_sound) {
        const int builtin = static_cast<int>(boot_sounds.size());
        if (settings_state_.choice < builtin) { settings_.boot_sound = settings_state_.choice; settings_.boot_file.clear(); }
        else if (static_cast<size_t>(settings_state_.choice - builtin) < sound_files_.size())
            settings_.boot_file = sound_files_[static_cast<size_t>(settings_state_.choice - builtin)];
        requestSound(SoundCue::boot, settings_.boot_sound, true);
    }
    else if (row.id == Id::screensaver_style) {
        settings_.screensaver_style = static_cast<AppSettings::ScreensaverStyle>(std::clamp(settings_state_.choice, 0, 1));
    }
    else if (row.id == Id::screensaver_minutes)
        settings_.screensaver_minutes = screensaver::minute_choices[std::clamp<size_t>(settings_state_.choice, 0, screensaver::minute_choices.size() - 1)];
    else if (row.id == Id::ui_accent) settings_.ui_accent_rgb = choice.color;
    else if (row.id == Id::button_color) settings_.button_rgb = choice.color;
    else if (row.id == Id::exit_color) settings_.exit_color_rgb = choice.color;
    else if (row.id == Id::desktop_accent) settings_.desktop_accent_rgb = choice.color ? choice.color : AppSettings{}.desktop_accent_rgb;
    else if (row.id == Id::desktop_button) settings_.desktop_button_rgb = choice.color;
    else if (row.id == Id::desktop_theme) settings_.desktop_theme = std::clamp(settings_state_.choice, 0, static_cast<int>(desktop_themes.size()) - 1);
    else if (row.id == Id::button_idle)
        settings_.button_idle = static_cast<AppSettings::ButtonIdle>(std::clamp(settings_state_.choice, 0, static_cast<int>(button_idles.size()) - 1));
    else if (row.id == Id::tv_scheme || row.id == Id::desktop_scheme)
        (row.id == Id::tv_scheme ? settings_.tv_scheme : settings_.desktop_scheme) =
            static_cast<AppSettings::Scheme>(std::clamp(settings_state_.choice, 0, static_cast<int>(schemes.size()) - 1));
    else if (row.id == Id::tv_corners) settings_.tv_square = settings_state_.choice == 1;
    else if (row.id == Id::menu_dialog) setMenuLook(settings_state_.choice);
    else if (row.id == Id::glass_colour) settings_.glass_rgb = choice.color;
    else if (row.id == Id::desktop_corners) settings_.desktop_square = settings_state_.choice == 1;
    else if (row.id == Id::exit_animation) {
        const int picked = std::clamp(settings_state_.choice, 0, static_cast<int>(exit_styles.size()) - 1);
        settings_.exit_animation = picked > 0;
        if (picked > 0) settings_.exit_style = static_cast<AppSettings::ExitStyle>(picked - 1);
    }
    else if (row.id == Id::tv_text) {
        settings_.tv_text = std::clamp(settings_state_.choice, 0, 2);
        renderer_.setTextSize(settings_.tv_text);
    }
    else if (row.id == Id::launch_centre)
        settings_.launch_centre = static_cast<AppSettings::LaunchCentre>(std::clamp(settings_state_.choice, 0, static_cast<int>(launch_centres.size()) - 1));
    else if (row.id == Id::hint_style)
        settings_.hint_style = static_cast<AppSettings::HintStyle>(std::clamp(settings_state_.choice, 0, static_cast<int>(hint_styles.size()) - 1));
    else if (row.id == Id::hint_size)
        settings_.hint_size = std::clamp(settings_state_.choice, 0, static_cast<int>(hint_sizes.size()) - 1);
    else if (row.id == Id::tile_entrance)
        settings_.tile_entrance = static_cast<AppSettings::TileEntrance>(std::clamp(settings_state_.choice, 0, static_cast<int>(tile_entrances.size()) - 1));
    else if (row.id == Id::focus_gap)
        settings_.focus_gap = static_cast<AppSettings::FocusGap>(std::clamp(settings_state_.choice, 0, static_cast<int>(focus_gaps.size()) - 1));
    else if (row.id == Id::achievement_place)
        settings_.achievement_place = static_cast<AppSettings::AchievementPlace>(std::clamp(settings_state_.choice, 0, static_cast<int>(achievement_place_names.size()) - 1));
    else if (row.id == Id::achievement_sound) {
        settings_.achievement_sound = static_cast<AppSettings::AchievementSound>(std::clamp(settings_state_.choice, 0, static_cast<int>(achievement_sound_names.size()) - 1));
        achievementSound(false); // Heard at once.
    }
    else if (row.id == Id::artwork_fit)
        settings_.artwork_fit = static_cast<AppSettings::ArtworkFit>(std::clamp(settings_state_.choice, 0, static_cast<int>(artwork_fits.size()) - 1));
    else if (row.id == Id::backdrop_fade)
        settings_.backdrop_fade = static_cast<AppSettings::BackdropFade>(std::clamp(settings_state_.choice, 0, static_cast<int>(backdrop_fades.size()) - 1));
    else if (row.id == Id::search_look)
        settings_.search_look = settings_state_.choice > 0 ? AppSettings::SearchLook::covers : AppSettings::SearchLook::list;
    else if (row.id == Id::search_art)
        settings_.search_art = static_cast<AppSettings::SearchArt>(std::clamp(settings_state_.choice, 0, static_cast<int>(search_arts.size()) - 1));
    else if (row.id == Id::overlay_key)
        settings_.overlay_key = static_cast<AppSettings::OverlayKey>(std::clamp(settings_state_.choice, 0, static_cast<int>(overlay_keys.size()) - 1));
    else if (row.id == Id::overlay_pad)
        settings_.overlay_pad = static_cast<AppSettings::OverlayPad>(std::clamp(settings_state_.choice, 0, static_cast<int>(overlay_pads.size()) - 1));
    else if (row.id == Id::overlay_style)
        settings_.overlay_style = static_cast<AppSettings::OverlayStyle>(std::clamp(settings_state_.choice, 0, static_cast<int>(overlay_styles.size()) - 1));
    else if (row.id == Id::device_menu)
        settings_.device_menu = static_cast<AppSettings::DeviceMenu>(std::clamp(settings_state_.choice, 0, static_cast<int>(device_menus.size()) - 1));
    else settings_.cover_accent_rgb = choice.color;
    settings_state_.editing = false;
    // A new language rebuilds shelves (titles, tiles) and with them these rows.
    settingsChanged(relabel);
}


// A switch (or a collection's visibility). Most rebuild the shelves; visual-only switches and
// those read later just save and repaint. Unknown rows do nothing.
void Launcher::settingsToggle(const Row& row) {
    for (const auto& opt : layout_options::switches) if (row.id == opt.id) {
        settings_.*opt.field = !(settings_.*opt.field);
        if (row.id == Id::mist_top && settings_.mist_top) settings_.shelves_hero_facts = true;
        if (row.id == Id::mist_top || row.id == Id::mist_expand) prefetchPosters();
        settingsChanged();
        audio_.context();
        return;
    }
    // Outside the else-if chain below (MSVC's nesting limit): read after the next game.
    if (row.id == Id::protondb_enabled) {
        settings_.protondb = !settings_.protondb;
        settingsChanged(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.id == Id::save_backups) { settings_.save_backup_after_game = !settings_.save_backup_after_game; settingsChanged(); audio_.context(); return; }
    if (achievementSettingsToggle(row)) return;
    if (row.id == Id::keep_achievements) { showKeptAchievements(!settings_.keep_achievements); settingsChanged(); audio_.context(); return; }
    if (row.id == Id::notifications_dnd) { settings_.notifications_dnd = !settings_.notifications_dnd; notification_center_.dnd = settings_.notifications_dnd; settingsChanged(); audio_.context(); return; }
    if (tileSettingsActivate(row)) return;
    if (webSetting(row)) return; // Discord and the browser (web_panel.cpp).
    if (settingsExtraToggle(row)) return; // 0.4.9's switches (settings_extras.cpp).
    if (moonlightSettingToggle(row)) return; // Moonlight client/host settings (moonlight_stream.cpp).
    if ((row.id == Id::home_section || row.id == Id::library_tab) && !row.key.empty()) {
        // A row's page (Ekran główny i kolekcje): on the home screen, a tab of Wszystkie gry (home_rows.cpp).
        if (row.locked) navigationBoundary(); else toggleHomeRow(row.key, row.id == Id::library_tab);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.id == Id::uninstalled || row.id == Id::installed_only) {
        // At once on the screen that is open (the home, a library, search, the desktop window), as Pokaż ukryte.
        if (desktop_mode_) {
            toggleDesktopInstalled();
            if (settingsOpen()) buildSettingsRows();
        } else {
            const bool next_show = !settings_.show_uninstalled;
            settings_.show_uninstalled = next_show;
            settings_.desktop_installed = !next_show;
            if (next_show) library_controls_.options.installed_only = false;
            settingsChanged();
            refreshRecentGames();
        }
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    else if (row.id == Id::recent_uninstalled) settings_.recent_uninstalled = !settings_.recent_uninstalled;
    else if (row.id == Id::merge_versions) settings_.merge_versions = !settings_.merge_versions; // buildShelves regroups.
    else if (row.id == Id::emulation) settings_.show_emulation = !settings_.show_emulation;
    else if (row.id == Id::show_private) {
        // The split into public and private games comes from the scan: onLibrary applies the setting
        // to the fresh snapshot of the same account and keeps this screen.
        settings_.show_private = !settings_.show_private;
        steam_rescan_->request();
    }
    else if (row.id == Id::show_categories) {
        settings_.show_categories = !settings_.show_categories;
        category_rail_focus_ = false;
        closeCategoryMenu(); category_menu_progress_ = 0;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::shelves_posters) {
        settings_.shelves_posters = !settings_.shelves_posters;
        if (!settings_.shelves_posters) settings_.shelves_steam = false; // Wygląd Steam is a poster look.
        prefetchPosters();
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::shelves_steam) {
        settings_.shelves_steam = !settings_.shelves_steam;
        if (settings_.shelves_steam) settings_.shelves_posters = true;
        rebuildCards(); // The first tile swaps its poster for the wide capsule (and back).
        prefetchPosters();
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::xmb_icons_only) {
        settings_.xmb_icons_only = !settings_.xmb_icons_only;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::xmb_platform_badge || row.id == Id::xmb_title_glow || row.id == Id::metro_title_corner) {
        auto& value = row.id == Id::xmb_platform_badge ? settings_.xmb_platform_badge :
                      row.id == Id::xmb_title_glow ? settings_.xmb_title_glow : settings_.metro_title_corner;
        value = !value;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::xmb_posters || row.id == Id::xmb_landscape) {
        if (row.id == Id::xmb_posters) {
            settings_.xmb_posters = !settings_.xmb_posters;
            if (settings_.xmb_posters) settings_.xmb_landscape = false;
        } else {
            settings_.xmb_landscape = !settings_.xmb_landscape;
            if (settings_.xmb_landscape) settings_.xmb_posters = false;
        }
        xmb_slots_ = ~uint64_t{0};
        if (xmbActive()) rebuildXmb(false, true);
        prefetchPosters();
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::xmb_recent_icon || row.id == Id::xmb_favorites_icon) {
        auto& value = row.id == Id::xmb_recent_icon ? settings_.xmb_recent_icon : settings_.xmb_favorites_icon;
        value = !value;
        xmb_slots_ = ~uint64_t{0};
        settingsChanged(true);
        if (xmbActive()) rebuildXmb(false, true);
        audio_.context(); return;
    }
    else if (row.id == Id::quick_resume) {
        settings_.quick_resume = !settings_.quick_resume;
        // Without the feature there is no menu to resume from: never leave a game suspended.
        if (!settings_.quick_resume) resumeFrozenGames();
    }
    else if (row.id == Id::guide_overlay) {
        settings_.guide_overlay = !settings_.guide_overlay;
        if (settings_.guide_overlay) settings_.guide_menu = true;
    }
    else if (row.id == Id::game_fps) settings_.game_fps = !settings_.game_fps;
    else if (row.id == Id::steam_controller) {
        settings_.steam_controller = !settings_.steam_controller;
        controller_input_.steamController(settings_.steam_controller);
    }
    else if (row.id == Id::dualsense_bt) { toggleDualSenseBridge(); audio_.context(); return; }
    else if (row.id == Id::dualsense_bt_mic) {
        settings_.dualsense_bt_mic = !settings_.dualsense_bt_mic;
        settingsChanged();
        sendDualSenseConfigure();
        audio_.context();
        return;
    }
    else if (row.id == Id::dualsense_bt_speaker) { toggleDualSenseSpeaker(); audio_.context(); return; }
    else if (row.id == Id::dualsense_game_light) {
        settings_.dualsense_game_light = !settings_.dualsense_game_light;
        dualsense_.game_light.reset();
        settingsChanged();
        syncDualSenseColors();
        buildSettingsRows();
        audio_.context();
        return;
    }
    else if (row.id == Id::dualsense_dsx_udp) {
        settings_.dualsense_dsx_udp = !settings_.dualsense_dsx_udp;
        settingsChanged();
        syncDualSenseDsxServer();
        buildSettingsRows();
        audio_.context();
        return;
    }
    else if (row.id == Id::glass_sweep) {
        settings_.glass_sweep = !settings_.glass_sweep;
        settingsChanged(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::focus_spring) {
        settings_.focus_spring = !settings_.focus_spring;
        settingsChanged(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::shelves_achievements) {
        settings_.shelves_achievements = !settings_.shelves_achievements;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::shelves_hero_facts) {
        settings_.shelves_hero_facts = !settings_.shelves_hero_facts;
        settingsChanged(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::steam_silent_launch || row.id == Id::steam_account_switch || row.id == Id::steam_install_dialog ||
             row.id == Id::hide_while_playing || row.id == Id::close_to_tray || row.id == Id::steam_hide_launch_window || row.id == Id::gog_comet) {
        auto& flag = row.id == Id::steam_silent_launch ? settings_.steam_silent_launch :
                     row.id == Id::close_to_tray ? settings_.close_to_tray : // The icon comes or goes at the next tick (tray.cpp).
                     row.id == Id::gog_comet ? settings_.gog_comet :
                     row.id == Id::steam_hide_launch_window ? settings_.steam_hide_launch_window :
                     row.id == Id::steam_account_switch ? settings_.steam_account_switch :
                     row.id == Id::hide_while_playing ? settings_.hide_while_playing : settings_.steam_install_dialog;
        flag = !flag;
        settingsChanged(); audio_.context(); return; // Read at the next launch or install: no shelf rebuild.
    }
    else if (row.id == Id::steam_collection_fallback) {
        settings_.steam_collection_fallback = !settings_.steam_collection_fallback;
        rebuildUninstalledSteamGames();
    }
    else if (row.id == Id::flix_category_all) settings_.flix_category_all = !settings_.flix_category_all; // Rebuild: the rows change.
    else if (row.id == Id::shelves_category_all) settings_.shelves_category_all = !settings_.shelves_category_all; // Rebuild: the shelves change.
    else if (row.id == Id::toast_sound) { // Powiadomienia: heard once switched on.
        settings_.toast_sound = settings_.toast_sound ? 0 : 1;
        requestSound(SoundCue::toast, settings_.toast_sound, true);
        settingsChanged(); return;
    }
    else if (row.id == Id::ui_muted || row.id == Id::ui_sound_moves || row.id == Id::ui_sound_menus || row.id == Id::ui_sound_launch || row.id == Id::ui_sound_keys || row.id == Id::ui_sound_jingles) {
        auto& flag = row.id == Id::ui_muted ? settings_.ui_muted : row.id == Id::ui_sound_moves ? settings_.ui_sound_moves :
                     row.id == Id::ui_sound_menus ? settings_.ui_sound_menus : row.id == Id::ui_sound_keys ? settings_.ui_sound_keys :
                     row.id == Id::ui_sound_jingles ? settings_.ui_sound_jingles : settings_.ui_sound_launch;
        flag = !flag;
        settingsChanged(); // applyUiSounds: switched on, its sound is heard at once.
        if (row.id == Id::ui_sound_moves) audio_.navigate();
        else if (row.id == Id::ui_sound_launch) audio_.launch();
        else if (row.id == Id::ui_sound_keys) audio_.key(key_sound::Key::done);
        else if (row.id == Id::ui_sound_jingles) audio_.jingle(jingles::Tune::start);
        else audio_.context();
        return;
    }
    else if (row.id == Id::panel_borders) {
        settings_.panel_borders = !settings_.panel_borders;
        settingsChanged(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::sidebar_music || row.id == Id::sidebar_store || row.id == Id::sidebar_platforms || row.id == Id::sidebar_studios) {
        auto& value = row.id == Id::sidebar_music ? settings_.desktop_sidebar_music :
                      row.id == Id::sidebar_store ? settings_.desktop_sidebar_store :
                      row.id == Id::sidebar_platforms ? settings_.desktop_sidebar_platforms : settings_.desktop_sidebar_studios;
        value = !value;
        buildDesktopSidebar();
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::desktop_platform_badges || row.id == Id::desktop_gray_uninstalled || row.id == Id::desktop_poster_glow) {
        auto& value = row.id == Id::desktop_platform_badges ? settings_.desktop_platform_badges :
                      row.id == Id::desktop_poster_glow ? settings_.desktop_poster_glow : settings_.desktop_gray_uninstalled;
        value = !value;
        settingsChanged(); audio_.context(); return; // Visual only: the posters redraw.
    }
    else if (row.id == Id::crt) { // Dostosuj wygląd → Inne: Tryb TV's CRT filter.
        settings_.crt = !settings_.crt;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::pad_cursor) {
        settings_.pad_cursor = !settings_.pad_cursor;
        if (!settings_.pad_cursor) padCursorOff();
    }
    else if (row.id == Id::details_media) {
        settings_.details_media = !settings_.details_media;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::handheld_mode) {
        settings_.handheld_mode = !settings_.handheld_mode;
        // One panel on a small screen; the bar the player had apart comes back with the mode off.
        if (settings_.handheld_mode && !settings_.panel_combined) settings_.panel_combined = settings_.handheld_panel = true;
        else if (!settings_.handheld_mode && std::exchange(settings_.handheld_panel, false)) settings_.panel_combined = false;
        settingsChanged(true); audio_.context(); // Home rebuilt: Metro's start page has its own shape there.
        buildSettingsRows(); InvalidateRect(hwnd_, nullptr, FALSE); // The whole of Tryb TV redraws at the new size.
        return;
    }
    else if (row.id == Id::hint_colors) { settings_.hint_colors = !settings_.hint_colors; settingsChanged(); audio_.context(); return; }
    else if (row.id == Id::less_motion) { setLessMotion(!settings_.less_motion); settingsChanged(); audio_.context(); return; }
    else if (row.id == Id::screen_transitions) {
        settings_.screen_transitions = !settings_.screen_transitions;
        if (!settings_.screen_transitions) screen_transition_ = 1.0f;
        settingsChanged(); buildSettingsRows(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::screen_bend) {
        settings_.screen_bend = !settings_.screen_bend;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::cover_art_glow) {
        settings_.cover_art_glow = !settings_.cover_art_glow;
        settingsChanged(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::metro_3d) {
        settings_.metro_3d = !settings_.metro_3d;
        settingsChanged(); audio_.context(); return; // Visual only: the tiles ease to their new targets.
    }
    else if (row.id == Id::metro_category_tabs || row.id == Id::flix_category_tabs || row.id == Id::psfive_category_tabs) {
        auto& value = row.id == Id::metro_category_tabs ? settings_.metro_category_tabs :
                      row.id == Id::flix_category_tabs ? settings_.flix_category_tabs : settings_.psfive_category_tabs;
        value = !value;
        settingsChanged(); audio_.context(); return; // Visual only: the strip or Metro's tabs at the top.
    }
    else if (row.id == Id::psfive_clock) {
        settings_.psfive_clock = !settings_.psfive_clock;
        settingsChanged(); audio_.context(); return; // Visual only: the icons take the clock's place.
    }
    else if (row.id == Id::psfive_summary) {
        settings_.psfive_summary = !settings_.psfive_summary;
        settingsChanged(); audio_.context(); return; // Visual only: the logo makes room for it or comes back down.
    }
    else if (row.id == Id::steam_trailers || row.id == Id::emulation_rom_art) {
        auto& flag = row.id == Id::steam_trailers ? settings_.steam_trailers : settings_.emulation_rom_art;
        flag = !flag;
        jobs_->rom_art = settings_.emulation_rom_art; // Artwork loaded from now on; F5 reloads a game.
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::emulation_names) {
        settings_.emulation_names = !settings_.emulation_names;
        applyEmulationNames(); // Shelves rebuilt with the chosen names.
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::game_videos) {
        settings_.game_videos = !settings_.game_videos;
        settingsChanged(); audio_.context(); return; // tickVideo stops or starts on its next frame.
    }
    else if (row.id == Id::console_colors) {
        settings_.console_colors = !settings_.console_colors;
        settingsChanged(); audio_.context(); return; // Visual only: no shelf rebuild.
    }
    else if (row.id == Id::screensaver) settings_.screensaver = !settings_.screensaver; // Shelves rebuild: poster prefetch.
    else if (row.id == Id::input_hints) {
        settings_.input_hints = !settings_.input_hints;
        settingsChanged(); audio_.context(); return; // Visual only.
    }
    else if (row.id == Id::glance) {
        settings_.glance = !settings_.glance;
        if (!settings_.glance) { glance_cancel_->store(true); glance_pending_ = false; }
        settingsChanged(homeWidgets() == home_widgets::Placement::tiles); audio_.context(); return;
    }
    else if (row.id == Id::epic_free_games) {
        settings_.epic_free_games = !settings_.epic_free_games;
        if (settings_.epic_free_games) settings_.enabled_pc_sources.insert("epic"); // They are Epic's games of the library.
        giveaways_.next = 0;
        settingsChanged(true); audio_.context(); return;
    }
    else if (row.id == Id::store_hub) {
        settings_.store_hub = !settings_.store_hub;
        store_tab_ = 0;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::save_resume) {
        settings_.save_resume = !settings_.save_resume;
        if (settings_.save_resume) saveResumeScanCatalog(false);
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::save_resume_ai) {
        settings_.save_resume_ai = !settings_.save_resume_ai;
        if (settings_.save_resume_ai && settings_.save_resume) {
            for (const auto& [id, entry] : save_resume_.entries) {
                if (entry && !entry->empty() && entry->synopsis.empty()) saveResumeRequestSynopsis(id, *entry);
            }
        }
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::save_resume_refresh) {
        saveResumeRefreshAll();
        audio_.context(); return;
    }
    else if (row.id == Id::save_resume_game) {
        return;
    }
    else if (row.id == Id::update_check) {
        settings_.update_check = !settings_.update_check;
        if (settings_.update_check) checkForUpdate(true);
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::low_memory) {
        settings_.low_memory = !settings_.low_memory;
        applyLowMemory(); // Takes effect for artwork decoded from now on (src/app/memory.cpp).
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::background_yield) {
        settings_.background_yield = !settings_.background_yield;
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::hq_effects) {
        settings_.hq_effects = !settings_.hq_effects;
        settingsChanged(); audio_.context(); return; // settingsChanged hands it to the renderer.
    }
    else if (row.id == Id::texture_compression) {
        settings_.texture_compression = !settings_.texture_compression;
        applyLowMemory();
        settingsChanged(); audio_.context(); return;
    }
    else if (row.id == Id::pcgw_enabled) {
        settings_.pcgw_enabled = !settings_.pcgw_enabled;
        settingsChanged(); audio_.context();
        if (settingsOpen()) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    else if (row.id == Id::pcgw_badges) {
        settings_.pcgw_badges = !settings_.pcgw_badges;
        settingsChanged(); audio_.context();
        if (settingsOpen()) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    else if (row.id == Id::sunshine_enabled) {
        settings_.sunshine_enabled = !settings_.sunshine_enabled;
        settingsChanged(); audio_.context();
        sunshineSyncLauncherShortcut(settings_.sunshine_enabled);
        if (settingsOpen()) buildSettingsRows();
        return;
    }
    else if (row.id == Id::sunshine_url) {
        settingsTextRow(settings_.sunshine_url.empty() ? L"https://127.0.0.1:47990" : settings_.sunshine_url, [this](const std::wstring& value) {
            if (value.size() > 256) return false;
            settings_.sunshine_url = value;
            return true;
        }, false);
        return;
    }
    else if (row.id == Id::sunshine_user) {
        settingsTextRow(settings_.sunshine_user, [this](const std::wstring& value) {
            if (value.size() > 128) return false;
            settings_.sunshine_user = value;
            return true;
        }, false);
        return;
    }
    else return;
    settingsChanged(true);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

namespace {
std::filesystem::path currentLauncherExe() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return len ? std::filesystem::path(buf, buf + len) : std::filesystem::path{};
#else
    std::error_code ec;
    const auto p = system_info::executablePath();
    return ec ? std::filesystem::path{} : p;
#endif
}

std::vector<uint8_t> sunshinePosterPng(const std::filesystem::path& source) {
    static constexpr uint32_t max_w = 600, max_h = 900;
    const auto image = image_codec::decodeFile(source, [](const image_codec::Info& info) -> std::optional<image_codec::Size> {
        if (!info.width || !info.height || info.width > 16384 || info.height > 16384) return std::nullopt;
        const double scale = std::min({1.0, static_cast<double>(max_w) / info.width, static_cast<double>(max_h) / info.height});
        return image_codec::Size{
            std::max<uint32_t>(1, static_cast<uint32_t>(info.width * scale)),
            std::max<uint32_t>(1, static_cast<uint32_t>(info.height * scale))
        };
    }, image_codec::Filter::cubic);
    return image ? image_codec::encodePng(*image) : std::vector<uint8_t>{};
}

std::wstring resolveSunshineCover(const sunshine::Session& session, const std::wstring& url, const std::string& slug,
                                  const std::filesystem::path& source_image, const std::filesystem::path& fallback_dir) {
    if (source_image.empty() || slug.empty()) return {};
    const auto png = sunshinePosterPng(source_image);
    if (png.empty()) return {};
    const std::string cover_key = "launchme_" + slug;
    // Prefer a local binary PNG on localhost: Apollo/Sunshine on Windows opens /api/covers/upload
    // output in text mode, turning 0x0A bytes into 0x0D 0x0A and corrupting PNGs.
    if (sunshine::isLocalHostUrl(url) && !fallback_dir.empty()) {
        const auto file = fallback_dir / text_encoding::wideLenient(cover_key + ".png");
        if (atomic_file::write(file, std::span<const uint8_t>(png.data(), png.size()))) return file.wstring();
    }
    if (const auto remote_path = sunshine::uploadCover(session, cover_key, png); remote_path && !remote_path->empty()) {
        return *remote_path;
    }
    return {};
}
} // namespace

void Launcher::sunshineSyncLauncherShortcut(bool add) {
    const std::wstring url = settings_.sunshine_url.empty() ? L"https://127.0.0.1:47990" : settings_.sunshine_url;
    const std::string user = text_encoding::utf8Lenient(settings_.sunshine_user);
    const std::string pass = text_encoding::utf8Lenient(userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt"));
    if (user.empty() || pass.empty()) {
        if (add) {
            sunshine_status_ = tr(L"Uzupełnij użytkownika i hasło Sunshine / Apollo, aby dodać skrót Launchme.");
            showNotification(NotificationKind::error, L"Sunshine / Apollo", sunshine_status_);
        }
        return;
    }
    const auto exe = currentLauncherExe();
    std::vector<sunshine::AppEntry> desired;
    std::set<std::wstring> managed{L"Launchme"};
    if (add && !exe.empty()) {
        sunshine::AppEntry entry;
        entry.id = "launchme:tv";
        entry.name = L"Launchme";
        entry.cmd = L"\"" + exe.wstring() + L"\"";
        entry.working_dir = exe.parent_path().wstring();
        desired.push_back(std::move(entry));
    }
    sunshine_syncing_ = true;
    sunshine_status_ = tr(L"Łączenie z hostem…");
    if (settingsOpen()) buildSettingsRows();
    auto post = uiPost();
    work_.start([post, alive = alive_, url, user, pass, desired = std::move(desired), managed = std::move(managed), add] {
        if (!alive->load()) return;
        const auto session = sunshine::connect(url, {user, pass});
        if (!session.ok()) {
            const std::wstring msg = text_encoding::wideLenient(session.error.empty() ? "Connection failed" : session.error);
            post([msg](Launcher& self) {
                self.sunshine_syncing_ = false;
                self.sunshine_status_ = msg;
                self.showNotification(NotificationKind::error, L"Sunshine / Apollo", msg);
                if (self.settingsOpen()) self.buildSettingsRows();
            });
            return;
        }
        const auto existing = sunshine::listApps(session);
        if (!existing) {
            post([](Launcher& self) {
                self.sunshine_syncing_ = false;
                self.sunshine_status_ = tr(L"Nie udało się odczytać listy aplikacji z hosta.");
                self.showNotification(NotificationKind::error, L"Sunshine / Apollo", self.sunshine_status_);
                if (self.settingsOpen()) self.buildSettingsRows();
            });
            return;
        }
        const auto plan = sunshine::buildSyncPlan(*existing, desired, managed);
        std::string err;
        sunshine::applySyncPlan(session, plan, nullptr, &err);
        const std::wstring kind = session.kind == sunshine::HostKind::apollo ? L"Apollo" : L"Sunshine";
        post([kind, err, add](Launcher& self) {
            self.sunshine_syncing_ = false;
            if (!err.empty()) {
                self.sunshine_status_ = text_encoding::wideLenient(err);
                self.showNotification(NotificationKind::error, kind, self.sunshine_status_);
            } else {
                self.sunshine_status_ = kind + L": " + std::wstring(add ? tr(L"dodano skrót Launchme.") : tr(L"usunięto skrót Launchme."));
                self.showNotification(NotificationKind::download, kind, self.sunshine_status_);
            }
            if (self.settingsOpen()) self.buildSettingsRows();
        });
    });
}

void Launcher::toggleSunshineShortcut(const Game& game) {
    const auto key = gameKey(game);
    if (key.empty() || !game.installed) return;
    const bool add = !settings_.sunshine_games.contains(key);
    if (add) settings_.sunshine_games.insert(key);
    else settings_.sunshine_games.erase(key);
    settingsChanged();
    showNotification(NotificationKind::download, L"Sunshine / Apollo",
                     game.name + L" · " + std::wstring(add ? tr(L"Dodawanie do Sunshine / Apollo…") : tr(L"Usuwanie z Sunshine / Apollo…")));
    audio_.context();
    sunshineSyncGameShortcut(game, add);
}

void Launcher::sunshineSyncGameShortcut(const Game& game, bool add) {
    const auto key = gameKey(game);
    const auto finishEditor = [this, key](const std::wstring& msg, bool failed, std::optional<bool> revert_to = std::nullopt) {
        if (revert_to) {
            if (*revert_to) settings_.sunshine_games.insert(key);
            else settings_.sunshine_games.erase(key);
            settingsChanged();
        }
        if (custom_editor_.open && gameKey(launch_choices_.game) == key) {
            if (revert_to) propsRefreshExtras();
            custom_editor_.note = msg;
            custom_editor_.note_failed = failed;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    };
    const std::wstring url = settings_.sunshine_url.empty() ? L"https://127.0.0.1:47990" : settings_.sunshine_url;
    const std::string user = text_encoding::utf8Lenient(settings_.sunshine_user);
    const std::string pass = text_encoding::utf8Lenient(userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt"));
    if (user.empty() || pass.empty()) {
        const std::wstring msg = tr(L"Podaj użytkownika i hasło Sunshine / Apollo przed synchronizacją.");
        showNotification(NotificationKind::error, L"Sunshine / Apollo", msg);
        finishEditor(msg, true, !add);
        return;
    }
    std::vector<sunshine::AppEntry> desired;
    std::set<std::wstring> managed{game.name};
    if (add) {
        sunshine::AppEntry entry;
        entry.id = key;
        entry.name = game.name;
        entry.working_dir = !game.install_directory.empty() ? game.install_directory.wstring()
                          : !game.executable.empty() ? game.executable.parent_path().wstring() : std::wstring{};
        entry.virtual_display = settings_.moonlight_virtual_display;
        if (!game.executable.empty()) {
            entry.cmd = L"\"" + game.executable.wstring() + L"\"";
            if (!game.play_action->arguments.empty()) entry.cmd += L" " + game.play_action->arguments;
        } else if (!game.play_action->target.empty()) {
            const auto& target = game.play_action->target;
            if (target.find(L"://") != std::wstring::npos) {
                entry.detached.push_back(target);
            } else {
                entry.cmd = L"\"" + target + L"\"";
                if (!game.play_action->arguments.empty()) entry.cmd += L" " + game.play_action->arguments;
            }
        } else if (game.source == GameSource::steam && game.kind == GameKind::steam && game.app_id) {
            entry.detached.push_back(L"steam://rungameid/" + std::to_wstring(game.app_id));
        } else if (const auto program = shortcutProgram(true); !program.empty() && !key.empty()) {
            static constexpr wchar_t hex_digits[] = L"0123456789abcdef";
            std::wstring hex;
            hex.reserve(key.size() * 2);
            for (const unsigned char c : key) { hex += hex_digits[c >> 4]; hex += hex_digits[c & 15]; }
            entry.cmd = L"\"" + program.wstring() + L"\" --jump=play:" + hex;
            if (entry.working_dir.empty()) entry.working_dir = program.parent_path().wstring();
        }
        if (entry.cmd.empty() && entry.detached.empty()) {
            const std::wstring msg = tr(L"Nie udało się zbudować polecenia uruchamiania tej gry.");
            showNotification(NotificationKind::error, L"Sunshine / Apollo", msg);
            finishEditor(msg, true, false);
            return;
        }
        desired.push_back(std::move(entry));
    }
    const auto cache = coverCacheDirectory();
    const bool rom_first = settings_.emulation_rom_art;
    std::filesystem::path poster_source;
    if (add) {
        poster_source = cachedArtworkFile(game, ArtworkKind::poster, cache, rom_first);
        if (poster_source.empty()) poster_source = cachedArtworkFile(game, ArtworkKind::cover, cache, rom_first);
    }
    const std::string cover_slug = game_shortcuts::slug(key.empty() ? text_encoding::utf8Lenient(game.name) : key);
    const auto fallback_dir = userConfigDirectory() / L"sunshine-covers";
    const std::wstring title = game.name;
    auto post = uiPost();
    work_.start([post, alive = alive_, url, user, pass, desired = std::move(desired), managed = std::move(managed),
                 key, title, add, poster_source = std::move(poster_source), cover_slug, fallback_dir]() mutable {
        if (!alive->load()) return;
        const auto session = sunshine::connect(url, {user, pass});
        if (!session.ok()) {
            const std::wstring msg = text_encoding::wideLenient(session.error.empty() ? "Connection failed" : session.error);
            post([msg, key, add](Launcher& self) {
                if (add) self.settings_.sunshine_games.erase(key);
                else self.settings_.sunshine_games.insert(key);
                self.settingsChanged();
                self.showNotification(NotificationKind::error, L"Sunshine / Apollo", msg);
                if (self.custom_editor_.open && gameKey(self.launch_choices_.game) == key) {
                    self.propsRefreshExtras();
                    self.custom_editor_.note = msg;
                    self.custom_editor_.note_failed = true;
                    InvalidateRect(self.hwnd_, nullptr, FALSE);
                }
            });
            return;
        }
        if (add && !desired.empty() && !poster_source.empty()) {
            desired[0].image_path = resolveSunshineCover(session, url, cover_slug, poster_source, fallback_dir);
        } else if (!add && !cover_slug.empty()) {
            std::error_code ec;
            std::filesystem::remove(fallback_dir / text_encoding::wideLenient("launchme_" + cover_slug + ".png"), ec);
        }
        const auto existing = sunshine::listApps(session);
        if (!existing) {
            post([key, add](Launcher& self) {
                if (add) self.settings_.sunshine_games.erase(key);
                else self.settings_.sunshine_games.insert(key);
                self.settingsChanged();
                const std::wstring msg = tr(L"Nie udało się odczytać listy aplikacji z hosta.");
                self.showNotification(NotificationKind::error, L"Sunshine / Apollo", msg);
                if (self.custom_editor_.open && gameKey(self.launch_choices_.game) == key) {
                    self.propsRefreshExtras();
                    self.custom_editor_.note = msg;
                    self.custom_editor_.note_failed = true;
                    InvalidateRect(self.hwnd_, nullptr, FALSE);
                }
            });
            return;
        }
        const auto plan = sunshine::buildSyncPlan(*existing, desired, managed);
        std::string err;
        sunshine::applySyncPlan(session, plan, nullptr, &err);
        const std::wstring kind = session.kind == sunshine::HostKind::apollo ? L"Apollo" : L"Sunshine";
        post([kind, err, key, title, add](Launcher& self) {
            if (!err.empty()) {
                if (add) self.settings_.sunshine_games.erase(key);
                else self.settings_.sunshine_games.insert(key);
                self.settingsChanged();
                const std::wstring msg = text_encoding::wideLenient(err);
                self.showNotification(NotificationKind::error, kind, msg);
                if (self.custom_editor_.open && gameKey(self.launch_choices_.game) == key) {
                    self.propsRefreshExtras();
                    self.custom_editor_.note = msg;
                    self.custom_editor_.note_failed = true;
                    InvalidateRect(self.hwnd_, nullptr, FALSE);
                }
            } else {
                const std::wstring msg = kind + L": " + std::wstring(add ? tr(L"dodano skrót") : tr(L"usunięto skrót"));
                self.showNotification(NotificationKind::download, kind, title + L" · " + std::wstring(add ? tr(L"dodano skrót") : tr(L"usunięto skrót")));
                if (self.custom_editor_.open && gameKey(self.launch_choices_.game) == key) {
                    self.propsRefreshExtras();
                    self.custom_editor_.note = msg;
                    self.custom_editor_.note_failed = false;
                    InvalidateRect(self.hwnd_, nullptr, FALSE);
                }
            }
        });
    });
}

// Mniej ruchu: one switch over everything that only moves for its looks. What it turned off is kept in the setting itself
// (bit 0: on), so turning it off brings the player's own choice back.
void Launcher::setLessMotion(bool on) {
    using Entrance = AppSettings::TileEntrance;
    auto& s = settings_;
    if (on) {
        s.less_motion = 1 | (s.screen_transitions ? 2 : 0) | (s.glow_pulse ? 4 : 0) | (s.glow_trace ? 8 : 0) | (s.glass_sweep ? 16 : 0) |
            (s.tile_entrance == Entrance::grow ? 32 : 0) | (s.tile_entrance == Entrance::rise ? 64 : 0) | (s.focus_spring ? 128 : 0) |
            (s.boot_logo ? 256 : 0);
        s.screen_transitions = s.glow_pulse = s.glow_trace = s.glass_sweep = s.focus_spring = s.boot_logo = false;
        s.tile_entrance = Entrance::none;
        screen_transition_ = 1.0f;
        return;
    }
    const int kept = std::exchange(s.less_motion, 0);
    if (kept & 2) s.screen_transitions = true;
    if (kept & 4) s.glow_pulse = !s.glow_trace;
    if (kept & 8) s.glow_trace = !s.glow_pulse;
    if (kept & 16) s.glass_sweep = true;
    if (kept & 128) s.focus_spring = true;
    if ((kept & 256) && s.boot_video_file.empty() && !s.boot_video_random) s.boot_logo = true;
    if (s.tile_entrance == Entrance::none && (kept & 96)) s.tile_entrance = kept & 32 ? Entrance::grow : Entrance::rise;
}
