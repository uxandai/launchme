#pragma once
// Desktop mode's dialogs (src/app/desktop_settings.cpp, src/ui/desktop_settings_renderer.cpp): the
// screens Tryb TV shows full screen (Ustawienia, …) open in the desktop window as a compact sheet
// over the frosted backdrop, below the window's own top bar. The same state and actions as the TV
// screens (settings_ui::State, Launcher::settingsActivate…); only geometry, drawing and the mouse
// differ. Geometry here is shared by drawing and hit tests, in desktop DIPs.
#include "desktop_view.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace desktop_ui {

inline constexpr float sheet_header = 56;

// The sheet: centred under the top bar, as large as the window allows up to its own size. Docked
// (Ustawienia: dock = the sidebar's right edge) it takes the library's place beside the sidebar.
struct Sheet {
    float width = 1280, height = 800;
    float max_width = 1160, max_height = 860;
    float dock = 0;
    Rect panel() const {
        if (dock > 0) return {dock, title_h, width, height - bottom_inset};
        const float w = std::min(max_width, width - 48), h = std::min(max_height, height - title_h - 28);
        const float left = std::round((width - w) * 0.5f);
        const float top = std::round(title_h + std::max(12.0f, (height - title_h - h) * 0.5f));
        return {left, top, left + w, top + h};
    }
    Rect header() const { const auto p = panel(); return {p.left, p.top, p.right, p.top + sheet_header}; }
    // ✕ on a sheet over the window. Docked, the sidebar beside it leads away: nothing to press (an empty rect).
    Rect close() const {
        const auto p = panel();
        return {dock > 0 ? p.right - 12 : p.right - 48, p.top + 10, p.right - 12, p.top + 46};
    }
    float actionsRight() const { return close().left - 8.0f; } // Where the header's own buttons end.
    Rect back() const { const auto p = panel(); return {p.left + 12, p.top + 10, p.left + 48, p.top + 46}; }
    // A small dialog inside the sheet (a key, a colour), centred.
    Rect dialog(float w, float h) const {
        const auto p = panel();
        const float cx = (p.left + p.right) * 0.5f, cy = (p.top + p.bottom) * 0.5f;
        w = std::min(w, p.right - p.left - 32); h = std::min(h, p.bottom - p.top - 32);
        return {std::round(cx - w * 0.5f), std::round(cy - h * 0.5f), std::round(cx + w * 0.5f), std::round(cy + h * 0.5f)};
    }
};

// What the pointer is over in a sheet. index: a row, category, option or tile; sub: within it.
struct SheetHit {
    enum class Kind {
        none, close, back, nav, row, field, toggle, track, action, cog, up, down, layout, avatar, tile, tile_action,
        dropdown, dropdown_item, dialog, dialog_field, dialog_save, dialog_cancel, dialog_browse, color_track, save_status,
        badge, // A row's badge with Row::reset: back to the default.
        search, search_clear // Settings header: inline search field and its clear button.
    } kind = Kind::none;
    int index = -1, sub = -1;
    bool operator==(const SheetHit&) const = default;
};

// The frame's state of a sheet (ViewContext::desktop_sheet).
struct SheetView {
    float scroll = 0;
    std::optional<float> nav_glide; // Fractional category/tab index gliding on a spring.
    SheetHit hover, pressed;
    bool keyboard = false; // Keys or the pad moved the focus: its ring shows.
    float dropdown_scroll = 0;
    bool maximized = false, active_window = true;
    int window_hover = -1; // Minimize, maximize, close of the top bar.
    bool max_hover = false;
    // Szczegóły: what the page offers beyond ViewContext's details fields.
    std::wstring playtime, last_played, protondb;
    Hardware hardware;
    bool folder = false, hideable = false, hidden = false;
    bool editable = true; // False in a child's profile: no Właściwości.
    // Pobierania: each row's button ("Anuluj" for the launcher's own installs, else "Otwórz") and
    // the rows "Wyczyść listę" put away.
    std::vector<char> download_hidden;
    bool store_loading = false; // Sklep: a search is under way.
    float dock = 0; // Ustawienia in the library's place: the sidebar's right edge (Sheet::dock).
    // Ustawienia: inline header search bar state.
    bool settings_search_focus = false;
    bool settings_search_return = false;
    std::wstring settings_search_query;
    size_t settings_search_caret = 0;
};
// Pages measured while drawn (Szczegóły, Zmień grafikę): every control the renderer drew with the
// area that answers for it, topmost last (Renderer::desktopHotspots).
struct SheetHotspot { SheetHit hit; Rect rect; };

