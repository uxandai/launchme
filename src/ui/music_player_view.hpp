#pragma once
// Pure geometry, snapshot data, and hit-testing for the built-in Soundtrack Player:
// - Full-screen Spotify-like screen (shared between Tryb TV and Desktop)
// - Desktop bottom Now Playing bar (Spotify-style, shown when a track is loaded)
// - Tryb TV compact mini-player popup anchored over the bottom bar's Muzyka button
#include "../i18n/i18n.hpp"
#include "quick_menu.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace music_ui {

using settings_ui::Rect;

enum class Filter { all, steam_ost, favorites, recent_listened };
constexpr int filter_count = 4;

enum class SortMode { recent_played, recent_listened, alpha };
constexpr int sort_count = 3;

inline const wchar_t* sortLabel(SortMode mode) {
    switch (mode) {
    case SortMode::recent_played: return tr(L"Ostatnio grane");
    case SortMode::recent_listened: return tr(L"Ostatnio słuchane");
    case SortMode::alpha: return tr(L"Alfabetycznie");
    }
    return L"";
}

inline const wchar_t* filterLabel(Filter filter) {
    switch (filter) {
    case Filter::all: return tr(L"Wszystkie");
    case Filter::steam_ost: return tr(L"Steam OST");
    case Filter::favorites: return tr(L"Ulubione");
    case Filter::recent_listened: return tr(L"Ostatnio słuchane");
    }
    return L"";
}

// Which zone holds focus in TV / keyboard navigation.
enum class FocusZone { back, search, filters, sort, list, album_actions, tracks, seek, controls, volume };

struct CatalogRow {
    std::string id;          // Game key, steam:<appid>, ytpl:<id>, ytvid:<id>
    std::wstring title;
    std::wstring subtitle;   // Platform / Steam OST / YouTube channel · tracks
    int cover_slot = -1;     // Renderer music cover slot (-1 = fallback glyph)
    bool steam_ost = false;
    bool steam_installed = false;
    bool favorite = false;
    bool is_playlist = false;
    bool playing_now = false;
};

struct TrackRow {
    std::string id;
    std::wstring title;
    std::wstring artist;
    std::wstring duration_text;
    double duration = 0.0;
    int queue_index = -1; // Index inside playing_album.tracks (used by clickable Up Next rows).
    bool playing = false;
    bool loading = false;
};

struct NowPlaying {
    bool active = false;        // A track is loaded (playing, buffering, or paused).
    bool playing = false;       // Actively audible (not user-paused).
    bool buffering = false;     // Resolving stream URL or opening decoder.
    bool ytdlp_downloading = false; // Waiting on one-time yt-dlp download from GitHub.
    std::wstring title;
    std::wstring album;
    std::wstring source_label;  // "Steam OST", "YouTube", ...
    int cover_slot = -1;        // Renderer slot for the playing album's cover.
    double position = 0.0;
    double buffered = 0.0;      // Buffered position in seconds (for secondary translucent bar).
    double duration = 0.0;
    float volume = 0.55f;
    bool shuffle = false;
    int repeat = 0;             // 0 = off, 1 = all, 2 = one.
    std::array<float, 20> spectrum{};
};

struct View {
    bool open = false;
    bool desktop = false;
    int backdrop_slot = -1;      // Renderer music_covers_ slot for ambient game hero backdrop.
    int prev_backdrop_slot = -1; // Outgoing backdrop slot during cross-fade.
    float backdrop_fade = 1.0f;  // 0 -> 1 cross-fade between prev_backdrop_slot and backdrop_slot.
    float view_fade = 1.0f;      // 0 -> 1 fast fade when switching catalog <-> album / YT results.
    Filter filter = Filter::all;
    SortMode sort_mode = SortMode::recent_played;
    int steam_ost_count = 0;
    FocusZone focus = FocusZone::list;

    // Search input (filters local games/Steam OST + triggers YouTube search on Enter).
    std::wstring query;
    size_t caret = 0;
    bool search_focused = false;
    bool caret_on = true;
    bool searching_yt = false;
    bool showing_yt_results = false;
    bool ytdlp_downloading = false;
    std::wstring status;
    bool status_error = false;

