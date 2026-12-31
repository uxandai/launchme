// Frame output and window state: ViewContext assembly for the renderer, notifications,
// system volume polling, resize/fullscreen/focus handling and the performance overlay.
#include "launcher.hpp"
#include "handheld_pad.hpp"
#include "../platform/unicode_text.hpp"
#include "../ui/carousel.hpp"
#include "../ui/category_rail.hpp"
#include "../ui/mist_layout.hpp"
#include "launcher_internal.hpp"
#include "../ui/drawer_clock.hpp"
#include "../ui/flix_layout.hpp"
#include "../ui/xmb_layout.hpp"
#include "../ui/grid_layout.hpp"
#include "../ui/psfive_layout.hpp"
#include "../friends/friend_networks.hpp"
#include "../library/steam_stats.hpp"

#include <algorithm>
#include <cmath>

std::wstring desktopPlayedWhen(uint64_t seconds); // desktop.cpp: "Dzisiaj", "3 dni temu", a date; 0: "Nigdy".

namespace {
// Metro tabs are lower case, like the dashboard they follow.
std::wstring lowered(std::wstring text) {
    if (!text.empty())
        LCMapStringEx(LOCALE_NAME_USER_DEFAULT, LCMAP_LOWERCASE, text.c_str(), static_cast<int>(text.size()),
                      text.data(), static_cast<int>(text.size()), nullptr, nullptr, 0);
    return text;
}
}

std::wstring desktopPlayedWhen(uint64_t seconds); // desktop.cpp

