#pragma once
// Desktop mode (src/app/desktop.cpp, desktop_window.cpp, src/ui/desktop_renderer.cpp): the launcher
// as a resizable window for the mouse and keyboard. The top bar holds search, the shortcuts (Glance,
// Towarzyszka, Sklep, Widżety, Pobierania, Tryb TV, Ustawienia) and the window buttons; the sidebar
// lists the library's sections, platforms, consoles and collections; the middle shows the section's
// games as 2:3 posters; the right pane is the selected game's card. The TV layouts (Domyślny, XMB,
// Flix, Metro, PSfive) are "Tryb TV". Geometry here is shared by drawing and hit tests.
#include "../model/game_badge.hpp"
#include "settings_view.hpp"
#include "downloads_view.hpp"
#include "meta_find_view.hpp"
#include "../model/game.hpp"
#include "../model/game_details.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace desktop_ui {
using settings_ui::Rect;

// Icon font glyphs: Segoe Fluent Icons (Windows 11) keeps the code points of Segoe MDL2 Assets.
namespace glyph {
inline constexpr wchar_t library = 0xE8F1, manual = 0xE82D, history = 0xE81C, star = 0xE734, star_fill = 0xE735, game = 0xE7FC, profile = 0xE77B, list = 0xE8FD,
    hide = 0xED1A, view = 0xE890, shop = 0xE719, folder = 0xE8B7, folder_open = 0xE838, settings = 0xE713,
    download = 0xE896, tv = 0xE7F4, people = 0xE716, search = 0xE721, close = 0xE711, sort = 0xE8CB, check = 0xE73E,
    add = 0xE710, chevron_up = 0xE70E, chevron_down = 0xE70D, chevron_right = 0xE76C, chevron_left = 0xE76B, play = 0xE768, pause = 0xE769, more = 0xE712,
    info = 0xE946, picture = 0xE8B9, refresh = 0xE72C, edit = 0xE70F, remove = 0xE74D, open = 0xE8A7, tag = 0xE8EC,
    minimize = 0xE921, maximize = 0xE922, restore = 0xE923, window_close = 0xE8BB, power = 0xE7E8, sync = 0xE895,
    stop = 0xE71A, copy = 0xE8C8, filter = 0xE71C, cloud = 0xE753, lock = 0xE72E, unlock = 0xE785, exclude = 0xE733, back = 0xE72B,
    bell = 0xEA8F, // Centrum powiadomień.
    swap = 0xE8AB, // Zmień wersję: another copy of the game.
    monitor = 0xE770, // Gry Windows (first steps).
    link = 0xE71B, // Połącz z inną grą….
    phone = 0xE8EA, keyboard = 0xE765,
    camera = 0xE722, record = 0xE7C8, mute = 0xE74F, volume = 0xE767, headphones = 0xE7F6, appearance = 0xE771,
    music = 0xE8D6; // Soundtracki.
}

// ---- Sidebar ----------------------------------------------------------------------------------

// recent: Ostatnio grane, the last three games as shortcuts (their square covers). publishers,
// developers: the studios with a logo (src/app/studio_libraries.cpp). Every group below Ostatnio
// grane starts folded; what the player unfolds is remembered (Launcher::desktopSaveState).
// lists: the plugins' (Backlog), apart from the player's own collections.
enum class Group { library, recent, platforms, emulation, lists, collections, publishers, developers };
inline constexpr int group_count = 8;
inline constexpr const char* group_names[group_count] = {"library", "recent", "platforms", "emulation", "lists", "collections", "publishers", "developers"};
inline bool studioGroup(Group group) { return group == Group::publishers || group == Group::developers; }
inline bool foldedByDefault(Group group) { return group != Group::library && group != Group::recent; }
// Platformy and Emulacja: a cog on the heading opens their place in Ustawienia (Ustawienia itself is already under Biblioteka).
inline bool settingsGroup(Group group) { return group == Group::platforms || group == Group::emulation; }
// friends, profile: Znajomi (the drawer's list) and Profil (a page in the library's place); game: a
// recent game's shortcut. These three are not sections: a click acts, the grid stays as it is.
// friends … store: Biblioteka's entries that act (a drawer, a page in the library's place) instead of listing games.
enum class EntryKind { all, favorites, hidden, music, friends, discord, profile, downloads, screenshots, settings, store, glance, source, console, collection, studio, game };
inline bool actionEntry(EntryKind kind) {
    return kind == EntryKind::music || kind == EntryKind::friends || kind == EntryKind::discord || kind == EntryKind::profile || kind == EntryKind::downloads || kind == EntryKind::screenshots || kind == EntryKind::settings ||
           kind == EntryKind::store || kind == EntryKind::glance || kind == EntryKind::game;
}
struct Entry {
    EntryKind kind = EntryKind::all;
    Group group = Group::library;
    std::string id;        // "all", "favorites", "hidden", "friends", "profile", "source:gog", "console:PS2", "collection:<id>", "publisher:capcom", "game:<key>".
    std::wstring title;
    std::wstring detail;   // A recent game: when it was played (under its name).
    size_t count = 0;
    size_t total = 0;      // Only installed games shown: all of them, the count being the installed ones ("150/500").
    bool counted = true;   // The count shows at the row's right.
    std::wstring badge;    // Non-empty: solid accent pill badge at the row's right (e.g. "37%" for active downloads).
    std::string game;      // EntryKind::game: its selection key.
    int image = -1;        // EntryKind::game: its square cover's slot (Renderer::desktop_recent_).
    GameSource source = GameSource::steam;
    std::wstring console;
    std::string collection; // SteamCollection::id.
    wchar_t icon = glyph::library;
    std::string brand; // The store's or console's mark (src/ui/brand_icons.hpp) instead of the icon; empty: the icon.
    bool droppable = false;   // Games dragged here join it (Ulubione, collections).
    bool reorderable = false; // Dragged within its group: the collection order.
    bool running = false;     // EntryKind::game: live running-now emerald dot in sidebar.
};
// A sidebar row: a group heading or an entry; `top` in the list's own space.
struct Row {
    bool heading = false;
    Group group = Group::library;
    int entry = -1;
    float top = 0, height = 0;
    bool divided = false; // A thin line above it: Biblioteka's entries that act (Znajomi, Profil…) after its sections.
};
inline constexpr float heading_h = 30, row_h = 32, recent_row_h = 44, heading_gap = 12, divider_gap = 13, companion_h = 74, start_h = 76;

// Headings and entries in order; a collapsed group keeps only its heading. Collections always keep
// their heading (its "+" makes a new one), the others only when they have entries. The narrow
// sidebar (icons only) has no headings: every entry, a gap between the groups, but no recent
// games, collections or studios (one icon each, nothing to tell them apart).
inline std::vector<Row> layoutRows(const std::vector<Entry>& entries, const std::array<bool, group_count>& collapsed, bool narrow = false) {
    std::vector<Row> rows;
    float y = 2;
    for (int g = 0; g < group_count; ++g) {
        const auto group = static_cast<Group>(g);
        const bool any = std::any_of(entries.begin(), entries.end(), [&](const Entry& e) { return e.group == group; });
        if (narrow && (!any || group == Group::recent || group == Group::collections || studioGroup(group))) continue;
        if (!any && group != Group::collections) continue;
        if (!rows.empty()) y += heading_gap;
        if (!narrow) {
            rows.push_back({true, group, -1, y, heading_h});
            y += heading_h;
            if (collapsed[g] && group != Group::library) continue;
        }
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
            if (entries[i].group != group) continue;
            // Folding BIBLIOTEKA hides only library sections (Wszystkie/Ulubione/Ukryte), never app navigation (Ustawienia, Pobierania…).
            if (!narrow && group == Group::library && collapsed[g] && !actionEntry(entries[i].kind)) continue;
            const float h = entries[i].kind == EntryKind::game ? recent_row_h : row_h;
            // Biblioteka: Znajomi, Profil… are not parts of the library: a line sets them apart from Wszystkie/Ulubione/Ukryte.
            const bool divided = group == Group::library && actionEntry(entries[i].kind) && !rows.empty() && !rows.back().heading &&
                                 rows.back().group == group && !actionEntry(entries[static_cast<size_t>(rows.back().entry)].kind);
            if (divided) y += divider_gap;
            rows.push_back({false, group, i, y, h, divided});
            y += h + 2;
        }
    }
    return rows;
}
inline float rowsHeight(const std::vector<Row>& rows) { return rows.empty() ? 0 : rows.back().top + rows.back().height + 8; }