// Szczegóły's and Zmień grafikę's sheets (their content is measured while drawn).
// dock: in the library's place beside the sidebar (Sheet::dock), as every desktop page now is.
inline Sheet detailsSheet(float width, float height, float dock = 0) { Sheet sheet; sheet.width = width; sheet.height = height; sheet.max_width = 1040; sheet.max_height = 860; sheet.dock = dock; return sheet; }
inline Sheet artworkSheet(float width, float height, float dock = 0) { Sheet sheet; sheet.width = width; sheet.height = height; sheet.max_width = 1160; sheet.max_height = 880; sheet.dock = dock; return sheet; }

// Sklep (the store's search, in Zmień grafikę's sheet): the field and its state line, then the
// results as posters with their names, scrolling below them.
struct StoreGrid {
    static constexpr float gap = 18, caption = 34;
    float left = 0, top = 0;
    int columns = 2;
    float poster_w = 0, poster_h = 0, row_h = 0;
    Rect poster(size_t index, float scroll) const {
        const float x = left + static_cast<float>(index % static_cast<size_t>(columns)) * (poster_w + gap);
        const float y = top + static_cast<float>(index / static_cast<size_t>(columns)) * row_h - scroll;
        return {x, y, x + poster_w, y + poster_h};
    }
    float height(size_t count) const { return count ? std::ceil(static_cast<float>(count) / static_cast<float>(columns)) * row_h + 8 : 0; }
};
inline StoreGrid storeGrid(const Sheet& sheet) {
    const auto p = sheet.panel();
    StoreGrid grid;
    grid.left = p.left + 24;
    grid.top = sheet.header().bottom + 92;
    const float width = p.right - p.left - 48;
    grid.columns = std::max(2, static_cast<int>((width + StoreGrid::gap) / (190 + StoreGrid::gap)));
    grid.poster_w = std::floor((width - StoreGrid::gap * static_cast<float>(grid.columns - 1)) / static_cast<float>(grid.columns));
    grid.poster_h = std::round(grid.poster_w * 9.0f / 16.0f);
    grid.row_h = grid.poster_h + StoreGrid::caption + StoreGrid::gap;
    return grid;
}
// Where a store plugin page's rows start: below the search field (with its state line), below the state
// line alone, or right under the header when the page has neither (the Stores' built-in tabs).
inline float storePageTop(const Sheet& sheet, bool field, bool state) {
    return sheet.header().bottom + (field ? 92.0f : state ? 54.0f : 18.0f);
}
// Tryb TV's Urządzenia, kadrowanie and plugin pages inside a desktop sheet: its body below the header
// holds the screen's own layout on a compact canvas (Renderer::desktopEmbedViewport).
inline Sheet embedSheet(float width, float height) { Sheet sheet; sheet.width = width; sheet.height = height; sheet.max_width = 1240; sheet.max_height = 900; return sheet; }
inline Rect embedBody(const Sheet& sheet) { const auto p = sheet.panel(); return {p.left + 1, p.top + sheet_header, p.right - 1, p.bottom - 1}; }
// Extra hit indices of Szczegóły's buttons (SheetHit::Kind::tile, sub).
enum class DetailsExtra { artwork, folder, hide, more, properties, shot, similar, viewer, viewer_previous, viewer_next, protondb, hardware, developer, publisher, achievement_filter }; // more: "… Więcej", properties: Właściwości gry; shot, similar: index = the item.
// Tryb TV's dialogs drawn as desktop dialogs over desktop pages (desktop_dialogs_renderer.cpp).
enum class DialogKind { none, collections, custom_editor, identify, power_menu, exit_prompt, aurelia, bulk_covers, dualsense_setup, whats_new };

