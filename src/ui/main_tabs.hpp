#pragma once
#include "../i18n/i18n.hpp"
#include "grid_layout.hpp"
#include "quick_menu.hpp"
#include "settings_view.hpp"
#include <algorithm>
#include <array>
#include <cmath>

// "Pasek u góry" set to tabs (AppSettings::HomeTop::tabs): Start, Biblioteka, Ustawienia and Więcej in the middle of the
// top line of those screens (src/app/main_tabs.cpp, src/ui/main_tabs_renderer.cpp). The categories stand left of them
// where the layout has no rows of its own, and as the library's filter. Więcej holds what the bottom bar has otherwise.
namespace main_tabs {
enum class Tab { start, library, settings, more };
inline const wchar_t* title(Tab tab) {
    switch (tab) {
    case Tab::start: return tr(L"Start");
    case Tab::library: return tr(L"Biblioteka");
    case Tab::settings: return tr(L"Ustawienia");
    default: return tr(L"Więcej");
    }
}
// The strip's focus: a tab's index, the category beside the tabs, the search button, or none.
inline constexpr int no_focus = -2, picker_focus = -1, search_focus = 100;

struct Layout {
    float width = 1600;
    int count = 4;
    float taken = 0; // The width of what stands at the right of the top line.
    float top = library_tabs::top; // Settings: raised, their heading comes close under it.
    bool has_search = false;
    bool hints = true;
    static constexpr float raised = 20, height = library_tabs::height, cap = 56, left_edge = 72, search_gap = cap + 24; // search_gap: past the key hint, whose widest is PgDn.
    float rightReserve() const { return has_search ? (hints ? search_gap : 14.0f) + height : cap; }
    float limit() const { return taken > 0 ? width - taken - 24 : width - 40; }
    float slot() const { return std::clamp((limit() - left_edge - 190 - cap - rightReserve()) / static_cast<float>(std::max(count, 1)), 92.0f, 118.0f); }
    float half() const { return slot() * static_cast<float>(count) * 0.5f; }
    float center() const { return std::min(width * 0.5f, limit() - rightReserve() - half()); }
    settings_ui::Rect strip() const { return {center() - half(), top, center() + half(), top + height}; }
    settings_ui::Rect tab(float index) const { const float x = strip().left + index * slot(); return {x + 3, top, x + slot() - 3, top + height}; }
    int hit(float x, float y) const {
        const auto r = strip();
        return r.contains(x, y) ? std::clamp(static_cast<int>((x - r.left) / slot()), 0, count - 1) : -1;
    }
    // The shown category: its name, with a chevron (home) or arrows at both ends (the library).
    settings_ui::Rect picker() const { return {left_edge, top, std::min(left_edge + 280, strip().left - cap - 16), top + height}; }
    // Quick search button beside the strip (Start, Ustawienia, Więcej; Library already has its own search icon).
    settings_ui::Rect searchButton(bool hints = true) const {
        const float left = strip().right + (hints ? search_gap : 14.0f);
        return {left, top, left + height, top + height};
    }
};

// Więcej: the bottom bar's items as tiles with a line about each.
inline constexpr std::array more_items{quick_menu::Action::search, quick_menu::Action::store, quick_menu::Action::downloads, quick_menu::Action::screenshots,
                                       quick_menu::Action::music, quick_menu::Action::friends, quick_menu::Action::widgets, quick_menu::Action::controllers,
                                       quick_menu::Action::audio, quick_menu::Action::power};
struct More {
    float width = 1600, height = 900;
    static constexpr int columns = 5, rows = 2, count = static_cast<int>(more_items.size());
    static constexpr float gap = 18, tile_height = 216;
    float tileWidth() const { return std::min(262.0f, (width - 144 - gap * (columns - 1)) / columns); }
    settings_ui::Rect cell(float column, float row) const {
        const float w = tileWidth(), left = (width - w * columns - gap * (columns - 1)) * 0.5f;
        const float top = std::max(130.0f, (height - tile_height * rows - gap * (rows - 1)) * 0.5f);
        const float x = left + column * (w + gap), y = top + row * (tile_height + gap);
        return {x, y, x + w, y + tile_height};
    }
    settings_ui::Rect tile(int index) const { return cell(static_cast<float>(index % columns), static_cast<float>(index / columns)); }
    int hit(float x, float y) const {
        for (int i = 0; i < count; ++i) if (tile(i).contains(x, y)) return i;
        return -1;
    }
};
}