// ---- Menus -----------------------------------------------------------------------------------

enum class Action {
    none, switch_profile, play, suspend, close_game, details, favorite, collections, collection_toggle, collection_new, collection_manage,
    versions, artwork, crop_cover, find_covers, retry_art, missing_art, identify, folder, hide, steam_private, exclude, plugin, sort, section_rename, section_games,
    tile_option, section_options, section_delete, section_up, section_down, section_tv, section_hide, clear_marks, select_all, store_page, downloads, merge, companion_change, companion_mind,
    companion_settings, uninstall, launch_options, aurelia, steam_account, remove_game,
    game_extras, // Dodatki gry…: an installed Epic or GOG game with optional parts (Launcher::openExtras).
    compat_options, // Linux: the game's Proton / Wine options (Launcher::openGameCompatSettings).
    shortcuts,      // Skróty ▸: the game's shortcuts outside Launchme (Launcher::setGameShortcut).
    shortcut_toggle, // One of them (value: ShortcutPlace), checked when it exists.
    sunshine_toggle, // Dodatki i narzędzia: add/remove this game on the Sunshine / Apollo host.
    saves,          // Zapisy ▸: Ludusavi's backup and restore of the game's saves.
    save_backup, save_restore, save_ludusavi, save_center, // save_center: the game's page in Ustawienia → Zapisy.
    manual,         // Instrukcja: the game's manual (Launcher::openGameManual).
    group,          // The game menu's groups (submenus; value: 0 Dane i grafika, 1 Opcje gry, 2 Więcej).
    tool,           // A title bar tool from the "…" menu (value: Tool).
    table_column,
    view_mode,      // The grid's cells (value: 0 posters, 1 squares, 2 landscape, 3 list).
    start_step,     // "Jak zacząć": one of its steps (value: the step).
    start_hide,     // "Jak zacząć": hide the card.
    forget_recent,  // Usuń z ostatnio granych (Launcher::forgetRecent).
    xbox_update,    // Aktualizuj: a newer package of a game Launchme installed from Xbox.
    filter          // Filtry: value -1 Zainstalowane, 0.. a library_view::Filter, filter_clear Wyczyść filtry.
};
struct MenuItem {
    Action action = Action::none;
    std::wstring label, shortcut;
    wchar_t icon = 0;
    bool enabled = true, checked = false, danger = false, separator = false, submenu = false;
    std::string key; // A collection, a plugin action, a sort order…
    int value = 0;
    std::wstring line; // A second, quieter line ("Jak zacząć"): a taller row in a wider menu.
};
struct Menu {
    enum class Kind { game, section, sort, collections, store, companion, tools, view, start, filters } kind = Kind::game;
    std::vector<MenuItem> items;
    float x = 0, y = 0;      // Top-left wanted (right edge with align_right).
    bool align_right = false;
    int hover = -1;          // Highlighted row: the mouse, or keys (keyboard = true).
    bool keyboard = false;
    int sub_parent = -1;     // The item whose submenu is open.
    std::vector<MenuItem> sub;
    int sub_hover = -1;
    bool in_sub = false;     // Keys move in the submenu.
    std::vector<std::string> games; // Selection keys the game menu acts on.
    std::string entry;       // The sidebar entry of a section menu.
};
inline constexpr int filter_clear = 1000; // MenuItem::value of Filtry's Wyczyść filtry.
inline constexpr int filter_advanced = 1001; // Filtry's Zaawansowany filtr… (the rule editor).
inline constexpr float menu_row = 32, menu_separator = 9, menu_padding = 7, menu_width = 256, submenu_width = 248, menu_tall_row = 48, menu_start_width = 340;
inline float menuRow(const MenuItem& item) { return item.separator ? menu_separator : item.line.empty() ? menu_row : menu_tall_row; }
inline float menuHeight(const std::vector<MenuItem>& items) {
    float h = 2 * menu_padding;
    for (const auto& item : items) h += menuRow(item);
    return h;
}
inline Rect menuRect(const Menu& menu, float width, float height) {
    const float w = menu.kind == Menu::Kind::start ? menu_start_width : menu_width, h = std::min(menuHeight(menu.items), height - 16);
    float x = menu.align_right ? menu.x - w : menu.x, y = menu.y;
    if (x + w > width - 8) x = std::max(8.0f, (menu.align_right ? width - 8 : menu.x) - w);
    x = std::clamp(x, 8.0f, std::max(8.0f, width - w - 8));
    // Below the pointer, else above it; fitting neither way it moves up just enough (not to the top).
    if (y + h > height - 8) { y = menu.y - h; if (y < 8) y = std::max(8.0f, height - 8 - h); }
    return {x, y, x + w, y + h};
}
inline Rect itemRect(Rect panel, const std::vector<MenuItem>& items, int index) {
    float y = panel.top + menu_padding;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const float h = menuRow(items[i]);
        if (i == index) return {panel.left + menu_padding, y, panel.right - menu_padding, y + h};
        y += h;
    }
    return {};
}
inline int hitItem(Rect panel, const std::vector<MenuItem>& items, float x, float y) {
    if (!panel.contains(x, y)) return -1;
    for (int i = 0; i < static_cast<int>(items.size()); ++i)
        if (!items[i].separator && itemRect(panel, items, i).contains(x, y)) return i;
    return -1;
}
// Beside its parent row, on the right unless the window ends there.
inline Rect subRect(const Menu& menu, float width, float height) {
    const auto panel = menuRect(menu, width, height);
    const auto parent = itemRect(panel, menu.items, menu.sub_parent);
    const float w = submenu_width, h = std::min(menuHeight(menu.sub), height - 16);
    float x = panel.right - 4;
    if (x + w > width - 8) x = panel.left - w + 4;
    const float y = std::clamp(parent.top - menu_padding, 8.0f, std::max(8.0f, height - h - 8));
    return {x, y, x + w, y + h};
}
// The next enabled row from `from` in `direction` (wrapping); -1 without one.
inline int stepItem(const std::vector<MenuItem>& items, int from, int direction) {
    const int n = static_cast<int>(items.size());
    for (int step = 1; step <= n; ++step) {
        const int i = ((from < 0 ? (direction > 0 ? -1 : 0) : from) + direction * step % n + n * 2) % n;
        if (!items[i].separator && items[i].enabled) return i;
    }
    return -1;
}

// ---- Hit targets and the top bar's shortcuts ---------------------------------------------------

