// Input handling (keyboard, gamepad, mouse, scroll) for the Soundtrack Player:
// - Full-screen TV & Desktop view
// - Tryb TV compact mini-player popup above the bottom bar
// - Desktop Spotify-style bottom Now Playing bar
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <cmath>

using namespace music_ui;

namespace {
Rect musicScreenBounds(float width, float height, bool desktop, const Rect& dock, bool bar_shown) {
    if (!desktop) return {0.0f, 0.0f, width, height};
    const auto sheet = desktop_ui::artworkSheet(width, height, dock.left);
    const auto p = sheet.panel();
    const auto h = sheet.header();
    const float bottom = std::min(p.bottom, height - (bar_shown ? 68.0f : 0.0f));
    return {p.left, h.bottom, p.right, bottom};
}
} // namespace

bool Launcher::musicKey(UINT key, bool repeat) {
    if (!musicPlayerOpen()) return false;
    (void)repeat;
    music_.caret_since = std::chrono::steady_clock::now();

    // Global media shortcuts when not typing in search box.
    if (!music_.search_focused && key == VK_SPACE) {
        musicTogglePlayPause();
        return true;
    }

    if (music_.search_focused) {
        if (key == VK_ESCAPE) {
            music_.search_focused = false;
            music_.focus = music_.in_album ? FocusZone::tracks : FocusZone::list;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        if (key == VK_RETURN) {
            music_.search_focused = false;
            const auto q = trimmedQuery(music_.query);
            const bool is_url = q.find(L"youtube.com/") != std::wstring::npos ||
                                q.find(L"youtu.be/") != std::wstring::npos ||
                                q.find(L"music.youtube.com/") != std::wstring::npos;
            if (is_url) {
                music_.source_switch_target.reset();
                musicSearchYoutube(q);
            } else if (!music_.catalog_entries.empty()) {
                // Keep the filtered game/OST cards visible and focus the first match!
                music_.showing_yt_results = false;
                music_.source_switch_target.reset();
                music_.catalog_selected = 0;
                music_.focus = FocusZone::list;
            } else if (!q.empty()) {
                music_.source_switch_target.reset();
                musicSearchYoutube(q);
            } else {
                music_.focus = FocusZone::list;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        if (key == VK_BACK) {
            if (music_.caret > 0 && music_.caret <= music_.query.size()) {
                music_.query.erase(music_.caret - 1, 1);
                --music_.caret;
                if (music_.query.empty()) { music_.showing_yt_results = false; music_.yt_results.clear(); }
                musicBuildCatalog();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return true;
        }
        if (key == VK_DELETE) {
            if (music_.caret < music_.query.size()) {
                music_.query.erase(music_.caret, 1);
                musicBuildCatalog();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return true;
        }
        if (key == VK_LEFT && music_.caret > 0) { --music_.caret; InvalidateRect(hwnd_, nullptr, FALSE); return true; }
        if (key == VK_RIGHT && music_.caret < music_.query.size()) { ++music_.caret; InvalidateRect(hwnd_, nullptr, FALSE); return true; }
        if (key == VK_HOME) { music_.caret = 0; InvalidateRect(hwnd_, nullptr, FALSE); return true; }
        if (key == VK_END) { music_.caret = music_.query.size(); InvalidateRect(hwnd_, nullptr, FALSE); return true; }
        if (key == VK_DOWN) {
            music_.search_focused = false;
            music_.focus = music_.in_album ? FocusZone::tracks : FocusZone::list;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        return true;
    }

    if (key == VK_ESCAPE || key == VK_BACK) {
        if (music_.in_album) {
            music_.in_album = false;
            music_.album_loading = false;
            if (music_.pending_ytdlp_kind == MusicPlayerState::PendingYtDlp::open_game ||
                music_.pending_ytdlp_kind == MusicPlayerState::PendingYtDlp::open_yt_entry ||
                music_.pending_ytdlp_kind == MusicPlayerState::PendingYtDlp::switch_alt) {
                music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::none;
            }
            music_.focus = FocusZone::list;
            audio_.back();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        if (music_.showing_yt_results) {
            music_.showing_yt_results = false;
            music_.searching_yt = false;
            music_.source_switch_target.reset();
            if (music_.pending_ytdlp_kind == MusicPlayerState::PendingYtDlp::search_youtube)
                music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::none;
            music_.yt_results.clear();
            music_.query.clear();
            music_.caret = 0;
            musicBuildCatalog();
            audio_.back();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        closeMusicPlayer();
        audio_.back();
        return true;
    }

    const auto vp = renderer_.viewport();
    const auto dock = desktop_mode_ ? desktopDock() : settings_ui::Rect{0, 0, vp.width, vp.height};
    const ScreenLayout layout{musicScreenBounds(vp.width, vp.height, desktop_mode_, dock, musicDesktopBarShown()), desktop_mode_};
    const int cols = music_.showing_yt_results ? 1 : layout.catalogCols();

    if (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN) {
        const int dx = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : 0;
        const int dy = key == VK_UP ? -1 : key == VK_DOWN ? 1 : 0;
        return musicPad(dx, dy, false, false, false, false, false, false);
    }
    if (key == VK_RETURN) return musicPad(0, 0, true, false, false, false, false, false);
    if (key == 'F' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        music_.search_focused = true;
        music_.focus = FocusZone::search;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    (void)cols;
    return false;
}

bool Launcher::musicCharacter(wchar_t ch) {
    if (!musicPlayerOpen() || !music_.search_focused) return false;
    if (ch < 32 || ch == 127) return false;
    if (music_.query.size() >= 140) return true;
    music_.caret = std::min(music_.caret, music_.query.size());
    music_.query.insert(music_.caret, 1, ch);
    ++music_.caret;
    music_.caret_since = std::chrono::steady_clock::now();
    musicBuildCatalog();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool Launcher::musicPad(int dx, int dy, bool accept, bool back, bool x, bool y, bool lb, bool rb) {
    if (!musicPlayerOpen()) return false;
    if (x) { musicTogglePlayPause(); return true; }
    if (lb) { musicPrevious(); return true; }
    if (rb) { musicNext(false); return true; }
    if (y) {
        music_.focus = FocusZone::search;
        music_.search_focused = true;
        if (!desktop_mode_) openKeyboard();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (back) return musicKey(VK_ESCAPE, false);

    const auto vp = renderer_.viewport();
    const auto dock = desktop_mode_ ? desktopDock() : settings_ui::Rect{0, 0, vp.width, vp.height};
    const ScreenLayout layout{musicScreenBounds(vp.width, vp.height, desktop_mode_, dock, musicDesktopBarShown()), desktop_mode_};
    const int cols = music_.showing_yt_results ? 1 : layout.catalogCols();

    if (accept) {
        const bool steam_inst = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
        switch (music_.focus) {
        case FocusZone::back:
            if (music_.in_album) {
                music_.in_album = false;
                music_.focus = FocusZone::list;
            } else {
                closeMusicPlayer();
            }
            audio_.back();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        case FocusZone::filters:
            music_.showing_yt_results = false;
            music_.in_album = false;
            musicBuildCatalog();
            music_.focus = FocusZone::list;
            break;
        case FocusZone::search:
            music_.search_focused = true;
            if (!desktop_mode_) openKeyboard();
            break;
        case FocusZone::sort:
            music_.sort_mode = static_cast<SortMode>((static_cast<int>(music_.sort_mode) + 1) % sort_count);
            music_.catalog_selected = 0;
            music_.catalog_scroll = music_.catalog_scroll_target = 0;
            musicBuildCatalog();
            break;
        case FocusZone::list:
            musicOpenCatalogIndex(music_.catalog_selected);
            break;
        case FocusZone::album_actions: {
            const bool has_game = musicFindAlbumGame(music_.opened_album) != nullptr;
            if (steam_inst) {
                if (music_.album_action == 0) musicSwitchGameAlternative();
                else if (music_.album_action == 1) {
                    const std::string target_id = !music_.opened_album.game_key.empty()
                                                      ? ("game:" + music_.opened_album.game_key)
                                                      : ("yt:" + music_.opened_album.id);
                    music_.source_switch_target = MusicPlayerState::SourceSwitchContext{
                        target_id, music_.opened_album.game_key, music_.opened_album.title, music_.opened_album.cover_file};
                    music_.in_album = false;
                    music_.query = music_.opened_album.title;
                    music_.caret = music_.query.size();
                    musicSearchYoutube(music_.query);
                } else if (has_game && music_.album_action == 2) {
                    musicOpenAlbumGame();
                } else {
                    musicToggleFavorite(music_.opened_album.id);
                }
            } else {
                const int fav_idx = has_game ? 1 : 0;
                if (has_game && music_.album_action == 0) musicOpenAlbumGame();
                else if (music_.album_action == fav_idx) musicToggleFavorite(music_.opened_album.id);
                else if (music_.opened_album.source != "steam") musicSwitchGameAlternative();
            }
            break;
        }
        case FocusZone::tracks:
            if (music_.track_selected >= 0 && music_.track_selected < static_cast<int>(music_.opened_album.tracks.size()))
                musicPlayAlbum(music_.opened_album, music_.track_selected, music_.session.shuffle);
            break;
        case FocusZone::controls:
            if (music_.control_index == 0) musicToggleShuffle();
            else if (music_.control_index == 1) musicPrevious();
            else if (music_.control_index == 2) musicTogglePlayPause();
            else if (music_.control_index == 3) musicNext(false);
            else if (music_.control_index == 4) musicCycleRepeat();
            else if (music_.control_index == 5) musicStop();
            break;
        case FocusZone::volume:
            musicTogglePlayPause();
            break;
        }
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    if (dx == 0 && dy == 0) return false;

    auto ensureCatalogVisible = [&] {
        if (music_.catalog_entries.empty()) return;
        const auto area = music_.showing_yt_results ? layout.leftPane() : layout.gridArea();
        const auto r = music_.showing_yt_results
                           ? layout.searchResultRow(static_cast<size_t>(music_.catalog_selected), music_.catalog_scroll_target)
                           : layout.catalogCard(static_cast<size_t>(music_.catalog_selected), music_.catalog_scroll_target);
        if (r.top < area.top) music_.catalog_scroll_target = std::max(0.0f, music_.catalog_scroll_target - (area.top - r.top) - 12.0f);
        else if (r.bottom > area.bottom) music_.catalog_scroll_target += (r.bottom - area.bottom) + 12.0f;
    };
    auto ensureTrackVisible = [&] {
        if (music_.opened_album.tracks.empty()) return;
        const bool steam_inst = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
        const auto area = layout.trackListArea(steam_inst);
        const auto r = layout.trackRow(static_cast<size_t>(music_.track_selected), music_.track_scroll_target, steam_inst);
        if (r.top < area.top) music_.track_scroll_target = std::max(0.0f, music_.track_scroll_target - (area.top - r.top) - 8.0f);
        else if (r.bottom > area.bottom) music_.track_scroll_target += (r.bottom - area.bottom) + 8.0f;
    };

    const bool has_filters = !music_.in_album && !music_.showing_yt_results;
    const bool has_sort = has_filters && (music_.filter == Filter::all || music_.filter == Filter::steam_ost);

    switch (music_.focus) {
    case FocusZone::back:
        if (dx > 0) { music_.focus = FocusZone::search; }
        else if (dy > 0) { music_.focus = music_.in_album ? FocusZone::album_actions : (has_filters ? FocusZone::filters : FocusZone::list); }
        break;
    case FocusZone::search:
        if (dx < 0 && !desktop_mode_) { music_.focus = FocusZone::back; }
        else if (dy > 0) { music_.focus = music_.in_album ? FocusZone::album_actions : (has_filters ? FocusZone::filters : FocusZone::list); }
        break;
    case FocusZone::filters:
        if (dx != 0) {
            const int next = static_cast<int>(music_.filter) + dx;
            if (next < 0) {
                navigationBoundary();
            } else if (next >= filter_count) {
                if (has_sort) music_.focus = FocusZone::sort;
                else music_.focus = FocusZone::controls;
            } else {
                music_.filter = static_cast<Filter>(next);
                music_.showing_yt_results = false;
                music_.in_album = false;
                music_.catalog_selected = 0;
                music_.catalog_scroll = music_.catalog_scroll_target = 0;
                musicBuildCatalog();
            }
        } else if (dy < 0) {
            music_.focus = FocusZone::search;
        } else if (dy > 0) {
            music_.focus = FocusZone::list;
        }
        break;
    case FocusZone::sort:
        if (dx < 0) { music_.focus = FocusZone::filters; }
        else if (dx > 0) { music_.focus = FocusZone::controls; }
        else if (dy < 0) { music_.focus = FocusZone::search; }
        else if (dy > 0) { music_.focus = FocusZone::list; }
        break;
    case FocusZone::list:
        if (music_.catalog_entries.empty()) {
            if (dy < 0) music_.focus = has_filters ? FocusZone::filters : FocusZone::search;
            else if (dx > 0) music_.focus = FocusZone::controls;
            break;
        }
        if (dx != 0) {
            const int col = music_.catalog_selected % cols;
            if (dx > 0 && (col == cols - 1 || music_.catalog_selected + 1 >= static_cast<int>(music_.catalog_entries.size()))) {
                music_.focus = FocusZone::controls;
            } else if (dx < 0 && col == 0) {
                navigationBoundary();
            } else {
                music_.catalog_selected = std::clamp(music_.catalog_selected + dx, 0, static_cast<int>(music_.catalog_entries.size()) - 1);
                ensureCatalogVisible();
            }
        } else if (dy != 0) {
            const int next = music_.catalog_selected + dy * cols;
            if (next < 0) music_.focus = has_filters ? FocusZone::filters : FocusZone::search;
            else if (next < static_cast<int>(music_.catalog_entries.size())) {
                music_.catalog_selected = next;
                ensureCatalogVisible();
            }
        }
        break;
    case FocusZone::album_actions: {
        const bool steam_inst = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
        const bool has_game = musicFindAlbumGame(music_.opened_album) != nullptr;
        const int max_act = steam_inst ? (has_game ? 3 : 2)
                                       : ((has_game ? 1 : 0) + (music_.opened_album.source != "steam" ? 1 : 0));
        if (dx != 0) {
            if (dx > 0 && music_.album_action >= max_act) music_.focus = FocusZone::controls;
            else if (dx < 0 && music_.album_action == 0 && !desktop_mode_) music_.focus = FocusZone::back;
            else music_.album_action = std::clamp(music_.album_action + dx, 0, max_act);
        } else if (dy < 0) {
            music_.focus = !desktop_mode_ ? FocusZone::back : FocusZone::search;
        } else if (dy > 0 && !music_.opened_album.tracks.empty()) {
            music_.focus = FocusZone::tracks;
        }
        break;
    }
    case FocusZone::tracks:
        if (dx > 0) { music_.focus = FocusZone::controls; }
        else if (dy != 0) {
            const int next = music_.track_selected + dy;
            if (next < 0) music_.focus = FocusZone::album_actions;
            else if (next < static_cast<int>(music_.opened_album.tracks.size())) {
                music_.track_selected = next;
                ensureTrackVisible();
            }
        }
        break;
    case FocusZone::controls:
        if (dx != 0) {
            if (dx < 0 && music_.control_index == 0)
                music_.focus = music_.in_album ? FocusZone::tracks : FocusZone::list;
            else
                music_.control_index = std::clamp(music_.control_index + dx, 0, 5);
        } else if (dy < 0) {
            music_.focus = FocusZone::search;
        } else if (dy > 0) {
            music_.focus = FocusZone::volume;
        }
        break;
    case FocusZone::volume:
        if (dx != 0) {
            musicSetVolume(settings_.music_player_volume + 0.05f * static_cast<float>(dx));
        } else if (dy < 0) {
            music_.focus = FocusZone::controls;
        }
        break;
    }

    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool Launcher::musicClick(float x, float y, bool double_click) {
    if (!musicPlayerOpen()) return false;
    (void)double_click;
    const auto view = desktop_mode_ ? renderer_.desktopViewport() : renderer_.viewport();
    const float lx = x / view.scale, ly = y / view.scale;
    const auto dock = desktop_mode_ ? desktopDock() : settings_ui::Rect{0, 0, view.width, view.height};
    const ScreenLayout layout{musicScreenBounds(view.width, view.height, desktop_mode_, dock, musicDesktopBarShown()), desktop_mode_};

    // TV top-left native Back button.
    if (!desktop_mode_ && hitRect(layout.backButton(), lx, ly)) {
        if (music_.in_album) {
            music_.in_album = false;
            music_.focus = FocusZone::list;
            audio_.back();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            closeMusicPlayer();
            audio_.back();
        }
        return true;
    }

    // Row 1: Search clear button & search box.
    if (!music_.query.empty() && hitRect(layout.searchClearRect(), lx, ly)) {
        music_.query.clear();
        music_.caret = 0;
        music_.showing_yt_results = false;
        music_.yt_results.clear();
        musicBuildCatalog();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (hitRect(layout.searchRect(), lx, ly)) {
        music_.search_focused = true;
        music_.focus = FocusZone::search;
        music_.caret = music_.query.size();
        music_.caret_since = std::chrono::steady_clock::now();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    music_.search_focused = false;

    // Row 2: Library-style filter chips + sort button right above the catalog grid.
    const bool has_filters = !music_.in_album && !music_.showing_yt_results;
    const bool has_sort = has_filters && (music_.filter == Filter::all || music_.filter == Filter::steam_ost);
    if (has_filters) {
        for (int i = 0; i < filter_count; ++i) {
            if (hitRect(layout.filterChipRect(i), lx, ly)) {
                music_.filter = static_cast<Filter>(i);
                music_.in_album = false;
                music_.showing_yt_results = false;
                music_.catalog_selected = 0;
                music_.catalog_scroll = music_.catalog_scroll_target = 0;
                musicBuildCatalog();
                audio_.navigate();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return true;
            }
        }
        if (has_sort && hitRect(layout.sortButtonRect(true), lx, ly)) {
            music_.sort_mode = static_cast<SortMode>((static_cast<int>(music_.sort_mode) + 1) % sort_count);
            music_.catalog_selected = 0;
            music_.catalog_scroll = music_.catalog_scroll_target = 0;
            musicBuildCatalog();
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
    }

    // Right pane: click Now Playing cover/title to jump straight to the currently playing album's tracklist!
    if (music_.active && !music_.playing_album.tracks.empty() &&
        (hitRect(layout.nowCover(), lx, ly) || hitRect(layout.nowTitleArea(), lx, ly))) {
        musicOpenPlayingAlbum();
        return true;
    }
    // Right pane: seek bar, transport controls, volume bar, up-next rows.
    if (hitRect(layout.progressBar(), lx, ly) && music_.active) {
        const auto pb = layout.progressBar();
        const float frac = std::clamp((lx - pb.left) / std::max(1.0f, pb.right - pb.left), 0.0f, 1.0f);
        music_.dragging_seek = true;
        double start = 0.0, dur = music_.track_duration;
        if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
            const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
            if (cur.end_sec > cur.start_sec) { start = cur.start_sec; dur = cur.end_sec - cur.start_sec; }
        }
        if (dur > 0.0) musicSeek(start + frac * dur);
        return true;
    }
    for (int i = 0; i < 6; ++i) {
        if (hitRect(layout.controlButton(i), lx, ly)) {
            music_.control_index = i;
            if (i == 0) musicToggleShuffle();
            else if (i == 1) musicPrevious();
            else if (i == 2) musicTogglePlayPause();
            else if (i == 3) musicNext(false);
            else if (i == 4) musicCycleRepeat();
            else if (i == 5) musicStop();
            return true;
        }
    }
    if (hitRect(layout.volumeBar(), lx, ly)) {
        const auto vb = layout.volumeBar();
        music_.dragging_volume = true;
        musicSetVolume(std::clamp((lx - vb.left) / std::max(1.0f, vb.right - vb.left), 0.0f, 1.0f));
        return true;
    }
    // Clickable "Następne w kolejce" rows in the right pane!
    if (music_.active && !music_.play_order.empty()) {
        const auto up = layout.upNextArea();
        const auto cur_it = std::find(music_.play_order.begin(), music_.play_order.end(), music_.playing_index);
        if (cur_it != music_.play_order.end()) {
            size_t pos = static_cast<size_t>(cur_it - music_.play_order.begin()) + 1;
            for (size_t k = 0; k < 4 && pos < music_.play_order.size(); ++k, ++pos) {
                const auto rr = layout.upNextRow(k);
                if (rr.bottom > up.bottom) break;
                if (hitRect(rr, lx, ly)) {
                    const int ti = music_.play_order[pos];
                    if (ti >= 0 && ti < static_cast<int>(music_.playing_album.tracks.size())) {
                        musicPlayTrackIndex(ti, 0.0);
                        return true;
                    }
                }
            }
        }
    }

    // Left pane: Album view OR Catalog view.
    if (music_.in_album) {
        if (desktop_mode_ && hitRect(layout.albumBackBtn(), lx, ly)) {
            music_.in_album = false;
            music_.focus = FocusZone::list;
            audio_.back();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        const bool steam_inst = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
        const bool can_switch_yt = music_.opened_album.source != "steam";
        const bool has_game = musicFindAlbumGame(music_.opened_album) != nullptr;
        if (has_game && hitRect(layout.albumGameBtn(can_switch_yt), lx, ly)) {
            musicOpenAlbumGame();
            return true;
        }
        if (hitRect(layout.albumFavoriteBtn(can_switch_yt), lx, ly)) {
            musicToggleFavorite(music_.opened_album.id);
            return true;
        }
        if (can_switch_yt && hitRect(layout.albumSourceBtn(), lx, ly)) {
            musicSwitchGameAlternative();
            return true;
        }
        if (steam_inst) {
            if (hitRect(layout.albumInstallBtn(0), lx, ly)) {
                musicSwitchGameAlternative();
                return true;
            }
            if (hitRect(layout.albumInstallBtn(1), lx, ly)) {
                const std::string target_id = !music_.opened_album.game_key.empty()
                                                  ? ("game:" + music_.opened_album.game_key)
                                                  : ("yt:" + music_.opened_album.id);
                music_.source_switch_target = MusicPlayerState::SourceSwitchContext{
                    target_id, music_.opened_album.game_key, music_.opened_album.title, music_.opened_album.cover_file};
                music_.in_album = false;
                music_.query = music_.opened_album.title;
                music_.caret = music_.query.size();
                musicSearchYoutube(music_.query);
                return true;
            }
        }
        const auto area = layout.trackListArea(steam_inst);
        if (hitRect(area, lx, ly)) {
            for (size_t i = 0; i < music_.opened_album.tracks.size(); ++i) {
                const auto r = layout.trackRow(i, music_.track_scroll, steam_inst);
                if (r.bottom < area.top || r.top > area.bottom) continue;
                if (hitRect(r, lx, ly)) {
                    music_.track_selected = static_cast<int>(i);
                    musicPlayAlbum(music_.opened_album, static_cast<int>(i), music_.session.shuffle);
                    return true;
                }
            }
        }
    } else {
        const auto area = music_.showing_yt_results ? layout.leftPane() : layout.gridArea();
        if (hitRect(area, lx, ly)) {
            if (music_.showing_yt_results && hitRect(layout.ytResultsBackRect(), lx, ly)) {
                music_.showing_yt_results = false;
                music_.searching_yt = false;
                music_.source_switch_target.reset();
                if (music_.pending_ytdlp_kind == MusicPlayerState::PendingYtDlp::search_youtube)
                    music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::none;
                music_.yt_results.clear();
                music_.catalog_scroll = music_.catalog_scroll_target = 0;
                musicBuildCatalog();
                audio_.back();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return true;
            }
            for (size_t i = 0; i < music_.catalog_entries.size(); ++i) {
                const auto r = music_.showing_yt_results ? layout.searchResultRow(i, music_.catalog_scroll)
                                                         : layout.catalogCard(i, music_.catalog_scroll);
                if (r.bottom < area.top || r.top > area.bottom) continue;
                if (hitRect(r, lx, ly)) {
                    music_.catalog_selected = static_cast<int>(i);
                    musicOpenCatalogIndex(static_cast<int>(i));
                    return true;
                }
            }
            if (!music_.showing_yt_results && !trimmedQuery(music_.query).empty()) {
                const auto banner = layout.ytSearchBannerRect(music_.catalog_entries.size(), music_.catalog_scroll);
                if (hitRect(banner, lx, ly)) {
                    musicSearchYoutube(music_.query);
                    return true;
                }
            }
        }
    }
    return false;
}

bool Launcher::musicMove(float x, float y) {
    if (!musicPlayerOpen()) return false;
    const auto view = desktop_mode_ ? renderer_.desktopViewport() : renderer_.viewport();
    const float lx = x / view.scale, ly = y / view.scale;
    const auto dock = desktop_mode_ ? desktopDock() : settings_ui::Rect{0, 0, view.width, view.height};
    const ScreenLayout layout{musicScreenBounds(view.width, view.height, desktop_mode_, dock, musicDesktopBarShown()), desktop_mode_};

    if (music_.dragging_seek && music_.active) {
        const auto pb = layout.progressBar();
        const float frac = std::clamp((lx - pb.left) / std::max(1.0f, pb.right - pb.left), 0.0f, 1.0f);
        double start = 0.0, dur = music_.track_duration;
        if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
            const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
            if (cur.end_sec > cur.start_sec) { start = cur.start_sec; dur = cur.end_sec - cur.start_sec; }
        }
        if (dur > 0.0) musicSeek(start + frac * dur);
        return true;
    }
    if (music_.dragging_volume) {
        const auto vb = layout.volumeBar();
        musicSetVolume(std::clamp((lx - vb.left) / std::max(1.0f, vb.right - vb.left), 0.0f, 1.0f));
        return true;
    }

    int prev_part = music_.hover_part, prev_idx = music_.hover_index;
    music_.hover_part = -1;
    music_.hover_index = -1;
    if (hitRect(layout.searchRect(), lx, ly)) {
        music_.hover_part = (!music_.query.empty() && hitRect(layout.searchClearRect(), lx, ly)) ? 7 : 6;
        music_.hover_index = 0;
    } else if (music_.active && !music_.playing_album.tracks.empty() &&
               (hitRect(layout.nowCover(), lx, ly) || hitRect(layout.nowTitleArea(), lx, ly))) {
        music_.hover_part = 7;
        music_.hover_index = 25;
    } else if (hitRect(layout.progressBar(), lx, ly) || hitRect(layout.volumeBar(), lx, ly)) {
        music_.hover_part = 7;
        music_.hover_index = 10;
    } else {
        for (int i = 0; i < 6; ++i) {
            if (hitRect(layout.controlButton(i), lx, ly)) { music_.hover_part = 7; music_.hover_index = i; break; }
        }
    }
    if (music_.hover_part < 0 && music_.active && !music_.play_order.empty()) {
        const auto up = layout.upNextArea();
        const auto cur_it = std::find(music_.play_order.begin(), music_.play_order.end(), music_.playing_index);
        if (cur_it != music_.play_order.end()) {
            size_t pos = static_cast<size_t>(cur_it - music_.play_order.begin()) + 1;
            for (size_t k = 0; k < 4 && pos < music_.play_order.size(); ++k, ++pos) {
                const auto rr = layout.upNextRow(k);
                if (rr.bottom > up.bottom) break;
                if (hitRect(rr, lx, ly)) { music_.hover_part = 5; music_.hover_index = static_cast<int>(k); break; }
            }
        }
    }
    if (music_.hover_part >= 0) {
        // Already matched top search / right pane controls / Up Next.
    } else if (music_.in_album) {
        const bool steam_inst = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
        const bool can_switch_yt = music_.opened_album.source != "steam";
        const bool has_game = musicFindAlbumGame(music_.opened_album) != nullptr;
        if (desktop_mode_ && hitRect(layout.albumBackBtn(), lx, ly)) { music_.hover_part = 7; music_.hover_index = 20; }
        else if (has_game && hitRect(layout.albumGameBtn(can_switch_yt), lx, ly)) { music_.hover_part = 7; music_.hover_index = 24; }
        else if (hitRect(layout.albumFavoriteBtn(can_switch_yt), lx, ly)) { music_.hover_part = 7; music_.hover_index = 21; }
        else if (can_switch_yt && hitRect(layout.albumSourceBtn(), lx, ly)) { music_.hover_part = 7; music_.hover_index = 22; }
        else if (steam_inst && (hitRect(layout.albumInstallBtn(0), lx, ly) || hitRect(layout.albumInstallBtn(1), lx, ly))) { music_.hover_part = 7; music_.hover_index = 23; }
        else {
            const auto area = layout.trackListArea(steam_inst);
            if (hitRect(area, lx, ly)) {
                for (size_t i = 0; i < music_.opened_album.tracks.size(); ++i) {
                    const auto r = layout.trackRow(i, music_.track_scroll, steam_inst);
                    if (r.bottom < area.top || r.top > area.bottom) continue;
                    if (hitRect(r, lx, ly)) { music_.hover_part = 2; music_.hover_index = static_cast<int>(i); break; }
                }
            }
        }
    } else {
        const bool has_filters = !music_.showing_yt_results;
        const bool has_sort = has_filters && (music_.filter == Filter::all || music_.filter == Filter::steam_ost);
        bool hit_bar = false;
        if (has_filters) {
            for (int i = 0; i < filter_count; ++i) {
                if (hitRect(layout.filterChipRect(i), lx, ly)) {
                    music_.hover_part = 3;
                    music_.hover_index = i;
                    hit_bar = true;
                    break;
                }
            }
            if (!hit_bar && has_sort && hitRect(layout.sortButtonRect(true), lx, ly)) {
                music_.hover_part = 4;
                music_.hover_index = 0;
                hit_bar = true;
            }
        }
        const auto area = music_.showing_yt_results ? layout.leftPane() : layout.gridArea();
        if (!hit_bar && hitRect(area, lx, ly)) {
            for (size_t i = 0; i < music_.catalog_entries.size(); ++i) {
                const auto r = music_.showing_yt_results ? layout.searchResultRow(i, music_.catalog_scroll)
                                                         : layout.catalogCard(i, music_.catalog_scroll);
                if (r.bottom < area.top || r.top > area.bottom) continue;
                if (hitRect(r, lx, ly)) { music_.hover_part = 1; music_.hover_index = static_cast<int>(i); break; }
            }
        }
    }
    if (prev_part != music_.hover_part || prev_idx != music_.hover_index) InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::musicUp() {
    music_.dragging_seek = false;
    music_.dragging_volume = false;
}

bool Launcher::musicWheel(float x, float y, int delta) {
    if (!musicPlayerOpen()) return false;
    const auto view = desktop_mode_ ? renderer_.desktopViewport() : renderer_.viewport();
    const float lx = x / view.scale, ly = y / view.scale;
    const auto dock = desktop_mode_ ? desktopDock() : settings_ui::Rect{0, 0, view.width, view.height};
    const ScreenLayout layout{musicScreenBounds(view.width, view.height, desktop_mode_, dock, musicDesktopBarShown()), desktop_mode_};
    if (!hitRect(layout.leftPane(), lx, ly)) return false;

    const float step = -static_cast<float>(delta) * 0.65f;
    if (music_.in_album) {
        const bool steam_inst = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
        const auto area = layout.trackListArea(steam_inst);
        const float content = static_cast<float>(music_.opened_album.tracks.size()) * (ScreenLayout::track_row_h + ScreenLayout::track_row_gap);
        const float max_s = std::max(0.0f, content - (area.bottom - area.top) + 12.0f);
        music_.track_scroll_target = std::clamp(music_.track_scroll_target + step, 0.0f, max_s);
    } else {
        const auto area = music_.showing_yt_results ? layout.leftPane() : layout.gridArea();
        float content = 0.0f;
        if (music_.showing_yt_results) {
            content = static_cast<float>(music_.catalog_entries.size()) * (ScreenLayout::search_row_h + ScreenLayout::search_row_gap);
        } else {
            const int cols = layout.catalogCols();
            const int rows = (static_cast<int>(music_.catalog_entries.size()) + cols - 1) / std::max(1, cols);
            content = static_cast<float>(rows) * (layout.catalogCardH() + layout.catalogCellGap());
        }
        const float max_s = std::max(0.0f, content - (area.bottom - area.top) + 16.0f);
        music_.catalog_scroll_target = std::clamp(music_.catalog_scroll_target + step, 0.0f, max_s);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// ---- Tryb TV compact mini-player popup over bottom bar ------------------------------------------

bool Launcher::musicPopupKey(UINT key, bool repeat) {
    if (!music_.popup_open) return false;
    (void)repeat;
    if (key == VK_ESCAPE || key == VK_BACK) {
        closeMusicPopup();
        audio_.back();
        return true;
    }
    if (key == VK_UP) {
        music_.popup_row = std::max(0, music_.popup_row - 1);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (key == VK_DOWN) {
        music_.popup_row = std::min(2, music_.popup_row + 1);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (key == VK_LEFT || key == VK_RIGHT) {
        const int dir = key == VK_LEFT ? -1 : 1;
        if (music_.popup_row == 0) {
            music_.popup_button = std::clamp(music_.popup_button + dir, 0, 3);
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (music_.popup_row == 1) {
            musicSetVolume(settings_.music_player_volume + 0.05f * static_cast<float>(dir));
        }
        return true;
    }
    if (key == VK_RETURN || key == VK_SPACE) {
        if (music_.popup_row == 0) {
            if (music_.popup_button == 0) musicPrevious();
            else if (music_.popup_button == 1) musicTogglePlayPause();
            else if (music_.popup_button == 2) musicNext(false);
            else if (music_.popup_button == 3) musicStop();
        } else if (music_.popup_row == 2) {
            closeMusicPopup();
            openMusicPlayer();
        }
        return true;
    }
    return false;
}

bool Launcher::musicPopupClick(float x, float y) {
    if (!music_.popup_open) return false;
    const auto view = renderer_.viewport();
    const float lx = x / view.scale, ly = y / view.scale;
    music_ui::PopupView pv;
    musicFillPopup(pv);
    const PopupLayout layout{view.width, pv.anchor_x, pv.bottom_y};
    if (!hitRect(layout.panel(), lx, ly)) {
        closeMusicPopup();
        return true;
    }
    for (int i = 0; i < 4; ++i) {
        if (hitRect(layout.transportButton(i), lx, ly)) {
            music_.popup_row = 0;
            music_.popup_button = i;
            if (i == 0) musicPrevious();
            else if (i == 1) musicTogglePlayPause();
            else if (i == 2) musicNext(false);
            else if (i == 3) musicStop();
            return true;
        }
    }
    if (hitRect(layout.volumeSlider(), lx, ly)) {
        const auto s = layout.volumeSlider();
        music_.popup_row = 1;
        musicSetVolume(std::clamp((lx - s.left) / std::max(1.0f, s.right - s.left), 0.0f, 1.0f));
        return true;
    }
    if (hitRect(layout.openFullRow(), lx, ly)) {
        closeMusicPopup();
        openMusicPlayer();
        return true;
    }
    return true;
}

// ---- Desktop Spotify-style bottom Now Playing bar -----------------------------------------------

bool Launcher::musicDesktopBarClick(float x, float y) {
    if (!musicDesktopBarShown()) return false;
    const auto view = renderer_.desktopViewport();
    const float lx = x / view.scale, ly = y / view.scale;
    const auto layout = musicDesktopBarLayout();
    if (!hitRect(layout.bounds, lx, ly)) return false;

    if (hitRect(layout.closeButton(), lx, ly)) {
        music_.bar_dismissed = true;
        musicStop();
        return true;
    }
    if (hitRect(layout.infoArea(), lx, ly)) {
        openMusicPlayer();
        return true;
    }
    for (int i = 0; i < 5; ++i) {
        if (hitRect(layout.transportButton(i), lx, ly)) {
            if (i == 0) musicToggleShuffle();
            else if (i == 1) musicPrevious();
            else if (i == 2) musicTogglePlayPause();
            else if (i == 3) musicNext(false);
            else if (i == 4) musicCycleRepeat();
            return true;
        }
    }
    if (hitRect(layout.seekBar(), lx, ly)) {
        const auto sb = layout.seekBar();
        const float frac = std::clamp((lx - sb.left) / std::max(1.0f, sb.right - sb.left), 0.0f, 1.0f);
        music_.dragging_bar_seek = true;
        double start = 0.0, dur = music_.track_duration;
        if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
            const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
            if (cur.end_sec > cur.start_sec) { start = cur.start_sec; dur = cur.end_sec - cur.start_sec; }
        }
        if (dur > 0.0) musicSeek(start + frac * dur);
        return true;
    }
    if (hitRect(layout.volumeBar(), lx, ly)) {
        const auto vb = layout.volumeBar();
        music_.dragging_bar_volume = true;
        musicSetVolume(std::clamp((lx - vb.left) / std::max(1.0f, vb.right - vb.left), 0.0f, 1.0f));
        return true;
    }
    return true;
}

bool Launcher::musicDesktopBarMove(float x, float y) {
    if (!musicDesktopBarShown()) return false;
    const auto view = renderer_.desktopViewport();
    const float lx = x / view.scale, ly = y / view.scale;
    const auto layout = musicDesktopBarLayout();
    if (music_.dragging_bar_seek) {
        const auto sb = layout.seekBar();
        const float frac = std::clamp((lx - sb.left) / std::max(1.0f, sb.right - sb.left), 0.0f, 1.0f);
        double start = 0.0, dur = music_.track_duration;
        if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
            const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
            if (cur.end_sec > cur.start_sec) { start = cur.start_sec; dur = cur.end_sec - cur.start_sec; }
        }
        if (dur > 0.0) musicSeek(start + frac * dur);
        return true;
    }
    if (music_.dragging_bar_volume) {
        const auto vb = layout.volumeBar();
        musicSetVolume(std::clamp((lx - vb.left) / std::max(1.0f, vb.right - vb.left), 0.0f, 1.0f));
        return true;
    }
    int next = -1;
    if (hitRect(layout.bounds, lx, ly)) {
        for (int i = 0; i < 5; ++i) if (hitRect(layout.transportButton(i), lx, ly)) { next = i; break; }
        if (next < 0 && hitRect(layout.infoArea(), lx, ly)) next = 5;
        if (next < 0 && hitRect(layout.seekBar(), lx, ly)) next = 6;
        if (next < 0 && hitRect(layout.volumeBar(), lx, ly)) next = 7;
        if (next < 0 && hitRect(layout.closeButton(), lx, ly)) next = 8;
    }
    if (next != music_.bar_hover) {
        music_.bar_hover = next;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    return hitRect(layout.bounds, lx, ly);
}

void Launcher::musicDesktopBarUp() {
    music_.dragging_bar_seek = false;
    music_.dragging_bar_volume = false;
}