    // Left column: either catalog cards/rows OR an opened album's tracklist.
    bool in_album = false;
    std::wstring album_title;
    std::wstring album_subtitle;
    int album_cover_slot = -1;
    bool album_favorite = false;
    bool album_has_game = false;          // Linked to a game in the user's library (shows Game button).
    bool album_steam_installable = false; // Owned Steam OST not yet installed.
    bool album_can_switch_yt = false;     // Game OST can pick an alternative YouTube result.
    bool album_loading = false;
    int album_action = 0;                 // 0: Play, 1: Shuffle, 2: Favorite, 3: Alt YT / Install Steam.

    size_t catalog_first = 0, catalog_count = 0;
    std::vector<CatalogRow> catalog; // Visible rows indexed from catalog_first.
    int catalog_selected = 0;
    float catalog_scroll = 0.0f;

    std::vector<TrackRow> tracks;
    int track_selected = 0;
    float track_scroll = 0.0f;

    // Right column: Now Playing controls focus.
    int control_index = 2; // 0: Shuffle, 1: Prev, 2: Play/Pause, 3: Next, 4: Repeat, 5: Stop.
    int hover_part = -1;   // General hover tag for mouse feedback.
    int hover_index = -1;

    NowPlaying now;
};

// Compact mini-player popup anchored above Tryb TV's bottom bar "Muzyka" button.
struct PopupView {
    bool open = false;
    float anchor_x = 0.0f;
    float bottom_y = 0.0f;
    int row = 0;        // 0: transport buttons, 1: volume slider, 2: open full player / resume.
    int button = 1;     // Inside row 0: 0=Prev, 1=Play/Pause, 2=Next, 3=Stop.
    bool has_resume = false;
    std::wstring resume_title;
    NowPlaying now;
};

// Desktop Spotify-style bottom bar geometry (shown across the bottom when a track is loaded).
struct DesktopBarView {
    bool shown = false;
    float height = 68.0f;
    int hover_button = -1; // 0=Shuffle, 1=Prev, 2=Play, 3=Next, 4=Repeat, 5=Cover/Open, 6=Seek, 7=Volume, 8=Close
    NowPlaying now;
};

// ---- Pure Layouts -------------------------------------------------------------------------------

struct ScreenLayout {
    Rect bounds;
    bool desktop = false;

    float pad() const { return desktop ? 24.0f : 64.0f; }
    float topBarTop() const { return bounds.top + (desktop ? 14.0f : 38.0f); }
    float topBarH() const { return desktop ? 38.0f : 44.0f; }

    // TV top-left native Back button (exact same 44x44 position as screenshots_view.hpp).
    Rect backButton() const {
        if (desktop) return {};
        return {bounds.left + pad(), topBarTop(), bounds.left + pad() + 44.0f, topBarTop() + 44.0f};
    }

    float titleLeft() const { return desktop ? bounds.left + pad() : backButton().right + 18.0f; }

    // Row 1: Wide global search bar.
    // In TV: next to [<-] Muzyka across the full width; in Desktop: cleanly aligned over the left catalog column
    // so the docked right Now Playing pane runs edge-to-edge from header to bottom (matching desktop_pane_renderer).
    Rect searchRect() const {
        if (desktop) {
            const auto l = leftPane();
            return {l.left, topBarTop(), l.right, topBarTop() + topBarH()};
        }
        const float left = backButton().right + 152.0f;
        const float right = bounds.right - pad();
        return {left, topBarTop(), std::max(left + 180.0f, right), topBarTop() + topBarH()};
    }

    Rect searchClearRect() const {
        const auto s = searchRect();
        const float sz = desktop ? 24.0f : 28.0f;
        const float cy = (s.top + s.bottom) * 0.5f;
        return {s.right - sz - 8.0f, cy - sz * 0.5f, s.right - 8.0f, cy + sz * 0.5f};
    }

    float bodyTop() const { return topBarTop() + topBarH() + (desktop ? 14.0f : 24.0f); }
    float bodyBottom() const { return bounds.bottom - (desktop ? 16.0f : 68.0f); }

    // Left column is a clean, frameless canvas aligned directly to the page margins.
    // In Desktop, rightPane is a sleek full-height docked sidebar (like desktop_pane_renderer / Spotify).
    Rect leftPane() const {
        const float p = pad();
        if (desktop) {
            const float avail = bounds.right - bounds.left;
            const float right_w = std::clamp(avail * 0.29f, 286.0f, 368.0f);
            return {bounds.left + p, bodyTop(), bounds.right - right_w - p, bodyBottom()};
        }
        const float avail = bounds.right - bounds.left - 2.0f * p;
        const float gap = 34.0f;
        const float right_w = std::clamp(avail * 0.33f, 296.0f, 430.0f);
        return {bounds.left + p, bodyTop(), bounds.right - p - right_w - gap, bodyBottom()};
    }