enum class Target {
    none, caption, minimize, maximize, close, search, search_clear, search_scope, search_installed, tool, sidebar_row, sidebar_add, companion_card, start_card,
    companion_bubble, card, card_play, card_check, popover_clear, popover_action, scrollbar, sort, installed_toggle, filters, size_slider, pane_primary, pane_stream, pane_favorite, pane_versions,
    pane_more, pane_quick, pane_chip, pane_plugin, pane_chip_add, pane_rating, pane_studio, bulk, menu_item, submenu_item, popover_row, popover_all,
    empty_primary, empty_secondary, grid, library_add, library_refresh, companion_more,
    sidebar_toggle, pane_resize, pane_close, pad_tip, pad_dismiss, view_mode, pane_achievements, pane_cloud, pane_backup, pane_auto_backup,
    pane_protondb, // Linux: ProtonDB and Steam Deck ratings, opening ProtonDB's page.
    pane_hardware, // The hardware check above Opis: unfolds this PC against the game's requirements.
    pane_section,  // Opis (0) or Informacje (1): its heading folds and unfolds it.
    sidebar_settings, // A heading's cog (Biblioteka, Platformy, Emulacja): its place in Ustawienia.
    filter_chip       // Active filter pill below the grid header: click removes that filter (or clears all).
};
struct Hit {
    Target target = Target::none;
    int index = -1;
    bool operator==(const Hit&) const = default;
};
// more: "…", the menu of the rest (Widżety, Glance, Sklep).
enum class Tool { glance, companion, store, friends, downloads, notifications, tv, settings, power, update, more }; // update: a newer Launchme waits.

// ---- What the renderer draws -------------------------------------------------------------------

// "Czy to u mnie zadziała": a PC game's requirements against this PC (src/app/hardware_check.cpp).
struct Hardware {
    bool shown = false, open = false, loading = false;
    int level = 0; // 0 grey (unknown), 1 green, 2 yellow, 3 red.
    std::wstring summary;
    struct Row { int level = 0; std::wstring label, yours, minimum, recommended; };
    std::vector<Row> rows;
};
struct Pane {
    bool game = false;
    std::wstring name, platform, origin_platform, status, primary;
    bool primary_enabled = true, running = false, frozen = false, installed = true, launching = false;
    std::optional<float> progress; // An installation's share, inside the primary button.
    bool favorite = false;
    float favorite_pulse = 0; // 1 → 0 after toggling favourite: the star pops.
    std::wstring playtime, last_played, achievements, rating;
    Hardware hardware;
    std::wstring protondb; // Linux: "ProtonDB: Gold · Steam Deck: Verified"; empty: unknown or not asked.
    std::vector<GameBadge> mod_badges; // Its mods (Opcje uruchamiania → Mody): a chip each under the rating.
    std::wstring steam_cloud; // Zapisy: "Steam Cloud" when the account keeps this game's saves there; empty: unknown.
    int auto_backup = -1;     // Zapisy: the switch of backups after this game: 0 off, 1 on, -1 none.
    std::wstring ludusavi;    // Zapisy: Ludusavi's backup (a click makes one) or this session's last; empty: no Ludusavi.
    bool description_folded = false, info_folded = false; // AppSettings::desktop_pane_*_folded.
    float achievements_share = -1;
    bool achievements_link = false; // The number opens Szczegóły → Osiągnięcia.
    std::vector<std::pair<std::wstring, std::string>> collections; // Name, sidebar entry id.
    bool folder = false, hideable = false, hidden = false;
    bool editable = true; // False in a child's profile: no Grafika, Opcje or collections to change.
    GameDetails details;
    bool details_loading = false;
    bool unhide = false;
    size_t marked = 0; // More than one: the bulk actions.
};
// Kontynuuj grę: the last games played, as wide tiles above Wszystkie gry.
// Kontynuuj grę: the first cards drawn as wide tiles (their picture, hover, selection and glow are the
// cards' own); what the tile says over its picture.
struct ContinueTile {
    std::wstring name, detail; // Its name; where and when it was played.
    bool installed = true;
};
struct EmptyState {
    wchar_t icon = 0;
    std::wstring title, body, primary, secondary;
};
// ---- Ctrl+K: quick search over the library window (src/app/desktop_quick.cpp) ----------------

struct QuickItem {
    enum class Kind { game, section, setting, action, person, store } kind = Kind::game;
    std::wstring title, detail; // Its name; what it is ("Steam", "Kolekcja", "Ustawienia", ...).
    wchar_t icon = 0;
    std::string brand;          // A store's or console's mark instead of the icon.
    std::string target;         // Game key, section id, settings category or action name.
    bool favourite = false;     // A game: its star is filled.
};
inline constexpr int quick_actions = 4; // A game's row: Graj, Szczegóły, Do kolekcji, Ulubione.
struct QuickView {
    bool open = false;
    std::wstring query;
    size_t caret = 0;
    int selected = 0, hover = -1;
    int action = -1, action_hover = -1; // Tab goes through the selected game's buttons.
    std::vector<QuickItem> items;
};
inline constexpr float quick_width = 640, quick_field = 58, quick_row = 46, quick_foot = 38;
inline constexpr int quick_rows = 9;
struct QuickLayout {
    float width = 0, height = 0;
    int count = 0;
    Rect panel() const {
        const float w = std::min(quick_width, width - 48);
        const float h = quick_field + 12 + static_cast<float>(std::max(1, std::min(count, quick_rows))) * quick_row + quick_foot;
        const float left = std::round((width - w) * 0.5f), top = std::max(72.0f, std::round(height * 0.12f));
        return {left, top, left + w, top + h};
    }
    Rect field() const { const auto p = panel(); return {p.left, p.top, p.right, p.top + quick_field}; }
    Rect row(int index) const {
        const auto p = panel();
        const float y = p.top + quick_field + 6 + static_cast<float>(index) * quick_row;
        return {p.left + 8, y, p.right - 8, y + quick_row};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < std::min(count, quick_rows); ++i) if (row(i).contains(x, y)) return i;
        return -1;
    }
    // The buttons at the right of the selected game's row.
    Rect action(int row_index, int index) const {
        const auto r = row(row_index);
        const float cy = (r.top + r.bottom) * 0.5f, right = r.right - 8 - static_cast<float>(quick_actions - 1 - index) * 36;
        return {right - 32, cy - 16, right, cy + 16};
    }
    int hitAction(int row_index, float x, float y) const {
        for (int i = 0; i < quick_actions; ++i) if (action(row_index, i).contains(x, y)) return i;
        return -1;
    }
};

// ---- Edytuj metadane: the player's own title and details (src/app/desktop_metadata.cpp) -----

