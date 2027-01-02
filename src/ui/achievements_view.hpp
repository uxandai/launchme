#pragma once

#include "game_details_layout.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <string>
#include <vector>

// Szczegóły → Osiągnięcia (src/app/achievements.cpp, src/ui/achievements_renderer.cpp): the
// signed-in account's achievements of one game over the details screen: Steam's own, or an
// achievements plugin's for other games (src/app/plugin_achievements.cpp). Icons use the
// renderer's artwork thumbnail slots, indexed like `items`.
namespace achievements_ui {
struct Item {
    std::wstring name, description;
    std::wstring detail;   // "Zdobyte 12.04.2026" or "61,3% graczy".
    bool achieved = false;
    // Its card (Enter/A or a click on the row): the date it was earned (empty: locked or unknown)
    // and the share of players with it (-1: unknown), both at once.
    std::wstring earned;
    float percent = -1;
    std::wstring share; // "12,4% graczy".
    bool kept = false;  // The store forgot it; Launchme's copy did not (earned_achievements.hpp).
    bool unknown = false;
};
// A share of players as a word: Steam's "rare" is under 10%.
// "4,2% graczy".
inline std::wstring players(float percent) {
    wchar_t text[16]{};
    swprintf_s(text, percent < 10 ? L"%.1f" : L"%.0f", percent);
    std::wstring result = text;
    if (i18n::language() != i18n::Language::en) std::replace(result.begin(), result.end(), L'.', L',');
    return result + tr(L"% graczy");
}
inline const wchar_t* rarity(float percent) {
    if (percent < 0) return L"";
    if (percent < 5) return tr(L"Bardzo rzadkie");
    if (percent < 15) return tr(L"Rzadkie");
    if (percent < 50) return tr(L"Niezbyt częste");
    return tr(L"Częste");
}
enum class Filter { all, earned, locked, rare };
inline constexpr int filter_count = 4;
inline const wchar_t* filterLabel(Filter filter) {
    switch (filter) {
    case Filter::all: return tr(L"Wszystkie");
    case Filter::earned: return tr(L"Zdobyte");
    case Filter::locked: return tr(L"Niezdobyte");
    case Filter::rare: return tr(L"Rzadkie");
    }
    return tr(L"Wszystkie");
}
inline bool matchesFilter(const Item& item, Filter filter) {
    switch (filter) {
    case Filter::all: return true;
    case Filter::earned: return item.achieved;
    case Filter::locked: return !item.achieved && !item.unknown;
    case Filter::rare: return item.percent >= 0 && item.percent < 10.0f;
    }
    return true;
}
struct State {
    bool open = false, loading = false, complete = false;
    uint32_t app_id = 0, unlocked = 0, total = 0; // app_id: Steam games only.
    uint32_t kept = 0;     // How many only Launchme remembers.
    std::string key;       // gameKey of the game shown.
    std::wstring title;    // Game name.
    std::wstring source;   // A plugin's source ("GOG", "RetroAchievements"), after the title.
    std::wstring message;  // Why there is no list (a plugin's answer), instead of the generic text.
    std::wstring folder;   // Icons' cache folder under achievements\.
    Filter filter = Filter::all;
    std::vector<Item> all_items;
    std::vector<std::wstring> all_icons;
    std::vector<Item> items;
    std::vector<std::wstring> icons; // URL per item, for the icon worker.
    int selected = 0;
    int hover_row = -1;     // Hovered list row (-1 none).
    int hover_filter = -1;  // Hovered filter pill (0..3; -1 none).
    bool hover_back = false;
    bool card = false; // The selected achievement's card over the list; Back closes it.
    float scroll = 0;
    // Items plus the "Pozostałe osiągnięcia: n" row when the list is the client's partial cache (only under "all").
    size_t rows() const { return items.size() + (filter == Filter::all && !complete && total > items.size() ? 1 : 0); }
};
struct Layout {
    float width, height;
    static constexpr float row_step = 92, row_height = 82, icon = 64, filter_h = 34, filter_gap = 10;
    details_layout::Layout panel() const { return {width, height}; }
    float left() const { return panel().origin(); }
    float right() const { return panel().right(); }
    float filterTop() const { return panel().top() + 62; }
    settings_ui::Rect filterPill(int index) const {
        const float w = 136.0f, x = left() + static_cast<float>(index) * (w + filter_gap);
        return {x, filterTop(), x + w, filterTop() + filter_h};
    }
    int hitFilter(float x, float y) const {
        for (int i = 0; i < filter_count; ++i) if (filterPill(i).contains(x, y)) return i;
        return -1;
    }
    float top() const { return panel().top() + 118; }   // First row, under the header and filter pills.
    float bottom() const { return height - 36; }
    settings_ui::Rect back() const { return details_layout::back(width, height); }
    settings_ui::Rect row(size_t index, float scroll) const {
        const float y = top() + index * row_step - scroll;
        return {left(), y, right(), y + row_height};
    }
    int hit(float x, float y, size_t count, float scroll) const {
        if (y < top() || y >= bottom()) return -1;
        const auto index = static_cast<size_t>((y - top() + scroll) / row_step);
        return index < count && row(index, scroll).contains(x, y) ? static_cast<int>(index) : -1;
    }
    float maxScroll(size_t count) const {
        return std::max(0.0f, count * row_step - (row_step - row_height) - (bottom() - top()));
    }
    float ensureVisible(int index, size_t count, float scroll) const {
        const auto r = row(static_cast<size_t>(std::max(0, index)), scroll);
        if (r.top < top()) scroll -= top() - r.top;
        else if (r.bottom > bottom()) scroll += r.bottom - bottom();
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    // An achievement's card over the list, centred; its round Back button at its top left.
    settings_ui::Rect card() const {
        const float w = std::min(760.0f, width - 160), h = std::min(440.0f, height - 160);
        const float left = std::round((width - w) * 0.5f), top = std::round((height - h) * 0.5f);
        return {left, top, left + w, top + h};
    }
    settings_ui::Rect cardBack() const { const auto c = card(); return {c.left + 24, c.top + 24, c.left + 68, c.top + 68}; }
    static constexpr float card_icon = 128;
    // Rows near the viewport that need their icon.
    std::pair<size_t, size_t> visible(size_t count, float scroll) const {
        const auto first = static_cast<size_t>(std::max(0.0f, scroll / row_step));
        const auto last = static_cast<size_t>((scroll + bottom() - top()) / row_step) + 2;
        return {std::min(count, first > 2 ? first - 2 : 0), std::min(count, last + 2)};
    }
};
}
