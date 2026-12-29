#pragma once
// Pure geometry and UI state for the screenshot gallery (shared by Tryb TV and the desktop window).
#include "../library/screenshots.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace screenshots_ui {

using Rect = settings_ui::Rect;

enum class Show { all, pictures, clips }; // What the grid holds; offered once there is a clip.
inline constexpr int show_count = 3;

struct State {
    Show show = Show::all;
    bool clips = false;    // There is one among `all`.
    size_t matching = 0;   // How many of `all` pass `show`.
    bool clip_paused = false, clip_playing = false; // The one in the viewer.
    std::vector<screenshots::Entry> all;
    std::vector<screenshots::GameGroup> groups; // Alphabetical list of games with screenshot counts.
    std::vector<size_t> visible;                // Indices into `all`, always newest-first.
    std::string game_filter;                    // Empty = Ostatnie (all games); otherwise GameGroup::key.
    std::wstring game_filter_name;

    int focus = 0;         // Focused tile index in `visible`.
    int header_focus = -1; // TV: -1 = grid, 0 = filter dropdown button, -2 = back button, -3 = pictures or clips.
    float scroll = 0;
    float scroll_target = 0;
    bool loading = false;
    bool capturing = false;

    // Single game filter dropdown: item 0 = Ostatnie, items 1..groups.size() = alphabetical games.
    bool dropdown_open = false;
    int dropdown_focus = 0;
    float dropdown_scroll = 0;
    float dropdown_scroll_target = 0;
    float dropdown_progress = 0; // 0..1 animated open/close.

    // Fullscreen lightbox viewer.
    bool viewer_open = false;
    int viewer_index = 0;
    int viewer_focus = -1;     // -1 = image browsing (Left/Right), 0 = Otwórz folder, 1 = Usuń, 2 = Zamknij, 3 = Dodaj do Steam (left of them).
    uint32_t steam_app = 0;    // The Steam game of the picture in the viewer, when it can be added to Steam's; else 0.
    enum class Steam { offered, adding, added } steam = Steam::offered;
    float viewer_progress = 0; // 0..1 animated open/close.

    // Delete confirmation dialog (stacked pill modal matching drawExitPrompt).
    bool confirm_delete = false;
    int confirm_choice = 1;     // 0 = Usuń, 1 = Anuluj (safe default).
    float confirm_progress = 0; // 0..1 animated open/close.
    float confirm_glide = 1.0f; // Gliding focus pill position (0..1).
    std::wstring confirm_subtitle;

    // Pointer hover state (TV mouse).
    int hover_tile = -1;
    int hover_action = -100; // -2 = back, 0 = filter button, -10 - n = the n-th of pictures or clips.
    int hover_dropdown = -1;
    int hover_viewer = -1;   // 0 = folder, 1 = delete, 2 = close, 3 = prev, 4 = next, 5 = Steam.
    int hover_confirm = -1;  // 0 = Usuń, 1 = Anuluj.

    const screenshots::Entry* entryAt(int visible_index) const {
        if (visible_index < 0 || visible_index >= static_cast<int>(visible.size())) return nullptr;
        const size_t idx = visible[static_cast<size_t>(visible_index)];
        return idx < all.size() ? &all[idx] : nullptr;
    }
    const screenshots::Entry* selected() const { return entryAt(viewer_open ? viewer_index : focus); }

    // The viewer's buttons from the left: Steam's (when offered), Folder, Usuń, Zamknij.
    int viewerNeighbour(int step) const {
        const int first = steam_app ? -1 : 0, at = viewer_focus == 3 ? -1 : viewer_focus;
        const int next = std::clamp(at + step, first, 2);
        return next < 0 ? 3 : next;
    }

    int dropdownCount() const { return 1 + static_cast<int>(groups.size()); }

    int activeFilterIndex() const {
        if (game_filter.empty()) return 0;
        for (size_t i = 0; i < groups.size(); ++i) {
            if (groups[i].key == game_filter) return 1 + static_cast<int>(i);
        }
        return 0;
    }

    // Changes the list under the same picture: the one looked at (or asked about before it is deleted) stays, though a
    // new one came before it. At the top of the grid the newest is shown instead.
    template <class Edit> void change(Edit edit) {
        const auto idAt = [&](int at) { const auto* entry = entryAt(at); return entry ? entry->id : std::string{}; };
        const auto focused = focus > 0 ? idAt(focus) : std::string{}, viewed = viewer_open ? idAt(viewer_index) : std::string{};
        edit(all);
        rebuildVisible();
        const auto find = [&](const std::string& id, int& at) {
            if (id.empty()) return true;
            for (int i = 0; i < static_cast<int>(visible.size()); ++i) if (entryAt(i)->id == id) { at = i; return true; }
            return false;
        };
        find(focused, focus);
        if (!find(viewed, viewer_index)) confirm_delete = false; // Gone meanwhile: the question was about it.
    }