inline constexpr int meta_fields = 8; // Tytuł, Opis, Producent, Wydawca, Data premiery, Gatunki, Czas przejścia, Czas gry.
inline constexpr size_t meta_limits[meta_fields] = {120, 4000, 160, 160, 40, 200, 16, 20}; // Characters each takes.
// find: "Znajdź metadane" / "Identyfikuj grę", first in the bottom row, the databases' and stores' list (src/app/metadata_find.cpp).
// identify and close are no items any more (Identyfikuj grę holds both; Anuluj and B close); kept for their numbers.
enum class MetaItem { title, description, developer, publisher, release_date, genres, hours, playtime, save, restore, cancel, close, identify, find };
struct MetaView {
    bool open = false;
    std::wstring game;                           // Its name when the dialog opened.
    std::wstring playtime_note;                  // Beside Czas gry: where the automatic value comes from.
    std::wstring identity;                       // Under the poster: what the game is identified as ("RAWG · Hades"), or empty.
    std::array<std::wstring, meta_fields> fields;
    std::array<std::wstring, meta_fields> shown; // As they were shown: unchanged ones keep their state.
    int focus = 0;                               // A MetaItem.
    size_t caret = 0;
    bool selected = false;                       // Ctrl+A: typing replaces the field.
    int hover = -1;
    bool overridden = false;                     // Przywróć automatyczne has something to undo.
    bool confirm_restore = false;                // Pressed once; the second press restores defaults.
    std::wstring error;                          // Inline validation error (e.g. invalid playtime).
    bool identify = false;                       // The databases identify it (not Steam's own games: their AppID does).
    bool identified = false;                     // Already identified (database or own/store metadata): button says "Zidentyfikuj ponownie…".
    bool pad = false;                            // Tryb TV: its look and measures, the pad's hint under the heading.
    meta_find::State find;                       // Identyfikuj grę: its pane, in place of the fields while open.
};
// The form: the fields on the left, the game's poster on the right with Identyfikuj grę under it (as the
// launch options' poster column), Przywróć automatyczne bottom left, Anuluj and Zapisz bottom right.
struct MetaLayout {
    float width = 0, height = 0;
    bool tv = false;
    Rect panel() const { return meta_find::dialogPanel(width, height, tv); }
    meta_find::Metrics m() const { return meta_find::metrics(tv); }
    float posterWidth() const { return tv ? 210.0f : 170.0f; }
    float fieldsRight() const { return panel().right - m().pad - posterWidth() - (tv ? 32.0f : 24.0f); }
    float textHeight() const { return tv ? 150.0f : 136.0f; }
    Rect close() const { const auto p = panel(); return {p.right - 48, p.top + 10, p.right - 12, p.top + 46}; } // The window's only (desktopDialogSheet).
    Rect poster() const {
        const auto p = panel(); const auto k = m(); const float top = p.top + k.head + k.label, right = p.right - k.pad;
        return {right - posterWidth(), top, right, top + std::round(posterWidth() * 1.5f)};
    }
    Rect field(int index) const {
        const auto p = panel(); const auto k = m();
        const float left = p.left + k.pad, right = fieldsRight(), half = (right - left - 16) * 0.5f;
        const float date = tv ? 210.0f : 170.0f, hours = tv ? 160.0f : 130.0f;
        float y = p.top + k.head + k.label;           // Tytuł.
        if (index == 0) return {left, y, right, y + k.line};
        y += k.line + k.gap + k.label;                // Opis.
        if (index == 1) return {left, y, right, y + textHeight()};
        y += textHeight() + k.gap + k.label;          // Producent | Wydawca.
        if (index == 2) return {left, y, left + half, y + k.line};
        if (index == 3) return {right - half, y, right, y + k.line};
        y += k.line + k.gap + k.label;                // Data premiery | Czas przejścia | Gatunki.
        if (index == 4) return {left, y, left + date, y + k.line};
        if (index == 6) return {left + date + 16, y, left + date + 16 + hours, y + k.line};
        if (index == 5) return {left + date + hours + 32, y, right, y + k.line};
        y += k.line + k.gap + k.label;                // Czas gry (its note beside it).
        return {left, y, left + date, y + k.line};
    }
    // The bottom row: Znajdź metadane / Identyfikuj grę first (white), Przywróć automatyczne beside it; Anuluj and Zapisz at the right.
    Rect button(MetaItem item) const {
        const auto p = panel(); const auto k = m();
        const float y = p.bottom - k.bottom - k.button_h, find = tv ? 260.0f : 200.0f, restore = tv ? 290.0f : 230.0f;
        if (item == MetaItem::find) return {p.left + k.pad, y, p.left + k.pad + find, y + k.button_h};
        if (item == MetaItem::restore) return {p.left + k.pad + find + 10, y, p.left + k.pad + find + 10 + restore, y + k.button_h};
        if (item == MetaItem::save) return {p.right - k.pad - k.button_w, y, p.right - k.pad, y + k.button_h};
        if (item == MetaItem::cancel) return {p.right - k.pad - 2 * k.button_w - 10, y, p.right - k.pad - k.button_w - 10, y + k.button_h};
        return {};
    }
    int hit(float x, float y) const {
        if (!tv && close().contains(x, y)) return static_cast<int>(MetaItem::close);
        if (poster().contains(x, y)) return static_cast<int>(MetaItem::find);
        for (int i = 0; i < meta_fields; ++i) if (field(i).contains(x, y)) return i;
        for (const auto item : {MetaItem::find, MetaItem::save, MetaItem::restore, MetaItem::cancel}) if (button(item).contains(x, y)) return static_cast<int>(item);
        return -1;
    }
    // Tryb TV: where the focus ring stands (it springs between the fields and the buttons: ViewContext::meta_glide).
    std::optional<Rect> focusRect(int focus) const {
        if (focus >= 0 && focus < meta_fields) return field(focus);
        switch (static_cast<MetaItem>(focus)) {
        case MetaItem::find: case MetaItem::restore: case MetaItem::cancel: case MetaItem::save: return button(static_cast<MetaItem>(focus));
        default: return std::nullopt;
        }
    }
};

struct FilterChip {
    std::wstring label;
    int value = 0; // -1 installed_only, 0..filter_count-1 Filter bit, filter_advanced rules, filter_clear all.
};

enum class PadTip { none, dualsense, steam };
struct Table {
    enum Field { title, stars, progress, collections, time, last, platform, installed, count };
    static constexpr int default_width[count] = {295, 148, 166, 218, 125, 152, 145, 148};
    std::array<int, count> order{0,1,2,3,4,5,6,7};
    std::array<int, count> widths{295,148,166,218,125,152,145,148}; // Negative: hidden.
    int sort = -1;
    bool descending = false;
    float scroll = 0;
    struct Row {
        std::wstring groups, played, hours, store;
        int rating = 0, percent = -1;
        uint32_t minutes = 0;
    };
    float pinned(float width) const { return std::min(float(widths[0]), std::max(120.f, width * .50f)); }
    float total() const {
        float result = 0;
        for (int i = 1; i < count; ++i) result += std::max(widths[i], 0);
        return result;
    }
    float limit(float width) const { return std::max(0.f, total() + pinned(width) - width); }
    float offset(float width) const { return std::clamp(scroll, 0.f, limit(width)); }
    static const wchar_t* label(int column);
};