    Rect rightPane() const {
        if (desktop) {
            const float avail = bounds.right - bounds.left;
            const float right_w = std::clamp(avail * 0.29f, 286.0f, 368.0f);
            return {bounds.right - right_w, bounds.top, bounds.right, bounds.bottom};
        }
        const float p = pad();
        const auto l = leftPane();
        return {l.right + 34.0f, bodyTop(), bounds.right - p, bodyBottom()};
    }

    // Row 2 inside leftPane (Library-style filter chips + sort pill right above the game grid).
    float filterBarH() const { return desktop ? 30.0f : 38.0f; }
    Rect filterChipRect(int i) const {
        const auto l = leftPane();
        const float widths[filter_count] = {
            desktop ? 84.0f : 106.0f,
            desktop ? 108.0f : 134.0f,
            desktop ? 82.0f : 104.0f,
            desktop ? 136.0f : 172.0f,
        };
        const float gap = desktop ? 8.0f : 10.0f;
        float x = l.left;
        for (int k = 0; k < i && k < filter_count; ++k) x += widths[k] + gap;
        return {x, l.top, x + widths[std::clamp(i, 0, filter_count - 1)], l.top + filterBarH()};
    }

    Rect sortButtonRect(bool visible) const {
        if (!visible) return {};
        const auto l = leftPane();
        const float w = desktop ? 148.0f : 182.0f;
        const float min_left = filterChipRect(filter_count - 1).right + 10.0f;
        const float left = std::max(min_left, l.right - w);
        if (left + 96.0f > l.right) return {};
        return {left, l.top, l.right, l.top + filterBarH()};
    }

    // Scrollable catalog grid viewport beneath the filter bar (zero extra box inset!).
    Rect gridArea() const {
        const auto l = leftPane();
        return {l.left, l.top + filterBarH() + (desktop ? 20.0f : 24.0f), l.right, l.bottom};
    }

    // Explicit "Szukaj „<query>” na YouTube" banner below filtered catalog tiles.
    Rect ytSearchBannerRect(size_t catalog_count, float scroll) const {
        const auto g = gridArea();
        const float bh = desktop ? 40.0f : 46.0f;
        float y = g.top + 40.0f;
        if (catalog_count > 0) {
            const int cols = catalogCols();
            const int rows = (static_cast<int>(catalog_count) + cols - 1) / std::max(1, cols);
            y = g.top + static_cast<float>(rows) * (catalogCardH() + catalogCellGap()) + 2.0f - scroll;
        }
        return {g.left, y, g.right, y + bh};
    }

    // Top bar inside leftPane when viewing YouTube search results ("← Wróć do katalogu").
    Rect ytResultsBackRect() const {
        const auto l = leftPane();
        const float bh = desktop ? 32.0f : 38.0f;
        return {l.left, l.top, l.left + (desktop ? 164.0f : 196.0f), l.top + bh};
    }

    // Frameless responsive square cover grid inside gridArea().
    int catalogCols() const {
        const auto g = gridArea();
        const float w = g.right - g.left;
        return std::clamp(static_cast<int>((w + catalogCellGap()) / (desktop ? 176.0f : 222.0f)), 2, 5);
    }
    float catalogCellGap() const { return desktop ? 22.0f : 26.0f; }
    float catalogCardW() const {
        const auto g = gridArea();
        const int cols = catalogCols();
        const float inner_w = g.right - g.left;
        return std::floor((inner_w - catalogCellGap() * static_cast<float>(cols - 1)) / static_cast<float>(cols));
    }
    float catalogCardH() const { return catalogCardW() + (desktop ? 48.0f : 54.0f); }

    Rect catalogCard(size_t index, float scroll) const {
        const auto g = gridArea();
        const int cols = catalogCols();
        const int col = static_cast<int>(index) % cols;
        const int row = static_cast<int>(index) / cols;
        const float cw = catalogCardW(), ch = catalogCardH(), gap = catalogCellGap();
        const float x = g.left + static_cast<float>(col) * (cw + gap);
        const float y = g.top + static_cast<float>(row) * (ch + gap) - scroll;
        return {x, y, x + cw, y + ch};
    }