namespace settings_sheet {
using settings_ui::Control;
using settings_ui::Row;

inline constexpr float nav_width = 236, nav_row = 38, nav_gap = 4, nav_group_gap = 14, row_gap = 10, section_gap = 52, pad = 36;
inline constexpr float dropdown_row = 32, dropdown_width = 280;
inline constexpr int dropdown_visible = 10;
inline constexpr float pad_tile = 196, tile_gap = 12;

// Visual grouping in the left category sidebar: (Appearance..Media) | (Audio..Controllers) | (Plugins..System).
inline bool navGroupStart(int category) {
    return category == static_cast<int>(settings_ui::Category::audio) ||
           category == static_cast<int>(settings_ui::Category::plugins);
}
// The line between groups is drawn above this category: the first open one of its group, with something above it.
inline bool navDivider(int category) {
    if (!settings_ui::categoryOpen(category) || settings_ui::categorySlot(category) == 0) return false;
    for (int k = category; k >= 0; --k) {
        if (k < category && settings_ui::categoryOpen(k)) return false;
        if (navGroupStart(k)) return true;
    }
    return false;
}

// Segoe Fluent / MDL2 glyphs of the categories.
inline wchar_t categoryGlyph(int category) {
    using settings_ui::Category;
    switch (static_cast<Category>(category)) {
    case Category::appearance: return 0xE771;
    case Category::library: return 0xE8F1;
    case Category::emulation: return 0xE7FC; // Unused: Renderer::drawDesktopSettings draws Tryb TV's cartridge.
    case Category::saves: return 0xE74E;     // Save: a floppy disk.
#ifndef _WIN32
    case Category::compat: return 0xE923; // Windows on top of each other: Windows programs here.
#endif
    case Category::media: return 0xE8B9;
    case Category::audio: return 0xE767;
    case Category::controllers: return 0xE7FC;
    case Category::plugins: return 0xEA86;
    case Category::companion: return 0xE8F2;
    case Category::profiles: return 0xE716; // People.
    default: return 0xE770;
    }
}

// focused: a dense row (Row::dense) shows its description only then.
inline float rowHeight(const Row& row, bool compact, bool focused = true) {
    if (row.featured != settings_ui::Featured::none) return 148;
    switch (row.control) {
    case Control::layout: return 200;
    case Control::avatar: return 292;
    case Control::pictures: return 272;
    case Control::sources: return 182;
    case Control::pads: return 216;
    default:
        if (compact) return 50;
        if (row.dense && !focused) return 46;
        if (row.lines > 2) return 72 + static_cast<float>(row.lines - 2) * 16; // A longer description (Row::lines).
        return row.description.empty() ? 56 : 72;
    }
}
inline bool tall(Control control) { return control == Control::layout || control == Control::avatar || control == Control::pictures || settings_ui::tiled(control); }
// Rows that sit together inside one shared section card with hairline separators between them.
inline bool groupable(const Row& row) { return !tall(row.control) && row.control != Control::fold && row.featured == settings_ui::Featured::none && row.indent == 0 && !row.lifted; }

struct Layout : Sheet {
    std::vector<float> tops, heights;
    std::vector<std::wstring> labels; // A heading above the row, or empty.
    std::vector<uint8_t> join_prev, join_next; // Adjacent rows sharing one section card.
    float content_height = 0;
    bool headed = true; // A page or the search's results: a heading over the list. A category's own list has none.
    float head = 0; // Taken by the page's head over the first row (Row::hero).
    bool import_help = false;
    // System's closing logo below its last row (list units, scrolls with the rows), -1 on other pages.
    float footer_top = -1;
    static constexpr float footer_gap = 44, footer_height = 72, footer_logo = 30;

