#pragma once
#include "category_menu.hpp"
#include "grid_layout.hpp"
#include "settings_view.hpp"
#include "../library/view_options.hpp"
#include <cmath>

// Library screen controls (src/app/library_view.cpp, src/ui/library_renderer.cpp).
// Top bar: filters, search (magnifier), and an icon opening the left view drawer.
// Left in the first column also opens that drawer, styled like the shelves' collection menu.
namespace library_ui {
enum class Panel { none, filters, views };
// back_button: the glass circle at the top left; installed_button: quick 1-click installed-only toggle.
constexpr int search_button = 0, filters_button = 1, views_button = 2, back_button = 3, installed_button = 4;
// The order's menu, two columns: Sortuj (the orders) and Filtry: Tylko zainstalowane, the game's
// modes (library_view::Filter) as check boxes, then Wyczyść filtry.
constexpr int installed_row = library_view::order_count;
constexpr int first_filter_row = installed_row + 1;
constexpr int filter_rows = first_filter_row + library_view::filter_count + 1;
constexpr int clear_row = filter_rows - 1;
// Zaawansowany filtr…: in the Filtry column (above Wyczyść filtry, the rule editor, smart_filter.hpp).
constexpr int advanced_row = filter_rows;
constexpr int menu_rows = advanced_row + 1;
constexpr int filter_column_count = library_view::filter_count + 3; // Installed + filters + Advanced + Clear.
inline int filterColumn(int row) { return row < library_view::order_count ? 0 : 1; }
// A row's place in its column, from the top.
inline int filterPlace(int row) {
    if (row < library_view::order_count) return row;
    if (row == advanced_row) return library_view::filter_count + 1;
    if (row == clear_row) return library_view::filter_count + 2;
    return row - installed_row;
}
inline int filterColumnRow(int place) {
    if (place <= library_view::filter_count) return installed_row + place;
    return place == library_view::filter_count + 1 ? advanced_row : clear_row;
}
// Up/Down within a column (no wrapping), Left/Right across to the row at the same height.
inline int filterMove(int row, int dx, int dy) {
    const int column = filterColumn(row), place = filterPlace(row);
    if (dx) {
        if ((dx > 0) == (column == 1)) return row;
        if (column == 0) return filterColumnRow(std::clamp(place, 0, filter_column_count - 1));
        return std::clamp(place, 0, library_view::order_count - 1);
    }
    if (column) return filterColumnRow(std::clamp(place + dy, 0, filter_column_count - 1));
    return std::clamp(place + dy, 0, library_view::order_count - 1);
}
struct State {
    library_view::Options options;
    bool installed_only = false; // Effective installed-only state (!settings_.show_uninstalled || options.installed_only).
    int advanced_rules = 0;   // Zaawansowany filtr: its rules in force (drawn beside its row, counted on the button).
    int focus = -1;           // Top bar button; -1 = the games have focus.
    int action = -1;          // Inline presentation buttons; -1 = focus is outside the preview.
    Panel panel = Panel::none;
    int choice = 0;           // Highlighted row of the open panel.
    bool view_dropdown = false;
    int view_row = 0;         // 0: selector; options follow; closeRow(view): pinned footer.
    // Library screen only: the magnifier opens a search field under the title that filters
    // the games below as it is typed (the home screen's search stays separate). Typing goes
    // to the field while the magnifier has focus.
    bool search = false;
    std::wstring query;
    size_t after = 0;         // Characters after the insertion point (LB/RB on the on-screen keyboard).
    size_t caret() const { return query.size() - std::min(after, query.size()); }
    bool open() const { return panel != Panel::none; }
    bool typing() const { return search && focus == search_button && !open(); }
};
// An empty view's "Wyczyść filtry", in the middle of the screen.
inline settings_ui::Rect clearButton(float width, float height) { return {width * 0.5f - 130, height * 0.5f + 50, width * 0.5f + 130, height * 0.5f + 102}; }
// The top bar, left to right: Back (grid_layout::hitBack), the category tabs in place of the
// title (library_tabs, grid_layout.hpp), the filters, the magnifier, the view icon.
struct Layout {
    float width;
    static constexpr float toggle_gap = 12, filters_width = 300, column_width = 300, column_gap = 12, heading_height = 42;
    // The longer column ends above the hints at the bottom of the lowest screen (900 high).
    static constexpr float row_step = std::min(53.0f, (900.0f - 90 - 74 - 16 - heading_height - toggle_gap) / filter_column_count);
    settings_ui::Rect installed() const { return {width - 48 - 46, 32, width - 48, 78}; }
    settings_ui::Rect views() const { const auto i = installed(); return {i.left - 46, 32, i.left, 78}; }
    settings_ui::Rect search() const { const auto v = views(); return {v.left - 46, 32, v.left, 78}; }
    settings_ui::Rect filters() const { const auto s = search(); return {s.left - library_tabs::filtersWidth(width), 32, s.left, 78}; }
    settings_ui::Rect toolbar(bool with_search) const {
        const auto f = filters();
        return with_search ? settings_ui::Rect{f.left, f.top, installed().right, f.bottom} : f;
    }
    settings_ui::Rect back() const { return {16, 35, 52, 71}; }
    settings_ui::Rect button(int index) const { return index == back_button ? back() : index == search_button ? search() : index == views_button ? views() : index == installed_button ? installed() : filters(); }
    // The search field unfolds into the free line under the top bar.
    settings_ui::Rect field() const { return {60, 92, filters().left - 24, 172}; }
    // The menu under its button, right-aligned with it: Sortuj on the left, Filtry (the taller) on the right.
    settings_ui::Rect menu() const {
        const auto f = filters();
        const float width = 2 * column_width + column_gap + 24;
        return {f.right - width, 90, f.right, 90 + 16 + heading_height + filter_column_count * row_step + toggle_gap};
    }
    settings_ui::Rect heading(int column) const {
        const auto m = menu();
        const float left = m.left + 12 + column * (column_width + column_gap);
        return {left, m.top + 8, left + column_width, m.top + 8 + heading_height};
    }
    settings_ui::Rect choice(int index) const {
        const auto m = menu();
        const int column = filterColumn(index), at = filterPlace(index);
        const float left = m.left + 12 + column * (column_width + column_gap);
        const float top = m.top + 8 + heading_height + at * row_step + (index == clear_row || index == advanced_row ? toggle_gap : 0);
        return {left, top, left + column_width, top + row_step - 5};
    }
    int hitChoice(float x, float y) const {
        for (int i = 0; i < menu_rows; ++i) if (choice(i).contains(x, y)) return i;
        return -1;
    }
};
// Full-height drawer. The selector expands above a pinned close button.
namespace views {
constexpr float width = 400, padding = 28;
// The options under the selector, by view. Wariant comes first in a family of several views (Lista,
// Kinowy, Coverflow: library_view::variants), then the shown view's own options.
enum class Option {
    variant, grid_art, grid_columns, grid_collections, list_year, list_playtime, list_rating, cinematic_platform, cinematic_played,
    cinematic_playtime, overview_columns, list_plus_steelbook, bookshelf_gray, bookshelf_platform, stage_summary, stage_dim, album_slant, box
};
struct OptionList { Option items[4]; int count = 0; };
inline OptionList options(library_view::View view) {
    using library_view::View;
    switch (view) {
    case View::grid: return {{Option::grid_art, Option::grid_columns, Option::grid_collections}, 3};
    case View::list: return {{Option::variant, Option::list_year, Option::list_playtime, Option::list_rating}, 4};
    case View::list_plus: return {{Option::variant, Option::list_plus_steelbook, Option::box}, 3};
    // Platform, last played and playtime beside the year (the sideways and column synopses).
    case View::cinematic: return {{Option::variant, Option::cinematic_platform, Option::cinematic_played, Option::cinematic_playtime}, 4};
    case View::overview: return {{Option::variant, Option::overview_columns}, 2};
    case View::stage: return {{Option::stage_summary, Option::stage_dim}, 2}; // Przyciemnij tło: every Scena's.
    case View::album: return {{Option::stage_summary, Option::album_slant, Option::box}, 3}; // Ukośnie: every Album's.
    case View::catalog: return {{Option::grid_art}, 1};
    case View::wall: return {{Option::stage_summary}, 1};
    case View::detailed: return {}; // Nothing to choose.
    case View::big_box: return {{Option::box}, 1};
    case View::bookshelf: return {{Option::variant, Option::bookshelf_gray, Option::bookshelf_platform, Option::box}, 4};
    default: return {{Option::variant}, 1}; // Coverflow's flat carousels.
    }
}
inline int optionCount(library_view::View view) { return options(view).count; }
// The option on a drawer row (0 is the selector, so the first option is row 1).
inline Option optionAt(library_view::View view, int row) {
    const auto list = options(view);
    return list.items[std::clamp(row - 1, 0, std::max(0, list.count - 1))];
}
inline int closeRow(library_view::View view) { return optionCount(view) + 1; }
inline float eased(float progress) { const float t = std::clamp(progress, 0.0f, 1.0f); return t * t * (3 - 2 * t); }
inline float offset(float progress) { return width * (eased(progress) - 1); }
inline settings_ui::Rect close(float height) { return {padding, height - 88, width - padding, height - 32}; }
inline float top(float) { return 152; }
inline float rowHeight(float height) { return std::min(54.0f, (close(height).top - 24 - top(height)) / library_view::drawer_rows); }
inline float revealedBottom(float height, float progress) { return top(height) + rowHeight(height) * library_view::drawer_rows * eased(progress); }
inline settings_ui::Rect selector() { return {padding, 64, width - padding, 128}; }
inline settings_ui::Rect option(int index) { return {padding, 160.0f + index * 92, width - padding, 240.0f + index * 92}; }
inline settings_ui::Rect panel(float height) { return {0, 0, width, height}; }
inline settings_ui::Rect track(int index = 0) { const auto r = option(index); return {r.left + 16, r.bottom - 20, r.right - 16, r.bottom - 16}; }
inline int columnsAt(float x) { const auto r = track(); return std::clamp(2 + static_cast<int>(std::lround((x - r.left) / (r.right - r.left) * 3)), 2, 5); }
inline int hit(float x, float y, float height, float progress = 1) {
    if (x < padding || x >= width - padding || y < top(height) || y >= revealedBottom(height, progress)) return -1;
    const float at = (y - top(height)) / rowHeight(height);
    const int row = static_cast<int>(at);
    const float inset = (at - row) * rowHeight(height);
    return inset >= 4 && inset < rowHeight(height) - 4 ? row : -1;
}
inline int hitOption(float x, float y, const State& state, float height, float dropdown_progress = 0) {
    if (close(height).contains(x, y)) return closeRow(state.options.view);
    if (selector().contains(x, y)) return 0;
    if (!state.view_dropdown && dropdown_progress < 0.01f)
        for (int i = 0; i < optionCount(state.options.view); ++i) if (option(i).contains(x, y)) return i + 1;
    return -1;
}
}
}