    // Search results list row inside leftPane (when showing YouTube search results).
    static constexpr float search_row_h = 62.0f;
    static constexpr float search_row_gap = 6.0f;
    Rect searchResultRow(size_t index, float scroll) const {
        const auto l = leftPane();
        const float start_y = ytResultsBackRect().bottom + 14.0f;
        const float y = start_y + static_cast<float>(index) * (search_row_h + search_row_gap) - scroll;
        return {l.left, y, l.right, y + search_row_h};
    }

    // Compact album detail header & tracklist directly on the clean leftPane canvas:
    // small square cover (so browsing album X while playing Y stays unmistakable) + title/subtitle + compact icon actions.
    static constexpr float track_row_h = 50.0f;
    static constexpr float track_row_gap = 6.0f;

    float albumHeaderH(bool steam_installable = false) const {
        if (steam_installable) return desktop ? 118.0f : 130.0f;
        return desktop ? 74.0f : 82.0f;
    }
    Rect albumHeader(bool steam_installable = false) const {
        const auto l = leftPane();
        return {l.left, l.top, l.right, l.top + albumHeaderH(steam_installable)};
    }
    Rect albumBackBtn() const {
        if (!desktop) return {};
        const auto l = leftPane();
        const float sz = 34.0f;
        const float y = l.top + 15.0f;
        return {l.left, y, l.left + sz, y + sz};
    }
    Rect albumCover() const {
        const auto l = leftPane();
        const float side = desktop ? 64.0f : 72.0f;
        const float x = desktop ? (albumBackBtn().right + 12.0f) : l.left;
        return {x, l.top, x + side, l.top + side};
    }
    // Compact header actions on the right edge: [Game] + [Favorite star] + [Źródło (switch YT source)].
    Rect albumSourceBtn() const {
        const auto l = leftPane();
        const float w = desktop ? 86.0f : 104.0f;
        const float h = desktop ? 34.0f : 40.0f;
        const float y = l.top + (desktop ? 15.0f : 16.0f);
        return {l.right - w, y, l.right, y + h};
    }
    Rect albumFavoriteBtn(bool can_switch_yt = false) const {
        const auto l = leftPane();
        const float sz = desktop ? 34.0f : 40.0f;
        const float y = l.top + (desktop ? 15.0f : 16.0f);
        const float gap = 8.0f;
        const float right = can_switch_yt ? (albumSourceBtn().left - gap) : l.right;
        return {right - sz, y, right, y + sz};
    }
    Rect albumGameBtn(bool can_switch_yt = false) const {
        const auto fav = albumFavoriteBtn(can_switch_yt);
        const float sz = desktop ? 34.0f : 40.0f;
        const float gap = 8.0f;
        return {fav.left - gap - sz, fav.top, fav.left - gap, fav.top + sz};
    }
    // Action pills shown ONLY for owned-but-uninstalled Steam OSTs (0: Install from Steam, 1: Listen on YouTube).
    Rect albumInstallBtn(int idx) const {
        const auto c = albumCover();
        const float x0 = c.left;
        const float bh = desktop ? 32.0f : 38.0f;
        const float y = c.bottom + (desktop ? 12.0f : 14.0f);
        const float widths[2] = {desktop ? 156.0f : 178.0f, desktop ? 142.0f : 164.0f};
        float x = x0;
        if (idx == 1) x += widths[0] + (desktop ? 8.0f : 10.0f);
        return {x, y, x + widths[std::clamp(idx, 0, 1)], y + bh};
    }
    Rect trackListArea(bool steam_installable = false) const {
        const auto l = leftPane();
        return {l.left, l.top + albumHeaderH(steam_installable) + (desktop ? 16.0f : 18.0f), l.right, l.bottom};
    }
    Rect trackRow(size_t index, float scroll, bool steam_installable = false) const {
        const auto a = trackListArea(steam_installable);
        const float y = a.top + static_cast<float>(index) * (track_row_h + track_row_gap) - scroll;
        return {a.left, y, a.right, y + track_row_h};
    }