    static Layout of(float width, float height, const settings_ui::State& state, const std::vector<Row>& rows, float dock = 0, bool headed = true) {
        Layout layout;
        layout.headed = headed;
        layout.width = width; layout.height = height; layout.dock = dock;
        layout.import_help = state.row() >= 0 && state.row() < static_cast<int>(rows.size()) && rows[state.row()].id == settings_ui::Id::companion_import_folder;
        const bool compact = state.at(settings_ui::Page::drm_games);
        layout.labels.reserve(rows.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            std::wstring label = rows[i].section;
            layout.labels.push_back(std::move(label));
        }
        layout.join_prev.assign(rows.size(), 0);
        layout.join_next.assign(rows.size(), 0);
        if (!compact) {
            for (size_t i = 1; i < rows.size(); ++i) {
                if (groupable(rows[i - 1]) && groupable(rows[i]) && layout.labels[i].empty()) {
                    layout.join_prev[i] = 1;
                    layout.join_next[i - 1] = 1;
                }
            }
        }
        if (!rows.empty() && rows.front().hero) layout.head = rows.front().hero->height(false) + settings_ui::Hero::gap;
        float y = layout.head;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (!layout.labels[i].empty()) y += i ? section_gap : section_gap - 12;
            layout.tops.push_back(y);
            const float h = rowHeight(rows[i], compact, state.options && state.row() == static_cast<int>(i));
            layout.heights.push_back(h);
            // Grouped rows touch seamlessly inside one section card; dense/standalone rows keep breathing room.
            const float gap = layout.join_next[i] ? 0.0f
                            : (compact || (rows[i].dense && i + 1 < rows.size() && rows[i + 1].dense && rows[i + 1].section.empty()) ? 4.0f : row_gap);
            y += h + gap;
        }
        layout.content_height = rows.empty() ? 0 : y + 12;
        if (!rows.empty() && state.category == static_cast<int>(settings_ui::Category::system) && !state.subpage()) {
            layout.footer_top = y + footer_gap;
            layout.content_height = layout.footer_top + footer_height;
        }
        return layout;
    }
    // The closing logo's centre line (System only; see footer_top).
    float footerY(float scroll) const { return listTop() + footer_top + footer_height * 0.5f - scroll; }