void Launcher::paint(bool overlay) {
    // Behind a game with its graphics given back (src/app/memory.cpp): nothing is drawn until the
    // launcher is in front again, or a paint would build the whole device back.
    if (memory_released_ && !overlay) {
        if (settings_.low_memory && launcherHidden()) { ValidateRect(hwnd_, nullptr); return; }
        restoreMemory();
    }
    // Yielding to a game (pollBackgroundMode): no GPU work for a window nobody sees.
    if (background_mode_ && !overlay && launcherHidden()) { ValidateRect(hwnd_, nullptr); return; }
    // Desktop mode's library is laid out in DIPs at the window's DPI; every other screen (and Tryb
    // TV) on the TV canvas. Switched first: the context below reads the viewport.
    const bool desktop = !overlay && desktopActive() && !launchAnimationActive() && !emulation_intro_expanded_;
    const bool sheet = !overlay && desktopSheet() && !launchAnimationActive() && !emulation_intro_expanded_; // Ustawienia as a desktop dialog.
    const bool embed = !overlay && desktopEmbedded() && !launchAnimationActive() && !emulation_intro_expanded_; // Urządzenia, kadrowanie, plugin pages in a sheet.
    const auto previous_view = renderer_.viewport();
    renderer_.setDesktopViewport(desktop || sheet || embed);
    // The animation may have ticked on desktop's shorter canvas before the first TV frame.
    if (previous_view.height != renderer_.viewport().height || previous_view.width != renderer_.viewport().width)
        details_glide_.valid = false;
    ViewContext context;
    desktopText(); // Pairs the selection with the field that has the focus now.
    std::tie(context.desktop_text_begin, context.desktop_text_end) = desktopTextSelection();
    GameDetails local_details;
    if (closing_) context.exit_progress = exit_progress_;
    context.exit_style = settings_.exit_style;
    context.boot_logo_seconds = boot_logo_seconds_;
    if (emulationIntroVisible()) {
        context.boot_video_alpha = emulation_intro_alpha_;
        context.boot_video_fill = false;
        context.boot_video_color = emulation_intro_color_;
    } else {
        context.boot_video_alpha = boot_video_alpha_;
        context.boot_video_fill = settings_.boot_video_fill;
    }
    hudContext(context);
    context.game_fps = overlayFps();
    if (profiler_.overlay()) {
        context.performance = profiler_.label(refresh_hz_, target_hz_);
        std::lock_guard lock(jobs_->mutex);
        context.performance += tr(L"\nGrafiki: ") + std::to_wstring(jobs_->jobs.size() + jobs_->secondary.size()) +
            tr(L" priorytet / ") + std::to_wstring(jobs_->prefetch.size()) + tr(L" tło / ") + std::to_wstring(jobs_->disk_cached.size()) + tr(L" gotowe");
    }
    if (profiler_.fpsOverlay()) context.launcher_fps = profiler_.fpsLabel(context.launcher_fps_value);
    syncScreenTransition();
    context.screen = screen_;
    const auto widget_spots = homeWidgetSpots();
    context.home_widgets = widget_spots.placement;
    context.glance_shortcut = glanceAvailable(true) && widget_spots.glance;
    if (!glanceAvailable(true)) glance_shortcut_progress_ = 0;
    context.glance_alpha = settings_.screen_transitions ? glance_ui::ease(glance_shortcut_progress_) : 1;
    context.glance_hover = glance_hover_motion_.value;
    if (widget_spots.glance) context.glance_spot = *widget_spots.glance;
    context.glance = glanceOpen() ? &glance_ : nullptr;
    context.screenshots = screenshotsOpen() ? &screenshots_.ui : nullptr;
    music_ui::View music_view;
    music_ui::PopupView music_popup_view;
    if (music_.active) {
        const auto& album = music_.playing_album;
        musicCoverSlotFor(album.id, album.cover_file, album.game_key);
    }
    if (musicPlayerOpen()) { musicFillView(music_view, desktop_mode_); context.music = &music_view; }
    if (music_.popup_open) { musicFillPopup(music_popup_view); context.music_popup = &music_popup_view; }
    musicFillDesktopBar(context.music_bar);
    const bool theme_panel_preview = theme_.open && !desktop_mode_ && theme_.panel_shown > 0.003f;
    if (friends_open_ || friends_progress_ > 0.003f || theme_panel_preview) {
        musicFillNow(context.panel_music);
        const auto& last = music_.session.current_album;
        if (!music_.active && !media_.active && !last.tracks.empty()) {
            context.panel_music_resume = last.title;
            if (drawer_page_.page == drawer_page::Page::music) musicCoverSlotFor(last.id, last.cover_file, last.game_key);
        }
        if (!music_.active && media_.active) context.panel_cover = media_.cover;
        else if (music_.active || !last.tracks.empty()) {
            auto [cover, focus] = renderer_.musicCover(musicAlbumSlot(music_.active ? music_.playing_album : last));
            context.panel_cover = std::move(cover); context.panel_cover_focus = focus;
        }
    }
    context.music_playing = music_.active && soundtrack_playing_();
    if (music_.active) {
        if (const auto it = music_.cover_slots.find(music_.playing_album.id); it != music_.cover_slots.end())
            context.media_cover_slot = it->second;
    }
    context.screenshots_bar = settings_.screenshots_bar;
    context.quick_bar_mask = quickBarMask();
    context.theme_studio = theme_.open ? &theme_ : nullptr; if (theme_.open) context.hint_device = hintDevice();
    CompanionView companion_view; // Borrowed by the context until the frame is painted.
    if (settings_.companion) { companionView(companion_view); context.companion = &companion_view; }
    const auto glance_device = hintDevice();
    context.glance_note = giveawayNote();
    context.glance_key = glance_device == HintDevice::keyboard ? L"G" : glance_device == HintDevice::playstation ? L"R2" :
                        glance_device == HintDevice::nintendo ? L"ZR" : L"RT";
    context.screen_transition = screen_transition_;
    context.screen_bend = settings_.screen_bend;
    context.screen_slide_dir = screen_transition_ < 0.999f ? screen_slide_dir_ : 0;
    if (screen_transition_ >= 0.999f) screen_slide_dir_ = 0;
    context.screen_rise = screen_ == ScreenMode::details && !settings_.less_motion;
    if (!overlay) fadeWindows();
    context.fade_serial = fade_serial_;
    context.motion_enabled = !overlay && fadesWanted();
    // Properties animate their own exit. Only a window above them needs the last frame for a fade.
    context.keep_frame = context.motion_enabled && (!custom_editor_.open || fade_windows_ != 0);
    if (!settings_.less_motion && pressed_at_ != std::chrono::steady_clock::time_point{})
        context.press_seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - pressed_at_).count();
    if (theme_.open && !desktop_mode_) { context.theme_scene = theme_.current() != theme_ui::Tab::audio; context.screen_transition = 1; } // The home behind the studio is drawn into its preview.
    context.wallpaper_zoom = wallpaper_zoom_;
    context.library_manager = libraryDialogOpen() ? &library_dialog_ : nullptr;
    context.detail_favorite_action = favoriteDetailAction();
    context.detail_collections_action = collectionsDetailAction();
    context.detail_versions_action = versionsDetailAction();
    context.detail_stream_action = streamDetailAction();
    if (moonlight_.dialog.open) {
        context.stream_dialog = &moonlight_.dialog;
        context.stream_dialog_rows = moonlight_.rows;
    }
    if (screen_ == ScreenMode::details && !cards_.empty()) {
        context.detail_favorite = isFavorite(cards_[0].game);
        int collections = 0;
        for (const auto& c : settings_collections_) {
            if (favoriteCollection(c) || pluginCollection(c) || (srmCollectionsHidden() && srmCollection(c))) continue;
            if (desktopMember(cards_[0].game, c)) ++collections;
        }
        context.detail_collection_count = collections;
        if (const auto* copies = versions_.find(cards_[0].game)) context.detail_versions_count = static_cast<int>(copies->size());
        if (favorite_pulse_ > 0.0f && library_view::selectionKey(cards_[0].game) == favorite_pulse_key_)
            context.detail_favorite_pulse = favorite_pulse_;
        context.menu_hidden = hiddenInLauncher(cards_[0].game);
        context.menu_private = privateInSteam(cards_[0].game);
    } else if (menu_open_ && selected_ < cards_.size()) {
        context.menu_hidden = hiddenInLauncher(cards_[selected_].game); // The full game menu's Ukryj / Pokaż.
        context.menu_private = privateInSteam(cards_[selected_].game);
    }
    context.identify = identifyOpen() ? &identify_state_ : nullptr;
    context.bulk_covers = bulkCoversOpen() ? &bulk_ui_ : nullptr;
    context.dualsense_setup = dualSenseSetupOpen() ? &dualsense_.setup : nullptr;
    context.rating_label = ratingLabel();
    context.detail_rating = ratingDetailAction();
    context.detail_identify = identifyDetailAction();
    context.detail_close_action = closeDetailAction();
    context.detail_cloud_action = cloudDetailAction();
    if (context.detail_cloud_action >= 0 && !cards_.empty()) {
        const auto found = aurelia_cloud_.find(cards_[0].game.app_id);
        context.detail_cloud = found == aurelia_cloud_.end() ? aurelia::CloudState::unknown : found->second.state;
    }
    // The board of logos has no order, filter or view of its own: what it is says a line under its tabs.
    library_controls_.installed_only = libraryInstalledOnly();
    context.library_controls = libraryControls() && !studioBoard() ? &library_controls_ : nullptr;
    if (studioBoard()) context.library_note = settings_.show_companies ?
        tr(L"Wybierz logo, aby zobaczyć gry tej firmy.") :
        library_category_ == "publishers" ?
        tr(L"Wydawcy gier z Twojej biblioteki, którzy mają logo. Wybierz logo, aby zobaczyć ich gry.") :
        tr(L"Twórcy gier z Twojej biblioteki, którzy mają logo. Wybierz logo, aby zobaczyć ich gry.");
    context.library_menu_progress = library_menu_progress_;
    context.library_views_progress = library_views_progress_;
    context.library_dropdown_progress = library_dropdown_progress_;
    context.library_panel = library_controls_.open() ? library_controls_.panel : library_panel_shown_;
    context.library_list = libraryList();
    context.library_mode = catalogShown() ? library_view::View::grid : libraryView(); // Katalog's games are Siatka.
    context.hide_game_background = hideGameBackground();
    context.home_background_pending = !context.hide_game_background && (screen_ == ScreenMode::shelves || screen_ == ScreenMode::platform_games) && selectedHeroPending();
    context.library_options = libraryPresentation();
    context.library_search_progress = library_search_progress_;
    libraryBandContext(context); // Siatka's collection tiles.
    catalogContext(context); // Katalog's list.
    if ((library_view::metadata(context.library_options) || finderShown() || showcaseActive()) && !cards_.empty()) {
        const auto& game = cards_[selected_].game;
        context.preview = preview_.find(game);
        if (!context.preview) context.preview = localDetails(game);
        const auto* own = metadataOverride(game);
        // Scena shows playtime and achievements side by side: every source of both, a Steam game's too
        // (Steam's own file, Aurelia's or the store's count; the game index's achievements).
        const bool stage = libraryView() == library_view::View::stage || libraryWall() || libraryAlbum() || libraryBigBox() || showcaseActive();
        if (!steamArtwork(game) || (own && own->playtime) || stage) {
            // What Szczegóły shows: the game index fills the gaps (store descriptions, RAWG, Edytuj metadane).
            // Drawn every frame: made again only when something it is made from changes.
            const bool complete = !steamArtwork(game) || stage;
            const auto playtime = gamePlaytime(game, context.preview ? context.preview->playtime_minutes : std::nullopt);
            const auto key = gameKey(game);
            auto& shown = shown_details_;
            const bool same_source = context.preview ? shown.source == *context.preview : shown.source == GameDetails{};
            if (!shown.valid || shown.key != key || shown.complete != complete || shown.playtime != playtime ||
                shown.revision != game_index_revision_ || shown.english != i18n::english() || !same_source) {
                shown.valid = true;
                shown.key = key;
                shown.complete = complete;
                shown.playtime = playtime;
                shown.revision = game_index_revision_;
                shown.english = i18n::english();
                shown.source = context.preview ? *context.preview : GameDetails{};
                shown.details = shown.source;
                shown.details.playtime_minutes = playtime;
                if (complete) completeDetails(shown.details, game);
            }
            context.preview = &shown.details;
        }
        if (stage && library_controls_.options.stage_summary) context.library_summary = gameSummary(game); // Krótki opis.
        // A Steam game's store details are on their way (the worker always answers, empty on failure).
        context.preview_waiting = steamArtwork(game) && game.app_id && !preview_.find(game);
    }
    context.hint_colors = settings_.hint_colors;
    context.hint_style = settings_.hint_style;
    context.hint_scale = settings_.hint_size == 2 ? 1.5f : settings_.hint_size == 1 ? 1.25f : 1.0f;
    context.hints_clean = settings_.hints_clean;
    context.qe_categories = settings_.qe_categories;
    context.album_slanted = settings_.album_slanted;
    context.stage_dim = settings_.stage_dim; // Scena's Przyciemnij tło (its background and its row in Opcje widoku).
    if (libraryTabsShown() || homeTabsShown()) {
        // The small LB/RB (PgUp/PgDn) caps beside the strip, as the bottom-right hints.
        context.strip_hints = settings_.input_hints;
        context.hint_device = hintDevice();
    }
    mainTabsContext(context);
    if (libraryTabsShown() && !mainTabs()) {
        const auto tabs = libraryTabs();
        for (const auto& tab : tabs) context.library_tabs.push_back({tab.title, tab.count, tab.mark});
        context.library_tab = libraryTabIndex(tabs);
        if (library_tab_glide_.valid) context.library_tab_glide = library_tab_glide_.value.value;
    }
    if (storeTabsShown()) {
        for (int i = 0; i < storeHubTabs(); ++i) context.store_tabs.push_back({std::wstring(i == store_hub::promos_tab ? tr(L"Promocje") : i == store_hub::recomps_tab ? tr(L"Recompy") : i == store_hub::plugins_tab ? tr(L"Pluginy") :
                                          i == store_hub::launchers_tab ? tr(L"Launchery") : i == store_hub::romm_tab ? L"RomM" : L"Switch"), 0, {}, true});
        for (const auto& entry : plugin_menu_) context.store_tabs.push_back({entry.item.title.localized(), 0, {}, true});
        context.store_tab = storeTabIndex();
        context.strip_hints = settings_.input_hints; context.hint_device = hintDevice(); // The LB/RB caps beside the strip, as in the library.
        if (screen_ == ScreenMode::store) {
            // The catalog screen draws them in the library's place.
            context.library_tabs = context.store_tabs; context.library_tab = context.store_tab;
            if (const auto* p = plugins_.find(catalog_plugin_)) context.store_title = p->manifest.name.localized();
        }
    }
    if (homeTabsShown()) {
        for (const auto& tab : homeTabs()) context.home_tabs.push_back({tab.title, tab.count, tab.mark});
        // Metro's glides with its pages; Flix's and PSfive's with their own spring.
        context.home_tab = metroActive() ? metro_tab_ : home_tab_glide_.valid ? home_tab_glide_.value.value : static_cast<float>(homeTabIndex());
        context.home_tabs_taken = homeTabsTaken();
        context.home_tabs_focus = metroTabsFocused() || (psfiveTopFocused() && psfive_top_ < psfiveTabCount());
        // Out of the way of the quick bar, the drawers and the menus, as Flix's top icons.
        const float away = std::max({quick_progress_, friends_progress_, category_menu_progress_, menu_progress_});
        // Dostosuj wygląd shows them in its preview, there out of the way of the bar and the panel it demonstrates.
        const float preview_away = std::max(theme_.bar_shown, theme_.panel_shown);
        context.home_tabs_alpha = theme_.open ? std::clamp(1.0f - preview_away, 0.0f, 1.0f) : homeOverlayAvailable(true) ? std::clamp(1.0f - away, 0.0f, 1.0f) : 0.0f;
        if (psfiveActive()) {
            // PSfive's top bar: the strip in place of its tabs, dimmed with the bar and faded in after the start-up row.
            context.home_tabs_alpha = std::clamp(psfive_top_opacity_.value, 0.66f, 1.0f) * (psfiveIntro() ? psfive_layout::intro::chrome(arrived_) : 1.0f);
            if (!psfiveTopAvailable()) context.home_tabs_alpha *= std::clamp(1.0f - away, 0.0f, 1.0f);
            context.home_tabs_alpha *= psfive_layout::hubBar(psfive_corner_); // Gone while the hub is up.
        }
    }
    if (libraryView() == library_view::View::list || libraryListPlus()) {
        const auto view = renderer_.viewport();
        const auto [first, end] = list_layout::visibleRange(cards_.size(), view.height, grid_scroll_);
        context.library_rows_from = first;
        context.library_rows.resize(end > first ? end - first : 0);
        for (size_t i = first; i < end; ++i) {
            const auto& game = cards_[i].game;
            const auto* info = preview_.find(game);
            if (!info) info = localDetails(game);
            auto& row = context.library_rows[i - first];
            if (info) {
                row.year = gameReleaseYear(info->release_date);
                row.rating = info->score;
            }
            if (const auto minutes = gamePlaytime(game, info ? info->playtime_minutes : std::nullopt)) row.playtime = formatPlaytime(*minutes);
            const auto key = gameKey(game);
            const ratings::Rating* rating = nullptr;
            if (const auto found = rawg_metadata_.find(key); found != rawg_metadata_.end()) rating = &found->second.rating;
            else if (const auto cached = ratings_.find(key); cached != ratings_.end()) rating = &cached->second;
            if (rating && rating->available()) row.rating = ratings::compactLabel(*rating);
        }
    }
    if (fast_scroll_alpha_ > 0.003f) { context.scroll_letter = scrollLetter(); context.scroll_letter_alpha = fast_scroll_alpha_; }
    context.grid_back = (libraryControls() && library_controls_.focus == library_ui::back_button && !library_controls_.open()) || searchBackFocused();
    context.crop_editor = cropOpen() ? &crop_state_ : nullptr;
    context.device_panel = devicesOpen() ? &device_state_ : nullptr;
    context.search_query = search_query_;
    if (recentSearchesShown()) { context.recent_searches = recent_searches_; context.clear_history_confirm = clear_history_confirm_; context.recent_search_focus = recentSearchFocused() ? recent_search_focus_ : -1; }
    context.search_caret = searchCaret();
    finderContext(context);
    context.library_title = pc_source_ ? sourceName(*pc_source_) : !library_console_.empty() ? library_console_ :
                            !library_category_.empty() ? category_library_title_ : tr(L"Wszystkie gry");
    context.logo_pending = selectedLogoPending();
    context.settings_rows = &settings_rows_;
    if (settingsOpen()) {
        // Before drawing, and so before the next click or scroll: rows with tags grow to hold their description.
        renderer_.fitSettingsDescriptions(settings_rows_, settings_state_, desktop_mode_);
        context.settings_toggles.reserve(settings_rows_.size());
        for (const auto& item : settings_rows_) {
            const auto found = settings_toggles_.find(settingsToggleKey(item));
            context.settings_toggles.push_back(found != settings_toggles_.end() ? found->second : (item.checked ? 1.0f : 0.0f));
        }
    }
    // The desktop list's first shown choice: kept while the list is open (settings_ui::State::choice_first).
    if (settingsPicking() && desktop_mode_) {
        const auto& item = settings_rows_[static_cast<size_t>(settings_state_.row())];
        settings_state_.choice_first = desktop_ui::settings_sheet::Layout::firstChoice(static_cast<int>(item.pickList(settings_state_.tile).size()),
                                                                         settings_state_.choice, settings_state_.choice_first);
    } else settings_state_.choice_first = -1;
    context.settings_state = settings_state_;
    {
        // The picker rises and fades in over 170 ms and fades out after closing with its last list.
        const bool picking = settingsPicking();
        const auto now = GetTickCount64();
        if (picking) {
            settings_picker_row_ = settings_state_.row(); settings_picker_tile_ = settings_state_.tile;
            settings_picker_choice_ = settings_state_.choice;
        }
        if (picking != settings_picker_open_) { settings_picker_open_ = picking; settings_picker_changed_ = now; }
        bool motion = true;
#ifdef LAUNCHME_UI_TEST
        motion = picker_motion_for_test_;
#endif
        const float progress = motion ? std::clamp(static_cast<float>(now - settings_picker_changed_) / 170.0f, 0.0f, 1.0f) : 1.0f;
        context.settings_picker_fade = !settingsOpen() ? 0.0f : picking ? progress : 1.0f - progress;
        context.settings_picker_row = context.settings_picker_fade > 0.004f ? settings_picker_row_ : -1;
        context.settings_picker_tile = settings_picker_tile_;
        context.settings_picker_choice = settings_picker_choice_;
    }
    context.settings_hover_row = settings_hover_row_;
    if (enter_held_ && !menu_open_ && !overlay && !cards_.empty()) { // A tap opens the game and shows nothing of it.
        constexpr float tap = 0.09f;
        const float held = std::chrono::duration<float>(std::chrono::steady_clock::now() - enter_started_).count();
        context.enter_hold = std::clamp((held - tap) / (enter_hold_seconds - tap), 0.0f, 1.0f);
    }
    if (settings_hold_)
        context.settings_hold = std::clamp(std::chrono::duration<float>(std::chrono::steady_clock::now() - settings_hold_started_).count() / enter_hold_seconds, 0.0f, 1.0f);
    if (const float flash = settingsFlashLevel(std::chrono::steady_clock::now()); flash > 0.001f) {
        context.settings_flash_row = settings_flash_row_;
        context.settings_flash_level = flash;
    }
    context.settings_hover_badge = settings_hover_badge_;
    context.settings_preview_option = settings_preview_.option;
    context.settings_preview_seconds = settings_preview_.seconds(GetTickCount64());
    context.settings_title = settingsPageTitle();
    context.settings_parent = settingsParentTitle();
    if (screen_ == ScreenMode::plugin_page) { arrangeStoreHub(); context.plugin_page = &plugin_page_; }
    if (plugin_drawer_active_) context.plugin_drawer = &plugin_page_;
    if (drawerPageOpen()) context.drawer_page = &drawer_page_;
    if (downloadsOpen()) context.downloads = &downloads_state_;
    if (quick_open_ || quick_progress_ > 0.003f || snitchActive() || glassyActive()) context.downloads_moving = downloadsMoving(); // The bar's Pobierania count.
    context.settings_save_failed = settings_save_failed_;
    context.secret_length = settings_secret_input_.size();
    if (editingSecret() && settings_rows_[settings_state_.row()].control == settings_ui::Control::text) {
        context.settings_text = settings_secret_input_;
        context.settings_text_caret = std::min(settings_secret_caret_, settings_secret_input_.size());
    }
    context.secret_selected = settings_secret_selected_;
    context.secret_cancel = settings_secret_cancel_;
    context.secret_browse = settings_secret_browse_;
    // One dock entry for every store plugin (its tabs switch between them); shown even with none.
    context.plugin_menu.push_back(tr(L"Sklepy"));
    context.plugin_menu_glyphs.push_back("store");
    for (size_t i = 0; i < plugin_widgets_.size(); ++i) {
        const auto& action = plugin_widgets_[i];
        const auto* owner = plugins_.find(action.plugin);
        context.plugin_widgets.push_back({action.item.title.localized(), pluginWidgetText(i),
            owner ? owner->manifest.icon_text : L"", action.plugin, owner ? owner->icon : ImageBytes{}});
        context.plugin_widgets.back().idle = action.item.active_game && !pluginActiveGame();
        if (action.item.active_game) if (const auto game = pluginActiveGame()) {
            auto& widget = context.plugin_widgets.back(); widget.title = game->name;
            if (const auto* data = pluginComparison(action.plugin, *game); data && data->value.main_seconds) {
                const auto played = pluginPlaytimeSeconds(*game);
                widget.text = plugins::percentLabel(data->value, played);
                widget.caption = plugins::compactTime(played) + L" / " + plugins::compactTime(data->value.main_seconds);
            }
        }
    }
    context.store_status = store_status_;
    if (!identifying_.empty()) context.identifying = &identifying_;
    context.game_details = &details_;
    if (const auto action = pluginDetailProvider()) {
        context.detail_comparison_title = action->item.title.localized();
        context.detail_comparison_action = pluginDetailAction();
        const auto& game = detail_games_[0];
        const auto* data = pluginComparison(action->plugin, game);
        context.detail_comparison = data ? data->value : plugins::TimeComparison{gameKey(game), 0, 0, 0, tr(L"Wczytywanie…")};
        context.detail_playtime_seconds = pluginPlaytimeSeconds(game);
        if (context.detail_playtime_seconds) {
            local_details = details_;
            local_details.playtime_minutes = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, *context.detail_playtime_seconds / 60));
            context.game_details = &local_details;
        }
    }
    if (screen_ == ScreenMode::details && !cards_.empty()) {
        for (auto& badge : xboxBadges(cards_[0].game)) context.mod_badges.emplace_back(std::move(badge)); // Game Pass, Offline do, Aktualizacja first.
        for (auto& badge : modBadges(cards_[0].game)) context.mod_badges.push_back(std::move(badge)); // Asks for its folder's scan the first time.
        detail_pills_.clear(); // Buttons beside Kolekcje instead of badges (collapsed to icons until focused/hovered).
        const auto pills = pluginPills(cards_[0].game);
        for (size_t i = 0; i < pills.size(); ++i) {
            const auto& one = pills[i];
            const auto icon = plugins::icons::find(one.badge->icon);
            const int act = details_layout::pill_action + static_cast<int>(i);
            const bool want = (detail_action_ == act || detail_hover_ == act);
            const float expand = icon == 0 ? 1.0f : ((!runtime_started_ || !settings_.screen_transitions) ? (want ? 1.0f : 0.0f) : detail_pill_expand_[i]);
            const float eased = expand * expand * (3.0f - 2.0f * expand);
            const float full_w = renderer_.detailPillWidth(one.badge->label, icon != 0);
            const float width = icon == 0 ? full_w : std::lerp(details_layout::Layout::button_height, full_w, eased);
            detail_pills_.push_back({one.badge->label, icon, width, expand});
            if (one.badge->installed) std::erase_if(context.mod_badges, [&](const GameBadge& badge) { return badge.mark == GameBadge::Mark::plugin && badge.text == one.badge->label; });
        }
        if (details_layout::pillAction(detail_action_) && detail_action_ - details_layout::pill_action >= static_cast<int>(detail_pills_.size())) detail_action_ = 0;
        context.plugin_pills = detail_pills_;
        context.tech_badges = techBadges(cards_[0].game);
        if (!settings_.mod_badges && !mods_.scanned.contains(gameKey(cards_[0].game))) requestModScan(cards_[0].game);
        { auto tip = detailTip(cards_[0].game); context.mod_tip = std::move(tip.text); context.mod_tip_title = std::move(tip.title); }
        if (cards_[0].game.last_played) context.detail_last_played = desktopPlayedWhen(cards_[0].game.last_played);
        context.detail_text_view = details_text_view_;
        context.detail_text_scroll = psfive_modal_scroll_;
    }
    if (screen_ == ScreenMode::details && !cards_.empty() && !context.detail_playtime_seconds) {
        const auto& game = cards_[0].game;
        const auto* own = metadataOverride(game);
        if (!steamArtwork(game) || (own && own->playtime)) {
            local_details = details_; local_details.playtime_minutes = gamePlaytime(game, details_.playtime_minutes);
            context.game_details = &local_details;
        }
    }
    if (screen_ == ScreenMode::details && !cards_.empty()) {
        if (const auto* own = metadataOverride(cards_[0].game)) { // Edytuj metadane: over whatever was found.
            if (context.game_details != &local_details) { local_details = *context.game_details; context.game_details = &local_details; }
            metadata::apply(*own, local_details);
        }
        // Tłumacz opisy gier: in the chosen language (a text already in it stays as written).
        if (context.game_details) {
            if (auto translated = translatedDescription(context.game_details->description); translated != context.game_details->description) {
                if (context.game_details != &local_details) { local_details = *context.game_details; context.game_details = &local_details; }
                local_details.description = std::move(translated);
            }
        }
        if (details_card_modal_ > 0 || details_text_view_) {
            const auto& game = cards_[0].game;
            const auto* info = context.game_details;
            ViewContext::PsfiveDetails modal;
            modal.card_modal = details_card_modal_ > 0 ? details_card_modal_ : 1;
            modal.modal_scroll = psfive_modal_scroll_;
            modal.description = info ? info->description : std::wstring{};
            modal.platform = activePlatformName(game);
            if (hasDisplayPlatform(game)) {
                const auto origin = originalPlatformName(game);
                if (!origin.empty() && origin != modal.platform)
                    modal.facts.push_back({tr(L"Źródło"), origin});
            }
            const auto session = sessionState(game);
            modal.status = session == SessionState::running ? std::wstring(tr(L"W grze")) :
                session == SessionState::frozen ? std::wstring(tr(L"Wstrzymana")) :
                game.installation.active() ? installationText(game.installation) :
                game.installed ? std::wstring(tr(L"Zainstalowana")) : std::wstring(tr(L"Do instalacji"));
            if (info && info->playtime_minutes && *info->playtime_minutes) modal.playtime = formatPlaytime(*info->playtime_minutes);
            else if (game.store_playtime_minutes) modal.playtime = formatPlaytime(game.store_playtime_minutes);
            modal.last_played = context.detail_last_played;
            modal.comparison = context.detail_comparison;
            modal.played_seconds = context.detail_playtime_seconds;
            if (!modal.played_seconds && info && info->playtime_minutes && *info->playtime_minutes)
                modal.played_seconds = static_cast<uint64_t>(*info->playtime_minutes) * 60;
            else if (!modal.played_seconds && game.store_playtime_minutes)
                modal.played_seconds = static_cast<uint64_t>(game.store_playtime_minutes) * 60;
            const auto fact = [&](const wchar_t* label, const std::wstring& value) { if (!value.empty()) modal.facts.push_back({tr(label), value}); };
            const auto main_fact = [&](const wchar_t* label, const std::wstring& value) { modal.facts.push_back({tr(label), value.empty() ? L"-" : value}); };
            main_fact(L"Developer", info ? info->developer : std::wstring{});
            main_fact(L"Wydawca", info ? info->publisher : std::wstring{});
            main_fact(L"Premiera", info && !info->release_date.empty() ? game_index::releaseLabel(info->release_date, i18n::english()) : std::wstring{});
            main_fact(L"Gatunek", info ? info->genres : std::wstring{});
            if (info) {
                fact(L"Gracze", info->players);
                if (info->playtime_minutes && *info->playtime_minutes) fact(L"Czas gry", formatPlaytime(*info->playtime_minutes));
                fact(L"Ocena", info->score);
            }
            {
                std::wstring mods;
                for (const auto& badge : context.mod_badges) if (badge.mark != GameBadge::Mark::plugin) mods += (mods.empty() ? L"" : L" · ") + badge.text;
                fact(L"Uruchamianie", mods);
            }
            {
                std::wstring tech;
                for (const auto& badge : context.tech_badges) tech += (tech.empty() ? L"" : L" · ") + badge.text;
                fact(L"Funkcje", tech);
            }
            context.detail_modal = std::move(modal);
        }
    }
    context.artwork_browser = artworkOpen() ? &artwork_state_ : nullptr;
    context.artwork_motion_index = artworkMotionIndex();
    context.artwork_preview_id = wallpaper_preview_active_id_;
    context.artwork_hover_cell = artworkOpen() ? artwork_hover_cell_ : -1;
    context.crop_hover = cropOpen() ? crop_hover_ : -2;
    context.downloads_hover = downloadsOpen() ? downloads_hover_ : -2;
    context.custom_editor_hover = customEditorOpen() ? custom_editor_hover_ : std::nullopt;
    if (screen_ == ScreenMode::details && !cards_.empty()) context.save_resume = saveResumeFor(cards_[0].game);
    else if (!desktop && !cards_.empty() && selected_ < cards_.size()) context.save_resume = saveResumeFor(cards_[selected_].game);
    if (screen_ == ScreenMode::details) {
        const auto shown = detailsActions();
        context.detail_more = shown.more;
        context.detail_description_card = shown.description >= 0; context.detail_facts_card = shown.facts >= 0;
    }
    context.details_loading = details_loading_ && context.game_details && context.game_details->description.empty() && context.game_details->error.empty();
    context.detail_action = detail_action_;
    context.details_modal = detailsWindow();
    context.details_modal_progress = details_window_progress_;
    context.detail_hover = screen_ == ScreenMode::details ? detail_hover_ : -3;
    if (screen_ == ScreenMode::details) {
        ViewContext::DetailsMedia media;
        media.scroll = details_scroll_;
        if (detailsMediaReady()) {
            media.shots_scroll = psfive_shots_scroll_; media.similar_scroll = psfive_similar_scroll_;
            media.shots = psfive_shot_full_urls_.size(); media.shot = psfive_shot_;
            media.loading = psfive_shots_loading_;
            media.viewer = psfive_shot_view_;
            for (const auto& similar : psfive_similar_games_) media.similar_names.push_back(similar.name);
        }
        context.details_media = std::move(media);
    }
    context.detail_achievements = achievementsDetailAction();
    if (achievementsOpen()) context.achievements = &achievements_;
    if (!cards_.empty()) {
        context.primary_action = actionLabel(cards_[selected_].game);
        context.primary_enabled = actionEnabled(cards_[selected_].game);
    }
    context.grid_scroll = grid_scroll_;
    context.band_scroll = band_scroll_;
    context.main_row = category_ == 0;
    context.category = categories_.empty() ? tr(L"Ostatnio grane") : categories_[category_].title;
    if (screen_ == ScreenMode::platform_games) context.category = nested_platform_;
    context.menu_progress = menu_progress_;
    context.menu_selected = menu_selected_;
    const auto menu_rows = menuRows();
    context.menu_rows = menu_rows;
    if (!tile_menu_.empty()) { context.tile_menu = &tile_menu_; context.tile_title = tile_title_; context.moving_tile = moving_tile_; }
    bindTileArtwork(context);
    context.menu_detail_options = menu_rows.detail_options;
    context.menu_folder = menu_rows.folder;
    context.menu_exclude = menu_rows.exclude;
    context.menu_hide = menu_rows.hide;
    context.menu_uninstall = menu_rows.uninstall;
    context.menu_remove = menu_rows.remove;
    context.menu_launch = menu_rows.launch;
    context.menu_compat = menu_rows.compat;
    context.menu_shortcuts = menu_rows.shortcuts;
    context.menu_extras = menu_rows.extras;
    context.menu_metadata = menu_rows.metadata;
    context.menu_aurelia = menu_rows.aurelia;
    if (menu_rows.steam_account && selected_ < cards_.size()) context.menu_steam_account = steamAccountLabel(cards_[selected_].game);
    if (selected_ < cards_.size()) context.aurelia_cloud = aureliaCloudText(cards_[selected_].game);
    // Kept while the menu fades out so its height does not jump mid-animation.
    if (!cards_.empty()) for (const auto& action : pluginContext(cards_[selected_].game)) context.menu_plugins.push_back(action.item.title.localized());
    context.menu_beside = menuBeside();
    context.menu_anchor = libraryMenuAnchor();
    const auto state = cards_.empty() ? SessionState::none : sessionState(cards_[selected_].game);
    context.menu_suspend = settings_.quick_resume && state == SessionState::running;
    context.menu_session = state != SessionState::none;
    context.frozen_games = static_cast<size_t>(std::count_if(game_sessions_.begin(), game_sessions_.end(),
        [](const auto& entry) { return entry.second.frozen(); }));
    if (settings_.quick_resume || settings_.guide_overlay || context.frozen_games) context.sessions = &game_sessions_;
    context.sessions_frozen_only = !settings_.quick_resume && !settings_.guide_overlay;
    if (keyboard_progress_ > 0 && !desktop_mode_) {
        context.keyboard = &keyboard_;
        context.keyboard_progress = keyboard_progress_;
        context.keyboard_pad = settings_.input_hints && pad_input_ && pad_connected_;
        context.hint_device = hintDevice();
        context.keyboard_text = keyboardPreview();
        context.keyboard_caret = std::min(keyboardPreviewCaret(), context.keyboard_text.size());
        if (customEditorOpen() && custom_editor_.suggestion_field >= 0 && !custom_editor_.suggestions.empty()) {
            const size_t cap = std::min<size_t>(4, custom_editor_.suggestions.size());
            context.keyboard_suggestions.reserve(cap);
            for (size_t i = 0; i < cap; ++i) context.keyboard_suggestions.push_back(custom_editor_.suggestions[i].label);
        }
    }
    context.exit_prompt = exit_prompt_.value_or(-1);
    if (exit_prompt_ && prompt_kind_ == PromptKind::uninstall) {
        context.prompt_question = std::wstring(tr(L"Odinstalować grę?")) + L" " + uninstall_game_.name;
        context.prompt_labels = {std::wstring(tr(L"Odinstaluj")), std::wstring(tr(L"Otwórz folder gry")), std::wstring(tr(L"Anuluj"))};
        context.prompt_body = tr(L"Gra zostanie odinstalowana z tego komputera; jej wpis w bibliotece zostaje.");
        context.prompt_danger = true; // Never the primary-looking answer.
    }