    // Right pane (Now Playing): spacious, optically balanced vertical composition with a prominent visualizer.
    float nowCoverSide() const {
        const auto r = rightPane();
        const float w = r.right - r.left;
        const float h = r.bottom - r.top;
        return desktop
                   ? std::clamp(std::min(w - 56.0f, h * 0.33f), 132.0f, 232.0f)
                   : std::clamp(std::min(w - 64.0f, h * 0.34f), 130.0f, 248.0f);
    }
    float visualizerH() const {
        const auto r = rightPane();
        const float h = r.bottom - r.top;
        return desktop
                   ? std::clamp(h * 0.135f, 52.0f, 92.0f)
                   : std::clamp(h * 0.145f, 62.0f, 112.0f);
    }
    float nowContentTop() const {
        const auto r = rightPane();
        const float h = r.bottom - r.top;
        const float gap_cov_vis   = desktop ? 22.0f : 26.0f;
        const float gap_vis_title = desktop ? 20.0f : 24.0f;
        const float title_block   = desktop ? 52.0f : 56.0f;
        const float gap_title_prg = desktop ? 22.0f : 26.0f;
        const float prg_h         = 18.0f;
        const float gap_prg_ctrl  = desktop ? 44.0f : 48.0f;
        const float ctrl_rad      = desktop ? 22.0f : 26.0f;
        const float gap_ctrl_vol  = desktop ? 28.0f : 32.0f;
        const float vol_h         = 20.0f;
        const float total = nowCoverSide() + gap_cov_vis + visualizerH() + gap_vis_title +
                            title_block + gap_title_prg + prg_h + gap_prg_ctrl + ctrl_rad + gap_ctrl_vol + vol_h;
        return r.top + std::max(desktop ? 22.0f : 24.0f, (h - total) * 0.44f);
    }
    Rect nowCover() const {
        const auto r = rightPane();
        const float side = nowCoverSide();
        const float cx = (r.left + r.right) * 0.5f;
        const float top = nowContentTop();
        return {cx - side * 0.5f, top, cx + side * 0.5f, top + side};
    }
    Rect visualizerRect() const {
        const auto r = rightPane();
        const auto c = nowCover();
        const float inset = desktop ? 24.0f : 26.0f;
        const float top = c.bottom + (desktop ? 22.0f : 26.0f);
        return {r.left + inset, top, r.right - inset, top + visualizerH()};
    }
    float titleTop() const { return visualizerRect().bottom + (desktop ? 20.0f : 24.0f); }
    Rect nowTitleArea() const {
        const auto r = rightPane();
        const float ty = titleTop();
        return {r.left + 16.0f, ty, r.right - 16.0f, ty + 52.0f};
    }
    Rect progressBar() const {
        const auto r = rightPane();
        const float y = titleTop() + (desktop ? 74.0f : 82.0f);
        return {r.left + 26.0f, y, r.right - 26.0f, y + 18.0f};
    }
    // Transport buttons: 0=Shuffle, 1=Prev, 2=Play/Pause, 3=Next, 4=Repeat, 5=Stop.
    Rect controlButton(int idx) const {
        const auto r = rightPane();
        const float cx = (r.left + r.right) * 0.5f;
        const float cy = progressBar().bottom + (desktop ? 44.0f : 48.0f);
        if (desktop) {
            const float half = std::max(100.0f, (r.right - r.left) * 0.5f - 28.0f);
            const float s = std::min(1.0f, half / 132.0f);
            const float offsets[6] = {-118.0f * s, -62.0f * s, -8.0f * s, 46.0f * s, 94.0f * s, 132.0f * s};
            const float rad = idx == 2 ? 22.0f : 16.0f;
            const float x = cx + offsets[std::clamp(idx, 0, 5)];
            return {x - rad, cy - rad, x + rad, cy + rad};
        }
        const float offsets[6] = {-124.0f, -66.0f, 0.0f, 66.0f, 124.0f, 170.0f};
        const float rad = idx == 2 ? 26.0f : 19.0f;
        const float x = cx + offsets[std::clamp(idx, 0, 5)];
        return {x - rad, cy - rad, x + rad, cy + rad};
    }
    Rect volumeBar() const {
        const auto r = rightPane();
        const float y = controlButton(2).bottom + (desktop ? 28.0f : 32.0f);
        return {r.left + 54.0f, y, r.right - 26.0f, y + 20.0f};
    }
};

struct PopupLayout {
    float screen_w = 1600.0f;
    float anchor_x = 800.0f;
    float bottom_y = 780.0f;
    static constexpr float width = 420.0f;
    static constexpr float height = 246.0f;