    float navRight() const { return panel().left + nav_width; }
    float navTop(int i) const {
        float y = panel().top + sheet_header + 12;
        bool above = false, gap = false; // A group's gap stands before its first open category.
        for (int k = 0; k <= i; ++k) {
            gap = gap || navGroupStart(k);
            if (!settings_ui::categoryOpen(k)) continue;
            if (above) y += nav_row + nav_gap + (gap ? nav_group_gap : 0.0f);
            above = true; gap = false;
        }
        return y;
    }
    Rect navRow(int i) const {
        const auto p = panel();
        const float y = navTop(i);
        return {p.left + 12, y, navRight() - 12, y + nav_row};
    }
    int hitNav(float x, float y) const {
        for (int i = 0; i < static_cast<int>(settings_ui::categories.size()); ++i) if (settings_ui::categoryOpen(i) && navRow(i).contains(x, y)) return i;
        return -1;
    }
    float contentLeft() const { return navRight() + pad; }
    static constexpr float content_max = 820; // A docked page in a wide window keeps its rows scannable and calm.
    float contentRight() const { return std::min(panel().right - pad, contentLeft() + content_max); }
    float headingY() const { return panel().top + sheet_header + 26; }
    Rect pageBack() const { return {contentLeft(), headingY() - 15, contentLeft() + 30, headingY() + 15}; }
    float listTop() const { return panel().top + sheet_header + (headed ? 84.0f : 12.0f); }
    float listBottom() const { return panel().bottom - 12; }
    float viewHeight() const { return listBottom() - listTop(); }
    float maxScroll() const { return std::max(0.0f, content_height - viewHeight()); }
    Rect hero(float scroll) const { return {contentLeft(), listTop() - scroll, contentRight(), listTop() - scroll + head - settings_ui::Hero::gap}; }
    Rect row(int i, float scroll) const {
        const float y = listTop() + tops[static_cast<size_t>(i)] - scroll;
        return {contentLeft(), y, contentRight(), y + heights[static_cast<size_t>(i)]};
    }
    int count() const { return static_cast<int>(tops.size()); }
    int hitRow(float x, float y, float scroll) const {
        if (y < listTop() || y >= listBottom()) return -1;
        for (int i = 0; i < count(); ++i) if (row(i, scroll).contains(x, y)) return i;
        return -1;
    }
    float ensureVisible(int i, float scroll) const {
        if (i < 0 || i >= count()) return scroll;
        auto r = row(i, scroll);
        if (!labels[static_cast<size_t>(i)].empty()) r.top -= section_gap;
        if (!i) r.top = listTop() - scroll;
        if (i == count() - 1 && footer_top >= 0) r.bottom = listTop() + footer_top + footer_height - scroll; // The last row brings the logo.
        if (r.top < listTop()) scroll -= listTop() - r.top;
        else if (r.bottom > listBottom()) scroll += r.bottom - listBottom() + 8;
        return std::clamp(scroll, 0.0f, maxScroll());
    }
    // The line the controls sit on: a row's centre, a tall row's title line.
    float controlY(int i, float scroll) const {
        const auto r = row(i, scroll);
        return heights[static_cast<size_t>(i)] > 90 ? r.top + 30 : (r.top + r.bottom) * 0.5f;
    }
    float right() const { return contentRight() - 16; }
    Rect field(int i, float s) const { const float y = controlY(i, s); return {right() - 260, y - 17, right(), y + 17}; }
    Rect action(int i, float s) const { const float y = controlY(i, s); return {right() - 172, y - 17, right(), y + 17}; }
    Rect actionFor(const Row& item, int i, float s) const {
        if (settings_ui::Layout::hasDangerBadge(item)) {
            const auto b = badge(item, i, s);
            const float r = b.left - 8.0f;
            return {r - 136.0f, b.top, r, b.bottom};
        }
        if (item.removes) { auto r = action(i, s); r.left = r.right - (settings_ui::Layout::removeAsked(item) ? 112.0f : 34.0f); return r; }
        return action(i, s);
    }
    Rect toggle(int i, float s, float right_edge) const { const float y = controlY(i, s); return {right_edge - 40, y - 11, right_edge, y + 11}; }
    Rect track(int i, float s) const { const float y = controlY(i, s); return {right() - 64 - 200, y - 10, right() - 64, y + 10}; }
    static float dangerRoom(const Row& item) { return settings_ui::Layout::hasDangerBadge(item) ? (settings_ui::Layout::isIconBadge(item) ? 34.0f : 112.0f) + 8.0f : 0.0f; }
    Rect cog(const Row& item, int i, float s) const { const float y = controlY(i, s), end = right() - dangerRoom(item); return {end - 34, y - 17, end, y + 17}; }
    // The switch of each kind of row, at its right edge.
    float toggleRight(const Row& item) const {
        if (item.control == Control::platform) return settings_ui::hasOptionsButton(item.id) ? right() - dangerRoom(item) - 48 : action(0, 0).left - 16;
        return right();
    }
    // Where a row's controls begin: its text (and badge) end before them.
    float controlsLeft(const Row& item, int i, float s) const {
        switch (item.control) {
        case Control::choice: case Control::secret: case Control::text: return field(i, s).left;
        case Control::action: return actionFor(item, i, s).left;
        case Control::count: return action(i, s).left;
        case Control::page: case Control::fold: return action(i, s).left - 60;
        case Control::slider: return track(i, s).left - 16;
        case Control::toggle: case Control::platform: return toggleRight(item) - 40;
        default: return right() - 16;
        }
    }
    // A row's badge (Row::badge) before its controls, or a trailing red trash button beside action.
    static constexpr float badge_width = 96;
    Rect badge(const Row& item, int i, float s) const {
        const float y = controlY(i, s);
        if (item.badge_danger) {
            const float r = right();
            const float w = settings_ui::Layout::isIconBadge(item) ? 34.0f : 112.0f;
            return {r - w, y - 17.0f, r, y + 17.0f};
        }
        const float r = controlsLeft(item, i, s) - 14;
        return {r - badge_width, y - 12, r, y + 12};
    }
    // Home layout previews under the row's title: a slider of layout_visible at a time, `first` its
    // leftmost slot (settings_ui::layoutFirst of the chosen one); the band clips them.
    static constexpr float layout_visible = 4.5f;
    Rect layoutTile(int i, float s, int option, float first = 0) const {
        const auto r = row(i, s);
        const float pitch = (r.right - r.left - 32 + 12) / layout_visible;
        const float left = r.left + 16 + (static_cast<float>(option) - first) * pitch;
        return {left, r.top + 60, left + pitch - 12, std::min(r.top + 60 + (pitch - 12) * 9 / 16, r.bottom - 34)};
    }
    Rect layoutBand(int i, float s) const { const auto r = row(i, s); return {r.left + 10, r.top + 52, r.right - 10, r.bottom - 4}; }
    // Two preview tiles for desktop surface style (Klasyczny / Szkło), styled like the TV layout strip.
    Rect desktopStyleTile(int i, float s, int option) const {
        const auto r = row(i, s);
        const float w = std::min(248.0f, (r.right - r.left - 32.0f - 14.0f) * 0.5f);
        const float left = r.left + 16.0f + static_cast<float>(option) * (w + 14.0f);
        return {left, r.top + 60, left + w, r.bottom - 34};
    }
    // One of a Control::pictures row's pictures, 16:9 with its words under it.
    Rect picture(int i, float s, int option, int count) const {
        const auto r = row(i, s);
        const float w = std::min(268.0f, (r.right - r.left - 32.0f - 14.0f * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count)));
        const float left = r.left + 16.0f + static_cast<float>(option) * (w + 14.0f);
        return {left, r.top + 68, left + w, r.top + 68 + w * 9.0f / 16.0f};
    }
    // Companion cards: up to four at a time, `first` the leftmost.
    static constexpr int avatar_visible = 4;
    static int avatarFirst(int choice, int count) { return std::clamp(choice - 1, 0, std::max(0, count - avatar_visible)); }
    Rect avatarCard(int i, float s, int option, int count, int first) const {
        const auto r = row(i, s);
        const int visible = std::clamp(count, 1, avatar_visible), slot = option - first;
        if (slot < 0 || slot >= visible) return {};
        const float w = (r.right - r.left - 32 - 12.0f * static_cast<float>(visible - 1)) / static_cast<float>(visible);
        const float left = r.left + 16 + static_cast<float>(slot) * (w + 12);
        return {left, r.top + 76, left + w, r.bottom - 16};
    }
    // Sound sources (two halves) or the controller gallery (fixed tiles, the focused one in view).
    int visibleTiles(Control control, int count) const {
        if (control == Control::sources) return count;
        return std::max(1, static_cast<int>((contentRight() - contentLeft() - 32 + tile_gap) / (pad_tile + tile_gap)));
    }
    int firstTile(Control control, int count, int focus) const {
        const int visible = visibleTiles(control, count);
        return count <= visible ? 0 : std::clamp(focus - visible / 2, 0, count - visible);
    }
    Rect tile(int i, float s, Control control, int which, int count, int focus) const {
        const auto r = row(i, s);
        const float top = r.top + 56, bottom = r.bottom - 16;
        if (control == Control::sources) {
            const int n = std::max(1, count);
            const float w = (r.right - r.left - 32 - tile_gap * static_cast<float>(n - 1)) / static_cast<float>(n);
            const float left = r.left + 16 + static_cast<float>(which) * (w + tile_gap);
            return {left, top, left + w, bottom};
        }
        const float left = r.left + 16 + static_cast<float>(which - firstTile(control, count, focus)) * (pad_tile + tile_gap);
        return {left, top, left + pad_tile, bottom};
    }
    int hitTile(int i, float s, Control control, int count, int focus, float x, float y) const {
        const int first = firstTile(control, count, focus), end = std::min(count, first + visibleTiles(control, count));
        for (int t = first; t < end; ++t) if (tile(i, s, control, t, count, focus).contains(x, y)) return t;
        return -1;
    }
    static Rect tileAction(Rect t) { return {t.left + 12, t.bottom - 42, t.right - 12, t.bottom - 12}; }
    // A picker's list under (or above) the control that opened it.
    Rect dropdown(Rect anchor, int count) const {
        const int shown = std::clamp(count, 1, dropdown_visible);
        const float w = std::max(anchor.right - anchor.left, dropdown_width), h = 10 + dropdown_row * static_cast<float>(shown);
        const float left = std::max(panel().left + 8, anchor.right - w);
        float top = anchor.bottom + 6;
        if (top + h > height - 8) top = std::max(title_h + 4, anchor.top - 6 - h);
        return {left, top, left + w, top + h};
    }
    // `first`: the list's own first shown choice (State::choice_first), kept while `selected` is in view;
    // -1 centres the list on `selected`.
    static int firstChoice(int count, int selected, int first = -1) {
        if (count <= dropdown_visible) return 0;
        const int last = count - dropdown_visible;
        if (first < 0) return selected < 0 ? 0 : std::clamp(selected - dropdown_visible / 2, 0, last);
        if (selected >= 0) first = std::clamp(first, selected - dropdown_visible + 1, selected);
        return std::clamp(first, 0, last);
    }
    Rect dropdownItem(Rect list, int slot) const {
        const float y = list.top + 5 + static_cast<float>(slot) * dropdown_row;
        return {list.left + 5, y, list.right - 5, y + dropdown_row};
    }
    // The key / text dialog.
    Rect secretDialog() const { return import_help ? dialog(660, 460) : dialog(540, 224); }
    Rect secretField() const { const auto d = secretDialog(); return {d.left + 24, d.top + 92, d.right - 24, d.top + 130}; }
    Rect secretSave() const { const auto d = secretDialog(); return {d.right - 24 - 120, d.bottom - 24 - 36, d.right - 24, d.bottom - 24}; }
    Rect secretCancel() const { const auto s = secretSave(); return {s.left - 10 - 110, s.top, s.left - 10, s.bottom}; }
    Rect secretBrowse() const { const auto d = secretDialog(), s = secretSave(); return {d.left + 24, s.top, d.left + 184, s.bottom}; }
    // "Inny…" colour.
    Rect colorDialog() const { return dialog(620, 340); }
    Rect colorSwatch() const { const auto d = colorDialog(); return {d.left + 24, d.top + 72, d.left + 164, d.top + 212}; }
    Rect colorTrack(int slider) const {
        const auto d = colorDialog(); const float y = d.top + 96 + static_cast<float>(slider) * 52;
        return {d.left + 280, y - 9, d.right - 80, y + 9};
    }
    Rect colorSave() const { const auto d = colorDialog(); return {d.right - 24 - 120, d.bottom - 24 - 36, d.right - 24, d.bottom - 24}; }
    Rect colorCancel() const { const auto s = colorSave(); return {s.left - 10 - 110, s.top, s.left - 10, s.bottom}; }
    Rect saveStatus() const { const auto h = header(); const float right = actionsRight() - 4; return {right - 300, h.top + 12, right, h.bottom - 12}; }
    // Docked, the field is the one in the top bar (Launcher::desktopSearchesSettings).
    Rect searchButton() const {
        if (dock > 0) return {};
        const auto h = header();
        const float width = std::clamp(h.right - h.left - 340.0f, 240.0f, 360.0f);
        return {h.right - 60 - width, h.top + 10, h.right - 60, h.bottom - 10};
    }
    Rect searchClear() const {
        const auto s = searchButton();
        return {s.right - 30, s.top + 4, s.right - 4, s.bottom - 4};
    }
};
} // namespace settings_sheet
} // namespace desktop_ui