#ifndef _WIN32
    if (exit_prompt_ && prompt_kind_ == PromptKind::steam_game_save) {
        // Linux: Steam runs without its CEF port, so it would not take a game's change now.
        context.prompt_question = std::wstring(tr(L"Steam jest włączony")) + L" · " + steam_game_.game.name;
        context.prompt_labels = {std::wstring(tr(L"Włącz zapis na żywo")), std::wstring(tr(L"Zapisz po zamknięciu Steama")), std::wstring(tr(L"Anuluj"))};
        context.prompt_body = tr(L"Steam nie przyjmie teraz tej zmiany. Zapisze się po zamknięciu Steama albo od razu, jeśli włączysz zapis na żywo (może wymagać restartu Steama).");
    }
#endif
    if (exit_prompt_ && prompt_kind_ == PromptKind::uninstall_prefix) {
        // Linux: the game's prefix after Odinstaluj; another game that still uses it is named, and the
        // answer that deletes it then says so ("Usuń mimo to"). "Zostaw prefiks" has the focus.
        const bool shared = !uninstall_prefix_users_.empty();
        context.prompt_question = std::wstring(tr(L"Usunąć też prefiks gry?")) + L" " + uninstall_game_.name;
        context.prompt_labels = {std::wstring(shared ? tr(L"Usuń mimo to") : tr(L"Usuń prefiks")), std::wstring(tr(L"Zostaw prefiks")), std::wstring(tr(L"Anuluj"))};
        std::wstring body = uninstall_prefix_.wstring() + L" · ";
        if (shared) {
            body += std::wstring(tr(L"Korzysta z niego jeszcze gier: ")) + std::to_wstring(uninstall_prefix_users_.size()) + L" (";
            for (size_t i = 0; i < uninstall_prefix_users_.size() && i < 3; ++i) body += (i ? L", " : L"") + uninstall_prefix_users_[i];
            body += uninstall_prefix_users_.size() > 3 ? L"…). " : L"). ";
            body += tr(L"Dostaną nowy, pusty prefiks.");
        } else body += tr(L"Zniknie dysk C: gry razem z zapisami, które gra trzyma w prefiksie.");
        context.prompt_body = std::move(body);
        context.prompt_danger = true;
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::remove) {
        context.prompt_question = std::wstring(tr(L"Usunąć z biblioteki?")) + L" " + remove_game_.name;
        context.prompt_labels = {std::wstring(tr(L"Usuń z biblioteki")), std::wstring(tr(L"Opcje uruchamiania…")), std::wstring(tr(L"Anuluj"))};
        context.prompt_body = tr(L"Zniknie tylko wpis w launcherze; plik gry na dysku zostaje.");
        context.prompt_danger = true;
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::forget_search) {
        context.prompt_question = std::wstring(tr(L"Usunąć z ostatnich wyszukiwań?")) +
            (forget_search_ < recent_searches_.size() ? L" „" + recent_searches_[forget_search_] + L"”" : std::wstring{});
        context.prompt_labels = {std::wstring(tr(L"Usuń")), std::wstring(tr(L"Usuń wszystkie")), std::wstring(tr(L"Anuluj"))};
        context.prompt_body = tr(L"Gry zostają w bibliotece; znika tylko wpis z listy ostatnich wyszukiwań.");
        context.prompt_danger = true;
        context.prompt_danger_mask = 0x03; // Both "Usuń" and "Usuń wszystkie" are destructive.
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::exclude) {
        context.prompt_question = std::wstring(tr(L"Wykluczyć grę?")) + L" " + exclude_game_.name;
        context.prompt_labels = {std::wstring(tr(L"Wyklucz")), std::wstring(tr(L"Ukryj")), std::wstring(tr(L"Anuluj"))};
        context.prompt_body = std::wstring(tr(L"Zniknie z biblioteki, kolekcji i wyszukiwania. Trafi do Biblioteka → Widoczność gier → Wykluczone gry")) +
                              L" (" + std::to_wstring(library_state_.excluded_games.size() + 1) + L"), " + tr(L"skąd ją przywrócisz.");
        if (!exclude_selection_.empty()) {
            context.prompt_question = std::wstring(tr(L"Wykluczyć zaznaczone gry?")) + L" (" + std::to_wstring(exclude_selection_.size()) + L")";
            context.prompt_body = tr(L"Pliki pozostaną na dysku. Gry przywrócisz w Biblioteka → Widoczność gier → Wykluczone gry.");
        }
        context.prompt_danger = true;
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::blocking_games) {
        context.prompt_question = blocked_action_ == BlockedAction::update ? std::wstring(tr(L"Uruchomione aplikacje blokują aktualizację"))
                                : blocked_action_ == BlockedAction::steam_install ? std::wstring(tr(L"Uruchomione aplikacje blokują instalację Steam"))
                                : std::wstring(tr(L"Uruchomione aplikacje blokują zmianę konta"));
        std::wstring names;
        for (size_t i = 0; i < blocking_games_.size() && i < 4; ++i) {
            if (i) names += L", ";
            names += blocking_games_[i].name;
            if (blocking_games_[i].frozen) names += std::wstring(L" (") + tr(L"wstrzymana") + L")";
        }
        if (blocking_games_.size() > 4) names += L" (+" + std::to_wstring(blocking_games_.size() - 4) + L")";
        const std::wstring reason = blocked_action_ == BlockedAction::update
            ? std::wstring(tr(L"Aktualizacja uruchomi Launchme ponownie."))
            : std::wstring(tr(L"Steam uruchomi się ponownie."));
        context.prompt_body = std::wstring(tr(L"Wykryte w tle: ")) + names + L"\n" + reason;
        const bool many = blocking_games_.size() > 1;
        const bool can_exclude = !blocking_games_.empty() && std::all_of(blocking_games_.begin(), blocking_games_.end(),
                                                                         [&](const BlockingGame& b) { return !b.frozen && canExclude(b.game); });
        context.prompt_labels = {
            std::wstring(many ? tr(L"Zamknij wszystkie i kontynuuj") : tr(L"Zamknij i kontynuuj")),
            std::wstring(can_exclude ? (many ? tr(L"Wyklucz wszystkie") : tr(L"Wyklucz")) : tr(L"Tylko zamknij")),
            std::wstring(tr(L"Anuluj"))
        };
        context.prompt_danger = true;
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::delete_collection) {
        // An own collection's trash: delete it, or only hide (show) it on the home screen; Anuluj has the focus.
        const auto found = std::find_if(settings_collections_.begin(), settings_collections_.end(),
                                        [&](const SteamCollection& c) { return collectionKey(account_, c) == delete_collection_key_; });
        context.prompt_question = std::wstring(tr(L"Usunąć kolekcję?")) + (found == settings_collections_.end() ? std::wstring{} : L" " + found->name);
        context.prompt_labels = {std::wstring(tr(L"Usuń kolekcję")),
                                 std::wstring(settings_.hidden_collections.contains(delete_collection_key_) ? tr(L"Pokaż na ekranie głównym") : tr(L"Ukryj na ekranie głównym")),
                                 std::wstring(tr(L"Anuluj"))};
        context.prompt_body = tr(L"Gry zostają w bibliotece; znika tylko kolekcja.");
        context.prompt_danger = true;
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::restore_saves) {
        context.prompt_question = std::wstring(tr(L"Przywrócić zapisy z ostatniej kopii?")) + L" " + restore_game_.name;
        context.prompt_labels = {std::wstring(tr(L"Przywróć")), std::wstring(tr(L"Najpierw zrób kopię obecnych")), std::wstring(tr(L"Anuluj"))};
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::cloud_saves) {
        context.prompt_question = tr(L"Które zapisy zostają?");
        context.prompt_labels = {std::wstring(tr(L"Z chmury")), std::wstring(tr(L"Z tego komputera")), std::wstring(tr(L"Anuluj"))};
        context.save_dates = storeCloudDates();
        context.prompt_body = std::wstring(sourceName(store_cloud_game_.source)) + L" · " + store_cloud_game_.name;
        if (!store_cloud_game_.epic_player.empty()) context.prompt_body += L" · " + epic_state_.accountLabel(store_cloud_game_.epic_player.get());
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::steam_controller) {
        context.prompt_question = tr(L"Wykryto Steam Controller (2026)");
        context.prompt_labels = {tr(L"Włącz"), tr(L"Później"), tr(L"Nie pytaj ponownie")};
        context.prompt_body = tr(L"Kontroler może działać bez Steama (funkcja eksperymentalna). Zmienisz to w ustawieniach kontrolerów.");
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::dualsense_bt) {
        // A DualSense came over Bluetooth while the bridge is off (dualsense_bt.cpp); Esc is "Później".
        const bool installed = dualsense_.status && dualsense_.status->ready();
        context.prompt_question = tr(L"Wykryto DualSense przez Bluetooth");
        context.prompt_labels = {std::wstring(installed ? tr(L"Włącz") : tr(L"Zainstaluj")), std::wstring(tr(L"Później")), std::wstring(tr(L"Nie pytaj ponownie"))};
        context.prompt_body = installed
            ? tr(L"Obsługa jest zainstalowana: włącz pełną haptykę, adaptacyjne triggery i głośnik kontrolera bez kabla.")
            : tr(L"Doinstaluj pełną haptykę, adaptacyjne triggery i głośnik kontrolera bez kabla. Wymaga sterowników systemowych.");
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::fullscreen) { // fullscreen.cpp; Esc is "Później".
        context.prompt_question = std::wstring(tr(L"Nakładka i licznik nie pokażą się w tej grze"));
        context.prompt_labels = {tr(L"Napraw"), tr(L"Później"), tr(L"Nie pytaj ponownie")};
        context.prompt_body = libraryGameName(fullscreen_games_.asked) + L" · " + tr(L"Ustaw w niej tryb bez ramek albo włącz tu optymalizacje pełnego ekranu Windows (od następnego startu).");
    }
    if (exit_prompt_ && prompt_kind_ == PromptKind::move_videos) {
        const auto megabytes = std::to_wstring((video_move_bytes_ + 512 * 1024) / (1024 * 1024));
        context.prompt_question = tr(L"Przenieść pobrane filmy?");
        context.prompt_labels = {tr(L"Przenieś") + (L" (" + megabytes + L" MB)"), std::wstring(tr(L"Zostaw w starym folderze")), std::wstring(tr(L"Anuluj"))};
    }
    if (power_menu_) {
        context.power_menu = *power_menu_ - (hud_menu_ ? hud_menu_first_ : 0);
        // Its first frame counts as opened now (the tick marks the time a moment later).
        context.power_entrance = !power_was_open_ ? 0.0f :
            std::clamp(std::chrono::duration<float>(std::chrono::steady_clock::now() - power_opened_at_).count() / power_entrance_seconds, 0.0f, 1.0f);
        if (hud_menu_) {
            for (int i = 0; i < hudMenuVisible(); ++i) {
                const auto& row = hud_menu_rows_[static_cast<size_t>(hud_menu_first_ + i)];
                context.power_labels.push_back(row.label); context.power_icons.push_back(row.icon);
                context.power_switches.push_back(row.toggle); context.power_values.push_back(row.value);
            }
            context.power_wide = hud_menu_kind_ == MenuKind::hud;
            context.power_more_above = hud_menu_first_ > 0;
            context.power_more_below = hud_menu_first_ + hud_menu_window < static_cast<int>(hud_menu_rows_.size());
            for (int i = 0; i < hudMenuVisible(); ++i) context.power_danger.push_back(hud_menu_rows_[static_cast<size_t>(hud_menu_first_ + i)].danger);
            if (hud_menu_kind_ == MenuKind::game_close) {
                context.power_title = tr(L"Zamknąć grę?");
                context.power_subtitle = overlay_target_ ? libraryGameName(overlay_target_->key) : std::wstring{};
                context.power_header_icon = 0xE7E8;
            } else {
                context.power_title = tr(L"Wskaźniki na ekranie gry");
                context.power_subtitle = tr(L"Co i jak pokazuje się w grze");
                context.power_header_icon = 0xE7B3;
            }
        }
        for (const auto item : hud_menu_ ? std::vector<power_menu::Item>{} : power_items_) {
            const std::wstring base_label = power_menu::label(item, desktop_mode_);
            context.power_labels.emplace_back(power_confirm_ == item ? std::wstring(tr(L"Potwierdź: ")) + base_label : base_label);
            context.power_danger.push_back(power_menu::danger(item));
            context.power_icons.push_back(power_menu::icon(item));
        }
        context.power_gaps = powerMenuGaps();
    }
    if (screen_ == ScreenMode::shelves && cards_.empty()) {
        context.empty_reason = emptyLibraryReason();
        context.empty_actions = emptyHomeActive();
        context.empty_focus = glassyTopFocused() ? -1 : empty_focus_;
        context.empty_hover = context.empty_actions ? empty_hover_ : -1;
    }
    if (screen_ == ScreenMode::shelves && settings_.home_layout == AppSettings::HomeLayout::shelves && !desktop_mode_ && !mistTop() && !cards_.empty()) {
        // The logo's place over the row: raised or large tiles push it up (drawHero).
        const auto view = renderer_.viewport();
        const float inset = categoryRailActive() ? category_rail::Layout{view.width, view.height}.right() : 0;
        const bool shelf_posters = shelfPosters();
        const float selected_mult = carousel::selectedFactor(shelf_posters, shelfScale());
        const bool fixed_row = !categoryRailActive() && category_ == 0 && carousel::fitsFixedRow(cards_.size(), view.width - inset, shelfScale(), selected_mult);
        const float tile = shelfSteamRow() ? carousel::steam_row::height * shelfScale() :
            selected_mult * carousel::smallSize(cards_.size(), view.width - inset, fixed_row, shelfScale(), selected_mult) / (shelf_posters ? 2.0f / 3.0f : 1.0f);
        context.shelf_top = carousel::bottom(view.height, settings_.shelves_lift, tile) - tile;
        context.logo_center = settings_.shelves_logo_center;
    }
    if (screen_ == ScreenMode::shelves && selected_ < cards_.size() && isGame(cards_[selected_].game)) context.pick_reason = playNextReason(cards_[selected_].game);
    if (heroFactsShown()) {
        // Under the default home's logo: what the details page would say first, never blank.
        const auto& game = cards_[selected_].game;
        const auto* info = preview_.find(game);
        if (!info) info = localDetails(game);
        // A fact the game does not have is left out rather than shown as a dash. Steam's count from the
        // preview, else (not read yet, or the preview had none) the game index's, as the profile shows it.
        std::optional<uint32_t> steam = info ? info->playtime_minutes : std::nullopt;
        if ((!steam || !*steam) && game_index_) {
            const auto key = gameKey(game);
            const auto indexed = game_index_->read([&](const game_index::Index& value) -> std::optional<uint32_t> {
                const auto* record = value.get(key);
                return record ? record->playtime_minutes : std::nullopt;
            });
            if (indexed && *indexed) steam = indexed;
        }
        const auto minutes = gamePlaytime(game, steam);
        if (minutes && *minutes) context.hero_facts.push_back({tr(L"Czas gry"), formatPlaytime(*minutes)});
        if (const auto reason = playNextReason(game); !reason.empty()) context.hero_facts.push_back({tr(L"Dlaczego ta gra"), reason});
        else context.hero_facts.push_back({tr(L"Ostatnio grane"), desktopPlayedWhen(game.last_played)});
        std::wstring released = info ? info->release_date : std::wstring{};
        if (const auto* own = metadataOverride(game); own && !own->release_date.empty()) released = own->release_date;
        if (!released.empty()) context.hero_facts.push_back({tr(L"Data wydania"), game_index::releaseLabel(released, i18n::english())});
        if (settings_.shelves_achievements) {
            const int percent = achievementPercent(game);
            if (percent >= 0) context.hero_facts.push_back({tr(L"Osiągnięcia"), std::wstring(tr(L"Osiągnięcia")) + L" " + std::to_wstring(percent) + L"%"});
        }
        context.hero_platform = activePlatformName(game);
        if (!context.hero_platform.empty()) context.hero_facts.push_back({tr(L"Platforma"), context.hero_platform});
    }
    if (libraryCinematic() && context.library_options.cinematic_scroll != library_view::CinematicScroll::down && !cards_.empty()) {
        // Kinowy's synopsis: the optional platform, last played and playtime beside year and genres.
        const auto& options = context.library_options;
        const auto& game = cards_[selected_].game;
        if (options.cinematic_platform && isGame(game)) context.cinematic_platform = activePlatformName(game);
        if (options.cinematic_played && isGame(game))
            context.cinematic_played = std::wstring(tr(L"Ostatnio grane: ")) + desktopPlayedWhen(game.last_played);
        if (options.cinematic_playtime && isGame(game) && context.preview && context.preview->playtime_minutes && *context.preview->playtime_minutes)
            context.cinematic_playtime = std::wstring(tr(L"Czas gry: ")) + formatPlaytime(*context.preview->playtime_minutes);
    }
    if (xmbActive() && xmb_column_ < xmb_top_.size() && cards_.size() >= xmb_top_.size()) {
        context.xmb = true;
        context.xmb_posters = settings_.xmb_posters;
        context.xmb_landscape = settings_.xmb_landscape;
        context.xmb_title_glow = settings_.xmb_title_glow;
        context.xmb_icons_only = settings_.xmb_icons_only;
        context.xmb_scale = xmb_layout::sizeScale(static_cast<int>(settings_.xmb_size));
        context.xmb_top = xmb_top_.size();
        context.xmb_column = xmb_column_;
        context.xmb_row = xmb_row_;
        const auto& tile = xmb_top_[xmb_column_];
        context.xmb_caption = tile.name;
        context.xmb_platform_badge = settings_.xmb_platform_badge;
        if (settings_.xmb_achievements && selected_ < cards_.size() && isGame(cards_[selected_].game))
            context.xmb_progress = achievementPercent(cards_[selected_].game);
        if (const auto* column = xmbColumn(tile))
            // A PC platform's column ends in "Zobacz wszystkie", which holds the count of all its games.
            context.xmb_subcaption = column->back().kind == GameKind::all ? column->back().platform : gamesLabel(column->size());
        else if (tile.kind == GameKind::all) context.xmb_subcaption = gamesLabel(public_library_.size());
        else if (isGame(tile)) {
            // What the column's focused game says: its state, else its platform (the row is Ostatnio grane already).
            const auto session = sessionState(tile);
            context.xmb_subcaption = session == SessionState::frozen ? std::wstring(tr(L"Wstrzymana")) :
                session == SessionState::running ? std::wstring(tr(L"W grze")) :
                tile.installation.active() ? installationText(tile.installation) :
                !tile.installed ? std::wstring(localFileGame(tile.source) ? missingFileLabel(tile) : tr(L"Do instalacji")) : activePlatformName(tile);
            if (session == SessionState::none && !tile.installation.active() && tile.installed) context.xmb_subcaption_platform = context.xmb_subcaption;
            if (auto reason = playNextReason(tile); session == SessionState::none && !reason.empty()) {
                context.xmb_subcaption = std::move(reason);
                context.xmb_subcaption_platform.clear();
            }
        }
        else if (tile.kind == GameKind::glance) context.xmb_subcaption = context.glance_note.empty() ? std::wstring(tr(L"Newsy i premiery")) : context.glance_note;
        else if (tile.kind == GameKind::companion && context.companion) {
            context.xmb_caption = context.companion->name;
            context.xmb_subcaption = context.companion->persona;
        }
    }
    if (flixActive() && !flix_rows_.empty()) {
        context.flix = true;
        if (extraPreviewShown()) flixHero(context);
        context.flix_row = flix_row_;
        context.flix_scale = flix_layout::sizeScale(static_cast<int>(settings_.flix_size));
        for (size_t i = 0; i < flix_rows_.size(); ++i) {
            const auto& row = flix_rows_[i];
            context.flix_rows.push_back({categories_[row.category].title, row.begin, row.count, i == 0});
        }
        if (flix_unfold_ > 0.0005f && flix_unfold_index_ < cards_.size()) {
            // The unfolded tile's card: what the details page says first, never blank.
            const auto& game = cards_[flix_unfold_index_].game;
            context.flix_unfold_index = flix_unfold_index_;
            context.flix_unfold = flix_unfold_;
            context.flix_unfold_action = actionLabel(game);
            context.flix_unfold_play = game.installed || sessionState(game) != SessionState::none;
            context.flix_unfold_details = settings_.accept_action == AppSettings::AcceptAction::details;
            if (flix_unfold_index_ == selected_) context.flix_unfold_rating = ratingLabel();
            const auto* info = preview_.find(game);
            if (!info) info = localDetails(game);
            std::wstring released = info ? info->release_date : std::wstring{};
            if (const auto* own = metadataOverride(game); own && !own->release_date.empty()) released = own->release_date;
            if (const auto year = gameReleaseYear(released); !year.empty()) context.flix_unfold_facts.push_back(year);
            const auto minutes = gamePlaytime(game, info ? info->playtime_minutes : std::nullopt);
            if (minutes && *minutes) context.flix_unfold_facts.push_back(formatPlaytime(*minutes));
            if (const auto platform = activePlatformName(game); !platform.empty()) context.flix_unfold_facts.push_back(platform);
            if (info) {
                // "Akcja, RPG" as "Akcja • RPG"; at most three.
                std::wstring genres;
                size_t count = 0, at = 0;
                const auto& all = info->genres;
                while (at < all.size() && count < 3) {
                    auto end = all.find(L',', at);
                    if (end == std::wstring::npos) end = all.size();
                    auto genre = all.substr(at, end - at);
                    while (!genre.empty() && genre.front() == L' ') genre.erase(genre.begin());
                    while (!genre.empty() && genre.back() == L' ') genre.pop_back();
                    if (!genre.empty()) { genres += (count ? L"  •  " : L"") + genre; ++count; }
                    at = end + 1;
                }
                context.flix_unfold_genres = std::move(genres);
            }
        }
        if (flixRailShown()) {
            // Pasek boczny: always there; it gives way only to the drawers and menus over the page.
            context.flix_rail = flixRailItems();
            context.flix_rail_focus = flixRailFocused() ? flix_rail_focus_ : -1;
            context.flix_rail_hover = flix_rail_hover_;
            context.flix_rail_active = flixRailActive(context.flix_rail);
            const float away = std::max({friends_progress_, category_menu_progress_, menu_progress_});
            context.flix_rail_alpha = std::clamp(1.0f - away, 0.0f, 1.0f);
        }
    }
    context.shelf_posters = shelfPosters();
    context.mist_top = mistTop();
    context.mist_bottom = mist_layout::Row{renderer_.viewport().height, settings_.mist_compact, false}.bottom();
    if (mistSummaryShown()) context.mist_summary = gameSummary(cards_[selected_].game);
    context.title_text = xmbActive() ? settings_.xmb_text : psfiveActive() ? settings_.psfive_text :
        settings_.home_layout == AppSettings::HomeLayout::shelves && settings_.mist_text;
    context.hide_meta = (xmbActive() && settings_.xmb_hide_meta) || (psfiveActive() && settings_.psfive_hide_meta);
    if (context.hide_meta && !context.xmb_subcaption_platform.empty()) {
        context.xmb_subcaption.clear();
        context.xmb_subcaption_platform.clear();
    }
    if (metroActive() && !metro_pages_.empty() && metro_tiles_.size() == cards_.size()) {
        using metro_layout::Role;
        context.metro = true;
        context.metro_tab = metro_tab_;
        context.metro_page = metro_page_;
        context.metro_tabs_focus = metro_tabs_;
        for (const auto& page : metro_pages_) {
            context.metro_tabs.push_back(lowered(page.category ? categories_[page.category].title : std::wstring(tr(L"Start"))));
            context.metro_tab_glyphs.push_back(page.category ? homeTabGlyph(page.category) : 0);
        }
        context.metro_tiles.reserve(cards_.size());
        for (size_t i = 0; i < cards_.size(); ++i) {
            const auto role = metro_tiles_[i].role;
            const auto& game = cards_[i].game;
            ViewContext::MetroTile tile{role, game.name, {}, metro_tiles_[i].page};
            const auto games = [&](size_t category) {
                return category < categories_.size() ? static_cast<size_t>(std::count_if(categories_[category].games.begin(),
                    categories_[category].games.end(), [](const Game& item) { return isGame(item); })) : size_t{0};
            };
            if (role == Role::recent_large) tile.sub = tr(L"Ostatnio grane");
            else if (role == Role::library) tile.sub = gamesLabel(public_library_.size());
            else if (role == Role::install) tile.sub = game.installation.active() ? tr(L"Instalacja") : tr(L"Ostatnio dodana");
            else if (role == Role::all) tile.sub = gamesLabel(games(game.app_id));
            else if (role == Role::glance) tile.sub = context.glance_note.empty() ? std::wstring(tr(L"Newsy i premiery")) : context.glance_note;
            else if (role == Role::companion && context.companion) { tile.caption = context.companion->name; tile.sub = context.companion->persona; }
            context.metro_tiles.push_back(std::move(tile));
        }
    }
    hubContext(context);
    if (stripsActive()) {
        context.strips = true;
        context.strips_slanted = settings_.strips_slanted;
        if (selected_ < cards_.size()) {
            const auto& game = cards_[selected_].game;
            auto& facts = context.strips_facts;
            const auto add = [&](const std::wstring& value) { if (!value.empty()) facts += (facts.empty() ? L"" : L"   ·   ") + value; };
            if (isGame(game)) {
                const auto* info = preview_.find(game);
                if (!info) info = localDetails(game);
                if (info) add(gameReleaseYear(info->release_date));
                if (const auto minutes = gamePlaytime(game, info ? info->playtime_minutes : std::nullopt); minutes && *minutes) add(formatPlaytime(*minutes));
            }
            if (isGame(game)) add(playNextReason(game));
        }
    }
    showcaseContext(context);
    if (snitchActive()) {
        context.snitch = true;
        snitchLoadAvatar();
        context.snitch_avatar = snitch_avatar_;
        context.snitch_profile_progress = snitch_profile_progress_;
        const auto local = local_time_();
        context.snitch_clock = drawer_clock::time(local, i18n::localeName());
        clock_minute_ = drawer_clock::minute(local);
        SYSTEM_POWER_STATUS power{};
        if (GetSystemPowerStatus(&power) && power.BatteryFlag != 255 && !(power.BatteryFlag & 128) && power.BatteryLifePercent <= 100) {
            context.snitch_battery = power.BatteryLifePercent;
            context.snitch_charging = (power.BatteryFlag & 8) != 0;
        }
    }
    if (glassyActive()) {
        if (settings_.glassy_clock) clock_minute_ = drawer_clock::minute(local_time_());
        fillGlassyContext(context);
    }
    if (psfiveActive()) {
        context.psfive = true;
        psfive_pill_ = {};
        if (psfiveButtons() && !appEntry(cards_[selected_].game))
            if (const auto pills = pluginPills(cards_[selected_].game); !pills.empty()) {
                const auto icon = plugins::icons::find(pills.front().badge->icon);
                const bool want = (psfive_action_ == psfive_layout::action_count || psfive_action_hover_ == psfive_layout::action_count);
                const float expand = icon == 0 ? 1.0f : ((!runtime_started_ || !settings_.screen_transitions) ? (want ? 1.0f : 0.0f) : psfive_pill_expand_);
                const float eased = expand * expand * (3.0f - 2.0f * expand);
                const float full_w = renderer_.detailPillWidth(pills.front().badge->label, icon != 0);
                const float width = icon == 0 ? full_w : std::lerp(psfive_layout::button_height, full_w, eased);
                psfive_pill_ = {pills.front().badge->label, icon, width, expand};
            }
        if (psfive_action_ >= psfiveActionCount()) psfive_action_ = psfiveActionCount() - 1;
        context.psfive_pill = psfive_pill_;
        context.psfive_action = psfiveActions() ? psfive_action_ : -1;
        context.psfive_scale = psfiveScale();
        context.psfive_hub = psfive_hub_;
        context.psfive_corner = psfive_corner_;
        context.psfive_raise = psfiveRaise();
        if (const float away = psfive_layout::hubEase(psfive_details_progress_); away > 0) { // Leaving with the logo as the details rise.
            const float t = 1.0f - away * away * (3 - 2 * away);
            context.glance_alpha *= t;
            if (context.companion) companion_view.tile_alpha *= t;
        }
        if (psfiveIntro()) {
            context.psfive_intro = psfive_layout::intro::chrome(arrived_);
            // The home widgets (Glance, her tile) come in with the top bar, after the row.
            context.glance_alpha *= context.psfive_intro;
            if (context.companion) companion_view.tile_alpha *= context.psfive_intro;
        }
        const auto tabs = psfiveTabs();
        const int tab_count = psfiveTabCount();
        for (const auto category : tabs) {
            context.psfive_tabs.push_back(category_titles_[category]);
            context.psfive_tab_glyphs.push_back(homeTabGlyph(category));
        }
        if (tab_count > static_cast<int>(tabs.size())) {
            context.psfive_tabs.push_back(category_ >= tabs.size() ? category_titles_[category_] + L"..." : tr(L"Więcej..."));
            // With the icons on, "Więcej..." is three dots (the name of an overflow category shown stays text).
            if (settings_.home_tab_icons && category_ < tabs.size()) context.psfive_tab_glyphs.push_back(L'');
        }
        context.psfive_tab = psfiveActiveTab();
        context.psfive_tab_focus = psfiveTopFocused() && psfive_top_ < tab_count ? psfive_top_ : -1;
        if (psfiveTopFocused() && psfive_top_ >= tab_count) context.psfive_top = psfive_top_ - tab_count; // An icon (a tab: it is the bold one).
        context.psfive_clock_shown = settings_.psfive_clock;
        context.psfive_dim = settings_.psfive_dim;
        context.psfive_summary_shown = settings_.psfive_summary || (context.save_resume != nullptr);
        if (psfiveSummaryShown()) context.psfive_summary = gameSummary(cards_[selected_].game);
        context.psfive_visible_tabs = psfiveVisibleTabs();
        if (settings_.psfive_clock) {
            const auto local = local_time_();
            context.psfive_clock = drawer_clock::time(local, i18n::localeName());
            clock_minute_ = drawer_clock::minute(local); // tick() repaints when this goes stale.
        }
        // Beside the library tile: how many games; beside a category's "Wszystkie": which category.
        if (selected_ < cards_.size()) {
            const auto& game = cards_[selected_].game;
            if (game.kind == GameKind::all) context.psfive_caption = gamesLabel(public_library_.size());
            else if (game.kind == GameKind::category && game.app_id < categories_.size()) {
                // A row's "Wszystkie": which category; a tile named after its category: only how many games.
                const auto& category = categories_[game.app_id];
                const auto count = gamesLabel(static_cast<size_t>(
                    std::count_if(category.games.begin(), category.games.end(), [](const Game& item) { return isGame(item); })));
                context.psfive_caption = game.name == category.title ? count : category.title + L" · " + count;
            } else if (game.kind == GameKind::platform) { // A console tile (Emulacja from the category menu): its games.
                if (const auto* games = consoleGames(game.platform)) context.psfive_caption = gamesLabel(games->size());
            } else if (isGame(game)) context.psfive_caption = playNextReason(game);
        }
        // Szczegóły pod rzędem (psfive_details.cpp): the sheet while it peeks under the buttons, shows or slides away.
        if ((psfiveDetailsShown() || psfive_details_progress_ > 0.001f || (psfive_hub_ > 0.001f && settings_.psfive_details)) && selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game)) {
            const auto& game = cards_[selected_].game;
            context.tech_badges = techBadges(game);
            if (auto own = modBadges(game); !own.empty()) { // This layout has one line of badges: the plugins' stand first in it.
                std::erase_if(own, [&](const GameBadge& badge) { return badge.mark != GameBadge::Mark::plugin || (psfive_pill_.width > 0 && badge.text == psfive_pill_.text); }); // Not what its button says already.
                context.tech_badges.insert(context.tech_badges.begin(), own.begin(), own.end());
            }
            ViewContext::PsfiveDetails details_sheet;
            details_sheet.progress = psfive_details_progress_;
            details_sheet.scroll = psfive_details_scroll_;
            details_sheet.section = std::max(0, psfive_details_);
            details_sheet.shot = psfive_shot_; details_sheet.similar = psfive_similar_;
            details_sheet.shots = psfive_shot_full_urls_.size();
            details_sheet.viewer = psfive_shot_view_ && psfiveDetailsShown();
            bool loading = false;
            const auto& info = desktopDetails(game, loading);
            details_sheet.loading = loading || psfive_shots_loading_;
            details_sheet.description = info.description;
            std::tie(details_sheet.achievements_unlocked, details_sheet.achievements_total) = psfiveAchievements();
            details_sheet.focus_glide = psfive_focus_glide_;
            details_sheet.shots_scroll = psfive_shots_scroll_; details_sheet.similar_scroll = psfive_similar_scroll_;
            details_sheet.similar_up = psfive_similar_up_;
            for (const auto card : psfiveCards()) details_sheet.cards.push_back(static_cast<int>(card));
            details_sheet.card = psfive_card_;
            details_sheet.text_view = psfive_text_view_ && psfiveDetailsShown();
            details_sheet.card_modal = psfiveDetailsShown() ? psfive_card_modal_ : 0;
            details_sheet.modal_scroll = psfive_modal_scroll_;
            details_sheet.platform = activePlatformName(game);
            {
                const auto session = sessionState(game);
                details_sheet.status = session == SessionState::running ? std::wstring(tr(L"W grze")) :
                    session == SessionState::frozen ? std::wstring(tr(L"Wstrzymana")) :
                    game.installation.active() ? installationText(game.installation) :
                    game.installed ? std::wstring(tr(L"Zainstalowana")) : std::wstring(tr(L"Do instalacji"));
            }
            if (info.playtime_minutes && *info.playtime_minutes) details_sheet.playtime = formatPlaytime(*info.playtime_minutes);
            else if (game.store_playtime_minutes) details_sheet.playtime = formatPlaytime(game.store_playtime_minutes);
            if (game.last_played) details_sheet.last_played = desktopPlayedWhen(game.last_played);
            // The details plugin's comparison (HowLongToBeat), as on Szczegóły: one Czas gry card holds both.
            if (const auto providers = plugins_.contributions("details", &game); !providers.empty()) {
                const auto* data = pluginComparison(providers.front().plugin, game);
                details_sheet.comparison = data ? data->value : plugins::TimeComparison{gameKey(game), 0, 0, 0, tr(L"Wczytywanie…")};
                details_sheet.played_seconds = pluginPlaytimeSeconds(game);
                if (details_sheet.played_seconds && *details_sheet.played_seconds) details_sheet.playtime = formatPlaytime(static_cast<uint32_t>(*details_sheet.played_seconds / 60));
            }
            details_sheet.focus_left = psfive_focus_box_[0]; details_sheet.focus_top = psfive_focus_box_[1];
            details_sheet.focus_right = psfive_focus_box_[2]; details_sheet.focus_bottom = psfive_focus_box_[3];
            details_sheet.focus_radius = std::clamp(psfive_focus_radius_.value, 0.0f, 36.0f);
            details_sheet.hover_section = psfive_details_hover_section_;
            details_sheet.hover_index = psfive_details_hover_index_;
            // As on Szczegóły: the four main facts always (a dash when unknown), the others when known.
            const auto fact = [&](const wchar_t* label, const std::wstring& value) { if (!value.empty()) details_sheet.facts.push_back({tr(label), value}); };
            const auto main_fact = [&](const wchar_t* label, const std::wstring& value) { details_sheet.facts.push_back({tr(label), value.empty() ? L"-" : value}); };
            main_fact(L"Developer", info.developer);
            main_fact(L"Wydawca", info.publisher);
            main_fact(L"Premiera", info.release_date.empty() ? std::wstring{} : game_index::releaseLabel(info.release_date, i18n::english()));
            main_fact(L"Gatunek", info.genres);
            fact(L"Gracze", info.players);
            if (info.playtime_minutes && *info.playtime_minutes) fact(L"Czas gry", formatPlaytime(*info.playtime_minutes));
            fact(L"Ocena", info.score);
            {
                std::wstring mods; // Opcje uruchamiania: the mods in its folder, HDR and logs.
                for (const auto& badge : modBadges(game)) if (badge.mark != GameBadge::Mark::plugin) mods += (mods.empty() ? L"" : L" · ") + badge.text;
                fact(L"Uruchamianie", mods);
            }
            for (const auto& similar : psfive_similar_games_) details_sheet.similar_names.push_back(similar.name);
            context.psfive_details = std::move(details_sheet);
            if (psfiveDetailsShown()) context.psfive_action = -1; // The buttons give their focus to the sheet.
        }
    }
    context.metro_light = settings_.metro_light;
    context.metro_title_corner = settings_.metro_title_corner;
    context.snitch_colour_icons = settings_.snitch_colour_icons;
    context.menu_dialog = menuDialog();
    context.menu_side = settings_.menu_side;
    context.friends_progress = std::max(friends_progress_, theme_panel_preview ? theme_.panel_shown : 0.0f);
    context.friends = &friends_;
    context.friends_loading = friends_loading_;
    if (friendTabs()) {
        context.friends_tabs.push_back(tr(L"Wszyscy"));
        for (const auto network : friend_networks_) context.friends_tabs.push_back(network == FriendNetwork::epic ? L"Epic" : friend_networks::name(network));
        context.friends_tab = friendTab();
        context.friends_tabs_focus = friends_tabs_focus_ && panel_.rail < 0;
    }
    context.friends_scroll = friends_scroll_;
    context.friends_cursor = friends_cursor_;
    context.dashboard.list = friends_list_;
    if (friends_list_ && friend_chat_.open) context.friend_chat = &friend_chat_;
    context.dashboard.focus = dashboard_tile_;
    context.dashboard.layout = dashboardLayout();
    dashboard_scroll_ = std::clamp(dashboard_scroll_, 0.0f, context.dashboard.layout.maxScroll(dashboardHeight()));
    context.dashboard.scroll = dashboard_scroll_;
    context.dashboard.editing = dashboardEditing();
    context.dashboard.grabbed = dashboard_grabbed_;
    context.dashboard.edit_seconds = static_cast<float>(GetTickCount64() - dashboard_edit_at_) / 1000;
    context.dashboard.sensors = sensors_;
    context.dashboard.discord_running = discord_running_;
    if (discordInside()) context.dashboard.discord_line = discordLine();
    if (friends_progress_ > 0.003f || friends_open_ || theme_panel_preview) {
        const auto local = local_time_();
        context.dashboard.time = drawer_clock::time(local, i18n::localeName());
        context.dashboard.date = drawer_clock::date(local, i18n::localeName());
        clock_minute_ = drawer_clock::minute(local); // tick() repaints when this goes stale.
        profileTile(context.dashboard);
        auto& board = context.dashboard;
        if (music_.active && music_.playing_index >= 0 &&
            music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
            const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
            board.media.active = true;
            board.media.playing = !music_.buffering && !audio_.soundtrackUserPaused() && !audio_.soundtrackSystemPaused() &&
                                  (!runtime_started_ || audio_.soundtrackPlaying());
            board.media.can_play_pause = true;
            board.media.can_next = music_.playing_album.tracks.size() > 1;
            board.media.can_previous = true;
            board.media.title = cur.title;
            board.media.artist = music_.playing_album.title;
            board.media.app_name = music_.playing_album.source == "steam" ? std::wstring(tr(L"Steam OST")) : std::wstring(tr(L"Soundtracki"));
        } else {
            board.media = media_;
        }
        {
            std::vector<downloads_ui::Row> rows;
            const auto games = collectDownloads(rows);
            board.downloads = static_cast<int>(rows.size());
            board.downloads_moving = static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const auto& row) { return row.moving; }));
            for (size_t i = 0; i < rows.size() && i < games.size(); ++i)
                if (rows[i].moving || board.download_title.empty()) {
                    board.download_title = games[i].name; board.download_fraction = rows[i].fraction;
                    if (rows[i].moving) break;
                }
        }
        board.controllers = connected_pads_;
        energyTile(board);
        gameTile(board.game);
        for (const auto tool : dashboardGameTools())
            board.game_tools.emplace_back(tool == drawer_page::Id::capture ? wchar_t{0xE722} : tool == drawer_page::Id::clip ? wchar_t{0xE7C8} : tool == drawer_page::Id::close ? wchar_t{0xE711} : wchar_t{0xE769},
                                          tool == drawer_page::Id::capture ? tr(L"Zrzut ekranu") : tool == drawer_page::Id::suspend ? tr(L"Wstrzymaj") : tool == drawer_page::Id::close ? tr(L"Zamknij grę") : clips_.saving ? tr(L"Zapisywanie…") : tr(L"Klip"));
        board.game_tool = dashboard_tile_ == static_cast<int>(friends_layout::dashboard::Tile::game) ? std::min(dashboard_tool_, static_cast<int>(board.game_tools.size()) - 1) : -1;
        board.game_tool_asked = drawer_page_asked_ == drawer_page::Id::close;
        board.clip_saving = clips_.saving;
        if (dashboard_tile_ >= 0 && friends_open_ && !friends_list_ && !drawer_page_ && !board.layout.items.empty() && !board.layout.find(dashboard_tile_))
            dashboard_tile_ = board.focus = board.layout.items.front().source; // Its widget is gone, as the game's once it is closed.
        board.volume = volume_initialized_ ? last_volume_.level : -1;
        board.muted = volume_initialized_ && last_volume_.muted;
        board.show_uninstalled = desktop_mode_ ? !desktopInstalledOnly() : (settings_.show_uninstalled && !(libraryControls() && library_controls_.options.installed_only));
        board.show_private = settings_.show_private;
    }
    panelContext(context);
    if (context.panel_away) context.dashboard.focus = friends_layout::dashboard::no_hit;
    context.categories = &category_titles_;
    context.category_rail = categoryRailActive();
    context.category_rail_focus = context.category_rail && category_rail_focus_;
    context.active_category = category_;
    context.category_menu_progress = context.category_rail ? 0 : category_menu_progress_;
    context.category_cursor = category_cursor_;
    context.category_highlight_y = category_highlight_y_;
    context.category_scroll = category_menu_scroll_;
    context.quick_progress = quick_progress_;
    context.quick_selected = quick_selected_;
    if (overlayGlass() && !desktop_mode_) context.overlay_glass = true; // The home's bar as the glass game bar.
    if (device_popup_ && !device_popup_->overlay) {
        context.device_popup = &*device_popup_; context.device_popup_layout = devicePopupLayout();
        if (device_popup_glide_.valid) context.device_popup_glide = device_popup_glide_.value.value;
    }
    if (theme_.open && !desktop_mode_ && theme_.bar_shown > 0.003f && !context.snitch) {
        // Dostosuj wygląd, a "Pasek dolny" option focused: the bar up in the live preview, as Home brings it,
        // the circle on the item the option switches (when it is in the bar).
        context.quick_progress = std::max(quick_progress_, theme_.bar_shown);
        const int store = static_cast<int>(context.plugin_menu.size());
        const int count = quick_menu::count(store, false, context.screenshots_bar, context.quick_bar_mask);
        quick_menu::Action wanted = quick_menu::Action::library;
        switch (themeBarItem()) {
        case quick_menu::bar_item::store: wanted = quick_menu::Action::store; break;
        case quick_menu::bar_item::downloads: wanted = quick_menu::Action::downloads; break;
        case quick_menu::bar_item::screenshots: wanted = quick_menu::Action::screenshots; break;
        case quick_menu::bar_item::controllers: wanted = quick_menu::Action::controllers; break;
        case quick_menu::bar_item::audio: wanted = quick_menu::Action::audio; break;
        case quick_menu::bar_item::music: wanted = quick_menu::Action::music; break;
        case quick_menu::bar_item::friends: wanted = quick_menu::Action::friends; break;
        case quick_menu::bar_item::widgets: wanted = quick_menu::Action::widgets; break;
        default: break;
        }
        context.quick_selected = 1; // Biblioteka when the item is off.
        for (int i = 0; i < count; ++i)
            if (quick_menu::action(i, store, false, context.screenshots_bar, context.quick_bar_mask) == wanted) { context.quick_selected = i; break; }
            else if (quick_menu::action(i, store, false, context.screenshots_bar, context.quick_bar_mask) == quick_menu::Action::more) context.quick_selected = i; // Under it.
    }
    focusContext(context);
    if (theme_.open && !desktop_mode_ && theme_.bar_shown > 0.003f && !context.snitch) context.quick_circle_x.reset(); // On the item at once.
    if (theme_.open && !desktop_mode_ && theme_.overlay_shown > 0.003f) { // Dostosuj wygląd → Nakładka: the overlay over the preview.
        context.theme_overlay = theme_.overlay_shown;
        context.theme_overlay_panel = settings_.panel_combined;
        context.theme_overlay_picture = themeOverlayPicture();
        context.overlay_glass = overlayGlass();
        context.overlay_display = overlay_display_;
    }
    if (!notifications_.empty()) {
        auto& notice = notifications_.front();
        if (notice.kind == NotificationKind::controller && notice.connected && !notice.device_id.empty()) {
            // HID battery reports may arrive just after the connection census. This only reads
            // cached Raw Input samples, so a toast never waits on device I/O in the paint loop.
            controller_input_.enrich(connected_pads_);
            launcher_state::handheldPad(connected_pads_, settings_.handheld_mode);
            const auto pad = std::find_if(connected_pads_.begin(), connected_pads_.end(), [&](const auto& item) { return item.id == notice.device_id; });
            if (pad != connected_pads_.end()) notice.battery = pad->battery;
        }
        context.notification = &notice;
    }
    context.library_filtered = libraryFilteredEmpty();
    if (volume_notice_) context.volume_notice = &*volume_notice_;
    context.volume_level = volume_initialized_ ? last_volume_.level : -1;
    context.volume_muted = volume_initialized_ && last_volume_.muted;
    context.launch_progress = launch_progress_;
    if (launchAnimationActive()) {
        const auto now = std::chrono::steady_clock::now();
        context.launch_animation_seconds = std::chrono::duration<float>(now - *launch_animation_started_).count();
        if (launch_animation_ending_) context.launch_animation_ending = std::chrono::duration<float>(now - *launch_animation_ending_).count();
        context.launch_animation_title = launch_animation_title_;
        context.launch_platform = launch_platform_;
        context.launch_centre = settings_.launch_centre; context.launch_status = settings_.launch_status;
        context.sessions = &game_sessions_;
        if (settings_.input_hints && !launch_animation_ending_) {
            context.hint_device = hintDevice();
            if (launchCancellable()) context.launch_hints.push_back({HintButton::back, tr(L"Anuluj")});
            context.launch_hints.push_back({HintButton::search, tr(L"Wróć do launchera"), L"Backspace"});
        }
        // The focused card first: its background and logo are the ones bound in the renderer.
        if (selected_ < cards_.size() && gameKey(cards_[selected_].game) == launch_artwork_key_) context.launch_artwork_index = selected_;
        else for (size_t i = 0; i < cards_.size(); ++i) if (gameKey(cards_[i].game) == launch_artwork_key_) { context.launch_artwork_index = i; break; }
    }
    if (recompOpen()) context.recomp = &recomps_.ui;
    if (emuSetupOpen()) context.emulator_setup = &emu_setup_.ui;
    if (gogInstallOpen()) {
        gog_install_ui_.can_play = (gog_install_ui_.steam ? gog_install_ui_.steam_done : gog_install_ui_.snapshot.state == gog::InstallState::completed) && installedCopy(gog_install_ui_.game);
        gog_install_ui_.speed_bps = download_telemetry_.speedFor(gameKey(gog_install_ui_.game));
        context.gog_install = &gog_install_ui_;
        const auto* art = art_.find(downloadArtTarget(gog_install_ui_.game).key());
        if (!art || !art->cover) art = art_.find(gameKey(gog_install_ui_.game));
        const auto* own = art_.find(gameKey(gog_install_ui_.game));
        renderer_.setInstallArt(gameKey(gog_install_ui_.game), !art ? nullptr : art->cover ? art->cover : art->poster, own ? own->disc : nullptr);
    }
    if (boxShown()) {
        if (selected_ < cards_.size() && isGame(cards_[selected_].game)) {
            const auto& game = cards_[selected_].game;
            big_box_.year = showcaseDate(game) / 10000;
            if (!big_box_.year) {
                const auto* info = preview_.find(game);
                if (!info) info = localDetails(game);
                if (const auto year = info ? gameReleaseYear(info->release_date) : std::wstring{}; !year.empty()) big_box_.year = std::stoi(year);
            }
        }
        context.big_box = &big_box_;
    }
    if (manual_.open || manual_.alpha > 0.003f) { context.manual = &manual_; context.hint_device = hintDevice(); }
    if (recap_.alpha > 0.003f) context.recap = &recap_;
    if (profile_.open || profile_.alpha > 0.003f) { context.profile = &profile_; context.hint_device = hintDevice(); }
    context.notifications_unread = static_cast<int>(notification_center_.unreadCount());
    context.notifications_dnd = settings_.notifications_dnd;
    context.notifications_progress = notifications_progress_;
    if (notification_center_.open || notifications_progress_ > 0.003f) { notification_center_.dnd = settings_.notifications_dnd; context.notification_center = &notification_center_; context.hint_device = hintDevice(); }
    if (whats_new_.open) context.whats_new = &whats_new_;
    if (aurelia_ui_.open) context.aurelia = &aurelia_ui_;
    else if (runtime_started_ && !desktop_mode_ && aurelia_motion_ > 0.003f && aurelia_closing_.open) context.aurelia = &aurelia_closing_; // Fading away.
    context.aurelia_motion = runtime_started_ ? aurelia_motion_ : 1.0f;
    // Dodaj / Edytuj grę (also under Edytuj metadane opened from it), or its last state while it fades away.
    if (custom_editor_.open) { context.custom_editor = &custom_editor_; context.custom_poster = custom_poster_; context.props_art = props_art_; }
    else if (runtime_started_ && editor_motion_ > 0.003f && editor_closing_.open) { context.custom_editor = &editor_closing_; context.custom_poster = editor_closing_poster_; }
    context.editor_motion = runtime_started_ ? editor_motion_ : 1.0f; // UI tests draw no frames in between: shown at once.
    // Edytuj metadane: Tryb TV's; the window's here only over Dodaj / Edytuj grę (else the window draws it, desktop.cpp).
    const bool meta_layer = !desktop_mode_ || custom_editor_.open || (editor_motion_ > 0.003f && editor_closing_.open);
    if (desktop_meta_.open && meta_layer) { context.tv_meta = &desktop_meta_; context.meta_poster = metaPoster(); }
    else if (runtime_started_ && !desktop_meta_.open && meta_motion_ > 0.003f && meta_closing_.open && meta_layer) {
        context.tv_meta = &meta_closing_; context.meta_poster = meta_closing_poster_;
    }
    if (desktop_mode_ && !meta_layer) context.meta_poster = desktop_meta_.open ? metaPoster() : meta_closing_poster_;
    context.meta_motion = runtime_started_ ? meta_motion_ : 1.0f;
    context.meta_shown = desktop_meta_.open || (meta_motion_ > 0.003f && meta_closing_.open);
    if (fileBrowserOpen()) context.file_browser = &file_browser_;
    if (color_editor_.open && settingsOpen()) context.color_editor = &color_editor_;
    screensaver::View screensaver;
    if (screensaverActive()) { screensaver = screensaverView(); context.screensaver = &screensaver; context.hint_device = hintDevice(); }
    std::optional<sign_in::View> sign_in_view;
    if (profiles_.sign_in.alpha > 0.003f && !overlay) {
        sign_in_view = signInView();
        if (!desktop_mode_) sign_in_view->clock = drawer_clock::time(local_time_(), i18n::localeName());
        context.sign_in = &*sign_in_view;
    }
    TourView tour;
    if (tour_.alpha > 0.003f) { tourView(tour); context.tour = &tour; }
    context.quick_ring_time = static_cast<float>(ambient_time_);
    if (overlay && game_overlay_) {
        context.snitch = false;
        context.guide_overlay = true;
        context.quick_ring_time = overlay_ring_time_;
        context.quick_selected = overlay_selected_;
        context.quick_progress = overlay_motion_.bar;
        context.friends_progress = overlay_motion_.drawer;
        context.guide_opacity = overlay_motion_.opacity;
        context.quick_circle_x = overlay_motion_.circle.value;
        context.overlay_glass = overlayGlass();
        context.overlay_display = overlay_display_;
        context.quick_fps_focus = overlay_fps_focus_ && overlayFpsCard();
        context.device_popup = device_popup_ && device_popup_->overlay ? &*device_popup_ : nullptr;
        if (context.device_popup) {
            context.device_popup_layout = devicePopupLayout();
            if (device_popup_glide_.valid) context.device_popup_glide = device_popup_glide_.value.value;
        }
        gameSwitcherContext(context); // Przełącz grę's list, when open.
        overlayHints(context);
        game_overlay_->renderer().paintOverlay(context);
        return;
    }
    context.trailer_fullscreen = trailer_fullscreen_;
    context.trailer_fullscreen_loading = trailer_fullscreen_loading_audio_;
    if (trailer_fullscreen_ && !cards_.empty()) {
        const auto& game = cards_[screen_ == ScreenMode::details ? 0 : std::min(selected_, cards_.size() - 1)].game;
        context.trailer_fullscreen_title = game.name;
    }
    inputHints(context);
    if (context.showcase && context.showcase_thin) for (auto& hint : context.hints) hint.label = unicode_text::lower(hint.label);
    if (friends_open_ && !desktop) context.hints_inset = (panelCombined() ? side_panel::width(true) : friends_layout::drawer_width) - 26; // Beside the panel, not over its foot.
    desktop_ui::View desktop_view; // Borrowed by the context until the frame is painted.
    desktop_ui::SheetView sheet_view;
    desktop_ui::View chrome_view;
    if (desktop) {
        desktopView(desktop_view);
        if (desktop_view.pane.game && selected_ < cards_.size()) context.save_resume = saveResumeFor(cards_[selected_].game);
        context.desktop = &desktop_view;
        context.hints.clear(); // Its own buttons say what they do; tooltips explain the rest.
        if (profileDocked()) {
            const auto dock = desktopDock();
            context.profile_dock_left = dock.left; context.profile_dock_top = dock.top;
            context.profile_dock_right = dock.right; context.profile_dock_bottom = dock.bottom;
        }
        if (friendsDocked()) {
            const auto dock = desktopDock();
            context.friends_docked = true;
            context.friends_chat_here = aurelia_active_ && aurelia_authenticated_;
            context.friends_dock_left = dock.left; context.friends_dock_top = dock.top;
            context.friends_dock_right = dock.right; context.friends_dock_bottom = dock.bottom;
        }
    }
    if (sheet) {
        desktopSheetView(sheet_view);
        if (screen_ == ScreenMode::details && !cards_.empty()) {
            sheet_view.protondb = protonDbLabel(cards_[0].game);
            hardwareView(cards_[0].game, sheet_view.hardware);
        }
        context.desktop_sheet = &sheet_view;
        if (desktop_menu_ && screen_ == ScreenMode::details) context.desktop_sheet_menu = &*desktop_menu_;
        context.hints.clear();
        if (desktopPageDocked()) { desktopChromeView(chrome_view); context.desktop_chrome = &chrome_view; }
    }
    if (embed) {
        desktopSheetView(sheet_view);
        context.desktop_embed = &sheet_view;
        context.desktop_embed_title = screen_ == ScreenMode::crop ? std::wstring(tr(L"Popraw kadr")) :
                                      screen_ == ScreenMode::plugin_page ? plugin_page_.title : std::wstring(tr(L"Urządzenia"));
        context.hints.clear();
    }
    context.pad_cursor = pad_cursor_.on;
    if (pointer_last_x_ >= 0 && !pointer_hidden_ && !pointerIdle()) {
        const float scale = std::max(0.01f, renderer_.viewport().scale);
        context.pointer = {pointer_last_x_ / scale, pointer_last_y_ / scale};
    }
    context.pad_cursor_x = pad_cursor_.x; context.pad_cursor_y = pad_cursor_.y;
    crtPoint(context.pad_cursor_x, context.pad_cursor_y); // Drawn where the CRT's bend shows it under the pointer.
    if (desktop_mode_) {
        context.desktop_window = true;
        context.desktop_dialog_hover = desktop_dialog_hover_;
        context.toast_bottom = desktop || sheet;
        // A TV screen inside the desktop window keeps the window's buttons in its corner.
        context.window_strip = !desktop && !sheet && !embed && !closing_;
        context.window_max_hover = desktop_max_hover_;
        context.window_maximized = IsZoomed(hwnd_) != FALSE;
        context.window_strip_hover = desktop_strip_hover_;
        context.window_dpi = windowDpi();
    }