struct View {
    const Table* table = nullptr;
    const std::vector<Table::Row>* records = nullptr;
    PadTip pad_tip = PadTip::none;
    bool web_page = false; // Discord's page stands over the library (a window of its own): only its ground is drawn.
    const std::vector<Entry>* entries = nullptr;
    bool companies = false; // Firmy: the publishers' group holds both, and is named so.
    std::vector<Row> rows;
    std::array<bool, group_count> collapsed{};
    std::wstring lists_title; // Group::lists of one plugin only: its name.
    std::array<float, group_count> collapse_progress{}; // 0 open … 1 folded: the heading chevron turns.
    int active = -1;          // Entry shown.
    std::string selected_game; // The library's selected game (its selection key): its row under Ostatnio grane is lit.
    std::optional<float> active_y; // Gliding list-space top of the active entry's indicator.
    int hover_row = -1, focus_row = -1, drop_row = -1;
    int drop_flash_entry = -1; // Entry that just received a drop…
    float drop_flash = 0;      // …and its 1 → 0 confirmation pulse.
    int reorder_row = -1;     // Collection being dragged within the sidebar…
    float reorder_y = -1;     // …and the line where it would land.
    float sidebar_scroll = 0;
    bool refreshing = false;  // Biblioteka's refresh arrows spin while libraries rescan.
    float refresh_angle = 0;  // Radians.
    std::vector<Tool> tools;  // Left to right.
    std::wstring title;
    std::wstring title_mark; // A studio's section: its logo (a platform badge) in place of the title.
    size_t count = 0;
    size_t total = 0; // Filtered (Zainstalowane, filtry): the section's games without them; the title shows "count/total".
    std::wstring query, search_scope;
    size_t caret = 0;
    bool search_focus = false, caret_on = false;
    bool search_settings = false; // Ustawienia is open: the field looks through the settings.
    std::wstring sort_label;
    bool installed_only = false;
    int filter_count = 0; // Filtry in force (Zainstalowane included): its button's number.
    std::vector<FilterChip> filter_chips; // Clickable dismissible pills under the header while filter_count > 0.
    float poster = 156;
    float scroll = 0, scrollbar = 0; // Scrollbar visibility 0..1.
    Hit hover, pressed;
    bool max_hover = false;   // The maximize button is hovered as non-client (snap layouts).
    std::vector<float> card_hover; // Per card, 0..1.
    QuickView quick; // Ctrl+K, over everything.
    MetaView meta;   // Edytuj metadane.
    bool platform_badges = false;  // Ustawienia: the store's or console's mark top right on each poster.
    bool gray_uninstalled = false; // Ustawienia: posters of games not installed without colour.
    bool poster_glow = true;       // Ustawienia: the selected poster's outline in the cover's colour, its art's glow behind.
    std::vector<char> marked;
    std::vector<float> card_mark; // Per card, 1 → 0 pop after toggling mark.
    size_t marked_count = 0;
    bool keyboard = false;    // Keys moved the focus: rings show (focus-visible).
    int zone = 1;             // 0 sidebar, 1 grid, 2 pane, 3 search.
    int pane_focus = -1;
    bool pane_favorite = true, pane_versions = false, pane_stream = false; // Layout::favorite, versions, stream.
    Pane pane;
    float pane_scroll = 0;
    bool maximized = false, active_window = true;
    int downloads_moving = 0, downloads_total = 0;
    float downloads_fraction = -1;
    float update_progress = -1; // Tool::update: the package's share while it downloads; -1 otherwise.
    bool downloads_open = false;
    int notifications_unread = 0;
    bool notifications_dnd = false;
    bool notifications_open = false;
    std::vector<downloads_ui::Row> download_rows;
    std::vector<std::wstring> download_names;
    std::vector<std::wstring> download_actions; // Each row's button: Anuluj (Launchme's own install) or Otwórz.
    bool downloads_clearable = false;          // Wyczyść listę: something is not moving.
    const Menu* menu = nullptr;
    std::wstring tooltip;
    Rect tooltip_anchor{};
    float tooltip_alpha = 0;
    bool tooltip_side = false; // At the anchor's right (the narrow sidebar's rows), not below it.
    bool dragging = false, drag_valid = false;
    float drag_x = 0, drag_y = 0;
    int drag_card = -1;
    size_t drag_count = 0;
    std::wstring drag_label;
    bool scanning = false;
    bool pane_open = true;
    float pane_t = 1; // The pane sliding in or out (Layout::pane_t, pane_leaving).
    bool pane_leaving = false;
    bool library_empty = false; // No games at all: the pane says so instead of "Wybierz grę".
    EmptyState empty;
    float launch = 0;
    bool companion_card = false;   // Her card at the sidebar's foot (Layout::companion_card).
    bool start_card = false;       // "Jak zacząć" above hers: the steps done of the total, the next one.
    int start_done = 0, start_total = 0;
    std::wstring start_next;
    float sidebar_narrow = 0;      // 0 wide … 1 narrow (icons only): the toggle's animation (Layout::narrow).
    int cell_view = 0;             // AppSettings::desktop_view (3: the list).
    std::vector<ContinueTile> continue_tiles; // Kontynuuj grę (Wszystkie gry, nothing searched).
    bool continue_session = false; // One of them is in play or suspended: the heading says Wróć do gry.
    const std::vector<std::wstring>* list_played = nullptr;   // The list: each card's "Ostatnio grane" (as cards_).
    const std::vector<std::wstring>* list_playtime = nullptr; // The list: each card's play time.
    float pane_width = 0;          // The pane's width the user dragged it to; 0 automatic (Layout::pane_width).
    bool companion_bubble = false; // Her line pops out of her card.
};

// ---- The window strip over the TV screens ----------------------------------------------------
// Settings, Glance, Szczegóły… keep their TV look inside the desktop window; its buttons (minimize,
// maximize, close) stay in the top-right corner and a slim band above the screens drags the window.
// Client pixels; `dpi` = the window's DPI / 96.
inline constexpr float strip_button = 46, strip_height = 32, strip_caption = 24;
inline Rect stripButton(int i, float client_width, float dpi) {
    const float w = strip_button * dpi, right = client_width - static_cast<float>(2 - i) * w;
    return {right - w, 0, right, strip_height * dpi};
}

// ---- Geometry --------------------------------------------------------------------------------

inline constexpr float title_h = 48, grid_pad = 28, caption_h = 44, gap_x = 20, gap_y = 18;
// What the player's bar takes at the bottom of the window (0: not shown): the sidebar, the library and the docked
// pages end above it. Kept by Launcher::desktopLayout.
inline float bottom_inset = 0;
inline constexpr float player_bar_height = 68;
inline constexpr float logo_height = 18; // launchme's logo in the window's top bar (Renderer::drawLaunchmeLogo).
inline constexpr float poster_min = 112, poster_max = 240, poster_default = 156;
inline constexpr float tool_size = 36, tool_gap = 2, window_button = 46;
// The narrow sidebar (its icons only), the narrowest pane and the narrowest the grid may get by it.
inline constexpr float sidebar_narrow = 60, pane_min = 300, main_min = 540, toggle_size = 32; // main_min: the header's controls still fit.
inline constexpr float popover_width = 392, popover_row = 64, popover_head = 50, popover_foot = 50;
inline constexpr int popover_rows = 5;
inline float posterFromLevel(float level) { return poster_min + std::clamp(level, 0.0f, 1.0f) * (poster_max - poster_min); }
inline float levelFromPoster(float poster) { return std::clamp((poster - poster_min) / (poster_max - poster_min), 0.0f, 1.0f); }

struct Layout {
    float width = 1280, height = 800;
    float poster_width = poster_default; // The narrowest a poster may be; each row stretches its posters.
    int tools = 0;
    bool companion_card = false;
    bool start_card = false;
    float narrow = 0;     // 0 wide … 1 narrow sidebar, animated between them.
    float pane_width = 0; // Dragged by its left edge; 0: a quarter of the window.
    bool favorite = true; // The pane's star beside Graj (none while Ulubione is switched off).
    bool versions = false; // Zmień wersję beside Graj: the selected game has copies in other stores or consoles.
    bool stream = false;   // Combined Moonlight streaming segment joined to Graj / Instaluj.
    static constexpr int pane_versions_focus = 10; // desktop_pane_focus_ of Zmień wersję (0 Graj, 1 star, 2 "…", 3+ quick).
    static constexpr int pane_stream_focus = 11;   // desktop_pane_focus_ of the Moonlight segment.
    float cell_aspect = 1.5f; // A cell's height over its width: 1.5 posters, 1 squares, 430/920 landscape (the capsules' own).
    bool pane_open = true; // No game selected (or its ✕ pressed): no pane, the grid takes its room.
    bool table = false;
    bool list = false;     // Widok → Lista: one game per row (a small cover, its name and columns).
    int continue_count = 0; // Kontynuuj grę: the first cards drawn as wide tiles above the grid (0: none), scrolling with it.
    float pane_t = 1;      // The pane sliding in (0 … 1) over the grid, which takes its final width at once.
    bool pane_leaving = false; // Its ✕: it slides out over a grid already as wide as without it.
    PadTip pad_tip = PadTip::none;
    bool filter_bar = false;   // Active filter chips strip below the grid header.

