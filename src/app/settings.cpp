#include "launcher.hpp"
#include <functional>
#include "../platform/diagnostics.hpp"
#include "../platform/etw_access.hpp"
#include "../platform/flac.hpp"
#include "../platform/music_themes.hpp"
#include "../platform/sound_cues.hpp"
#include "../library/screenscraper_config.hpp"
#include "../artwork/image_compact.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

using namespace settings_ui;

void Launcher::settingsPreviewFocus() {
    settings_hover_row_ = -1;
    const bool layout = settingsOpen() && settings_state_.options && !settings_state_.editing &&
        !settings_rows_.empty() && settings_rows_[settings_state_.row()].control == Control::layout;
    settings_preview_.focus(layout ? settings_rows_[settings_state_.row()].choice : -1, GetTickCount64());
}

bool Launcher::settingsPicking() const {
    return settingsOpen() && settings_state_.editing && !color_editor_.open && !settings_rows_.empty() &&
           settings_state_.row() < static_cast<int>(settings_rows_.size()) && settings_rows_[settings_state_.row()].picker();
}

void Launcher::ensureSettingVisible() {
    const auto view = renderer_.viewport();
    const auto layout = Layout::of(view.width, view.height, settings_state_, settings_rows_);
    settings_state_.scroll[settings_state_.category] = layout.ensureVisible(settings_state_.row(),
        static_cast<int>(settings_rows_.size()), settings_state_.offset());
}

void Launcher::openSettings() {
    desktopLeaveLibrary(); rememberPlace();
    stopVideo(); video_key_.clear(); // The focused game's video does not play on under Settings.
    audio_.pauseGameMusic(true);
    screen_ = ScreenMode::settings;
    profiles_.settings_open = false; // An administrator's PIN opens them once.
    color_editor_ = {};
    settings_page_exits_ = false;
    plugin_catalogue_.settings_return = false;
    platforms_all_ = false; // Biblioteka: "Więcej platform" starts closed.
    settings_state_.closeAll();
    settings_search_query_.clear();
    desktop_settings_search_focus_ = false;
    desktop_settings_search_caret_ = 0;
    settings_search_return_.reset();
    settings_hits_.clear();
    settings_state_.options = settings_state_.editing = settings_state_.back_focused = false;
    settings_motion_.valid = false;
    closeFriends();
    closeCategoryMenu();
    dismissMenu();
    closeQuick();
    quick_progress_ = 0;
    buildSettingsRows();
    settingsPreviewFocus();
    refreshPcLibraries();
    audio_.quick();
    rebuildCards(true);
}