    void rebuildVisible() {
        groups = screenshots::groupByGame(all, true); // Alphabetical game list for the dropdown.
        clips = std::any_of(all.begin(), all.end(), [](const auto& entry) { return entry.video; });
        if (!clips) show = Show::all;
        const auto shown = [&](size_t i) { return show == Show::all || all[i].video == (show == Show::clips); };
        matching = 0;
        for (size_t i = 0; i < all.size(); ++i) matching += shown(i);
        for (auto& group : groups) std::erase_if(group.indices, [&](size_t i) { return !shown(i); });
        std::erase_if(groups, [](const auto& group) { return group.indices.empty(); });
        visible.clear();
        if (!game_filter.empty()) {
            bool found = false;
            for (const auto& g : groups) {
                if (g.key == game_filter) {
                    visible = g.indices;
                    game_filter_name = g.name;
                    found = true;
                    break;
                }
            }
            if (!found) {
                game_filter.clear();
                game_filter_name.clear();
            }
        }
        if (visible.empty() && game_filter.empty()) {
            visible.reserve(matching);
            for (size_t i = 0; i < all.size(); ++i) if (shown(i)) visible.push_back(i);
        }
        dropdown_focus = std::clamp(dropdown_focus, 0, std::max(0, dropdownCount() - 1));
        if (visible.empty()) {
            focus = 0;
            viewer_open = false;
            viewer_focus = -1;
            confirm_delete = false;
        } else {
            focus = std::clamp(focus, 0, static_cast<int>(visible.size()) - 1);
            viewer_index = std::clamp(viewer_index, 0, static_cast<int>(visible.size()) - 1);
        }
    }
};

struct Layout {
    float width = 1600, height = 900;
    static constexpr float margin = 64.0f;
    static constexpr float header_top = 36.0f;
    static constexpr float grid_top = 112.0f;
    static constexpr float gap = 22.0f;
    static constexpr float caption_h = 56.0f;
    // A tile's picture has the screen's own shape, as what was taken on it: 16:10 on a handheld, 21:9 on a wide one.
    static constexpr float narrowest = 1.6f, widest = 2.4f;
    float shape() const { return std::clamp(width / std::max(1.0f, height), narrowest, widest); }

    // Dropdown geometry.
    static constexpr float dropdown_width = 392.0f;
    static constexpr float dropdown_pad = 10.0f;
    static constexpr float dropdown_row_h = 56.0f;
    static constexpr float dropdown_divider_h = 12.0f;