    float sidebarWide() const { return std::clamp(std::round(width * 0.17f), 228.0f, 272.0f); }
    float sidebarRight() const { return std::round(sidebarWide() + (sidebar_narrow - sidebarWide()) * std::clamp(narrow, 0.0f, 1.0f)); }
    float paneWidth() const {
        if (!pane_open) return 0;
        const float automatic = std::clamp(std::round(width * 0.25f), 340.0f, 420.0f);
        if (pane_width <= 0) return automatic;
        return std::clamp(std::round(pane_width), pane_min, std::max(pane_min, width - sidebarRight() - main_min));
    }
    float paneLeft() const { return std::round(width - paneWidth() * std::clamp(pane_t, 0.0f, 1.0f)); }
    float paneRight() const { return paneLeft() + paneWidth(); }
    // The grab zone of the pane's left edge (the pointer turns into ↔).
    Rect paneEdge() const { return pane_open ? Rect{paneLeft() - 4, title_h, paneLeft() + 4, height} : Rect{}; }
    Rect paneClose() const { return pane_open ? Rect{paneRight() - 46, title_h + 10, paneRight() - 14, title_h + 42} : Rect{}; } // ✕ over the picture.
    // The sidebar's toggle, then the logo: whole while it is wide, its mark alone when narrow.
    Rect sidebarToggle() const { const float top = (title_h - toggle_size) * 0.5f; return {12, top, 12 + toggle_size, top + toggle_size}; }
    float logoLeft() const { return sidebarToggle().right + 12; }
    Rect titlebar() const { return {0, 0, width, title_h}; }
    Rect sidebar() const { return {0, title_h, sidebarRight(), height}; }
    float gridEdge() const { return pane_leaving ? width : width - paneWidth(); } // The grid's right edge (not the sliding pane's).
    Rect main() const { return {sidebarRight(), title_h, gridEdge(), height}; }
    Rect pane() const { return {paneLeft(), title_h, paneRight(), height}; }

    // Minimize, maximize/restore, close: the full height of the top bar.
    Rect windowButton(int i) const {
        const float right = width - static_cast<float>(2 - i) * window_button;
        return {right - window_button, 0, right, title_h};
    }
    // The shortcuts, `i` from the left of `tools`.
    Rect tool(int i) const {
        const float right = width - 3 * window_button - 10 - static_cast<float>(tools - 1 - i) * (tool_size + tool_gap);
        const float top = (title_h - tool_size) * 0.5f;
        return {right - tool_size, top, right, top + tool_size};
    }
    float toolsLeft() const { return tools ? tool(0).left : width - 3 * window_button - 10; }
    Rect brand() const { return {0, 0, sidebarRight(), title_h}; }
    Rect search() const {
        const float brand_limit = sidebarRight() + 12.0f;
        const float tools_limit = toolsLeft() - 16.0f;
        const float w = std::min(480.0f, std::max(140.0f, tools_limit - brand_limit));
        float left = (width - w) * 0.5f, right = left + w;
        if (right > tools_limit) { right = tools_limit; left = std::max(brand_limit, right - w); }
        if (left < brand_limit) { left = brand_limit; right = std::min(tools_limit, left + w); }
        return {left, 7, std::max(left + 120, right), title_h - 7};
    }
    Rect searchScope(size_t letters) const {
        const auto s = search();
        const float space = std::max(0.0f, (s.right - s.left - 62) * 0.53f);
        const float w = letters ? std::min({space, 170.0f, 35.0f + static_cast<float>(letters) * 7.5f}) : 0;
        return {s.left + 32, s.top + 4, s.left + 32 + w, s.bottom - 4};
    }
    float searchTextLeft(size_t letters) const { return letters ? searchScope(letters).right + 7 : search().left + 36; }
    Rect searchClear() const { const auto s = search(); return {s.right - 32, s.top + 4, s.right - 4, s.bottom - 4}; }
    Rect searchInstalled(bool has_query) const {
        const auto s = search();
        const float right = has_query ? s.right - 34 : s.right - 4;
        return {right - 28, s.top + 4, right, s.bottom - 4};
    }

    // The section's heading with its controls; narrow, they move to a second line.
    float mainWidth() const { return gridEdge() - sidebarRight(); }
    bool compactHeader() const { return mainWidth() < 920; }
    float filterBarTop() const { return title_h + (compactHeader() ? 106.0f : 68.0f); }
    float headerHeight() const { return (compactHeader() ? 112.0f : 76.0f) + (filter_bar ? 34.0f : 0.0f); }
    float headerTitleY() const { return title_h + 38; }
    float controlsY() const { return compactHeader() ? title_h + 82 : headerTitleY(); }
    // The poster size (none in the list: its rows have one height).
    float sliderWidth() const { return mainWidth() < 580 ? 78.0f : 104.0f; }
    float filtersWidth() const { return mainWidth() < 580 ? 108.0f : 124.0f; }
    bool installedLabel() const { return mainWidth() >= 680; }
    float installedToggleWidth() const { return installedLabel() ? 128.0f : 36.0f; }
    float sortWidth() const { return mainWidth() < 580 ? 150.0f : 168.0f; }
    Rect sizeSlider() const { const float r = main().right - grid_pad, y = controlsY(); return list ? Rect{r + 14, y - 14, r + 14, y + 14} : Rect{r - sliderWidth(), y - 14, r, y + 14}; }
    Rect installedChip() const { const auto s = sizeSlider(); const float gap = mainWidth() < 580 ? 12.0f : 18.0f; return {s.left - gap - filtersWidth(), s.top - 2, s.left - gap, s.bottom + 2}; }
    Rect installedToggle() const { const auto f = installedChip(); return {f.left - 8 - installedToggleWidth(), f.top, f.left - 8, f.bottom}; }
    Rect sortButton() const { const auto c = installedToggle(); return {c.left - 8 - sortWidth(), c.top, c.left - 8, c.bottom}; }
    // The cells' shape: a glyph and its chevron; with room, "Widok: Plakaty" between them.
    bool viewLabel() const { return !compactHeader() && mainWidth() >= 1100; }
    Rect viewButton() const { const auto s = sortButton(); return {s.left - 8 - (viewLabel() ? 156.0f : 52.0f), s.top, s.left - 8, s.bottom}; }
    float titleRight() const { return compactHeader() ? main().right - grid_pad : viewButton().left - 16; }