// A page opened from the focused row of the current category: that row and the list's scroll are
// kept for Back, the page starts at its first row.
void Launcher::openSettingsPage(Page page, std::string key, int value) {
    settings_confirm_id_.reset(); settings_confirm_key_.clear();
    if (page == Page::emulation) { // Emulacja: a category of its own now, its rows focused.
        if (!settingsOpen()) { settings_state_.category = static_cast<int>(settings_ui::Category::emulation); openSettings(); }
        else settings_state_.selectCategory(static_cast<int>(settings_ui::Category::emulation));
        settings_state_.options = true; settings_state_.editing = settings_state_.back_focused = false;
        clearSecretInput();
        settings_motion_.valid = false;
        buildSettingsRows(); settingsPreviewFocus(); audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    std::optional<RowRef> opener;
    if (settings_state_.row() >= 0 && settings_state_.row() < static_cast<int>(settings_rows_.size()))
        opener = RowRef::of(settings_rows_[settings_state_.row()]);
    settings_state_.open(page, std::move(key), value, std::move(opener));
    clearSecretInput();
    settings_motion_.valid = false;
    buildSettingsRows(); settingsPreviewFocus(); audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeSettingsPage() {
    settings_confirm_id_.reset(); settings_confirm_key_.clear();
    settings_state_.close();
    settings_motion_.valid = false;
    buildSettingsRows(); settingsPreviewFocus();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The row wherever it is in the current category: its own list, or one of the pages its tiles open.
bool Launcher::revealSetting(Id id, const std::string& key) {
    if (!settingsOpen()) return false;
    const auto focus = [&] {
        const auto found = std::find_if(settings_rows_.begin(), settings_rows_.end(), [&](const Row& row) {
            return row.id == id && (key.empty() || row.key == key);
        });
        if (found == settings_rows_.end()) return false;
        settings_state_.options = true; settings_state_.editing = false; settings_state_.back_focused = false;
        settings_state_.selected[settings_state_.category] = static_cast<int>(found - settings_rows_.begin());
        ensureSettingVisible(); settingsPreviewFocus();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    };
    if (focus()) return true;
    settings_state_.closeAll();
    settings_search_query_.clear();
    desktop_settings_search_focus_ = false;
    desktop_settings_search_caret_ = 0;
    settings_search_return_.reset();
    settings_hits_.clear(); settings_motion_.valid = false;
    buildSettingsRows();
    if (focus()) return true;
    // The pages behind the list's tiles, and the pages behind those (Interfejs → Wszystkie opcje wyglądu → Zaznaczona okładka).
    const std::function<bool(int)> search = [&](int depth) {
        std::vector<std::pair<int, Page>> tiles;
        for (int i = 0; i < static_cast<int>(settings_rows_.size()); ++i)
            if (settings_rows_[i].control == Control::page) tiles.push_back({i, settings_rows_[i].page});
        for (const auto& [index, page] : tiles) {
            settings_state_.selected[settings_state_.category] = index;
            settings_state_.open(page, {}, 0, RowRef::of(settings_rows_[index]));
            buildSettingsRows();
            if (focus() || (depth > 0 && search(depth - 1))) return true;
            settings_state_.close();
            buildSettingsRows();
        }
        return false;
    };
    return search(1);
}

void Launcher::settingsMove(int amount) {
    if (bulkCoversOpen()) { bulkCoversKey(amount < 0 ? VK_LEFT : VK_RIGHT, false); return; }
    if (dualSenseSetupOpen()) { dualSenseSetupKey(amount < 0 ? VK_LEFT : VK_RIGHT, false); return; }
    if (!settingsOpen() || !amount) return;
    desktop_sheet_keyboard_ = true; // Keys or the pad: the desktop dialog shows its focus.
    settings_hold_ = false; // Moving away while A is held: no lift, no page.
    if (homeRowMoving()) { settingsReorder(amount); return; } // A lifted collection goes with the arrows.
    if (color_editor_.open) { colorEditorMove(amount); return; }
    if (editingSecret()) {
        // Inline settings search: Down moves straight from the field onto the first live result.
        if (settings_rows_[settings_state_.row()].id == Id::settings_search && amount > 0 && settings_rows_.size() > 1) {
            settings_state_.editing = false;
        } else return;
    }
    if (!drm_confirm_.empty()) { drm_confirm_.clear(); buildSettingsRows(); } // Moving away cancels "Potwierdź".
    if (settings_confirm_id_) { settings_confirm_id_.reset(); settings_confirm_key_.clear(); buildSettingsRows(); }
    if (clearRemovals()) buildSettingsRows();
#ifndef _WIN32
    if (!compat_.confirm.empty() && !settings_state_.editing) { compat_.confirm.clear(); buildSettingsRows(); }
#endif
    if (settings_state_.editing && !settings_rows_.empty() && settings_rows_[settings_state_.row()].picker()) {
        const auto count = static_cast<int>(settings_rows_[settings_state_.row()].pickList(settings_state_.tile).size());
        const int before = settings_state_.choice;
        const auto& item = settings_rows_[settings_state_.row()];
        settings_state_.choice = item.pictures() ? settings_ui::PictureGrid{0, 0, count}.moved(settings_state_.choice, 0, amount)
                                                 : std::clamp(settings_state_.choice + amount, 0, count - 1);
        if (before == settings_state_.choice) { navigationBoundary(); return; }
    } else {
        settings_state_.editing = false;
        const int previous = settings_state_.category;
        const int row = settings_state_.row();
        if (settings_state_.icons_top && (!settings_state_.options || (amount < 0 && row == 0 && !settings_state_.subpage()))) {
            if (settings_state_.options) { settings_state_.options = false; audio_.navigate(); settingsPreviewFocus(); InvalidateRect(hwnd_, nullptr, FALSE); }
            else settingsTopStep(0, amount);
            return;
        }
        const bool back = settings_state_.backFocused() || settings_state_.pageBackFocused();
        if (amount < 0 && !settings_state_.options && !settings_state_.backFocused() && !settings_state_.pageBackFocused() &&
                   settings_ui::nextCategory(settings_state_.category, -1) == settings_state_.category && mainTabsReady()) {
            // Up from the first category goes straight to the top tab bar in one press (Esc/B leaves Settings).
            mainTabFocus(mainTabIndex()); audio_.navigate(); return;
        } else settings_state_.move(amount, static_cast<int>(settings_rows_.size()));
        if (previous == settings_state_.category && row == settings_state_.row() && back == (settings_state_.backFocused() || settings_state_.pageBackFocused())) {
            if (amount < 0 && mainTabsReady()) { settings_state_.back_focused = false; mainTabFocus(mainTabIndex()); audio_.navigate(); return; }
            navigationBoundary(); return;
        }
        if (settings_state_.category != previous) buildSettingsRows();
        ensureSettingVisible();
    }
    audio_.navigate();
    settingsPreviewFocus();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::settingsChanged(bool shelves) {
    settings_dirty_ = true;
    settings_save_failed_ = false;
    settings_edited_ = std::chrono::steady_clock::now();
    renderer_.setDrawerStyle(settings_.drawer);
    renderer_.setFontFamily(settings_.font_family);
    renderer_.setHandheld(settings_.handheld_mode);
    renderer_.setTextSize(settings_.tv_text);
    renderer_.setCoverAccent(settings_.cover_accent_rgb);
    applyAccentColors();
    renderer_.setDesktopTheme(settings_.desktop_theme);
    applyScheme();
    renderer_.setDesktopGlass(settings_.desktop_glass);
    renderer_.setFocusGap(settings_.focus_gap);
    renderer_.setGlow(settings_.glow_level, settings_.glow_pulse, settings_.glow_trace, settings_.cover_art_glow);
    renderer_.setGlassSweep(settings_.glass_sweep);
    renderer_.setBackgroundGrid(settings_.background_grid, settings_.background_grid_style);
    renderer_.setWallpaperUpscale(settings_.wallpaper_upscale);
    renderer_.setArtworkFit(settings_.artwork_fit, settings_.artwork_clarity, settings_.backdrop_fade, settings_.artwork_zoom);
    setBackgrounds4k(settings_.backgrounds_4k);
    noteScreen();
    renderer_.setTileShape(settings_.tile_shape);
    renderer_.setPanelBorders(settings_.panel_borders);
    renderer_.setGlass(settings_.glass);
    renderer_.setGlassColour(settings_.glass_rgb, settings_.glass_rgb_level);
    renderer_.setHighQualityEffects(settings_.hq_effects);
    applyCrt();
    renderer_.setConsoleColors(settings_.console_colors);
    renderer_.setMetroLight(settings_.metro_light);
    renderer_.setWallpaperPlaces(settings_.wallpaper_menus, settings_.wallpaper_artwork, settings_.wallpaper_tiles);
    configureGameOverlay();
    audio_.setMusicLevel(settings_.music_volume);
    audio_.suppressMusic(settings_.game_music);
    audio_.setGameMusicLevel(settings_.game_music_volume);
    audio_.setSoundtrackLevel(settings_.music_player_volume);
    applyUiSounds();
    if (shelves) buildShelves(); else buildSettingsRows();
}

void Launcher::saveSettings() {
    if (!settings_dirty_) return;
    settings_save_failed_ = !saveAppSettings(settings_);
    if (!settings_save_failed_) { settings_dirty_ = false; settings_.load_failed = false; } // The unreadable file was kept once.
    else showNotification(NotificationKind::error, tr(L"Nie udało się zapisać ustawień"),
                          tr(L"Zmiany są aktywne. Ponów zapis w Ustawieniach."));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::settingsReorder(int amount) {
    if (!settingsOpen() || !settings_state_.options || settings_state_.editing) return;
    // Ekran główny i kolekcje: the focused row one place up or down, keeping the focus.
    if (!settings_state_.at(Page::home_rows)) return;
    const int index = settings_state_.row();
    if (index < 0 || index >= static_cast<int>(settings_rows_.size()) || settings_rows_[index].id != Id::home_row) return;
    const auto key = settings_rows_[index].key;
    if (!homeRowMovable(key) || !moveHomeRow(key, amount)) return;
    for (size_t i = 0; i < settings_rows_.size(); ++i)
        if (settings_rows_[i].id == Id::home_row && settings_rows_[i].key == key) settings_state_.selected[settings_state_.category] = static_cast<int>(i);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::settingsSetLevel(float level) {
    if (settings_rows_.empty()) return;
    level = std::clamp(level, 0.0f, 1.0f);
    switch (settings_rows_[settings_state_.row()].id) {
    case Id::system_volume: {
        // The default output's volume, through the device service like the Dźwięk panel's slider.
        auto& channel = settings_devices_.audio[0];
        const float value = std::round(level * 50) / 50;
        if (!device_service_ || !channel.available || std::abs(channel.volume - value) < 0.005f) return;
        const auto sequence = ++audio_command_sequence_;
        settings_volume_pending_[0] = sequence;
        channel.volume = value;
        device_service_->submit({devices::Action::volume, channel.endpoint, value, false, sequence});
        buildSettingsRows();
        return;
    }
    case Id::glass: settings_.glass = std::round(level * 20) / 20.0f; settingsChanged(); return; // Visual only.
    case Id::glass_colour_level: settings_.glass_rgb_level = std::max(0.05f, std::round(level * 20) / 20.0f); settingsChanged(); return;
    case Id::psfive_dim: settings_.psfive_dim = std::round(level * 20) / 20.0f; settingsChanged(); return;
    case Id::glassy_dim: settings_.glassy_dim = std::round(level * 20) / 20.0f; settingsChanged(); return;
    case Id::music: settings_.music_volume = std::round(level * 40) / 100.0f; break;
    case Id::ui_volume: { // Głośność interfejsu, in fives: each new level is heard.
        const int volume = static_cast<int>(std::round(level * 20)) * 5;
        if (volume == settings_.ui_volume) return;
        settings_.ui_volume = volume;
        settingsChanged();
        audio_.navigate(true);
        return;
    }
    case Id::opacity: settings_.drawer.opacity = std::round(level * 98) / 100.0f; break;
    case Id::fade: settings_.drawer.fade_fraction = (6 + std::round(level * 69)) / 100.0f; break;
    case Id::xmb_size: settings_.xmb_size = tileSizeAt(level); break;
    case Id::flix_size: settings_.flix_size = tileSizeAt(level); break;
    case Id::psfive_size: settings_.psfive_size = tileSizeAt(level); break;
    case Id::shelves_size: settings_.shelves_size = tileSizeAt(level); break;
    case Id::shelves_lift: settings_.shelves_lift = liftAt(level); break;
    case Id::companion_reply_length: settings_.companion_reply_length = static_cast<companion::ReplyLength>(static_cast<int>(std::round(level * 2))); break;
    case Id::hud_size: settings_.hud_size = hudSizeAt(level); break;
    case Id::hud_background: settings_.hud_background = static_cast<int>(std::round(level * 100)); break;
    case Id::glow_level: settings_.glow_level = std::round(level * 20) / 10.0f; settingsChanged(); return; // Visual only.
    case Id::artwork_clarity: settings_.artwork_clarity = std::round(level * 20) / 20.0f; settingsChanged(); return;
    case Id::artwork_zoom: settings_.artwork_zoom = artworkZoomAt(level); settingsChanged(); return;
    case Id::background_grid: settings_.background_grid = std::round(level * 20) / 20.0f; settingsChanged(); return;
    case Id::trailer_volume: {
        settings_.trailer_volume = std::round(level * 20) / 20.0f;
        if (video_player_.active() && video_silent_ && settings_.trailer_sound) {
            video_player_.setVolume(settings_.trailer_volume);
            const bool audible = settings_.trailer_volume > 0.001f;
            audio_.duckMusic(audible);
            audio_.muteUiForVideo(audible);
        }
        tickGameMusic();
        settingsChanged();
        return;
    }
    case Id::game_music_volume:
        settings_.game_music_volume = std::round(level * 20) / 20.0f;
        audio_.setGameMusicLevel(settings_.game_music_volume);
        settingsChanged();
        return;
    case Id::music_player_volume:
        settings_.music_player_volume = std::round(level * 20) / 20.0f;
        audio_.setSoundtrackLevel(settings_.music_player_volume);
        settingsChanged();
        return;
    default: return;
    }
    settingsChanged();
}

void Launcher::settingsAdjust(int amount) {
    if (bulkCoversOpen()) { bulkCoversKey(amount < 0 ? VK_LEFT : VK_RIGHT, false); return; }
    if (dualSenseSetupOpen()) { dualSenseSetupKey(amount < 0 ? VK_LEFT : VK_RIGHT, false); return; }
    if (!settingsOpen() || !amount) return;
    if (homeRowMoving()) { stopHomeRowMove(); return; }
    desktop_sheet_keyboard_ = true;
    if (color_editor_.open) { colorEditorAdjust(amount); return; }
    if (settingsPicking() && settings_rows_[settings_state_.row()].pictures()) {
        const int next = settings_ui::PictureGrid{0, 0, static_cast<int>(settings_rows_[settings_state_.row()].choices.size())}.moved(settings_state_.choice, amount, 0);
        if (next == settings_state_.choice) { navigationBoundary(); return; }
        settings_state_.choice = next; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (editingSecret()) {
        // On keyboard in a plain text field, Left/Right move the text caret instead of flipping Cancel/Save.
        if (!pad_input_ && settings_rows_[settings_state_.row()].control == Control::text) {
            settings_secret_selected_ = false;
            settings_secret_caret_ = std::min(settings_secret_caret_, settings_secret_input_.size());
            if (amount < 0 && settings_secret_caret_ > 0) --settings_secret_caret_;
            else if (amount > 0 && settings_secret_caret_ < settings_secret_input_.size()) ++settings_secret_caret_;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (settings_rows_[settings_state_.row()].id == Id::companion_import_folder) {
            const int current = settings_secret_browse_ ? 0 : settings_secret_cancel_ ? 1 : 2;
            const int next = std::clamp(current + (amount < 0 ? -1 : 1), 0, 2);
            if (current == next) { navigationBoundary(); return; }
            settings_secret_browse_ = next == 0;
            settings_secret_cancel_ = next == 1;
            audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        // Left: Cancel, Right: Save (the dialog opens on Save).
        const bool cancel = amount < 0;
        if (cancel == settings_secret_cancel_) { navigationBoundary(); return; }
        settings_secret_cancel_ = cancel; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const bool in_rows = settings_state_.options;
    if (settings_state_.icons_top && !in_rows) { settingsTopStep(amount, 0); return; }
    if (!settings_state_.options) {
        if (settings_state_.pageBackFocused()) {
            if (amount < 0) settings_state_.page_back_focused = false; // Left goes to the category rail.
            else return;
        } else if (settings_state_.backFocused()) return;
        else if (amount > 0) settings_state_.enter(static_cast<int>(settings_rows_.size()));
    } else if (!settings_rows_.empty() && settings_rows_[settings_state_.row()].control == Control::layout) {
        // Left/Right pick the preview directly; Left on the first one returns to the category rail.
        const auto& row = settings_rows_[settings_state_.row()];
        const int current = row.choice;
        if (amount < 0 && current == 0) settings_state_.options = false;
        else if (row.id == Id::desktop_glass) {
            const int next = std::clamp(current + amount, 0, static_cast<int>(desktop_glass_styles.size()) - 1);
            if (next != current) { settings_.desktop_glass = (next == 0); settingsChanged(); }
        } else setHomeLayout(std::clamp(current + amount, 0, home_layout_count - 1));
    } else if (!settings_rows_.empty() && settings_rows_[settings_state_.row()].control == Control::pictures) {
        const int next = settings_rows_[settings_state_.row()].choice + amount; // The pictures side by side.
        if (next < 0) settings_state_.options = false;
        else if (next >= static_cast<int>(settings_rows_[settings_state_.row()].choices.size())) { navigationBoundary(); return; }
        else { settingsPicture(settings_rows_[settings_state_.row()].id, next); return; }
    } else if (!settings_rows_.empty() && settings_rows_[settings_state_.row()].control == Control::avatar) {
        // Left/Right pick a companion (past the "Wkrótce" cards); Left on the first one returns to the category rail.
        const int current = settings_rows_[settings_state_.row()].choice;
        int next = current + amount;
        while (next >= 0 && next < companion::lookCount() && companion::character(static_cast<companion::Look>(next))->soon) next += amount;
        if (amount < 0 && next < 0) settings_state_.options = false; // Nobody to the left.
        else if (next >= companion::lookCount()) { navigationBoundary(); return; }
        else { settings_.companion_look = std::string(companion::lookKey(static_cast<companion::Look>(next))); settingsChanged(); audio_.navigate(); }
    } else if (!settings_state_.editing && !settings_rows_.empty() && settings_rows_[settings_state_.row()].id == Id::profile_avatar) {
        // Profile avatar: Left/Right go through the pictures on the row; A opens all of them.
        const auto& row = settings_rows_[settings_state_.row()];
        if (row.locked) { navigationBoundary(); return; }
        const int count = static_cast<int>(row.choices.size());
        if (count > 0) {
            settings_state_.choice = ((row.choice + amount) % count + count) % count;
            profileSettingsChoose(row);
        }
        return;
    } else if (!settings_state_.editing && !settings_rows_.empty() && tiled(settings_rows_[settings_state_.row()].control)) {
        // Tiles: Left/Right move between them; Left on the first one returns to the category rail.
        const int count = static_cast<int>(settings_rows_[settings_state_.row()].tiles.size());
        const int current = std::clamp(settings_state_.tile, 0, std::max(0, count - 1));
        if (amount < 0 && current == 0) settings_state_.options = false;
        else if (current + amount < 0 || current + amount >= count) { navigationBoundary(); return; }
        else { settings_state_.tile = current + amount; audio_.navigate(); }
    } else if (settings_state_.editing && !settings_rows_.empty()) {
        const auto& row = settings_rows_[settings_state_.row()];
        if (row.control == Control::platform || Layout::hasDangerBadge(row)) {
            const bool cog_first = row.control == Control::platform && Layout::hasDangerBadge(row); // A plugin: its options, then "Odinstaluj".
            if (amount < 0) {
                if (cog_first && settings_state_.subcontrol == 1) settings_state_.subcontrol = 0; else settings_state_.editing = false;
                if (clearRemovals()) buildSettingsRows();
                audio_.navigate();
            } else if (cog_first && settings_state_.subcontrol == 0) { settings_state_.subcontrol = 1; audio_.navigate(); }
            else if (Layout::hasDangerBadge(row)) navigationBoundary();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (row.picker()) { settingsMove(amount); return; }
        const int steps = sizeSteps(row.id);
        const float range = steps ? steps - 1.0f : row.id == Id::music ? 40.0f : row.id == Id::opacity ? 98.0f : row.id == Id::ui_volume ? 20.0f :
                            row.id == Id::system_volume ? 50.0f :
                            row.id == Id::glow_level || row.id == Id::hud_background || row.id == Id::background_grid || row.id == Id::artwork_clarity || row.id == Id::glass || row.id == Id::glass_colour_level || row.id == Id::psfive_dim || row.id == Id::glassy_dim || row.id == Id::trailer_volume || row.id == Id::game_music_volume || row.id == Id::music_player_volume ? 20.0f : 69.0f;
        settingsSetLevel(row.level + amount / range);
    } else if (amount < 0) settings_state_.options = false;
    else if (!settings_rows_.empty() && (settings_rows_[settings_state_.row()].control == Control::platform ||
             Layout::hasDangerBadge(settings_rows_[settings_state_.row()]))) {
        settings_state_.editing = true; settings_state_.subcontrol = 0;
        audio_.navigate();
    }
    else { settingsActivate(); return; }
    if (settings_state_.icons_top && in_rows && !settings_state_.options) { settings_state_.options = true; navigationBoundary(); return; } // The categories are above, not to the left.
    settingsPreviewFocus();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Ikony ustawień na górze: the arrows on the row of tiles, Back at its left and Podstawowe / Zaawansowane at its right.
void Launcher::settingsTopStep(int horizontal, int vertical) {
    auto& state = settings_state_;
    if (vertical < 0) { // Up: a page's Back, the tiles, Back out of Settings.
        if (state.pageBackFocused()) state.page_back_focused = false;
        else if (!state.back_focused) state.back_focused = true;
        else { navigationBoundary(); return; }
    } else if (vertical > 0) {
        if (state.back_focused) state.back_focused = false;
        else if (state.subpage() && !state.page_back_focused) state.page_back_focused = true;
        else state.enter(static_cast<int>(settings_rows_.size()));
    } else if (state.back_focused || state.page_back_focused) { navigationBoundary(); return; }
    else { settingsTopCategory(horizontal); return; }
    audio_.navigate(); settingsPreviewFocus(); InvalidateRect(hwnd_, nullptr, FALSE);
}
// LB and RB, Q and E, Page Up and Page Down, or the arrows on the tiles: the next category.
void Launcher::settingsTopCategory(int amount) {
    const int next = nextCategory(settings_state_.category, amount < 0 ? -1 : 1);
    if (next == settings_state_.category) { navigationBoundary(); return; }
    const bool rows = settings_state_.options;
    settings_search_return_.reset();
    settings_state_.selectCategory(next);
    buildSettingsRows();
    if (rows) settings_state_.enter(static_cast<int>(settings_rows_.size()));
    ensureSettingVisible();
    audio_.navigate(); settingsPreviewFocus(); InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::settingsActivate() {
    if (bulkCoversOpen()) { bulkCoversKey(VK_RETURN, false); return; }
    if (dualSenseSetupOpen()) { dualSenseSetupAccept(); return; }
    if (!settingsOpen()) return;
    if (homeRowMoving()) { stopHomeRowMove(); return; }
    if (color_editor_.open) {
        // A on a slider saves as well: the colour is already shown everywhere. Cancel restores it.
        closeColorEditor(color_editor_.focus != settings_ui::ColorEditor::cancel);
        return;
    }
    // The key/text dialog: Save, or Cancel (Left) as Esc does.
    if (editingSecret() && settings_secret_browse_) { browseCompanionImport(); return; }
    if (editingSecret() && settings_secret_cancel_) { back(); return; }
    if (settings_state_.backFocused() || settings_state_.pageBackFocused()) { back(); return; }
    if (!settings_state_.options) {
        settings_state_.enter(static_cast<int>(settings_rows_.size()));
        settingsPreviewFocus();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (settings_state_.row() < 0 || settings_state_.row() >= static_cast<int>(settings_rows_.size())) return;
    const auto row = settings_rows_[settings_state_.row()];
    if (dangerFocused(settings_state_, row)) {
        settingsResetRow(row);
        return;
    }
    if (settingsNeedsConfirm(row)) {
        if (settings_confirm_id_ != row.id || settings_confirm_key_ != row.key) {
            settings_confirm_id_ = row.id;
            settings_confirm_key_ = row.key;
            buildSettingsRows();
            audio_.context();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        settings_confirm_id_.reset();
        settings_confirm_key_.clear();
    } else if (settings_confirm_id_) {
        settings_confirm_id_.reset();
        settings_confirm_key_.clear();
    }
    if (row.id == Id::settings_search) { // Search in Settings: A types, A again goes down to the first result.
        settingsTextRow(settings_search_query_, [this](const std::wstring& value) {
            settings_search_query_ = value;
            return true;
        }, false);
        if (!settings_state_.editing) {
            buildSettingsRows();
            if (settings_rows_.size() > 1 && settings_rows_[1].id == Id::settings_hit) { settings_state_.selected[settings_state_.category] = 1; ensureSettingVisible(); }
        }
        return;
    }
    if (row.id == Id::settings_hit) {
        if (row.locked) navigationBoundary(); else settingsSearchJump(static_cast<size_t>(std::stoul(row.key)));
        return;
    }
#ifndef _WIN32
    if (compatSettingsActivate(row)) return; // Proton i Wine and its pages (compat_activate.cpp).
    if (row.id == Id::compat_install_game) { compatInstallGame(); return; } // Also on Gry dodane ręcznie.
#endif
    if (row.id == Id::ludusavi) { if (row.locked) navigationBoundary(); else openLudusavi(); return; }
    // A game's shortcuts (Page::game_shortcuts) and every game's at once (Biblioteka → Skróty gier).
    if (settings_state_.at(Page::game_shortcuts) && (row.id == Id::launch_shortcut_desktop || row.id == Id::launch_shortcut_menu || row.id == Id::launch_steam)) {
        const auto place = row.id == Id::launch_shortcut_desktop ? ShortcutPlace::desktop : row.id == Id::launch_shortcut_menu ? ShortcutPlace::menu : ShortcutPlace::steam;
        setShortcut(shortcuts_game_, place, !hasShortcut(shortcuts_game_, place));
        buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.id == Id::shortcuts_all_menu || row.id == Id::shortcuts_all_steam) {
        addShortcutsForAll(row.id == Id::shortcuts_all_steam ? ShortcutPlace::steam : ShortcutPlace::menu);
        buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.id == Id::aurelia) { toggleAurelia(); return; }
    if (row.id == Id::aurelia_open) { openAurelia(); return; }
    if (row.id == Id::aurelia_cloud || row.id == Id::aurelia_default) { // Steam's page: what Aurelia does.
        if (row.locked) { navigationBoundary(); return; }
        auto& value = row.id == Id::aurelia_cloud ? settings_.aurelia_cloud : settings_.aurelia_default;
        value = !value;
        if (row.id == Id::aurelia_cloud && !value) aurelia_cloud_.clear();
        settingsChanged(true); buildSettingsRows();
        if (aurelia_ui_.open) aureliaRows();
        audio_.context(); return;
    }
    // Its settings on a page of their own; a row of one kind (Emulacja's systems) passes which one.
    if (row.control == Control::page) {
        openSettingsPage(row.page, row.id == Id::page ? std::string{} : row.key);
        if (row.featured == Featured::companion && !row.checked && !companion_assets_.busy) { // "Pobierz": on her page, with its progress.
            companionAssetsDownload();
            buildSettingsRows();
        }
        return;
    }
    if (row.id == Id::bulk_covers) { openBulkCovers(); return; }
    if (row.id == Id::pad_monitor) { openPadMonitor(); return; }
    if (row.id == Id::dualsense_bt_setup) {
        // The setup also confirms a pending restart. A single press on a settings row never reboots the PC.
        openDualSenseSetup(false);
        return;
    }
    if (row.id == Id::default_grid_options) { openSettingsPage(Page::default_grid, row.key); return; }
    if (row.id == Id::default_view_reset) { resetLibraryViews(row.key); return; }
    if (row.control == Control::action && webSetting(row)) return; // Discord and the browser (web_panel.cpp).
    if (settingsExtraActivate(row)) return; // The wallpaper picker, Bez tapety (settings_extras.cpp).
    if (row.id == Id::platforms_more) {
        platforms_all_ = !platforms_all_;
        buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (tileSettingsActivate(row)) return;
    if (homeRowActivate(row)) return; // Ekran główny i kolekcje: a collection's games, name, place (home_rows.cpp).
    if (row.id == Id::steam_sync) {
#ifndef LAUNCHME_UI_TEST
        if (steam_sync_error_ == "unavailable") {
            std::error_code ec;
            const auto root = findSteamRoot();
            const auto flag = root.empty() ? std::filesystem::path{} : root / L".cef-enable-remote-debugging";
            if (!flag.empty() && std::filesystem::is_directory(root, ec) && !std::filesystem::exists(flag, ec)) {
                std::ofstream out(flag, std::ios::binary);
                if (out) {
                    out.close();
                    showNotification(NotificationKind::launch, L"Steam", tr(L"Utworzono .cef-enable-remote-debugging — zrestartuj Steam, aby włączyć synchronizację."), 0, {NoticeTarget::Action::history});
                    buildSettingsRows();
                }
            }
        }
#endif
        if (aurelia_active_ && aurelia_library_source_) { // Its library is read again in the background, with no answer to wait for.
            requestSteamSync(true); audio_.context();
            showNotification(NotificationKind::download, L"Steam", tr(L"Odświeżanie…"), 0, {NoticeTarget::Action::temporary});
            return;
        }
        refreshAsked(row.id, GameSource::steam, [this] { requestSteamSync(true); });
        return;
    }
    if (row.id == Id::steam_cef_bridge) {
        if (row.locked) { navigationBoundary(); return; }
#ifndef LAUNCHME_UI_TEST
        std::error_code ec;
        const auto root = findSteamRoot();
        const auto flag = root.empty() ? std::filesystem::path{} : root / L".cef-enable-remote-debugging";
        if (!flag.empty() && std::filesystem::is_directory(root, ec)) {
            if (std::filesystem::exists(flag, ec)) {
                std::filesystem::remove(flag, ec);
                if (!ec) showNotification(NotificationKind::launch, L"Steam", tr(L"Usunięto .cef-enable-remote-debugging — wyłączy się po restarcie Steam."));
                else showNotification(NotificationKind::error, L"Steam", tr(L"Nie można usunąć pliku .cef-enable-remote-debugging."));
            } else {
                std::ofstream out(flag, std::ios::binary);
                if (out) {
                    out.close();
                    showNotification(NotificationKind::launch, L"Steam", tr(L"Utworzono .cef-enable-remote-debugging — zrestartuj Steam, aby włączyć synchronizację."), 0, {NoticeTarget::Action::history});
                } else {
                    showNotification(NotificationKind::error, L"Steam", tr(L"Nie można utworzyć pliku .cef-enable-remote-debugging."));
                }
            }
            buildSettingsRows();
            requestSteamSync(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
#endif
        audio_.context(); return;
    }
    if (row.id == Id::collection_manage) { openCollectionManager(); return; }
    if (row.id == Id::studio_hidden) { openSettingsPage(Page::hidden_studios); return; }
    if (row.id == Id::studio_show_all) { showStudios(); closeSettingsPage(); return; }
    if (row.id == Id::collections_open) { openSettingsCollections(); return; }
    if (row.control == Control::sources && settings_state_.editing) { settingsPickSource(row, settings_state_.choice); return; }
    if (settingsTileActivate(row)) return;
    if (row.id == Id::bt_devices) { openDevices(devices::Panel::bluetooth); return; }
    if (row.id == Id::windows_sound || (row.id == Id::bt_audio && row.checked)) {
        // Windows owns connecting paired audio devices and their formats.
        if (execute_(hwnd_, GameAction{row.id == Id::windows_sound ? L"ms-settings:sound" : L"ms-settings:bluetooth"}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie udało się otworzyć ustawień Windows."), row.title);
        return;
    }
    if (row.id == Id::bt_audio) {
        if (row.locked || !device_service_) { navigationBoundary(); return; }
        device_service_->submit({devices::Action::pair, text_encoding::wideLenient(row.key)});
        settings_device_poll_ = 0; audio_.context();
        return;
    }
    if (row.id == Id::custom_games) { openSettingsPage(Page::custom_games); return; } // "Dodaj grę", the games below it.
    if (row.id == Id::windowed) {
        // Tryb TV's window; the desktop window stays as it is meanwhile.
        if (desktop_mode_) { settings_.windowed = !settings_.windowed; settingsChanged(); }
        else toggleFullscreen();
        audio_.context(); return;
    }
    settingsPreviewFocus();
    if (pluginSettingsActivate(row)) return;
    if (pcSettingsActivate(row)) return; // Also the store accounts and their sign-in codes.
    if (row.id == Id::custom_add || row.id == Id::custom_game) { openCustomEditor(row.key); return; }
    if (row.id == Id::custom_covers) {
        std::vector<Game> games;
        for (const auto& game : custom_library_) if (isGame(game)) games.push_back(game);
        openBulkCovers(std::move(games), true); // Starts at once: the row asked for exactly this.
        return;
    }
    if (row.id == Id::achievement_try) { achievement_try_rare_ = !achievement_try_rare_; testAchievementToast(achievement_try_rare_ ? L"achievement-test" : L"achievement-test:rare"); return; }
    if (row.id == Id::screensaver_start) { startScreensaver(); return; } // Also while it is switched off: a preview.
    if (transferSetting(row)) return; // Kopia i przenoszenie (transfer.cpp).
    if (storageSettingsActivate(row)) return; // Pamięć masowa (storage.cpp).
    if (profileSettingsActivate(row)) return; // Profile (profiles.cpp).
    if (saveCenterActivate(row)) return; // Zapisy (save_center.cpp).
    if (row.id == Id::notifications_open) { openNotificationCenter(); return; }
    if (companionSetting(row)) return; // Towarzyszka's rows (companion_settings.cpp).
    if (row.id == Id::screenscraper_test) { testScreenScraper(); return; }
    if (row.id == Id::screenscraper_clear) { clearScreenScraper(); return; }
    if (row.id == Id::discord_program_reset) {
        settings_.discord_program.clear();
        settingsChanged(); audio_.context();
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1); // Its row is gone.
        return;
    }
    if (row.id == Id::discord_program) {
        const auto apply = [this](const std::filesystem::path& picked) {
            if (!settingsOpen() || picked.empty()) return;
            settings_.discord_program = mac_build::launchable(picked);
            settingsChanged(); audio_.context();
        };
        file_browser::Request request;
        request.title = tr(L"Wybierz program Discorda");
#ifdef _WIN32
        request.extensions = {L".exe"};
        request.filter_label = tr(L"Programy (.exe)");
        request.all_files_option = true;
#endif
        request.initial = settings_.discord_program.empty() ? std::filesystem::path{} : settings_.discord_program.parent_path();
        openFileBrowser(std::move(request), apply);
        return;
    }
    if (row.id == Id::video_folder_reset) {
        settings_.video_folder.clear();
        settingsChanged(); audio_.context();
        settings_state_.selected[settings_state_.category] = std::max(0, settings_state_.row() - 1); // Its row is gone.
        return;
    }
    if (row.id == Id::video_folder) {
        const auto apply = [this](const std::filesystem::path& picked) {
            if (!settingsOpen() || picked.empty()) return;
            settings_.video_folder = picked;
            settingsChanged(); audio_.context();
        };
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = tr(L"Wybierz folder filmów");
        request.initial = settings_.video_folder.empty() ? userConfigDirectory() / L"media" : settings_.video_folder;
        request.native = [this, initial = request.initial] { return pickVideoFolder(hwnd_, initial); };
        openFileBrowser(std::move(request), apply);
        return;
    }
    if (row.id == Id::sound_folder) {
        const auto apply = [this](const std::filesystem::path& picked) {
            if (!settingsOpen()) return;
            settings_.sound_folder = picked;
            setUserSoundFolder(picked);
            settingsChanged(); // Lists the folder's files in the rows below.
            requestMusic();    // A theme missing before may be there now.
            requestSound(SoundCue::boot, settings_.boot_sound, false);
            audio_.context();
        };
        if (pick_sound_folder_) { // Tests: an injected picker answers at once.
            const auto picked = pick_sound_folder_(hwnd_, settings_.sound_folder);
            mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
            if (picked.empty()) InvalidateRect(hwnd_, nullptr, FALSE); else apply(picked);
            return;
        }
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = tr(L"Wybierz folder dźwięków");
        request.initial = settings_.sound_folder;
        request.native = [this, initial = settings_.sound_folder] { return pickSoundFolder(hwnd_, initial); };
        openFileBrowser(std::move(request), apply);
        return;
    }
    if (row.id == Id::tour) { // Back to the first-run state: the walkthrough runs now, and again at the next start until finished.
        settings_.tour_done = false;
        settings_dirty_ = true; settings_edited_ = std::chrono::steady_clock::now();
        startTour();
        return;
    }
    if (row.id == Id::start_reset) { startReset(); return; }
    if (row.id == Id::fps_access) {
        if (etw_access::state() != etw_access::State::missing) return;
        if (etw_access::grant()) {
            showNotification(NotificationKind::launch, tr(L"Uprawnienia nadane"), tr(L"Wyloguj się z Windows i zaloguj ponownie, aby pomiar FPS zadziałał."), 0, {NoticeTarget::Action::history});
            settingsChanged(); // Rebuilds the page: the row now says to sign in again.
        } else showNotification(NotificationKind::error, tr(L"Nie nadano uprawnień"), tr(L"Potrzebna jest zgoda administratora."));
        return;
    }
    if (row.id == Id::update) { updateAction(); return; } // Aktualizuj (one click), or look for one now.
    if (row.id == Id::logs) { // logs\launchme-app and logs\games.
        const auto folder = diagnostics::logsFolder().empty() ? userConfigDirectory() / L"logs" : diagnostics::logsFolder();
        std::error_code ec; std::filesystem::create_directories(folder / L"launchme-app", ec);
        if (execute_(hwnd_, GameAction{folder.wstring(), {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), folder.wstring(), 0, {NoticeTarget::Action::temporary});
        return;
    }
    if (row.id == Id::about) { // The data folder: crashes\ to send with a report.
        if (execute_(hwnd_, GameAction{userConfigDirectory().wstring(), {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), userConfigDirectory().wstring(), 0, {NoticeTarget::Action::temporary});
        return;
    }
    if (row.id == Id::discord || row.id == Id::save_resume_discord) { // The community server, in the browser.
        constexpr wchar_t invite[] = L"https://discord.gg/JrEwvwAMKu";
        if (execute_(hwnd_, GameAction{invite, {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć strony"), invite);
        return;
    }
    if (row.id == Id::autostart) {
        settings_.autostart = !settings_.autostart;
        if (!applyAutostart(settings_.autostart)) {
            settings_.autostart = !settings_.autostart;
            showNotification(NotificationKind::error, tr(L"Nie można zmienić uruchamiania z systemem"), L"");
        }
        settingsChanged(); audio_.context(); return;
    }
    if (row.id == Id::screenscraper) {
        const auto* field = screenscraper::findField(row.key);
        if (!field) return;
        if (settings_state_.editing) {
            if (!screenscraper::save(field->field, settings_secret_input_)) {
                showNotification(NotificationKind::error, tr(L"Nie udało się zapisać ustawienia ScreenScraper"),
                    field->field == screenscraper::Field::base_url ? tr(L"Adres musi zaczynać się od https://.") :
                    field->field == screenscraper::Field::output ? tr(L"Wpisz json albo xml.") :
                    tr(L"Sprawdź wartość i dostęp do katalogu konfiguracji."));
                return;
            }
            clearSecretInput();
            settings_state_.editing = false;
            buildSettingsRows();
        } else {
            clearSecretInput();
            // Text fields edit the current value; an emptied field returns to its default.
            settings_secret_input_ = screenscraper::value(field->field);
            settings_secret_selected_ = true;
            settings_state_.editing = true;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.control == Control::secret) {
        if (settings_state_.editing) {
            const bool saved = row.id == Id::steam_key ? saveUserSecret(L"steam_web_api_key.txt", settings_secret_input_) :
                               row.id == Id::rawg_key ? saveUserSecret(L"rawg_api_key.txt", settings_secret_input_) :
                               row.id == Id::sgdb_key ? saveUserSecret(L"steamgriddb_api_key.txt", settings_secret_input_) :
                               row.id == Id::thegamesdb_key ? saveUserSecret(L"thegamesdb_api_key.txt", settings_secret_input_) :
                               row.id == Id::igdb_client ? saveUserSecret(L"igdb_client_id.txt", settings_secret_input_) :
                               row.id == Id::igdb_secret ? saveUserSecret(L"igdb_client_secret.txt", settings_secret_input_) :
                               row.id == Id::deepl_key ? saveUserSecret(L"deepl_api_key.txt", settings_secret_input_) :
                               row.id == Id::sunshine_password ? saveUserSecret(L"sunshine_password.txt", settings_secret_input_) :
                               row.id == Id::itch_key ? saveUserSecret(L"itch_api_key.txt", settings_secret_input_) :
                               false;
            if (!saved) {
                showNotification(NotificationKind::error, tr(L"Nie udało się zapisać klucza"), tr(L"Sprawdź klucz i dostęp do katalogu konfiguracji."));
                return;
            }
            const bool sync_itch = row.id == Id::itch_key && !settings_secret_input_.empty();
            if (row.id == Id::deepl_key) descriptionTranslationReset(); // A new key: what it stopped at is asked again.
            clearSecretInput();
            settings_state_.editing = false;
            buildSettingsRows();
            if (sync_itch) syncItchLibrary();
        } else {
            clearSecretInput();
            settings_secret_input_ = row.id == Id::steam_key ? userSecret(L"STEAM_WEB_API_KEY", L"steam_web_api_key.txt") :
                                     row.id == Id::rawg_key ? userSecret(L"RAWG_API_KEY", L"rawg_api_key.txt") :
                                     row.id == Id::sgdb_key ? userSecret(L"STEAMGRIDDB_API_KEY", L"steamgriddb_api_key.txt") :
                                     row.id == Id::thegamesdb_key ? userSecret(L"THEGAMESDB_API_KEY", L"thegamesdb_api_key.txt") :
                                     row.id == Id::igdb_client ? userSecret(L"IGDB_CLIENT_ID", L"igdb_client_id.txt") :
                                     row.id == Id::igdb_secret ? userSecret(L"IGDB_CLIENT_SECRET", L"igdb_client_secret.txt") :
                                     row.id == Id::deepl_key ? userSecret(L"DEEPL_API_KEY", L"deepl_api_key.txt") :
                                     row.id == Id::sunshine_password ? userSecret(L"SUNSHINE_PASSWORD", L"sunshine_password.txt") :
                                     row.id == Id::itch_key ? userSecret(L"ITCH_API_KEY", L"itch_api_key.txt") : std::wstring{};
            settings_secret_selected_ = true;
            settings_state_.editing = true;
        }
    } else if (row.control == Control::choice) {
        if (!settings_state_.editing) { settings_state_.choice = row.choice; settings_state_.editing = true; }
        else if (row.choices[settings_state_.choice].custom) { openColorEditor(row); return; } // "Inny…".
        else settingsChoose(row);
    } else if (row.control == Control::slider) settings_state_.editing = !settings_state_.editing;
    else if (row.control == Control::layout) {
        if (row.id == Id::desktop_glass) { settings_.desktop_glass = !settings_.desktop_glass; settingsChanged(); }
        else setHomeLayout((row.choice + 1) % home_layout_count);
    }
    else if (row.control == Control::pictures) { settingsPicture(row.id, (row.choice + 1) % std::max(1, static_cast<int>(row.choices.size()))); return; }
    else { settingsToggle(row); return; }
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The choice picked from a row's list, applied at once.
// Motyw muzyczny → Własny plik…: an .mp3, .wav or .flac anywhere; it plays at once and the row names it.
void Launcher::pickMusicFile() {
    settings_state_.editing = false;
    const auto apply = [this](const std::filesystem::path& picked) {
        const bool studio = theme_.resume && theme_.current() == theme_ui::Tab::audio;
        if ((!settingsOpen() && !studio) || picked.empty()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
        settings_.music_path = picked;
        settings_.music_file.clear();
        requestMusic();
        settingsChanged();
        audio_.context();
    };
    file_browser::Request request;
    request.title = tr(L"Wybierz plik muzyki");
    request.extensions = {L".mp3", L".wav", L".flac"};
    if (!settings_.music_path.empty()) request.initial = settings_.music_path.parent_path();
    openFileBrowser(std::move(request), apply);
}

// High-consequence / destructive Settings actions require a second press ("Potwierdź") before executing.
bool Launcher::settingsNeedsConfirm(const settings_ui::Row& row) const {
    if (row.locked) return false;
    switch (row.id) {
    case Id::companion_forget:
    case Id::screenshots_extra:
    case Id::emulation_folder_extra:
    case Id::save_folder_remove:
    case Id::app_added:
    case Id::phone_paired:
    case Id::plugin_remove:
    case Id::gog_logout:
    case Id::epic_logout:
    case Id::amazon_logout:
    case Id::xbox_logout:
    case Id::ea_remove:
    case Id::battlenet_remove:
    case Id::screenscraper_clear:
    case Id::mod_cache:
    case Id::storage_clear_cache:
    case Id::profile_delete:
    case Id::save_restore_entry: // Overwrites the saves there now (a copy of them is kept: Przed ostatnim przywróceniem).
        return true;
    case Id::amazon_helper: return amazon_state_.helper;
    case Id::xbox_helper: return xbox_state_.helper;
    default: return false;
    }
}

// Rows whose button removes something: a red bin, then a red "Potwierdź" in its place (Renderer::drawDangerButton).
bool Launcher::settingsRemoves(const settings_ui::Row& row) const {
    if (row.control != Control::action) return false;
    switch (row.id) {
    case Id::drm_root: case Id::screenshots_extra: case Id::emulation_folder_extra: case Id::save_folder_remove: case Id::app_added:
    case Id::phone_paired: case Id::profile_delete: case Id::ea_remove: case Id::plugin_remove: case Id::home_row_delete:
#ifndef _WIN32
    case Id::prefix_delete:
#endif
        return true;
    case Id::battlenet_remove: return row.value == tr(L"Usuń"); // With OpenBNet it signs out.
    case Id::amazon_helper: return amazon_state_.helper && !amazon_state_.downloading;
    case Id::xbox_helper: return xbox_state_.helper && !xbox_state_.downloading;
    default: return false;
    }
}

// "Potwierdź" on a red button is taken back; true when one was asked.
bool Launcher::clearRemovals() {
    const bool asked = !storage_.confirm_delete_key.empty() || !plugin_catalogue_.confirm_remove.empty();
    storage_.confirm_delete_key.clear(); plugin_catalogue_.confirm_remove.clear();
    return asked;
}

// A row's badge button (Row::reset): its value back to the default (a game's option, compat_activate.cpp).
bool Launcher::settingsResetRow(const Row& row) {
    if (row.reset.empty()) return false;
    // Interfejs → Widoki biblioteki: every library of the kind follows the default view again.
    if (row.reset.starts_with("views:")) { resetLibraryViews(std::string_view(row.reset).substr(6)); return true; }
    // Pamięć masowa: two-press confirmed uninstall / Trash deletion of any game.
    if (row.reset.starts_with("storage-delete:")) return storageDeleteGame(row.reset.substr(15));
    if (row.reset.starts_with("plugin-remove:")) return pluginRemoveRow(row.reset.substr(14));
#ifndef _WIN32
    return compatResetOption(row);
#else
    return false;
#endif
}
// Delete and the pad's Y on the focused row.
bool Launcher::settingsResetFocused() {
    if (!settingsOpen() || !settings_state_.options || settings_state_.editing || editingSecret() || settings_rows_.empty()) return false;
    return settingsResetRow(settings_rows_[static_cast<size_t>(settings_state_.row())]);
}

void Launcher::settingsClick(float x, float y) {
    if (homeRowMoving()) { stopHomeRowMove(); return; } // A click puts the lifted collection down.
    const auto view = renderer_.viewport();
    const auto layout = Layout::of(view.width, view.height, settings_state_, settings_rows_);
    if (color_editor_.open) { colorEditorClick(x, y); return; }
    if (editingSecret()) {
        if (layout.import_help && layout.secretBrowse().contains(x, y)) browseCompanionImport();
        else if (layout.secretSave().contains(x, y)) { settings_secret_cancel_ = settings_secret_browse_ = false; settingsActivate(); }
        else if (layout.secretCancel().contains(x, y) || !layout.secretPanel().contains(x, y)) back();
        return;
    }
    if (settings_state_.editing && !settings_rows_.empty() && settings_rows_[settings_state_.row()].picker()) {
        const int count = static_cast<int>(settings_rows_[settings_state_.row()].pickList(settings_state_.tile).size());
        const settings_ui::PictureGrid grid{view.width, view.height, count};
        const bool pictures = settings_rows_[settings_state_.row()].pictures();
        const int choice = pictures ? grid.hit(x, y) : layout.hitChoice(x, y, count, settings_state_.choice);
        if (choice >= 0) { settings_state_.choice = choice; settingsActivate(); }
        else if (!(pictures ? grid.panel() : layout.picker(count)).contains(x, y)) back();
        return;
    }
    if (settings_state_.subpage() && layout.pageBack().contains(x, y)) { back(); return; }
    if (layout.backButton().contains(x, y)) {
        settings_state_.options = settings_state_.editing = false;
        back();
        return;
    }
    if (settings_save_failed_ && layout.saveStatus().contains(x, y)) { saveSettings(); return; }
    const int category = layout.hitRail(x, y, settings_motion_.valid ? std::optional{settings_motion_.top_scroll.value} : std::nullopt);
    if (category >= 0) {
        settings_state_.selectCategory(category);
        buildSettingsRows();
        settingsPreviewFocus();
        audio_.navigate();
        return;
    }
    const int index = layout.hitRow(x, y, static_cast<int>(settings_rows_.size()), settings_state_.offset());
    if (index < 0) return;
    const bool revealing = settings_rows_[index].dense && !(settings_state_.options && settings_state_.row() == index);
    settings_state_.enter(static_cast<int>(settings_rows_.size()));
    settings_state_.editing = false;
    settings_state_.selected[settings_state_.category] = index;
    const auto& row = settings_rows_[index];
    // A badge button: back to the default (or uninstall / delete). A dense row: its description first, then its control.
    if (!row.reset.empty() && !row.badge.empty() && layout.badge(index, settings_state_.offset(), row).contains(x, y)) {
        settingsResetRow(row);
        return;
    }
    if (revealing) {
        settings_state_.scroll[settings_state_.category] = Layout::of(view.width, view.height, settings_state_, settings_rows_)
            .ensureVisible(index, static_cast<int>(settings_rows_.size()), settings_state_.offset());
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.control == Control::platform) {
        settings_state_.subcontrol = 0;
        settings_state_.editing = (hasOptionsButton(row.id) ? layout.pluginCog(index, settings_state_.offset(), row) : layout.connect(index, settings_state_.offset())).contains(x, y);
        settingsActivate();
    } else if (row.control == Control::slider) {
        settings_state_.editing = true;
        if (layout.minus(index, settings_state_.offset()).contains(x, y)) settingsAdjust(-1);
        else if (layout.plus(index, settings_state_.offset()).contains(x, y)) settingsAdjust(1);
        else if (layout.track(index, settings_state_.offset()).contains(x, y)) {
            settings_dragging_ = true;
            SetCapture(hwnd_);
            mouseMove(x * view.scale, y * view.scale);
        }
    } else if (row.control == Control::avatar) {
        const int count = companion::lookCount();
        const int first = settings_ui::Layout::avatarFirst(row.choice, count);
        for (int option = 0; option < count; ++option)
            if (layout.avatarOption(index, settings_state_.offset(), option, count, first).contains(x, y)) {
                if (companion::character(static_cast<companion::Look>(option))->soon) { navigationBoundary(); break; } // "Wkrótce".
                settings_.companion_look = std::string(companion::lookKey(static_cast<companion::Look>(option)));
                settingsChanged(); audio_.context();
            }
    } else if (row.control == Control::layout) {
        // The slider: a tile half out of view comes into it once chosen.
        const float first = layout.layoutFirstOf(index, row.choice);
        if (layout.layoutBand(index, settings_state_.offset()).contains(x, y))
            for (int option = 0; option < home_layout_count; ++option)
                if (layout.layoutOption(index, settings_state_.offset(), option, first).contains(x, y)) { setHomeLayout(option); audio_.context(); break; }
    } else if (row.control == Control::pictures) {
        const int count = static_cast<int>(row.choices.size());
        for (int option = 0; option < count; ++option)
            if (layout.picture(index, settings_state_.offset(), option, count).contains(x, y)) { settingsPicture(settings_ui::Id(row.id), option); return; }
    } else if (tiled(row.control)) {
        const int count = static_cast<int>(row.tiles.size());
        const int tile = layout.hitTile(index, settings_state_.offset(), row.control, count, settings_state_.tile, x, y);
        if (tile >= 0) { settings_state_.tile = tile; settingsActivate(); }
    }
    else settingsActivate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A picture chosen in a Control::pictures row.
void Launcher::settingsPicture(settings_ui::Id id, int option) {
    if (id == Id::panel_mode && settings_.panel_combined != (option == 0)) {
        settings_.panel_combined = option == 0;
        settings_.handheld_panel = false; // The player's own choice: turning the handheld mode off leaves it.
        closeQuick();
        settingsChanged();
        buildSettingsRows();
    }
    if (id == Id::launch_tv_mode && settings_.launch_tv_mode != (option == 0)) { // Read at the next start; the mode now stays.
        settings_.launch_tv_mode = option == 0;
        settingsChanged();
        buildSettingsRows();
    }
    if (id == Id::details_mode && settings_.details_window != (option == 1)) {
        settings_.details_window = option == 1;
        settingsChanged();
        buildSettingsRows();
    }
    if (id == Id::menu_dialog && option != menuLook()) {
        setMenuLook(option);
        settingsChanged();
        buildSettingsRows();
    }
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::applyLanguage() {
    using LanguageChoice = AppSettings::LanguageChoice;
    const auto next = settings_.language == LanguageChoice::system ? i18n::systemLanguage() :
                      settings_.language == LanguageChoice::en ? i18n::Language::en :
                      settings_.language == LanguageChoice::pt_br ? i18n::Language::pt_br :
                      settings_.language == LanguageChoice::es ? i18n::Language::es :
                      settings_.language == LanguageChoice::de ? i18n::Language::de :
                      settings_.language == LanguageChoice::fr ? i18n::Language::fr : i18n::Language::pl;
    if (next == i18n::language()) return false;
    i18n::setLanguage(next);
    // Store descriptions and save-resume labels are localized: refresh in the new language.
    preview_.clear();
    if (settings_.save_resume) saveResumeRefreshAll();
    else { ++save_resume_.generation; save_resume_.entries.clear(); save_resume_.pending.clear(); save_resume_.catalog_scanned = false; }
    // Stand-in names are stored in the game list that buildShelves() copies from.
    for (auto& game : uninstalled_library_) {
        if (i18n::matches(game.name, loading_game_name)) game.name = tr(loading_game_name);
        else if (i18n::matches(game.name, missing_game_name)) game.name = tr(missing_game_name);
    }
    return true;
}

void Launcher::setHomeLayout(int option) {
    settings_preview_.focus(std::clamp(option, 0, home_layout_count - 1), GetTickCount64());
    const auto layout = static_cast<AppSettings::HomeLayout>(std::clamp(option, 0, home_layout_count - 1));
    if (settings_.home_layout == layout) return;
    // The console rows keep twelve games: rebuild Recent when entering or leaving them.
    const bool recent_count = layout == AppSettings::HomeLayout::psfive || settings_.home_layout == AppSettings::HomeLayout::psfive ||
                              layout == AppSettings::HomeLayout::snitch || settings_.home_layout == AppSettings::HomeLayout::snitch ||
                              layout == AppSettings::HomeLayout::glassy || settings_.home_layout == AppSettings::HomeLayout::glassy ||
                              layout == AppSettings::HomeLayout::strips || settings_.home_layout == AppSettings::HomeLayout::strips ||
                              layout == AppSettings::HomeLayout::showcase || settings_.home_layout == AppSettings::HomeLayout::showcase ||
                              layout == AppSettings::HomeLayout::blades || settings_.home_layout == AppSettings::HomeLayout::blades;
    settings_.home_layout = layout;
    category_rail_focus_ = false;
    closeCategoryMenu(); category_menu_progress_ = 0;
    xmb_column_ = 0; xmb_row_ = -1; xmb_rows_.clear();
    flix_row_ = 0;
    metro_page_ = 0; metro_scroll_ = metro_tab_ = 0; metro_tabs_ = false;
    psfive_action_ = psfive_top_ = psfive_details_ = -1;
    glassy_top_ = glassy_action_ = -1; glassy_scroll_ = 0; glassy_desc_scroll_ = 0;
    place_focus_ = place_last_ = -1;
    blade_page_ = places::Page::home;
    closeQuick(); quick_progress_ = 0; quick_circle_valid_ = false;
    // Metro pages keep a tile per category; positions from a row layout mean nothing there.
    if (layout == AppSettings::HomeLayout::metro) for (auto& category : categories_) category.selected = 0;
    category_ = 0;
    settingsChanged(recent_count);
    prefetchPosters(); // Queue artwork needed by the chosen layout; drop unused poster/capsule jobs.
}

void Launcher::settingsWheel(float mouse_x, float mouse_y, int amount) {
    if (!settingsOpen() || customEditorOpen()) return;
    const auto view = renderer_.viewport();
    if (!settings_state_.editing) {
        settings_state_.page_back_focused = false;
        if (settings_state_.icons_top && mouse_y / view.scale >= Layout::top_tile_top &&
            mouse_y / view.scale <= Layout::top_tile_top + Layout::top_tile_height) {
            settingsTopCategory(amount);
            return;
        }
        settings_state_.options = (settings_state_.icons_top || mouse_x / view.scale > Layout{view.width, view.height}.railRight()) && !settings_rows_.empty();
    }
    settingsMove(amount);
}