    int columns() const { return width < 1100 ? 3 : width >= 2800 ? 6 : 4; }
    float tileWidth() const {
        const int cols = columns();
        return (width - margin * 2.0f - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    }
    float imageHeight() const { return std::round(tileWidth() / shape()); }
    float tileHeight() const { return imageHeight() + caption_h; }
    float rowStride() const { return tileHeight() + gap; }

    Rect backButton() const { return {margin, header_top + 4, margin + 44, header_top + 48}; }
    Rect filterButton() const {
        const float w = std::min(340.0f, std::max(220.0f, width * 0.24f));
        return {width - margin - w, header_top + 4, width - margin, header_top + 48};
    }

    // Wszystko, Zrzuty, Klipy: three parts of one bar beside the filter.
    Rect showBar() const {
        const auto filter = filterButton();
        const float w = std::min(378.0f, std::max(300.0f, width * 0.235f));
        return {filter.left - 14 - w, filter.top, filter.left - 14, filter.bottom};
    }
    Rect showPart(int index) const {
        const auto bar = showBar();
        const float w = (bar.right - bar.left) / static_cast<float>(show_count);
        return {bar.left + w * static_cast<float>(index), bar.top, bar.left + w * static_cast<float>(index + 1), bar.bottom};
    }

    float dropdownContentHeight(int item_count) const {
        if (item_count <= 0) return dropdown_pad * 2.0f;
        const float divider = item_count > 1 ? dropdown_divider_h : 0.0f;
        return dropdown_pad * 2.0f + static_cast<float>(item_count) * dropdown_row_h + divider;
    }

    Rect dropdownPanel(int item_count) const {
        const auto btn = filterButton();
        const float w = std::min(dropdown_width, width - margin * 2.0f);
        const float max_h = std::min(520.0f, std::max(160.0f, height - (btn.bottom + 44.0f)));
        const float h = std::min(dropdownContentHeight(item_count), max_h);
        return {btn.right - w, btn.bottom + 10.0f, btn.right, btn.bottom + 10.0f + h};
    }

    float dropdownMaxScroll(int item_count) const {
        const auto p = dropdownPanel(item_count);
        return std::max(0.0f, dropdownContentHeight(item_count) - (p.bottom - p.top));
    }

    float dropdownItemTop(int index) const {
        return dropdown_pad + static_cast<float>(index) * dropdown_row_h + (index > 0 ? dropdown_divider_h : 0.0f);
    }

    Rect dropdownRow(int index, int item_count, float scroll) const {
        const auto p = dropdownPanel(item_count);
        const float y = p.top + dropdownItemTop(index) - scroll;
        return {p.left + 10.0f, y, p.right - 10.0f, y + dropdown_row_h};
    }

    float revealDropdown(int index, int item_count, float current) const {
        if (item_count <= 0 || index < 0) return 0;
        const auto p = dropdownPanel(item_count);
        const float view_h = p.bottom - p.top;
        const float top = dropdownItemTop(index) - dropdown_pad;
        const float bottom = dropdownItemTop(index) + dropdown_row_h + dropdown_pad;
        float next = current;
        if (top < next) next = top;
        if (bottom > next + view_h) next = bottom - view_h;
        return std::clamp(next, 0.0f, dropdownMaxScroll(item_count));
    }

    int hitDropdown(float x, float y, int item_count, float scroll) const {
        const auto p = dropdownPanel(item_count);
        if (!p.contains(x, y)) return -1;
        for (int i = 0; i < item_count; ++i) {
            if (dropdownRow(i, item_count, scroll).contains(x, y)) return i;
        }
        return -1;
    }

    Rect tile(int index, float scroll) const {
        const int cols = columns();
        const int col = index % cols;
        const int row = index / cols;
        const float w = tileWidth(), h = tileHeight();
        const float x = margin + static_cast<float>(col) * (w + gap);
        const float y = grid_top + static_cast<float>(row) * rowStride() - scroll;
        return {x, y, x + w, y + h};
    }

    float contentHeight(int count) const {
        if (count <= 0) return 0;
        const int rows = (count + columns() - 1) / columns();
        return static_cast<float>(rows) * rowStride() + 48.0f;
    }

    float maxScroll(int count) const {
        return std::max(0.0f, contentHeight(count) - (height - grid_top));
    }

    float reveal(int index, int count, float current) const {
        if (count <= 0 || index < 0) return 0;
        const float top = static_cast<float>(index / columns()) * rowStride();
        const float bottom = top + tileHeight();
        const float view_h = height - grid_top - 36.0f;
        float next = current;
        if (top < next) next = top;
        if (bottom > next + view_h) next = bottom - view_h;
        return std::clamp(next, 0.0f, maxScroll(count));
    }

    int hitTile(float x, float y, int count, float scroll) const {
        if (y < grid_top || y > height) return -1;
        for (int i = 0; i < count; ++i) {
            const auto r = tile(i, scroll);
            if (r.bottom < grid_top || r.top > height) continue;
            if (r.contains(x, y)) return i;
        }
        return -1;
    }

    // Lightbox viewer buttons (native pill geometry, top-right clear of bottom-right input hints).
    Rect viewerPrev() const { return {28, height * 0.5f - 26, 80, height * 0.5f + 26}; }
    Rect viewerNext() const { return {width - 80, height * 0.5f - 26, width - 28, height * 0.5f + 26}; }
    Rect viewerPlay() const { return {width * 0.5f - 44, (height - 10) * 0.5f - 44, width * 0.5f + 44, (height - 10) * 0.5f + 44}; } // In the middle of the picture.
    Rect viewerClose() const { return {width - margin - 44, 30, width - margin, 74}; }
    Rect viewerDelete() const { return {width - margin - 44 - 12 - 118, 30, width - margin - 44 - 12, 74}; }
    Rect viewerFolder() const { return {width - margin - 44 - 12 - 118 - 12 - 178, 30, width - margin - 44 - 12 - 118 - 12, 74}; }

    Rect viewerSteam() const { const auto folder = viewerFolder(); return {folder.left - 12 - 200, folder.top, folder.left - 12, folder.bottom}; }

    // Delete confirmation modal matching exit_prompt::Layout (stacked 56px pills inside 22px glass panel).
    static constexpr float confirm_button_h = 56.0f;
    static constexpr float confirm_button_step = 66.0f;
    Rect confirmPanel() const {
        const float w = std::min(500.0f, width - 64.0f);
        const float h = 278.0f;
        return {(width - w) * 0.5f, (height - h) * 0.5f, (width + w) * 0.5f, (height + h) * 0.5f};
    }
    Rect confirmButton(float index) const {
        const auto p = confirmPanel();
        const float top = p.top + 128.0f + index * confirm_button_step;
        return {p.left + 26.0f, top, p.right - 26.0f, top + confirm_button_h};
    }
    Rect confirmDeleteButton() const { return confirmButton(0.0f); }
    Rect confirmCancelButton() const { return confirmButton(1.0f); }
};

} // namespace screenshots_ui