    // The poster grid: columns around `poster` wide (down to 88% of it), stretched to the row; a
    // strict minimum left narrow windows with a few oversized posters. The list: one row per game.
    static constexpr float list_row = 56, list_gap = 2;
    float tableTop() const { return title_h + headerHeight() + (pad_tip == PadTip::none ? 0.f : 54.f); }
    float gridTop() const { return tableTop() + (table ? 46.f : 0.f); }
    Rect padTip() const { return {gridLeft(), tableTop() - 52, gridRight(), tableTop() - 6}; }
    Rect padDismiss() const { auto r = padTip(); r.left = r.right - 42; return r; }
    float gridLeft() const { return main().left + grid_pad; }
    float gridRight() const { return main().right - grid_pad; }
    int columns() const {
        if (list) return 1;
        const float w = gridRight() - gridLeft();
        return std::max(1, static_cast<int>(std::floor((w + gap_x) / (poster_width * 0.88f + gap_x))));
    }
    float cellWidth() const { const int c = columns(); return (gridRight() - gridLeft() - gap_x * (c - 1)) / c; }
    float posterHeight() const { return table ? 40.f : list ? list_row : std::round(cellWidth() * cell_aspect); }
    float captionHeight() const { return list ? 0.0f : caption_h; }
    float gapY() const { return table ? 1.f : list ? list_gap : gap_y; }
    float rowStep() const { return posterHeight() + captionHeight() + gapY(); }
    // Kontynuuj grę: its label, then up to three wide tiles above the first row (in the grid's scroll).
    static constexpr float continue_label = 34, continue_gap = 30;
    // The tiles share the grid's width (its first and last columns' outer edges), however many there are.
    float continueTileWidth() const { const float n = static_cast<float>(std::max(1, continue_count)); return (gridRight() - gridLeft() - gap_x * (n - 1)) / n; }
    float continueTileHeight() const { return std::clamp(std::round((gridRight() - gridLeft() - 2 * gap_x) / 3 * (430.0f / 920.0f)), 110.0f, 190.0f); }
    float continueHeight() const { return continue_count > 0 ? continue_label + continueTileHeight() + continue_gap : 0.0f; }
    float continueLabelY(float scroll) const { return gridTop() + 8 + 14 - scroll; }
    Rect continueTile(int i, float scroll) const {
        const float w = continueTileWidth(), x = gridLeft() + static_cast<float>(i) * (w + gap_x);
        const float y = gridTop() + 8 + continue_label - scroll;
        return {x, y, x + w, y + continueTileHeight()};
    }
    int hitContinue(float scroll, float x, float y) const {
        if (y < gridTop()) return -1;
        for (int i = 0; i < continue_count; ++i) if (continueTile(i, scroll).contains(x, y)) return i;
        return -1;
    }
    // Cards [0, continue_count) are Kontynuuj grę's tiles; the grid's cells follow from card continue_count.
    size_t continueCards() const { return static_cast<size_t>(std::max(0, continue_count)); }
    bool continueCard(size_t index) const { return index < continueCards(); }
    Rect poster(size_t index, float scroll) const {
        if (continueCard(index)) return continueTile(static_cast<int>(index), scroll);
        index -= continueCards();
        const auto c = static_cast<size_t>(columns());
        const float x = gridLeft() + static_cast<float>(index % c) * (cellWidth() + gap_x);
        const float y = gridTop() + 8 + continueHeight() + static_cast<float>(index / c) * rowStep() - scroll;
        return {x, y, x + cellWidth(), y + posterHeight()};
    }
    Rect cell(size_t index, float scroll) const { auto r = poster(index, scroll); if (!continueCard(index)) r.bottom += captionHeight(); return r; }
    // The list's small square cover at a row's left.
    static Rect listThumb(Rect row) { const float s = row.bottom - row.top - 12; return {row.left + 10, row.top + 6, row.left + 10 + s, row.top + 6 + s}; }
    float contentHeight(size_t count) const {
        count -= std::min(count, continueCards());
        const size_t rows = (count + columns() - 1) / columns();
        return rows ? 8 + continueHeight() + rows * rowStep() - gapY() + 32 : continueHeight();
    }
    float viewHeight() const { return height - gridTop(); }
    float maxScroll(size_t count) const { return std::max(0.0f, contentHeight(count) - viewHeight()); }
    std::pair<size_t, size_t> visibleRange(size_t count, float scroll, size_t extra_rows = 1) const {
        // The grid's own cards after Kontynuuj grę's; its tiles with the first rows.
        const size_t tiles = std::min(count, continueCards());
        const auto [first, end] = gridRange(count - tiles, scroll, extra_rows);
        return {first == 0 ? 0 : first + tiles, std::min(count, end + tiles)};
    }
    std::pair<size_t, size_t> gridRange(size_t count, float scroll, size_t extra_rows) const {
        const auto c = static_cast<size_t>(columns());
        const float step = rowStep();
        const float band = continueHeight();
        const auto first_row = static_cast<size_t>(std::max(0.0f, std::floor((scroll - 8 - band) / step)));
        const auto last_row = static_cast<size_t>(std::max(0.0f, std::floor((scroll + viewHeight() - band) / step)));
        const size_t first = (first_row > extra_rows ? first_row - extra_rows : 0) * c;
        const size_t end = std::min(count, (last_row + 1 + extra_rows) * c);
        return {std::min(first, count), end};
    }
    int hitCard(size_t count, float scroll, float x, float y) const {
        const auto m = main();
        if (x < gridLeft() || x >= gridRight() || y < gridTop() || y >= m.bottom) return -1;
        if (const int tile = hitContinue(scroll, x, y); tile >= 0 && static_cast<size_t>(tile) < count) return tile;
        const size_t tiles = std::min(count, continueCards());
        const auto c = static_cast<size_t>(columns());
        const auto column = static_cast<size_t>((x - gridLeft()) / (cellWidth() + gap_x));
        const float local = y - gridTop() - 8 - continueHeight() + scroll;
        if (local < 0 || column >= c) return -1;
        const auto index = tiles + static_cast<size_t>(local / rowStep()) * c + column;
        return index < count && cell(index, scroll).contains(x, y) ? static_cast<int>(index) : -1;
    }
    static Rect playButton(Rect p) {
        const float s = std::clamp((p.right - p.left) * 0.26f, 34.0f, 46.0f);
        return {p.right - s - 10, p.bottom - s - 10, p.right - 10, p.bottom - 10};
    }
    static Rect checkBox(Rect p) { return {p.left + 9, p.top + 9, p.left + 33, p.top + 33}; }
    float reveal(size_t index, size_t count, float scroll) const {
        if (continueCard(index)) return 0; // Kontynuuj grę's tiles: with their heading, at the top.
        const auto r = cell(index, scroll);
        if (r.top < gridTop() + 4) scroll -= gridTop() + 4 - r.top;
        else if (r.bottom > height - 12) scroll += r.bottom - (height - 12);
        return std::clamp(scroll, 0.0f, maxScroll(count));
    }
    Rect scrollTrack() const { const auto m = main(); return {m.right - 12, gridTop() + 6, m.right - 3, height - 6}; }
    Rect scrollThumb(size_t count, float scroll) const {
        const auto track = scrollTrack();
        const float content = contentHeight(count), view = viewHeight();
        if (content <= view + 1) return {};
        const float length = std::max(36.0f, (track.bottom - track.top) * view / content);
        const float top = track.top + (track.bottom - track.top - length) * (scroll / std::max(1.0f, maxScroll(count)));
        return {track.left, top, track.right, top + length};
    }
    float scrollFromThumb(size_t count, float thumb_top) const {
        const auto track = scrollTrack();
        const auto thumb = scrollThumb(count, 0);
        const float travel = track.bottom - track.top - (thumb.bottom - thumb.top);
        return travel > 0 ? std::clamp((thumb_top - track.top) / travel, 0.0f, 1.0f) * maxScroll(count) : 0;
    }

