// Settings added in 0.4.9, kept apart from settings.cpp's long chains (MSVC's nesting limit):
// the artwork sources of "Zmień grafikę", the wallpaper, the home's special tiles, PSfive's
// details, the large game menu and Metro's light theme.
#include "launcher.hpp"
#include "../ui/quick_menu.hpp"
#include "../artwork/artwork_sources.hpp"
#include "../artwork/image_compact.hpp"
#include "../library/emulation_intros.hpp"
#include "../platform/sound_packs.hpp"
#include "../platform/text_encoding.hpp"
#include "../store/game_music.hpp"

using namespace settings_ui;

#ifdef _WIN32
void Launcher::changeHibernation(const Row& row) {
    using H = windows_hibernation::State;
    using R = windows_hibernation::Result;
    if (row.locked || row.control != Control::action || hibernation_busy_) { navigationBoundary(); return; }
    const auto confirmed = row.checked ? H::on : row.key == "reduced" ? H::reduced : H::off;
    if (hibernation_read_() != confirmed) { buildSettingsRows(); return; }
    hibernation_busy_ = true;
    const auto finish = [](Launcher& app, R result) {
        app.hibernation_busy_ = false;
        if (app.settingsOpen()) app.buildSettingsRows();
        if (result == R::failed)
            app.showNotification(NotificationKind::error, tr(L"Hibernacja w Windows"),
                tr(L"Nie udało się zmienić ustawień hibernacji."), 0, {NoticeTarget::Action::temporary});
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    buildSettingsRows();
    if (!work_.start([hwnd = hwnd_, alive = alive_, change = hibernation_change_, confirmed, finish] {
        const auto result = change(confirmed);
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [finish, result](Launcher& app) { finish(app, result); };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    })) finish(*this, R::failed);
}
#endif

// A switch of these settings; false: not one of them.
bool Launcher::settingsExtraToggle(const Row& row) {
    if (gamingSettingActivate(row)) return true; // Tryb gry (suspended_games.cpp).
    if (gameModsSettingsToggle(row)) return true; // Uruchamianie → Mody gier (game_mods.cpp).
    if (studioSettingsToggle(row)) return true; // Wydawcy, Developerzy, the Steam rows, the tab icons (studio_libraries.cpp).
    if (row.id == Id::settings_icons_top) {
        settings_.settings_icons_top = !settings_.settings_icons_top;
        settingsChanged(false); buildSettingsRows(); ensureSettingVisible(); audio_.context();
        return true;
    }
    if (row.id == Id::box_scans) {
        settings_.box_scans = !settings_.box_scans;
        case_extras_key_.clear(); // The box looked at last asks again.
        settingsChanged(false); buildSettingsRows(); audio_.context();
        if (settings_.box_scans) fetchBoxList();
        return true;
    }
    if (row.id == Id::showcase_timeline) {
        settings_.showcase_timeline = !settings_.showcase_timeline;
        settingsChanged(false);
        return true;
    }
    if (row.id == Id::showcase_consoles) {
        settings_.showcase_consoles = !settings_.showcase_consoles;
        settingsChanged(false); audio_.context();
        return true;
    }
    if (row.id == Id::hints_clean) {
        settings_.hints_clean = !settings_.hints_clean;
        settingsChanged(false); buildSettingsRows(); audio_.context();
        return true;
    }
    if (row.id == Id::show_battery || row.id == Id::show_wifi || row.id == Id::home_inside) {
        auto& flag = row.id == Id::show_battery ? settings_.show_battery : row.id == Id::show_wifi ? settings_.show_wifi : settings_.home_inside;
        flag = !flag;
        device_status_at_ = 0;
        if (row.id == Id::home_inside && !flag && homeInsideOpen()) homeInsideRestore();
        settingsChanged(row.id == Id::home_inside); audio_.context();
        return true;
    }
    if (row.id == Id::artwork_source) {
        if (row.key.empty()) return true;
        if (!settings_.artwork_sources_off.erase(row.key)) settings_.artwork_sources_off.insert(row.key);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::hide_home_game_background || row.id == Id::hide_details_game_background) {
        auto& flag = row.id == Id::hide_home_game_background ? settings_.hide_home_game_background : settings_.hide_details_game_background;
        flag = !flag;
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::wallpaper_menus || row.id == Id::wallpaper_artwork || row.id == Id::wallpaper_tiles) {
        auto& flag = row.id == Id::wallpaper_menus ? settings_.wallpaper_menus :
                     row.id == Id::wallpaper_artwork ? settings_.wallpaper_artwork : settings_.wallpaper_tiles;
        flag = !flag;
        settingsChanged(); audio_.context(); // Visual only: the renderer reads the places.
        return true;
    }
    if (row.id == Id::hud_pin) { // Shown or hidden on the game's screen (src/app/game_overlay.cpp).
        toggleHudPin(row.key);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::hud_load) { // How busy the processor or the graphics card is.
        auto& flag = row.key == "cpu" ? settings_.hud_cpu_load : settings_.hud_gpu_load;
        flag = !flag;
#ifdef __linux__
        if (!flag) std::erase(settings_.hud_pins, row.key);
#endif
        next_hud_at_ = 0;
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::fps_graph || row.id == Id::fps_frametime || row.id == Id::fps_frametime_spike ||
        row.id == Id::fps_limiter || row.id == Id::fps_limit_precise || row.id == Id::fps_badges ||
        row.id == Id::hud_label_colors || row.id == Id::hud_enabled) {
        auto& flag = row.id == Id::fps_graph ? settings_.fps_graph :
                     row.id == Id::fps_frametime ? settings_.fps_frametime :
                     row.id == Id::fps_frametime_spike ? settings_.fps_frametime_spike :
                     row.id == Id::fps_limiter ? settings_.fps_limiter :
                     row.id == Id::fps_badges ? settings_.fps_badges : row.id == Id::hud_label_colors ? settings_.hud_label_colors :
                     row.id == Id::hud_enabled ? settings_.hud_enabled : settings_.fps_limit_precise;
        flag = !flag;
        next_hud_at_ = 0;
        settingsChanged(); audio_.context(); // The limiter's rows appear and go; the monitor follows the switch.
        return true;
    }
    if (row.id == Id::stores_tile) {
        settings_.stores_tile = !settings_.stores_tile;
        settingsChanged(true); audio_.context();
        return true;
    }
    if (row.id == Id::add_game_tile) {
        settings_.add_game_tile = !settings_.add_game_tile;
        settingsChanged(true); audio_.context(); // The first row changes.
        return true;
    }
    if (row.id == Id::screenshots_tile) {
        settings_.screenshots_tile = !settings_.screenshots_tile;
        settingsChanged(true); audio_.context();
        return true;
    }
    if (row.id == Id::glance_tile) {
        settings_.glance_tile = !settings_.glance_tile;
        settingsChanged(true); audio_.context();
        return true;
    }
    if (row.id == Id::screenshots_bar) {
        settings_.screenshots_bar = !settings_.screenshots_bar;
        if (settings_.screenshots_bar) settings_.quick_bar_mask |= quick_menu::bar_item::screenshots;
        else settings_.quick_bar_mask &= ~quick_menu::bar_item::screenshots;
        quick_selected_ = std::clamp(quick_selected_, 0, quick_menu::count(quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask()) - 1);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::music_tile) {
        settings_.music_tile = !settings_.music_tile;
        settingsChanged(true); audio_.context();
        return true;
    }
    if (row.id == Id::music_bar) {
        settings_.music_bar = !settings_.music_bar;
        if (settings_.music_bar) settings_.quick_bar_mask |= quick_menu::bar_item::music;
        else settings_.quick_bar_mask &= ~quick_menu::bar_item::music;
        quick_selected_ = std::clamp(quick_selected_, 0, quick_menu::count(quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask()) - 1);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::quick_bar_fold) {
        settings_.quick_bar_fold = !settings_.quick_bar_fold;
        quick_selected_ = std::clamp(quick_selected_, 0, quick_menu::count(quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask()) - 1);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::friends_bar) {
        settings_.friends_bar = !settings_.friends_bar;
        quick_selected_ = std::clamp(quick_selected_, 0, quick_menu::count(quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask()) - 1);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::music_mute_on_game || row.id == Id::music_resume_tv || row.id == Id::music_resume_desktop) {
        auto& flag = row.id == Id::music_mute_on_game ? settings_.music_mute_on_game :
                     row.id == Id::music_resume_tv ? settings_.music_resume_tv : settings_.music_resume_desktop;
        flag = !flag;
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::quick_bar_store || row.id == Id::quick_bar_downloads || row.id == Id::quick_bar_controllers ||
        row.id == Id::quick_bar_audio || row.id == Id::quick_bar_widgets) {
        const uint32_t bit = row.id == Id::quick_bar_store ? quick_menu::bar_item::store :
                             row.id == Id::quick_bar_downloads ? quick_menu::bar_item::downloads :
                             row.id == Id::quick_bar_controllers ? quick_menu::bar_item::controllers :
                             row.id == Id::quick_bar_audio ? quick_menu::bar_item::audio : quick_menu::bar_item::widgets;
        settings_.quick_bar_mask ^= bit;
        quick_selected_ = std::clamp(quick_selected_, 0, quick_menu::count(quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask()) - 1);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::screenshots_steam || row.id == Id::screenshots_outside_games) {
        auto& flag = row.id == Id::screenshots_steam ? settings_.screenshots_steam : settings_.screenshots_outside_games;
        flag = !flag;
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::clips) {
        if (row.locked) { navigationBoundary(); return true; }
        settings_.clips = !settings_.clips;
        clips_.next = 0;
        configureScreenshotHotkey(); // The game in play is looked for even without a shortcut.
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::trailer_sound) {
        settings_.trailer_sound = !settings_.trailer_sound;
        stopVideo();
        video_key_.clear();
        tickGameMusic();
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::identify_in_background) {
        settings_.identify_in_background = !settings_.identify_in_background;
        if (settings_.identify_in_background) identifyStoreGames(); // Now, not only at the next start.
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::translate_descriptions) {
        settings_.translate_descriptions = !settings_.translate_descriptions;
        descriptionTranslationReset();
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::game_music) {
        settings_.game_music = !settings_.game_music;
        if (settings_.game_music) {
            audio_.suppressMusic(true);
            audio_.setGameMusicLevel(settings_.game_music_volume);
            if (runtime_started_ && !game_music_resolve_ && gameMusicYtDlpProgram().empty() && !ytdlp_busy_)
                installGameMusicYtDlp(true);
            prefetchGameMusic(true);
        } else {
            cancelGameMusicPrefetch();
            stopGameMusic(false);
            game_music_key_.clear();
            audio_.suppressMusic(false);
        }
        tickGameMusic();
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::game_music_normalize) {
        settings_.game_music_normalize = !settings_.game_music_normalize;
        // The track playing now loads again, at its new level.
        if (game_music_key_.size() && !music_preview_) { stopGameMusic(false); tickGameMusic(); }
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::psfive_details) {
        settings_.psfive_details = !settings_.psfive_details;
        psfiveCloseDetails(false);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::metro_light || row.id == Id::snitch_colour_icons ||
        row.id == Id::glassy_large_tiles || row.id == Id::glassy_title || row.id == Id::glassy_list_meta ||
        row.id == Id::glassy_visualizer || row.id == Id::glassy_video || row.id == Id::glassy_clock ||
        row.id == Id::qe_categories) {
        auto& flag = row.id == Id::metro_light ? settings_.metro_light :
                     row.id == Id::snitch_colour_icons ? settings_.snitch_colour_icons :
                     row.id == Id::glassy_large_tiles ? settings_.glassy_large_tiles :
                     row.id == Id::glassy_title ? settings_.glassy_title :
                     row.id == Id::glassy_list_meta ? settings_.glassy_list_meta :
                     row.id == Id::glassy_visualizer ? settings_.glassy_visualizer :
                     row.id == Id::glassy_video ? settings_.glassy_video :
                     row.id == Id::glassy_clock ? settings_.glassy_clock : settings_.qe_categories;
        flag = !flag;
        if (row.id == Id::glassy_video && !settings_.glassy_video && glassyActive()) stopVideo();
        settingsChanged(); audio_.context(); // Visual only.
        return true;
    }
    if (row.id == Id::wallpaper_upscale) {
        settings_.wallpaper_upscale = !settings_.wallpaper_upscale;
        renderer_.setWallpaperUpscale(settings_.wallpaper_upscale);
        settingsChanged(); audio_.context();
        return true;
    }
    if (row.id == Id::boot_video_random || row.id == Id::emulation_launch_intro || row.id == Id::boot_logo || row.id == Id::launch_status) {
        auto& flag = row.id == Id::boot_video_random ? settings_.boot_video_random :
                     row.id == Id::emulation_launch_intro ? settings_.emulation_launch_intro :
                     row.id == Id::launch_status ? settings_.launch_status : settings_.boot_logo;
        flag = !flag;
        if (row.id == Id::boot_video_random && flag) settings_.boot_logo = false; // A video starts now.
        settingsChanged(); audio_.context();
        if (row.id == Id::boot_logo && flag) startBootLogo(true); // Seen and heard once switched on.
        return true;
    }
    if (row.id == Id::backgrounds_4k) {
        settings_.backgrounds_4k = !settings_.backgrounds_4k;
        setBackgrounds4k(settings_.backgrounds_4k);
        if (settings_.backgrounds_4k) {
            const auto alive = alive_;
            const auto hwnd = hwnd_;
            work_.start([alive, hwnd] {
                SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
                const auto removed = releaseSub4kBackgrounds(userConfigDirectory(), [&] { return alive->load(); });
                SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
                if (!alive->load() || !removed) return;
                auto message = std::make_unique<RemoteMessage>();
                message->run = [](Launcher& app) {
                    for (const auto& game : app.grouped_library_) app.invalidateArtwork(game, CoverMessage::Kind::hero);
                    app.requestVisibleArt();
                };
                if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
            });
        }
        settingsChanged(); audio_.context();
        return true;
    }
    return false;
}

// A choice picked from these rows' lists; false: not one of them.
bool Launcher::settingsExtraChoose(const Row& row) {
    if (gamingSettingActivate(row)) return true;
    if (emulationSettingsChoose(row)) return true; // Gry emulowane (emulation_library.cpp).
    if (gameModsSettingsChoose(row)) return true;  // Uruchamianie → Mody gier (game_mods.cpp).
    if (readyLookChoose(row)) return true;         // Interfejs → Gotowy wygląd (theme_looks.cpp).
    if (row.id == Id::blades_shape || row.id == Id::blades_art) {
        if (row.id == Id::blades_shape) settings_.blade_shape = static_cast<AppSettings::BladeShape>(std::clamp(settings_state_.choice, 0, 2));
        else settings_.blades_art = static_cast<AppSettings::BladeArt>(std::clamp(settings_state_.choice, 0, 2));
        settings_state_.editing = false;
        settingsChanged(row.id == Id::blades_art);
        return true;
    }
    if (row.id == Id::showcase_ground || row.id == Id::showcase_letters || row.id == Id::showcase_colour || row.id == Id::showcase_order || row.id == Id::showcase_across) {
        if (row.id == Id::showcase_ground) {
            settings_.showcase_ground = static_cast<AppSettings::ShowcaseGround>(std::clamp(settings_state_.choice, 0, 5));
            if (settings_.showcase_ground == AppSettings::ShowcaseGround::game) settings_.hide_home_game_background = false; // Asked for: shown again.
        }
        else if (row.id == Id::showcase_colour) settings_.showcase_colour = static_cast<AppSettings::ShowcaseColour>(std::clamp(settings_state_.choice, 0, 5));
        else if (row.id == Id::showcase_order) settings_.showcase_order = static_cast<AppSettings::ShowcaseOrder>(std::clamp(settings_state_.choice, 0, 2));
        else if (row.id == Id::showcase_across) settings_.showcase_across = settings_state_.choice == 1;
        else settings_.showcase_letters = static_cast<AppSettings::ShowcaseLetters>(std::clamp(settings_state_.choice, 0, 1));
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::glassy_tint) {
        settings_.glassy_tint = static_cast<AppSettings::GlassyTint>(std::clamp(settings_state_.choice, 0, 2));
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::boot_video_fill) {
        settings_.boot_video_fill = settings_state_.choice != 0;
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::two_pads_category || row.id == Id::two_pads_library) { // Kontrolery (devices.cpp).
        if (row.id == Id::two_pads_library) settings_.two_pads_library = settings_state_.choice == 1;
        else {
            // By name: the rows may have been built again under the open list.
            const auto choices = twoPadsChoices();
            const auto& label = row.choices[static_cast<size_t>(std::clamp(settings_state_.choice, 0, static_cast<int>(row.choices.size()) - 1))].label;
            const auto index = static_cast<size_t>(std::max(0, settings_state_.choice));
            const auto same = index < choices.size() && choices[index].second == label ? choices.begin() + static_cast<std::ptrdiff_t>(index) :
                std::find_if(choices.begin(), choices.end(), [&](const auto& item) { return item.second == label; });
            if (same != choices.end()) settings_.two_pads_category = same->first;
        }
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::studio_min_games) { // Najmniej gier of a studio (studio_libraries.cpp).
        settings_.studio_min_games = studio_min_counts[static_cast<size_t>(std::clamp(settings_state_.choice, 0, static_cast<int>(studio_min_counts.size()) - 1))];
        settings_state_.editing = false;
        settingsChanged(true); // The shelves again: their studios with it.
        return true;
    }
    if (row.id == Id::hud_level || row.id == Id::hud_corner || row.id == Id::hud_text_color || row.id == Id::hud_font || row.id == Id::hud_layout) { // Licznik wydajności (settings_rows_hud.cpp).
        const int choice = settings_state_.choice;
        settings_state_.editing = false;
        next_hud_at_ = 0;
        if (row.id == Id::hud_level) { setHudLevel(static_cast<AppSettings::HudLevel>(std::clamp(choice, 0, static_cast<int>(hud_levels.size()) - 1))); return true; }
        if (row.id == Id::hud_corner) settings_.hud_corner = static_cast<AppSettings::HudCorner>(std::clamp(choice, 0, static_cast<int>(hud_corners.size()) - 1));
        else if (row.id == Id::hud_font) settings_.hud_font = std::clamp(choice, 0, static_cast<int>(hud_fonts.size()) - 1);
        else if (row.id == Id::hud_layout) setHudLayout(choice);
        else settings_.hud_text_rgb = row.choices[static_cast<size_t>(std::clamp(choice, 0, static_cast<int>(row.choices.size()) - 1))].color;
        settingsChanged();
        return true;
    }
    if (row.id == Id::cpu_temp_source) {
        settings_.cpu_temp_source = std::clamp(settings_state_.choice, 0, 1);
        afterburner_cpu_->store(settings_.cpu_temp_source == 0);
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::web_search) return webSetting(row);
    if (row.id == Id::download_limit) {
        settings_.download_limit = download_limits[static_cast<size_t>(std::clamp(settings_state_.choice, 0, static_cast<int>(download_limits.size()) - 1))];
        applyDownloadLimit(); // Downloads already running, too.
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::update_channel) {
        setBetaChannel(settings_state_.choice == 1);
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::fps_limit_mode) {
        settings_.fps_limit_mode = std::clamp(settings_state_.choice, 0, 1);
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::fps_limit || row.id == Id::fps_game_limit) { // The limiter's limits (src/platform/frame_limiter.hpp).
        const int limit = _wtoi(row.choices[static_cast<size_t>(settings_state_.choice)].label.c_str()); // "60 FPS"; "Bez limitu" reads 0.
        if (row.id == Id::fps_limit) settings_.fps_limit = limit;
        else if (settings_state_.choice == 0) settings_.fps_game_limits.erase(row.key); // "Jak globalny".
        else settings_.fps_game_limits[row.key] = limit;
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::screenshots_jpeg) {
        settings_.screenshots_jpeg = settings_state_.choice != 0;
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id == Id::screenshot_key) {
        settings_.screenshot_key = static_cast<AppSettings::ScreenshotKey>(
            std::clamp(settings_state_.choice, 0, static_cast<int>(screenshot_keys.size()) - 1));
        settings_.screenshot_custom_vk = 0;
        settings_.screenshot_custom_mods = 0;
        settings_state_.editing = false;
        configureScreenshotHotkey();
        settingsChanged();
        return true;
    }
    if (row.id == Id::screenshot_pad) {
        settings_.screenshot_pad = static_cast<AppSettings::ScreenshotPad>(
            std::clamp(settings_state_.choice, 0, static_cast<int>(screenshot_pads.size()) - 1));
        settings_.screenshot_custom_pad = 0;
        settings_.screenshot_custom_pad_lt = false;
        settings_state_.editing = false;
        configureScreenshotHotkey();
        settingsChanged();
        return true;
    }
    if (row.id == Id::home_top) {
        settings_.home_top = static_cast<AppSettings::HomeTop>(std::clamp(settings_state_.choice, 0, static_cast<int>(home_tops.size()) - 1));
        settings_state_.editing = false;
        settingsChanged(true);
        return true;
    }
    if (row.id != Id::home_tiles) return false;
    settings_.home_tiles = static_cast<AppSettings::HomeTiles>(std::clamp(settings_state_.choice, 0, static_cast<int>(home_tile_places.size()) - 1));
    settings_state_.editing = false;
    settingsChanged(true); // Every layout's first row is built again.
    return true;
}

// The action rows: the wallpaper picker and "Bez tapety"; false: not one of them.
bool Launcher::settingsExtraActivate(const Row& row) {
    if ((row.id == Id::page_file || row.id == Id::game_bar_guide) && gamingSettingActivate(row)) return true;
    if (row.id == Id::showcase_pack) { consolePackDownload(); return true; }
    if (phoneSettingsActivate(row)) return true;     // System → Telefon (phone.cpp).
    if (emulationSettingsActivate(row)) return true; // Folder ROM-ów (emulation_library.cpp).
    if (gameModsSettingsActivate(row)) return true;  // Uruchamianie → Mody gier: Pobrane mody (game_mods.cpp).
    // Biblioteka → Co pokazywać → Wykluczone gry (collections.cpp): back to the library, one or all.
    if (row.id == Id::excluded_games) { openSettingsPage(Page::excluded_games); return true; }
    if (row.id == Id::excluded_game || row.id == Id::excluded_restore_all) {
        if (row.id == Id::excluded_game) restoreExcludedGame(row.key);
        else if (!library_state_.excluded_games.empty()) {
            library_state_.excluded_games.clear();
            library_state_dirty_ = true; saveLibraryPreferences();
            refreshRecentGames(); audio_.context();
        }
        if (library_state_.excluded_games.empty() && settings_state_.at(Page::excluded_games)) closeSettingsPage();
        else buildSettingsRows();
        return true;
    }
    if (row.id == Id::theme_studio) { // From the desktop window: Tryb TV with the studio open, and that window again after it.
        const int category = settings_state_.category;
        const bool desktop = desktop_mode_;
        if (desktop) setDesktopMode(false);
        themeStudio(true);
        if (desktop && themeStudioOpen()) { theme_.from_desktop = true; theme_.back_category = category; }
        return true;
    }
    if (row.id == Id::overlay_studio) { // Kontrolery → Wygląd nakładki: the studio on Paski, at the overlay; back here after.
        const int category = settings_state_.category;
        const bool desktop = desktop_mode_;
        if (desktop) setDesktopMode(false);
        themeStudio(true);
        if (themeStudioOpen()) {
            theme_.from_desktop = desktop;
            theme_.back_category = category; theme_.back_row = Id::overlay_studio;
            themeSetTab(static_cast<int>(theme_ui::Tab::bar));
            for (size_t i = 0; i < theme_.options.size(); ++i) if (theme_.options[i].id == Id::guide_overlay) theme_.row = static_cast<int>(i);
            themeEnsureVisible();
        }
        return true;
    }
    if (row.id == Id::wallpaper_pick) { openWallpaperBrowser(); return true; }
    if (row.id == Id::wallpaper_clear) {
        settings_.wallpaper = AppSettings::WallpaperKind::none;
        settings_.wallpaper_file.clear();
        settings_.wallpaper_id = 0;
        applyWallpaper();
        settingsChanged(); audio_.context();
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1); // Its row is gone.
        return true;
    }
    if (row.id == Id::boot_video_pick) { openBootVideoBrowser(); return true; }
    if (row.id == Id::boot_video_clear) {
        clearBootVideo();
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1);
        return true;
    }
    if (row.id == Id::boot_video_preview) { previewBootVideo(); return true; }
    if (row.id == Id::emulation_intros_folder) {
        const auto folder = emulation_intros::ensureUserDirectoryWithGuide(userConfigDirectory());
        if (execute_(hwnd_, GameAction{folder.wstring(), {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), folder.wstring(), 0, {NoticeTarget::Action::temporary});
        else
            audio_.context();
        return true;
    }
    if (soundThemeActivate(row)) return true;
    if (row.id == Id::ui_sound_packs) { // How a set's folder looks; its button opens <config>/sounds (made with a README).
        const auto sounds = sound_packs::root(userConfigDirectory());
        sound_packs::prepare(sounds);
        openInfoSheet(tr(L"Własne zestawy dźwięków"), tr(L"Jak przygotować folder z dźwiękami"), sound_packs::guide(sounds), tr(L"Otwórz folder"),
                      [this, sounds] {
                          if (execute_(hwnd_, GameAction{sounds.wstring(), {}, {}, ActionKind::open_client}) <= 32)
                              showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), sounds.wstring(), 0, {NoticeTarget::Action::temporary});
                      });
        return true;
    }
    if (row.id == Id::screenshots_open) { openScreenshots(); return true; }
    if (row.id == Id::game_music_ytdlp) {
        const bool current = !gameMusicYtDlpProgram().empty() && ytdlp_check_done_ && !game_music::ytDlpOutdated(ytdlp_version_, ytdlp_latest_);
        if (current) showNotification(NotificationKind::download, L"yt-dlp", tr(L"Masz najnowszą wersję: ") + text_encoding::wideLenient(ytdlp_version_));
        else if (!ytdlp_busy_) installGameMusicYtDlp(false);
        audio_.context();
        return true;
    }
    if (row.id == Id::screenshots_extra) { // Out of the gallery; its files stay.
        std::erase(settings_.screenshots_extra, std::filesystem::path(text_encoding::wideLenient(row.key)));
        settingsChanged(); audio_.context();
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1);
        buildSettingsRows();
        return true;
    }
    if (row.id == Id::screenshots_extra_minecraft) { addScreenshotFolder(screenshots_.minecraft_fn()); return true; }
    if (row.id == Id::screenshots_extra_add) {
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = tr(L"Dodaj folder ze zrzutami");
        request.initial = !settings_.screenshots_extra.empty() ? settings_.screenshots_extra.back() : screenshots::effectiveFolder(settings_.screenshots_folder);
        request.native = [this, initial = request.initial] { return pickPath(hwnd_, true, tr(L"Dodaj folder ze zrzutami"), {}, {}, false, initial); };
        openFileBrowser(std::move(request), [this](const std::filesystem::path& picked) { addScreenshotFolder(picked); });
        return true;
    }
    if (row.id == Id::screenshots_folder_reset) {
        settings_.screenshots_folder.clear();
        settingsChanged(); audio_.context();
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1);
        return true;
    }
    if (row.id == Id::screenshots_folder) {
        const auto apply = [this](const std::filesystem::path& picked) {
            if (!settingsOpen() || picked.empty()) return;
            settings_.screenshots_folder = picked;
            settingsChanged(); audio_.context();
        };
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = tr(L"Wybierz folder zrzutów ekranu");
        request.initial = screenshots::effectiveFolder(settings_.screenshots_folder);
        request.native = [this, initial = request.initial] {
            return pickPath(hwnd_, true, tr(L"Wybierz folder zrzutów ekranu"), {}, {}, false, initial);
        };
        openFileBrowser(std::move(request), apply);
        return true;
    }
    if (row.id == Id::screenshot_key_custom) {
        screenshots_.record_mode = screenshots_.record_mode == ScreenshotsState::RecordMode::keyboard
                                       ? ScreenshotsState::RecordMode::none
                                       : ScreenshotsState::RecordMode::keyboard;
        updateScreenshotHotkey();
        buildSettingsRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (row.id == Id::screenshot_pad_custom) {
        screenshots_.record_mode = screenshots_.record_mode == ScreenshotsState::RecordMode::pad
                                       ? ScreenshotsState::RecordMode::none
                                       : ScreenshotsState::RecordMode::pad;
        screenshots_.pad_record_ready = false;
        screenshots_.pad_record_started = 0;
        screenshots_.pad_record_buttons = 0;
        screenshots_.pad_record_lt = false;
        buildSettingsRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    return false;
}
