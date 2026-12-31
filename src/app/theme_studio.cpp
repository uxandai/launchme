// Settings → Interfejs → Dostosuj wygląd: the theme studio (src/ui/theme_studio.hpp). Every choice is
// applied to the running launcher at once through the settings' own handlers, so the screen behind and
// the preview on the right are the real thing; Cofnij restores the look the studio was opened with.
// The options themselves are theme_options.cpp, the Style tab (ready-made and saved looks) theme_looks.cpp.
#include "launcher.hpp"
#include "layout_options.hpp"
#include "../platform/theme_preset.hpp"
#include "../platform/flac.hpp"
#include "../platform/sound_cues.hpp"
#include "../platform/sound_packs.hpp"
#include "../platform/music_themes.hpp"
#include "../ui/quick_menu.hpp"
#include "../ui/ui_motion.hpp"

using namespace settings_ui;

bool Launcher::themeStudioOpen() const { return theme_.open; }

void Launcher::themeStudio(bool open) {
    auto& state = theme_;
    if (open == state.open) return;
    if (open) {
        if (gameOverlayOpen()) return;
        const bool from_settings = settingsOpen() && !desktop_mode_;
        if (from_settings) { saveSettings(); showCategory(category_); } // The real home behind the studio is its preview.
        // From Zasilanie or the drawer (Tryb TV): the home behind it, whatever screen was open.
        else if (!desktop_mode_ && !glassyActive() && screen_ != ScreenMode::shelves) showCategory(category_);
        state = {};
        state.open = true;
        state.tab = static_cast<int>(theme_ui::Tab::looks);
        state.tab_pos = static_cast<float>(state.tab);
        state.bar = true;
        state.item = theme_ui::State::first_saved;
        state.from_settings = from_settings;
        theme_backup_ = settings_;
        themeListLooks();
        if (state.saved.empty()) state.item = theme_ui::State::undo_item;
        themeBuildOptions();
        themeRefreshActive();
        closeKeyboard(); cancelEnterHold(); cancelTabHold();
        audio_.context();
    } else {
        themeTouch(); // The home leaves with its focus where it was.
        if (state.example != 0 && !desktop_mode_) { state.example = 0; themeApplyExample(); }
        const bool to_desktop = state.from_desktop, back_to_settings = state.from_settings || to_desktop;
        const int back_category = state.back_category;
        const Id back_row = state.back_row;
        state = {};
        saveSettings();
        audio_.navigate();
        if (back_to_settings) { // Back to Interfejs on the studio's own row, or to the row that opened it.
            auto search = std::exchange(settings_search_return_, std::nullopt);
            if (to_desktop || (search && search->desktop)) setDesktopMode(true);
            openSettings();
            if (search && search->desktop == desktop_mode_) {
                settings_search_return_ = std::move(search);
                if (restoreSettingsSearch()) return;
            }
            settings_state_.selectCategory(back_category >= 0 ? back_category : 0); buildSettingsRows();
            revealSetting(back_row);
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeBuildOptions() {
    auto& state = theme_;
    auto options = themeOptions(state.current(), state.advanced[static_cast<size_t>(state.tab)], desktop_mode_);
    for (auto& o : options) { // What is drawn glides from where the same option stood.
        o.on_shown = o.on ? 1.0f : 0.0f; o.level_shown = o.level;
        for (const auto& before : state.options)
            if (before.id == o.id && before.kind == o.kind) { o.on_shown = before.on_shown; o.level_shown = before.level_shown; break; }
    }
    {
        const auto view = dialogViewport();
        const theme_ui::Layout layout{view.width, view.height};
        for (auto& o : options) {
            o.strip_shown = layout.stripTarget(o);
            for (const auto& before : state.options)
                if (before.id == o.id && before.kind == o.kind) { o.strip_shown = before.strip_shown; break; }
        }
    }
    state.options = std::move(options);
    state.layout = static_cast<int>(settings_.home_layout);
    const int count = static_cast<int>(state.options.size());
    state.row = std::clamp(state.row, 0, std::max(0, count - 1));
    if (count && state.options[static_cast<size_t>(state.row)].kind == theme_ui::Kind::cards)
        state.card = state.options[static_cast<size_t>(state.row)].current;
}

void Launcher::themeEnsureVisible() {
    auto& state = theme_;
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    if (state.current() == theme_ui::Tab::looks) { // The focused row of Wyglądy.
        const float top = layout.lookTop(state.item, state.builtins), bottom = top + (state.item < theme_ui::State::first_saved ? layout.row_h : layout.look_h) + layout.bottom_pad, room = layout.list().bottom - layout.list().top;
        if (top < state.scroll) state.scroll = top;
        else if (bottom > state.scroll + room) state.scroll = bottom - room;
        state.scroll = std::clamp(state.scroll, 0.0f, layout.scrollLimit(state));
        return;
    }
    if (state.options.empty()) { state.scroll = 0; return; }
    const int row = std::clamp(state.row, 0, static_cast<int>(state.options.size()) - 1);
    const auto& option = state.options[static_cast<size_t>(row)];
    const float y = layout.optionTop(state.options, row);
    const float top = y - layout.headingHeight(option), bottom = y + layout.optionHeight(option) + layout.bottom_pad;
    const float room = layout.list().bottom - layout.list().top;
    if (top < state.scroll) state.scroll = top;
    else if (bottom > state.scroll + room) state.scroll = bottom - room;
    state.scroll = std::clamp(state.scroll, 0.0f, layout.maxScroll(state.options));
}

void Launcher::themeLoadAudio() {
    ui_sound_packs_.clear();
    for (const auto& pack : sound_packs::list(sound_packs::root(userConfigDirectory()))) ui_sound_packs_.push_back(pack.name);
    sound_files_ = soundFolderFiles(settings_.sound_folder);
}

void Launcher::themeSetTab(int tab) {
    auto& state = theme_;
    tab = std::clamp(tab, 0, theme_ui::tab_count - 1);
    if (tab == state.tab) { navigationBoundary(); return; }
    state.tab = tab; state.tab_fade = 0; state.row = 0; state.card = 0; state.scroll = 0; state.shown_scroll = 0; state.bar = state.current() == theme_ui::Tab::looks;
    state.item = (state.bar && !state.saved.empty()) ? theme_ui::State::first_saved : theme_ui::State::undo_item;
    state.naming = false; state.delete_armed = false; state.status.clear();
    if (state.current() == theme_ui::Tab::audio) themeLoadAudio();
    themeBuildOptions();
    themeSyncExample();
    // The overlay's preview shows the mode of the display the launcher is on.
    if (state.current() == theme_ui::Tab::bar) overlay_display_ = display_mode::query(hwnd_).value_or(display_mode::Info{});
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A card chosen, a switch flipped, a slider moved: applied to the launcher, the options drawn again.
void Launcher::themeChooseCard(int option, int card) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto& o = state.options[static_cast<size_t>(option)];
    if (o.locked || o.kind != theme_ui::Kind::cards || card < 0 || card >= static_cast<int>(o.cards.size()) ||
        card == o.current) {
        if (!o.locked && o.id == Id::ui_sound && card == o.current) audio_.navigate(true);
        return;
    }
    const Id id = o.id;
    if (id == Id::home_layout) setHomeLayout(card);
    else if (id == Id::xmb_achievements) {
        settings_.xmb_achievements = card == 2;
        if (card != 2) settings_.xmb_platform_badge = card == 1;
        settingsChanged();
    } else if (id == Id::flix_summary) {
        settings_.flix_summary = card;
        settingsChanged();
    } else if (id >= Id::flix_field1 && id <= Id::flix_field4) {
        auto& fields = settings_.flix_fields;
        auto& field = fields[static_cast<int>(id) - static_cast<int>(Id::flix_field1)];
        if (card) for (auto& other : fields) if (other == card) other = field;
        field = card;
        settingsChanged();
    }
    else if (id == Id::panel_mode || id == Id::details_mode) settingsPicture(id, card);
    else if (id == Id::theme_focus_preset) {
        const bool reduced = settings_.less_motion != 0;
        if (reduced) setLessMotion(false);
        settings_.glow_level = .7f * card;
        settings_.glow_pulse = card == 2;
        settings_.glow_trace = card == 1;
        settings_.cover_art_glow = card == 2;
        settings_.glass_sweep = card != 0;
        settings_.focus_spring = card != 0;
        if (reduced) setLessMotion(true);
        settingsChanged();
    } else if (id == Id::theme_glass_preset) {
        if (card == 0) { settings_.glass = 0.0f; settings_.drawer.opacity = 0.94f; settings_.drawer.fade_fraction = 0.18f; }
        else if (card == 1) { settings_.glass = 0.65f; settings_.drawer.opacity = 0.80f; settings_.drawer.fade_fraction = 0.30f; }
        else { settings_.glass = 0.95f; settings_.drawer.opacity = 0.62f; settings_.drawer.fade_fraction = 0.42f; }
        settingsChanged();
    } else if (id == Id::theme_transition_mode) {
        settings_.screen_transitions = card > 0;
        settings_.screen_bend = card == 2;
        if (!card) screen_transition_ = 1.0f; // One under way ends with it.
        settingsChanged();
    } else if (id == Id::theme_backdrop_preset) {
        if (card == 0) {
            settings_.hide_home_game_background = false;
            settings_.hide_details_game_background = false;
            settings_.artwork_clarity = 0.78f;
        } else if (card == 1) {
            settings_.hide_home_game_background = false;
            settings_.hide_details_game_background = false;
            settings_.artwork_clarity = 0.45f;
        } else {
            settings_.hide_home_game_background = true;
            settings_.hide_details_game_background = true;
        }
        settingsChanged();
    } else if (id == Id::input_hints) {
        settings_.hint_glyphs = static_cast<AppSettings::HintGlyphs>(card);
        settingsChanged();
    } else if (id == Id::theme_hints_preset) {
        settings_.input_hints = card > 0;
        if (card == 1) settings_.hints_clean = true;
        else if (card == 2) settings_.hints_clean = false;
        settingsChanged();
    }
    else if (id == Id::crt_mask) { settings_.crt_mask = std::clamp(card, 0, crt_view::mask_count - 1); settingsChanged(); }
    else if (id == Id::background_grid_style) { // Brak first: no grid; a pattern brings it back.
        if (card == 0) settings_.background_grid = 0;
        else {
            settings_.background_grid_style = static_cast<AppSettings::GridStyle>(std::clamp(card - 1, 0, 2));
            if (settings_.background_grid <= 0.001f) settings_.background_grid = 0.5f;
        }
        settingsChanged();
    }
    else {
        // The rest go through the settings' own choice handler.
        Row row{id, Control::choice, o.title, {}};
        for (const auto& c : o.cards) row.choices.push_back({c.label, c.color});
        row.choice = card;
        const int keep = settings_state_.choice;
        settings_state_.choice = card;
        if (id == Id::font) row.choices[static_cast<size_t>(card)].label = fonts[static_cast<size_t>(card)];
        settingsChoose(row);
        settings_state_.choice = keep;
    }
    state.active = -1;
    if (state.current() == theme_ui::Tab::layout || id == Id::tile_shape) themeRefreshHome(id == Id::home_layout); // Only another layout goes through black.
    themeBuildOptions();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeToggle(int option) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto& o = state.options[static_cast<size_t>(option)];
    if (o.kind != theme_ui::Kind::toggle) return;
    if (o.locked) { navigationBoundary(); return; }
    Row row{o.id, Control::toggle, o.title, {}};
    settingsToggle(row);
    state.active = -1;
    if (state.current() == theme_ui::Tab::layout) themeRefreshHome(false);
    themeBuildOptions();
    // A variant can hide options above its own switch. Keep A/Enter on that switch.
    if (row.id == Id::mist_top) {
        for (size_t i = 0; i < state.options.size(); ++i)
            if (state.options[i].id == row.id) { state.row = static_cast<int>(i); break; }
    }
    themeEnsureVisible(); // Options may appear or go.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// One press of an arrow, − or +: the next of a slider's own steps, or a twentieth of it.
float Launcher::themeSliderStep(int option) const {
    const int steps = sizeSteps(theme_.options[static_cast<size_t>(option)].id);
    return steps > 1 ? 1.0f / static_cast<float>(steps - 1) : 0.05f;
}

void Launcher::themeSetLevel(int option, float level) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto id = state.options[static_cast<size_t>(option)].id;
    level = std::clamp(level, 0.0f, 1.0f);
    switch (id) {
    case Id::music: settings_.music_volume = std::round(level * 40) / 100.f; break;
    case Id::ui_volume: settings_.ui_volume = static_cast<int>(std::round(level * 20)) * 5; break;
    case Id::glass: settings_.glass = std::round(level * 20) / 20.0f; break;
    case Id::glass_colour_level: settings_.glass_rgb_level = std::max(0.05f, std::round(level * 20) / 20.0f); break;
    case Id::psfive_dim: settings_.psfive_dim = std::round(level * 20) / 20.0f; break;
    case Id::glassy_dim: settings_.glassy_dim = std::round(level * 20) / 20.0f; break;
    case Id::artwork_clarity: settings_.artwork_clarity = std::round(level * 20) / 20.0f; break;
    case Id::artwork_zoom: settings_.artwork_zoom = artworkZoomAt(level); break;
    case Id::background_grid: settings_.background_grid = std::round(level * 20) / 20.0f; break;
    case Id::glow_level: settings_.glow_level = std::round(level * 20) / 10.0f; break;
    case Id::xmb_size: settings_.xmb_size = tileSizeAt(level); break;
    case Id::flix_size: settings_.flix_size = tileSizeAt(level); break;
    case Id::psfive_size: settings_.psfive_size = tileSizeAt(level); break;
    case Id::shelves_size: settings_.shelves_size = tileSizeAt(level); break;
    case Id::shelves_lift: settings_.shelves_lift = liftAt(level); break;
    case Id::opacity: settings_.drawer.opacity = std::round(level * 98) / 100.0f; break;
    case Id::fade: settings_.drawer.fade_fraction = (6 + std::round(level * 69)) / 100.0f; break;
    case Id::crt_warp_x: settings_.crt_warp_x = std::round(level * 20) / 20.0f; break;
    case Id::crt_warp_y: settings_.crt_warp_y = std::round(level * 20) / 20.0f; break;
    case Id::crt_scanlines: settings_.crt_scanlines = std::round(level * 20) / 20.0f; break;
    case Id::crt_mask_level: settings_.crt_mask_level = std::round(level * 20) / 20.0f; break;
    case Id::crt_glow: settings_.crt_glow = std::round(level * 20) / 20.0f; break;
    case Id::crt_phosphor: settings_.crt_phosphor = std::round(level * 20) / 20.0f; break;
    default: return;
    }
    settingsChanged();
    if (id == Id::ui_volume) audio_.navigate(true);
    state.active = -1;
    themeBuildOptions();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeAction(int option) {
    auto& state = theme_;
    if (option < 0 || option >= static_cast<int>(state.options.size())) return;
    const auto id = state.options[static_cast<size_t>(option)].id;
    Row row{id, Control::action, {}, {}};
    if (id == Id::theme_music_file) {
        themeTouch();
        state.resume = true; state.open = false;
        pickMusicFile();
        return;
    }
    if (id == Id::sound_themes && categoryOpen(static_cast<int>(settings_ui::Category::audio))) {
        themeTouch();
        state.resume = true; state.open = false;
        auto origin = std::exchange(settings_search_return_, std::nullopt);
        openSettings();
        settings_search_return_ = std::move(origin);
        settings_state_.selectCategory(static_cast<int>(settings_ui::Category::audio));
        buildSettingsRows();
        openSettingsPage(Page::sound_themes);
        settings_page_exits_ = true;
        return;
    }
    if ((id == Id::wallpaper_pick || id == Id::boot_video_pick) && !desktop_mode_) { // The picker is a screen of its own: the studio waits and comes back.
        themeTouch();
        state.resume = true; state.open = false;
        if (id == Id::boot_video_pick) openBootVideoBrowser();
        else openWallpaperBrowser();
        if (screen_ != ScreenMode::artwork) { state.resume = false; state.open = true; }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == Id::layout_reset) {
        themeResetTab();
        settingsChanged();
        themeRefreshActive(); // The look in use may be none of the saved ones now, or one of them again.
        prefetchPosters();
        themeRefreshHome(false);
        themeBuildOptions();
        themeEnsureVisible();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id == Id::boot_video_preview) {
        previewBootVideo();
        return;
    }
    if (id == Id::wallpaper_pick || id == Id::boot_video_pick) {
        themeStudio(false);
        settingsExtraActivate(row);
        return;
    }
    settingsExtraActivate(row);
    state.active = -1;
    themeBuildOptions();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The appearance of `look` over the running launcher: layout through its own switch (it rebuilds the screen).
void Launcher::themeApplyLook(const AppSettings& look) {
    const auto layout = look.home_layout, previous = settings_.home_layout;
    const bool reduced = settings_.less_motion != 0;
    const bool music = look.music_theme != settings_.music_theme || look.music_file != settings_.music_file ||
                       look.music_path != settings_.music_path;
    const bool sounds = look.ui_sound != settings_.ui_sound || look.ui_sound_pack != settings_.ui_sound_pack;
    const bool toast = sounds || look.toast_sound != settings_.toast_sound;
    theme_preset::copyLook(look, settings_);
    settings_.handheld_panel = false; // The look's own panel, whatever the handheld mode had put there.
    if (reduced) setLessMotion(true);
    settings_.home_layout = previous;
    applyWallpaper();
    setHomeLayout(static_cast<int>(layout));
    xmb_slots_ = ~uint64_t{0};
    settingsChanged(true);
    if (music) requestMusic();
    if (sounds) requestSound(SoundCue::navigation, settings_.ui_sound, true);
    if (toast) requestSound(SoundCue::toast, settings_.toast_sound, false);
    prefetchPosters();
    themeRefreshHome(layout != previous);
}

// Tapeta / Wideo startowe bin: clears the active item.
void Launcher::themeClearWallpaper() {
    auto& state = theme_;
    if (state.row >= 0 && state.row < static_cast<int>(state.options.size()) &&
        state.options[static_cast<size_t>(state.row)].id == Id::boot_video_pick) {
        clearBootVideo();
    } else {
        Row row{Id::wallpaper_clear, Control::action, {}, {}};
        settingsExtraActivate(row);
        audio_.context();
    }
    state.active = -1; state.card = 0;
    themeBuildOptions();
    themeEnsureVisible();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The home behind the preview built again after a change of the layout or of what it shows (the settings do
// that on leaving). The preview comes back from black instead of the tiles flying about.
void Launcher::themeRefreshHome(bool black) {
    if (desktop_mode_ || categories_.empty()) return;
    const auto focused = !black && selected_ < cards_.size() && isGame(cards_[selected_].game) ?
        gameKey(cards_[selected_].game) : std::string{};
    const size_t category = category_;
    buildShelves();
    if (focused.empty() || theme_.example != 0 || category >= categories_.size()) themeApplyExample();
    else {
        showCategory(category);
        for (size_t i = 0; i < cards_.size(); ++i)
            if (gameKey(cards_[i].game) == focused) { focusCard(i); break; }
        theme_.idle = 0;
        theme_.demoing = false;
    }
    if (black) theme_.scene_in = 0;
}

// What the preview shows suits the option in focus: a collection's row for "Kafel „Wszystkie”", the end of the
// first row for the home's own tiles, the library for fonts, the tile without art for the wallpaper; the home otherwise.
int Launcher::themeWantedExample() const {
    const auto& state = theme_;
    if (state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return 0;
    const auto id = state.options[static_cast<size_t>(state.row)].id;
    if (id == Id::wallpaper_pick || id == Id::wallpaper_tiles ||
        id == Id::wallpaper_menus || id == Id::wallpaper_artwork) return 4; // Custom wallpaper shows behind a tile without art.
    if (id == Id::shelves_category_all || id == Id::flix_category_all) return 1;
    if (id == Id::home_tiles || id == Id::add_game_tile || id == Id::stores_tile || id == Id::screenshots_tile || id == Id::glance_tile || id == Id::music_tile) return 3;
    return (id == Id::font || id == Id::tv_text) ? 2 : 0;
}

void Launcher::themeSyncExample() {
    if (desktop_mode_ || !theme_.open) return;
    const int want = themeWantedExample();
    if (want == theme_.example) return;
    theme_.example = want;
    themeApplyExample();
}

void Launcher::themeApplyExample() {
    if (desktop_mode_ || categories_.empty()) return;
    dismissMenu();
    size_t row = 0;
    if (theme_.example == 1)
        for (size_t i = 1; i < categories_.size(); ++i)
            if (std::any_of(categories_[i].games.begin(), categories_[i].games.end(), [](const Game& game) { return isGame(game); })) { row = i; break; }
    if (theme_.example == 2 && !public_library_.empty()) { showCategory(0); openLibrary(); return; }
    showCategory(row);
    if (theme_.example == 3 && !cards_.empty()) focusCard(cards_.size() - 1);
    if (theme_.example == 4 && !cards_.empty()) { // Wszystkie gry has no art: the wallpaper (a picture or a video) is its background.
        size_t tile = cards_.size() - 1;
        for (size_t i = 0; i < cards_.size(); ++i) if (cards_[i].game.kind == GameKind::all) { tile = i; break; }
        focusCard(tile);
    }
    theme_.idle = 0; theme_.demoing = false;
}

void Launcher::themeStudioKey(WPARAM key, bool repeated) {
    auto& state = theme_;
    if (!state.open) return;
    themeTouch();
    if (state.naming) {
        if (key == VK_ESCAPE) { state.naming = false; audio_.navigate(); }
        else if (key == VK_RETURN) { if (!repeated) themeSaveLook(); return; }
        else if (key == VK_BACK) { if (!state.name.empty()) state.name.pop_back(); }
        else return;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (key != VK_DELETE) state.delete_armed = false;
    state.hover = {};
    const int count = static_cast<int>(state.options.size());
    const auto changed = [&] { themeSyncExample(); audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); };
    switch (key) {
    case VK_ESCAPE: case VK_BACK: if (!repeated) themeStudio(false); return;
    case VK_PRIOR: case 'Q': themeSetTab(state.tab - 1); return;
    case VK_NEXT: case 'E': themeSetTab(state.tab + 1); return;
    case VK_UP:
        if (state.bar) { // Wyglądy: back up the rows.
            if (state.item < theme_ui::State::first_saved) { navigationBoundary(); return; }
            state.item = state.item == theme_ui::State::first_saved ? theme_ui::State::save_item : state.item - 1;
            themeEnsureVisible(); changed();
        } else if (state.row > 0) {
            --state.row;
            const auto& o = state.options[static_cast<size_t>(state.row)];
            state.card = o.kind == theme_ui::Kind::cards ? o.current : 0;
            themeEnsureVisible(); changed();
        } else navigationBoundary();
        return;
    case VK_DOWN:
        if (state.bar) {
            if (state.item < theme_ui::State::first_saved && state.saved.empty()) { navigationBoundary(); return; }
            if (state.item < theme_ui::State::first_saved) state.item = theme_ui::State::first_saved;
            else if (state.item + 1 < state.items()) ++state.item;
            else { navigationBoundary(); return; }
            themeEnsureVisible(); changed();
        } else if (state.row + 1 < count) {
            ++state.row;
            const auto& o = state.options[static_cast<size_t>(state.row)];
            state.card = o.kind == theme_ui::Kind::cards ? o.current : 0;
            themeEnsureVisible(); changed();
        } else navigationBoundary(); // The preview is not part of the navigation: nothing below the last option.
        return;
    case VK_LEFT: case VK_RIGHT: {
        const int step = key == VK_LEFT ? -1 : 1;
        if (state.bar) {
            const int next = std::clamp(state.item + step, 0, theme_ui::State::save_item); // Cofnij and Zapisz side by side.
            if (state.item >= theme_ui::State::first_saved || next == state.item) { navigationBoundary(); return; }
            state.item = next; changed();
            return;
        }
        if (!count) return;
        const auto& o = state.options[static_cast<size_t>(state.row)];
        if (o.kind == theme_ui::Kind::cards) {
            const int next = std::clamp(o.current + step, 0, static_cast<int>(o.cards.size()) - 1);
            if (next == o.current) { navigationBoundary(); return; }
            state.card = next;
            const bool preview = o.id == Id::ui_sound;
            themeChooseCard(state.row, next);
            if (!preview) audio_.navigate();
        } else if (o.kind == theme_ui::Kind::toggle) {
            if (o.on == (step > 0)) { navigationBoundary(); return; }
            themeToggle(state.row);
        } else if (o.kind == theme_ui::Kind::slider) {
            const float next = std::clamp(o.level + step * themeSliderStep(state.row), 0.0f, 1.0f);
            if (next == o.level) { navigationBoundary(); return; }
            const bool preview = o.id == Id::ui_volume;
            themeSetLevel(state.row, next);
            if (!preview) audio_.navigate();
        } else if (o.kind == theme_ui::Kind::fold) {
            const bool want = step > 0;
            auto& open = state.advanced[static_cast<size_t>(std::clamp(state.tab, 0, theme_ui::tab_count - 1))];
            if (open == want) { navigationBoundary(); return; }
            open = want;
            themeBuildOptions(); themeEnsureVisible(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (o.kind == theme_ui::Kind::action && o.trash) { // The bin is left of the button.
            const int next = step < 0 ? 1 : 0;
            if (next == state.card) { navigationBoundary(); return; }
            state.card = next; changed();
        } else navigationBoundary();
        return;
    }
    case VK_RETURN: case VK_SPACE:
        if (repeated) return;
        if (state.bar) { themeActivateBar(); return; }
        if (count) {
            const auto kind = state.options[static_cast<size_t>(state.row)].kind;
            if (kind == theme_ui::Kind::cards && state.options[static_cast<size_t>(state.row)].id == Id::ui_sound)
                audio_.navigate(true);
            else if (kind == theme_ui::Kind::toggle) { themeToggle(state.row); audio_.context(); }
            else if (kind == theme_ui::Kind::fold) {
                auto& open = state.advanced[static_cast<size_t>(std::clamp(state.tab, 0, theme_ui::tab_count - 1))];
                open = !open;
                themeBuildOptions(); themeEnsureVisible(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
            }
            else if (kind == theme_ui::Kind::action) { if (state.card == 1 && state.options[static_cast<size_t>(state.row)].trash) themeClearWallpaper(); else themeAction(state.row); }
        }
        return;
    case VK_DELETE:
        if (!state.bar && count && state.options[static_cast<size_t>(state.row)].trash) { themeClearWallpaper(); return; }
        if (state.bar && state.item >= theme_ui::State::first_saved) themeDeleteLook(state.item - theme_ui::State::first_saved);
        return;
    case VK_HOME: case VK_END:
        if (!count || state.bar) return;
        state.row = key == VK_HOME ? 0 : count - 1;
        { const auto& o = state.options[static_cast<size_t>(state.row)]; state.card = o.kind == theme_ui::Kind::cards ? o.current : 0; }
        themeEnsureVisible(); changed();
        return;
    default: return;
    }
}

void Launcher::themeStudioChar(wchar_t ch) {
    auto& state = theme_;
    if (!state.open || !state.naming) return;
    if (ch < 32 || ch == 127 || state.name.size() >= 40 || std::wstring_view(L"<>:\"/\\|?*").find(ch) != std::wstring_view::npos) return;
    state.name.push_back(ch);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeStudioWheel(float amount) {
    auto& state = theme_;
    if (!state.open) return;
    themeTouch();
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    state.scroll = std::clamp(state.scroll + amount, 0.0f, layout.scrollLimit(state));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A press: the thing under the pointer. Sliders follow the pointer until it is released (themeStudioDrag).
void Launcher::themeStudioClick(float x, float y) {
    auto& state = theme_;
    themeTouch();
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto hit = layout.hit(state, x, y);
    state.pressed = hit;
    using H = theme_ui::Hit;
    if (hit.kind >= H::option && hit.kind <= H::fold) { state.bar = false; state.row = hit.index; themeSyncExample(); }
    switch (hit.kind) {
    case H::close: themeStudio(false); return;
    case H::tab: themeSetTab(hit.index); return;
    case H::card: {
        state.bar = false; state.row = hit.index; state.card = hit.slot;
        const bool preview = state.options[static_cast<size_t>(hit.index)].id == Id::ui_sound;
        themeChooseCard(hit.index, hit.slot);
        if (!preview) audio_.navigate();
        return;
    }
    case H::toggle: state.bar = false; state.row = hit.index; themeToggle(hit.index); audio_.context(); return;
    case H::minus: case H::plus: {
        state.bar = false; state.row = hit.index;
        const bool preview = state.options[static_cast<size_t>(hit.index)].id == Id::ui_volume;
        themeSetLevel(hit.index, state.options[static_cast<size_t>(hit.index)].level + (hit.kind == H::plus ? 1 : -1) * themeSliderStep(hit.index));
        if (!preview) audio_.navigate();
        return;
    }
    case H::track: state.bar = false; state.row = hit.index; state.dragging = true; themeSetLevel(hit.index, hit.level); return;
    case H::action: state.bar = false; state.row = hit.index; themeAction(hit.index); return;
    case H::trash: state.row = hit.index; themeClearWallpaper(); return;
    case H::fold: {
        state.bar = false; state.row = hit.index;
        auto& open = state.advanced[static_cast<size_t>(std::clamp(state.tab, 0, theme_ui::tab_count - 1))];
        open = !open;
        themeBuildOptions(); themeEnsureVisible(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    case H::revert: state.bar = true; state.item = theme_ui::State::undo_item; themeRevert(); return;
    case H::save: state.bar = true; state.item = theme_ui::State::save_item; themeBeginSave(); return;
    case H::chip: state.bar = true; state.item = theme_ui::State::first_saved + hit.index; themeLoadLook(hit.index); return;
    case H::chip_delete: themeDeleteLook(hit.index); return;
    case H::name_ok: themeSaveLook(); return;
    case H::name_cancel: state.naming = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    default: return;
    }
}

void Launcher::themeStudioDrag(float x, float y) {
    auto& state = theme_;
    if (!state.open || !state.dragging) return;
    themeTouch();
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    if (state.row < 0 || state.row >= static_cast<int>(state.options.size())) return;
    const auto track = layout.track(layout.option(state.options, state.row, state.scroll));
    (void)y;
    themeSetLevel(state.row, (x - track.left) / (track.right - track.left));
}

void Launcher::themeStudioRelease() { theme_.dragging = false; theme_.pressed = {}; }

void Launcher::themeStudioHover(float x, float y) {
    auto& state = theme_;
    if (!state.open) return;
    themeTouch();
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto hit = layout.hit(state, x, y);
    if (hit == state.hover) return;
    state.hover = hit;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::themeStudioHot(float x, float y) const {
    if (!theme_.open) return false;
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    const auto hit = layout.hit(theme_, x, y);
    return hit.kind != theme_ui::Hit::none && hit.kind != theme_ui::Hit::option && hit.kind != theme_ui::Hit::name_field;
}

// Per frame: the opening, the tab pill, the arriving options, the scroll, the switches and sliders; and the
// studio's return from the wallpaper picker. True while something moves (the real home behind it always does).
bool Launcher::themeAnimate(float dt) {
    auto& state = theme_;
    if (state.resume) {
        if (fileBrowserOpen()) return false;
        if (screen_ == ScreenMode::shelves) {
            state.resume = false; state.open = true; state.appear = 1;
            if (state.current() == theme_ui::Tab::audio) {
                themeLoadAudio();
                if (state.row >= 0 && state.row < static_cast<int>(state.options.size()) &&
                    state.options[static_cast<size_t>(state.row)].id == Id::sound_themes) state.row = 0;
            }
            themeBuildOptions(); themeRefreshActive();
            if (state.current() == theme_ui::Tab::audio) themeEnsureVisible();
            return true;
        }
        if (screen_ != ScreenMode::artwork && !(state.current() == theme_ui::Tab::audio && settingsOpen())) { state = {}; saveSettings(); }
        return false;
    }
    if (!state.open) return false;
    const float k = ui_motion::share(dt, 14.0f);
    bool moving = false;
    const auto glide = [&](float& shown, float target, float rate) {
        if (std::abs(target - shown) < 0.002f) { shown = target; return; }
        shown += (target - shown) * rate; moving = true;
    };
    const auto rise = [&](float& value, float seconds) {
        if (value >= 1.0f) return;
        value = std::min(1.0f, value + ui_motion::part(dt, seconds)); moving = true;
    };
    rise(state.appear, 0.34f);
    rise(state.tab_fade, 0.24f);
    rise(state.scene_in, 0.5f);
    const bool overlay = themeOverlayFocused();
    const bool panel = themePanelFocused();
    glide(state.bar_shown, overlay || settings_.panel_combined ? 0.0f : themeBarItem() || (state.current() == theme_ui::Tab::bar && !desktop_mode_) ? 1.0f : 0.0f, ui_motion::reduced ? 1.0f : k * 0.8f);
    glide(state.overlay_shown, overlay ? 1.0f : 0.0f, ui_motion::reduced ? 1.0f : k * 0.8f);
    // "Razem w panelu": over a game the side panel is the overlay.
    glide(state.panel_shown, panel || (overlay && settings_.panel_combined) ? 1.0f : 0.0f, ui_motion::reduced ? 1.0f : k * 0.8f);
    glide(state.tab_pos, static_cast<float>(state.tab), k);
    glide(state.shown_scroll, state.scroll, k);
    const auto view = dialogViewport();
    const theme_ui::Layout layout{view.width, view.height};
    for (auto& o : state.options) {
        if (layout.strip(o)) glide(o.strip_shown, layout.stripTarget(o), k);
        glide(o.on_shown, o.on ? 1.0f : 0.0f, k);
        glide(o.level_shown, o.level, std::min(1.0f, k * 1.6f));
    }
    if (!desktop_mode_ && !state.naming && state.current() != theme_ui::Tab::audio) { // Quiet for 1.5 s: the preview walks along the tiles by itself.
        state.idle += dt;
        if (state.idle >= 1.5f) {
            if (!state.demoing) { state.demoing = true; state.demo_origin = selected_; state.demo_clock = 1.2f; state.demo_dir = 1; }
            state.demo_clock += dt;
            if (state.demo_clock >= 1.7f) { state.demo_clock = 0; themeDemoStep(); }
        }
    }
    return moving || (!desktop_mode_ && state.current() != theme_ui::Tab::audio);
}

void Launcher::themeTouch() {
    auto& state = theme_;
    state.idle = 0;
    if (!state.demoing) return;
    state.demoing = false;
    if (!desktop_mode_ && screen_ == ScreenMode::shelves && !cards_.empty()) focusCard(std::min(state.demo_origin, cards_.size() - 1));
}

// One step of the demo: along one row of the layout (a Flix row, a Metro page, XMB's tile row, the shelf), a few
// tiles to the right and back. Silent, and never into another row or page: that would scroll the whole layout.
void Launcher::themeDemoStep() {
    auto& state = theme_;
    if (cards_.size() < 2 || screen_ != ScreenMode::shelves) return;
    std::vector<size_t> track;
    if (flixActive()) {
        if (flix_row_ >= flix_rows_.size()) return;
        const auto& row = flix_rows_[flix_row_];
        for (size_t i = 0; i < row.count && row.begin + i < cards_.size(); ++i) track.push_back(row.begin + i);
    } else if (metroActive()) {
        if (selected_ >= metro_tiles_.size() || metro_tiles_.size() != cards_.size()) return;
        const auto& page = metro_pages_[metro_tiles_[selected_].page];
        for (size_t i = page.begin; i < page.begin + page.count && i < cards_.size(); ++i) track.push_back(i);
        std::stable_sort(track.begin(), track.end(), [&](size_t a, size_t b) {
            const auto &x = metro_tiles_[a].rect, &y = metro_tiles_[b].rect;
            return x.left != y.left ? x.left < y.left : x.top < y.top;
        });
    } else if (xmbActive()) {
        for (size_t i = 0; i < xmb_top_.size() && i < cards_.size(); ++i) track.push_back(i);
    } else {
        for (size_t i = 0; i < cards_.size(); ++i) track.push_back(i);
    }
    const auto here = std::find(track.begin(), track.end(), selected_);
    if (here == track.end() || track.size() < 2) return;
    const auto origin = std::find(track.begin(), track.end(), state.demo_origin);
    const int at = static_cast<int>(here - track.begin());
    const int low = origin == track.end() ? 0 : static_cast<int>(origin - track.begin());
    const int high = std::min(static_cast<int>(track.size()) - 1, low + 5);
    int next = at + state.demo_dir;
    if (next > high || next < low) { state.demo_dir = -state.demo_dir; next = at + state.demo_dir; }
    next = std::clamp(next, 0, static_cast<int>(track.size()) - 1);
    if (next != at) focusCard(track[static_cast<size_t>(next)]);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Paski, on one of the overlay's own options: the preview shows the overlay, not the bar.
bool Launcher::themeOverlayFocused() const {
    const auto& state = theme_;
    if (!state.open || desktop_mode_ || state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return false;
    const auto id = state.options[static_cast<size_t>(state.row)].id;
    // Styl paska is the bar's look too: the overlay when the studio was opened for it (Kontrolery → Wygląd nakładki).
    return id == Id::guide_overlay || id == Id::overlay_key || id == Id::overlay_pad || (id == Id::overlay_style && state.back_row == Id::overlay_studio);
}

// What stands behind the overlay's preview, as a game would: the newest screenshot, else the large art of the game
// played last; none yet = the dark screen.
ImageBytes Launcher::themeOverlayPicture() {
    if (profileAllows(profiles::Action::screenshots)) requestPlaceShot(true);
    if (place_shot_) return place_shot_;
    const Game* last = nullptr;
    for (const auto& game : public_library_) if (isGame(game) && game.last_played && (!last || game.last_played > last->last_played)) last = &game;
    if (!last) return {};
    if (const auto* art = art_.find(gameKey(*last)); art && art->hero) return art->hero;
    requestArt(*last, CoverMessage::Kind::hero, true);
    return {};
}

// Side panel / drawer / glass / opacity options: show the real side panel in the live preview.
bool Launcher::themePanelFocused() const {
    const auto& state = theme_;
    if (!state.open || desktop_mode_ || state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return false;
    const auto id = state.options[static_cast<size_t>(state.row)].id;
    return id == Id::panel_mode || id == Id::theme_glass_preset || id == Id::opacity || id == Id::fade || id == Id::glass ||
           id == Id::glass_colour || id == Id::glass_colour_level;
}

// The bottom bar's item behind the focused "Paski" option (0 for none): the preview shows the bar while it is
// focused, the circle on that item when it is in the bar.
uint32_t Launcher::themeBarItem() const {
    const auto& state = theme_;
    if (!state.open || desktop_mode_ || state.bar || state.row < 0 || state.row >= static_cast<int>(state.options.size())) return 0;
    using settings_ui::Id;
    switch (state.options[static_cast<size_t>(state.row)].id) {
    case Id::quick_bar_store: return quick_menu::bar_item::store;
    case Id::quick_bar_downloads: return quick_menu::bar_item::downloads;
    case Id::screenshots_bar: return quick_menu::bar_item::screenshots;
    case Id::quick_bar_controllers: return quick_menu::bar_item::controllers;
    case Id::quick_bar_audio: return quick_menu::bar_item::audio;
    case Id::music_bar: return quick_menu::bar_item::music;
    case Id::friends_bar: return quick_menu::bar_item::friends;
    case Id::quick_bar_widgets: return quick_menu::bar_item::widgets;
    default: return 0;
    }
}