    // Sidebar: its rows scroll above her card.
    float sidebarTop() const { return title_h + 8; }
    float sidebarBottom() const { return height - (companion_card ? companion_h + 20 : 8) - (start_card ? start_h + 8 : 0); }
    Rect sidebarRow(const Row& row, float scroll) const {
        const float y = sidebarTop() + row.top - scroll;
        return {10, y, sidebarRight() - 10, y + row.height};
    }
    Rect headingAdd(const Row& row, float scroll) const {
        const auto r = sidebarRow(row, scroll);
        return {r.right - 30, r.top + 1, r.right - 2, r.bottom - 1};
    }
    // Biblioteka's heading: the refresh button left of its "+".
    Rect headingRefresh(const Row& row, float scroll) const {
        const auto add = headingAdd(row, scroll);
        return {add.left - 32, add.top, add.left - 4, add.bottom};
    }
    // The cog of Platformy and Emulacja (at the right).
    Rect headingCog(const Row& row, float scroll) const {
        return headingAdd(row, scroll);
    }
    // The heading's chevron, left of its buttons.
    float headingChevronX(const Row& row, float scroll) const {
        const auto r = sidebarRow(row, scroll);
        if (row.group == Group::library) return r.right - 74;
        if (row.group == Group::collections || settingsGroup(row.group)) return r.right - 42;
        return r.right - 14;
    }
    float sidebarMaxScroll(const std::vector<Row>& rows) const { return std::max(0.0f, rowsHeight(rows) - (sidebarBottom() - sidebarTop())); }
    int hitRow(const std::vector<Row>& rows, float scroll, float x, float y) const {
        if (x < 0 || x >= sidebarRight() || y < sidebarTop() || y >= sidebarBottom()) return -1;
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) if (sidebarRow(rows[i], scroll).contains(x, y)) return i;
        return -1;
    }
    // "Jak zacząć": above her card (at the foot when she is off).
    Rect startCard() const { const float bottom = companion_card ? height - companion_h - 20 : height - 12; return {12, bottom - start_h, sidebarRight() - 12, bottom}; }
    Rect companionCard() const { return {12, height - companion_h - 12, sidebarRight() - 12, height - 12}; }
    Rect companionMore() const { const auto r = companionCard(); const float y = (r.top + r.bottom) * 0.5f; return {r.right - 38, y - 16, r.right - 6, y + 16}; }

    // The right pane, scrolled as one page: its picture, name, buttons, numbers and quick actions
    // have fixed places; collections, description and facts follow (measured while drawing).
    float bannerHeight() const { return std::clamp(std::round(paneWidth() * 0.52f), 170.0f, 220.0f); }
    float paneTop(float scroll) const { return title_h - scroll; }
    Rect banner(float scroll) const { const float t = paneTop(scroll); return {paneLeft(), t, paneRight(), t + bannerHeight()}; }
    float paneY(float offset, float scroll) const { return paneTop(scroll) + bannerHeight() + offset; }
    // Graj at most 320 wide (a dragged-wide pane stretched it over 600), with optional joined Moonlight segment and version/star/"…" beside it.
    Rect panePrimary(float scroll) const {
        const float y = paneY(74, scroll), left = paneLeft() + 20;
        const int aux = (versions ? 1 : 0) + (favorite ? 1 : 0) + 1;
        const float total = std::min(320.0f, paneRight() - 20 - aux * 48 - left);
        const float w = stream ? std::max(96.0f, total - 44.0f) : total;
        return {left, y, left + w, y + 42};
    }
    Rect paneStream(float scroll) const {
        const auto p = panePrimary(scroll);
        return stream ? Rect{p.right, p.top, p.right + 44.0f, p.bottom} : p;
    }
    Rect paneVersions(float scroll) const { const auto p = stream ? paneStream(scroll) : panePrimary(scroll); return {p.right + 6, p.top, p.right + 48, p.bottom}; }
    Rect paneFavorite(float scroll) const { const auto p = versions ? paneVersions(scroll) : (stream ? paneStream(scroll) : panePrimary(scroll)); return {p.right + 6, p.top, p.right + 48, p.bottom}; }
    Rect paneMore(float scroll) const {
        const auto f = favorite ? paneFavorite(scroll) : versions ? paneVersions(scroll) : (stream ? paneStream(scroll) : panePrimary(scroll));
        return {f.right + 6, f.top, f.right + 48, f.bottom};
    }
    Rect paneStats(float scroll) const { const float y = paneY(132, scroll); return {paneLeft() + 20, y, paneRight() - 20, y + 66}; }
    static constexpr int quick_count = 4; // Szczegóły, Grafika, Folder, Ukryj.
    Rect paneQuick(int i, float scroll) const {
        const float y = paneY(214, scroll), left = paneLeft() + 20, w = (paneRight() - 20 - left - 3 * 8) / quick_count;
        const float x = left + static_cast<float>(i) * (w + 8);
        return {x, y, x + w, y + 54};
    }
    float paneContentTop(float scroll) const { return paneY(288, scroll); }
    // Several games marked: their actions in a column.
    enum Bulk { bulk_collection, bulk_favorite, bulk_artwork, bulk_hide, bulk_merge, bulk_exclude, bulk_clear, bulk_count };
    Rect paneBulk(int i) const { const float y = title_h + 132 + static_cast<float>(i) * 50 + (i == bulk_clear ? 14.0f : 0.0f); return {paneLeft() + 20, y, paneRight() - 20, y + 42}; }

    // Pobierania under its shortcut.
    Rect popover(int rows, Rect anchor) const {
        const float h = popover_head + std::max(1, std::min(rows, popover_rows)) * popover_row + popover_foot;
        const float right = std::min(width - 8, anchor.right + 6), left = std::max(8.0f, right - popover_width);
        return {left, anchor.bottom + 6, right, anchor.bottom + 6 + h};
    }
    // Wyczyść listę in the head; a row's own button (Anuluj, Otwórz) at its right, while hovered.
    Rect popoverClear(int rows, Rect anchor) const {
        const auto p = popover(rows, anchor);
        return {p.right - 14 - 116, p.top + 11, p.right - 14, p.top + popover_head - 11};
    }
    static Rect popoverAction(Rect row) { return {row.right - 12 - 88, row.top + 17, row.right - 12, row.bottom - 17}; }
    Rect popoverRow(int i, int rows, Rect anchor) const {
        const auto p = popover(rows, anchor);
        const float y = p.top + popover_head + static_cast<float>(i) * popover_row;
        return {p.left + 6, y, p.right - 6, y + popover_row};
    }
    Rect popoverAll(int rows, Rect anchor) const {
        const auto p = popover(rows, anchor);
        return {p.left + 12, p.bottom - popover_foot + 8, p.right - 12, p.bottom - 10};
    }
    // The empty grid's message line (its icon sits 40 px above it): the whole group, from the icon's
    // circle to the buttons or the description, is centred in the view.
    float emptyMessageY(bool buttons, bool body) const {
        return gridTop() + std::max(150.0f, viewHeight() * 0.5f + (buttons ? -34.0f : body ? 0.0f : 24.0f));
    }
    // The empty grid's buttons, centred under its message: below room for the description's three
    // lines (it starts 32 px under the message line), so a long one never runs into them.
    Rect emptyButton(int i, bool two) const {
        const auto m = main();
        const float cx = (m.left + m.right) * 0.5f, y = emptyMessageY(true, true) + 102;
        const float w = 190;
        const float left = two ? (i == 0 ? cx - w - 6 : cx + 6) : cx - w * 0.5f;
        return {left, y, left + w, y + 38};
    }
};
} // namespace desktop_ui