    Rect panel() const {
        const float l = std::clamp(anchor_x - width * 0.5f, 24.0f, std::max(24.0f, screen_w - width - 24.0f));
        return {l, bottom_y - height, l + width, bottom_y};
    }
    Rect cover() const {
        const auto p = panel();
        return {p.left + 18.0f, p.top + 18.0f, p.left + 18.0f + 62.0f, p.top + 18.0f + 62.0f};
    }
    Rect progressBar() const {
        const auto p = panel();
        return {p.left + 18.0f, p.top + 92.0f, p.right - 18.0f, p.top + 104.0f};
    }
    // Row 0: 4 buttons (0=Prev, 1=Play/Pause, 2=Next, 3=Stop).
    Rect transportButton(int idx) const {
        const auto p = panel();
        const float cx = (p.left + p.right) * 0.5f;
        const float cy = p.top + 132.0f;
        const float offsets[4] = {-84.0f, -20.0f, 44.0f, 102.0f};
        const float rad = idx == 1 ? 21.0f : 17.0f;
        const float x = cx + offsets[std::clamp(idx, 0, 3)];
        return {x - rad, cy - rad, x + rad, cy + rad};
    }
    // Row 1: Volume slider.
    Rect volumeRow() const {
        const auto p = panel();
        return {p.left + 14.0f, p.top + 162.0f, p.right - 14.0f, p.top + 194.0f};
    }
    Rect volumeSlider() const {
        const auto vr = volumeRow();
        return {vr.left + 96.0f, vr.top + 6.0f, vr.right - 46.0f, vr.bottom - 6.0f};
    }
    // Row 2: Open full Soundtracki screen.
    Rect openFullRow() const {
        const auto p = panel();
        return {p.left + 14.0f, p.top + 200.0f, p.right - 14.0f, p.bottom - 12.0f};
    }
};

struct DesktopBarLayout {
    Rect bounds; // Full bar rect across bottom of Desktop window (height ~68).

    Rect coverArea() const {
        return {bounds.left + 14.0f, bounds.top + 11.0f, bounds.left + 60.0f, bounds.top + 57.0f};
    }
    Rect infoArea() const {
        return {bounds.left + 14.0f, bounds.top + 6.0f, std::min(bounds.left + 320.0f, bounds.left + (bounds.right - bounds.left) * 0.30f), bounds.bottom - 6.0f};
    }
    // Center transport: 0=Shuffle, 1=Prev, 2=Play/Pause, 3=Next, 4=Repeat.
    Rect transportButton(int idx) const {
        const float cx = (bounds.left + bounds.right) * 0.5f;
        const float cy = bounds.top + 23.0f;
        const float offsets[5] = {-82.0f, -42.0f, 0.0f, 42.0f, 82.0f};
        const float rad = idx == 2 ? 16.0f : 13.0f;
        const float x = cx + offsets[std::clamp(idx, 0, 4)];
        return {x - rad, cy - rad, x + rad, cy + rad};
    }
    Rect seekBar() const {
        const float cx = (bounds.left + bounds.right) * 0.5f;
        const float half = std::clamp((bounds.right - bounds.left) * 0.20f, 120.0f, 240.0f);
        return {cx - half, bounds.top + 45.0f, cx + half, bounds.top + 61.0f};
    }
    Rect closeButton() const {
        return {bounds.right - 38.0f, bounds.top + 19.0f, bounds.right - 12.0f, bounds.top + 45.0f};
    }
    Rect volumeBar() const {
        const float r = closeButton().left - 14.0f;
        return {r - 104.0f, bounds.top + 22.0f, r, bounds.top + 46.0f};
    }
};

inline std::wstring formatTime(double seconds) {
    if (seconds < 0.0 || !std::isfinite(seconds)) return L"0:00";
    const auto total = static_cast<long long>(std::floor(seconds + 0.25));
    const auto h = total / 3600;
    const auto m = (total % 3600) / 60;
    const auto s = total % 60;
    if (h > 0) {
        return std::to_wstring(h) + (m < 10 ? L":0" : L":") + std::to_wstring(m) +
               (s < 10 ? L":0" : L":") + std::to_wstring(s);
    }
    return std::to_wstring(m) + (s < 10 ? L":0" : L":") + std::to_wstring(s);
}

inline bool hitRect(const Rect& r, float x, float y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

} // namespace music_ui