#ifdef LAUNCHME_UI_TEST
    if (context_for_test_) context_for_test_(context);
#endif
    // Store games still arriving: "loading" rather than "no games" while nothing is shown yet.
    // Start-up (startupHold): the cards wait behind the loading state until the libraries are in.
    renderer_.setUploadBudget(target_hz_ ? target_hz_ : 60, std::chrono::steady_clock::now() - last_input_ < std::chrono::milliseconds(250));
    // A new category's tiles on their way in: only as drawn.
    const auto [slide_x, slide_y] = slideShift();
    const auto shift = [&](float sign) { for (auto& card : cards_) { card.x += slide_x * sign; card.y += slide_y * sign; } };
    if (slide_x || slide_y) shift(1);
    renderer_.paint(cards_, selected_, scanning_ || (cards_.empty() && libraryLoading()) || startup_hold_, ambient_time_, detail_, context);
    if (slide_x || slide_y) shift(-1);
    if (screenshotsOpen()) pumpScreenshotThumbnails(); // The tiles just drawn come first.
    if (recap_film_) recapFilmPainted();
    if (closing_ && exit_progress_ >= 1) exit_black_painted_ = true;
    profiler_.frame(renderer_.timing());
    if (!scanning_ && !cards_.empty() && screen_ == ScreenMode::shelves) profiler_.startup(FrameProfiler::Startup::first_shelf);
}

bool Launcher::deferPaint() {
    if (frame_painting_ || size_move_ || closing_ || !hwnd_) return false;
    // Frames still run when the last tick is recent (2.5 frame periods, at least 50 ms); a modal
    // loop (menu, dialog, the system's own move/size loop) stops them and paints on its own.
    const auto period = static_cast<ULONGLONG>(2500 / std::max(1, target_hz_));
    if (GetTickCount64() - last_tick_ms_ > std::max<ULONGLONG>(50, period)) return false;
    paint_deferred_ = true;
    return true;
}

void Launcher::updateFrame() {
    const HWND window = frameWindow();
    if (paint_deferred_) { paint_deferred_ = false; InvalidateRect(hwnd_, nullptr, FALSE); }
    if (IsIconic(window)) return;
    frame_painting_ = true;
    UpdateWindow(window);
    frame_painting_ = false;
}

void Launcher::togglePerformance() {
    profiler_.toggle(); renderer_.profile(profiler_.enabled());
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::toggleLauncherFps() {
    profiler_.toggleFps(); renderer_.profile(profiler_.enabled());
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::showNotification(NotificationKind kind, std::wstring title,
                                std::wstring subtitle, float level, NoticeTarget target) {
    if (kind == NotificationKind::volume) { showVolume(level, false); return false; }
    if (kind == NotificationKind::error) diagnostics::log("error", title + (subtitle.empty() ? std::wstring{} : L" - " + subtitle));
    // Closed into the tray (a game started from the icon's menu, say): an error shows by the icon too.
    if (kind == NotificationKind::error && tray_closed_) trayBalloon(title, subtitle);
    // Archive into Notification Center; Do Not Disturb suppresses non-error popups while playing.
    const bool dnd_suppressed = settings_.notifications_dnd && anyActiveSession() && kind != NotificationKind::error;
    // An icon does not imply a durable event. Routine confirmations, intermediate download
    // stages and device changes expire with their toast. Background results opt into history.
    if (target.action == NoticeTarget::Action::automatic)
        target.action = kind == NotificationKind::error ? NoticeTarget::Action::history : NoticeTarget::Action::temporary;
    if (target.action != NoticeTarget::Action::temporary) {
        target.account = account_;
        recordNotification(kind, title, subtitle, dnd_suppressed, std::move(target));
    }
    if (dnd_suppressed) { InvalidateRect(hwnd_, nullptr, FALSE); return false; }
    // The same message already waiting (e.g. a save retried every frame) is not queued twice.
    const bool queued = std::any_of(notifications_.begin(), notifications_.end(), [&](const Notification& notice) {
        return notice.kind == kind && notice.title == title && notice.subtitle == subtitle;
    });
    if (queued && kind != NotificationKind::controller && kind != NotificationKind::headphones && kind != NotificationKind::download) return false;
    audio_.toast();
    if (notifications_.size() >= 64 || (notifications_.size() >= 3 && kind != NotificationKind::download &&
        std::none_of(notifications_.begin(), notifications_.end(), [](const auto& n) { return n.kind == NotificationKind::download; }))) {
        // A full queue drops the oldest plain toast first, so an error is not lost to later news.
        const auto plain = std::find_if(notifications_.begin(), notifications_.end(),
            [](const Notification& notice) { return notice.kind != NotificationKind::error; });
        notifications_.erase(plain != notifications_.end() ? plain : notifications_.begin());
    }
    notifications_.push_back(Notification{kind, std::move(title), std::move(subtitle), level, 0});
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::pollVolume() {
    // The worker owns the 120 ms cadence; consume on the next frame rather than
    // adding a second polling interval to the hardware volume-key response.
    const auto snapshot = volume_monitor_.take();
    if (!snapshot) return;
    const auto& volume = *snapshot;
    if (volume_initialized_ &&
        (std::abs(volume.level - last_volume_.level) >= 0.007f || volume.muted != last_volume_.muted)) {
        showVolume(volume.level, volume.muted);
    }
    last_volume_ = volume;
    volume_initialized_ = true;
}

void Launcher::resize() {
    renderer_.resize();
    if (friends_open_) { dashboardEnsureVisible(); drawerPageBuild(); drawer_glide_.valid = false; }
    if (artworkOpen()) requestArtworkThumbnails();
    else if (settingsOpen()) ensureSettingVisible();
    else requestVisibleArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::toggleFullscreen() {
    if (desktop_mode_) { toggleMaximized(); return; } // F11 in the desktop window (Tryb TV keeps its setting).
    fullscreen_ = !fullscreen_;
    if (fullscreen_) {
        GetWindowRect(hwnd_, &previous_rect_);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT& r = monitor.rcMonitor;
        SetWindowPos(hwnd_, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_OVERLAPPEDWINDOW);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor);
        const auto& work = monitor.rcWork;
        const LONG width = std::min(std::max<LONG>(640, previous_rect_.right - previous_rect_.left), work.right - work.left);
        const LONG height = std::min(std::max<LONG>(480, previous_rect_.bottom - previous_rect_.top), work.bottom - work.top);
        const LONG x = std::clamp(previous_rect_.left, work.left, work.right - width);
        const LONG y = std::clamp(previous_rect_.top, work.top, work.bottom - height);
        previous_rect_ = {x, y, x + width, y + height};
        const RECT& r = previous_rect_;
        SetWindowPos(hwnd_, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    settings_.windowed = !fullscreen_;
    settings_dirty_ = true; settings_save_failed_ = false; settings_edited_ = std::chrono::steady_clock::now();
    if (settingsOpen()) buildSettingsRows();
}

void Launcher::focusRegained() {
    if (closing_) return;
    // Steam and the PC stores are not rescanned here: their workers follow the files and
    // registry keys they read (ChangeWatch) and rescan exactly when those change.
    pokeRunningScan(); // A game may have been started (or closed) while the launcher was in the background.
    refreshCustomGames(); // A drive with user-added games may have been (dis)connected.
    if (settings_.emulation_source == AppSettings::EmulationSource::roms && !rom_scanning_) startRomScan(); // ROMs added meanwhile.
}
