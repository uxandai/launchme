#pragma once

#include "../model/game_card.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace context_menu {
// Display order; hidden rows are skipped and the remaining ones shift up.
// Experimental quick resume: "suspend" for a running game; while a game runs or
// is suspended, "close" takes the place of "retry". Plugin rows follow the primary actions.
// The crop editor also opens from "Zmień grafikę" (the artwork browser's "Kadruj").
// "launch": Details' "…" → Opcje uruchamiania (a game's file, options and folder; Steam: its options).
// "merge": Połącz z inną grą… (Launcher::openMergeDialog): one tile with Zmień wersję, whatever the titles. The
// player's own title and details live in Właściwości gry → Ogólne ("launch").
// "remove": Usuń z biblioteki, a game added by hand (only its entry goes, after a question), red and last like Odinstaluj.
// "compat": Details' "…" → Proton / Wine (Linux: a Windows game's Wine/Proton options).
// "shortcuts": Details' "…" → Skróty (the game's desktop, menu and Steam shortcuts).
// "identify": Zidentyfikuj grę… on a game no RAWG or ScreenScraper match names yet (Launcher::unidentifiedGame).
// "forget_recent": Usuń z ostatnio granych, a game in the recent rows (Launcher::forgetRecent), in both menus.
// "studio_*": a publisher's or developer's logo tile (Rows::studio, only these): move it earlier or later in
// its row, or hide it (Biblioteka → Ukryci wydawcy i developerzy shows it again).
// "more": Więcej opcji, the game's menu only: Details with its "…" open (every other row lives there).
// "collections": Kolekcje, the game's menu after Szczegóły and a running game's rows (second on PSfive, third
// elsewhere): the game's collections (tick, untick, a new one), as Szczegóły' own Kolekcje button.
// "update": Aktualizuj, a newer build of a game Launchme installed (Xbox, Epic, GOG, Amazon, itch.io, Battle.net) or a Steam update held back (Launcher::gameUpdateAvailable),
// right after the play rows in every menu.
// "manual": Instrukcja, the game's own manual, once one has been found.
// "group_*": Dane i grafika, Dodatki i narzędzia, Widoczność gry: the long menu's rows behind three (Rows::submenus), as on the desktop;
// a group of one row stands in the menu itself.
enum class Item { primary, suspend, plugin, details, artwork, crop_cover, find_covers, retry, close, folder, hide, steam_private, exclude, uninstall, launch, merge, aurelia, steam_account, remove, compat, shortcuts, sunshine, identify,
                  studio_earlier, studio_later, studio_hide, forget_recent, more, collections, update, favorite, versions, saves, manual, extras,
                  group_data, group_options, group_more };
struct Rows {
    bool suspend = false;
    int plugins = 0;
    bool session = false;
    bool detail_options = false, folder = false, exclude = false, hide = false, steam_private = false;
    bool secondary_only = false; // PSfive has a separate primary button; Details leads its menu.
    bool uninstall = false;      // Details' "…" and the game's menu: an installed game Launchme knows how to remove.
    bool launch = false;         // Details' "…": Launcher::launchEditable.
    bool metadata = false;       // Details' "…": a game with its own key.
    bool merge = false;          // Połącz z inną grą…: a game of its own in the public library (versions::linkable).
    bool aurelia = false;
    bool steam_account = false;  // Details' "…": a Steam game and more than one remembered account to launch it from.
    bool remove = false;         // Launcher::canRemoveFromLibrary (never while the game runs).
    bool compat = false;         // Details' "…": Launcher::compatGame (Linux).
    bool identify = false;       // Details' "…": a game the identify dialog takes (not Steam's).
    bool identified = false;     // ...already identified: the row reads Zidentyfikuj ponownie….
    bool shortcuts = false;      // Details' "…": the game can have shortcuts (Launcher::shortcutAvailable).
    bool sunshine = false;       // Dodatki i narzędzia: Sunshine / Apollo integration enabled for this installed game.
    bool sunshine_added = false; // True when the game is currently synced to Sunshine / Apollo (shown in red as Remove).
    bool studio = false;         // A studio's logo tile: only its three rows.
    bool recent = false;         // The game stands in the recent rows (Launcher::inRecent): Usuń z ostatnio granych.
    bool full = false;           // The game's menu with every row (Details' "…" ones too) instead of Więcej opcji.
    bool collections = false;    // The game's menu: Kolekcje (a game with its own key).
    bool update = false;         // Aktualizuj (Launcher::gameUpdateAvailable; never while the game runs).
    bool favorite = false;       // Dodaj / Usuń z ulubionych (when favorites are enabled).
    bool favorited = false;      // True when the game is currently in Favorites.
    bool versions = false;       // Zmień wersję (when multiple merged copies exist).
    bool manual = false;         // Instrukcja: the game has a manual to read (Launcher::gameManualAvailable).
    bool extras = false;         // Dodatki gry…: an Epic game Launchme installed, with optional parts.
    bool saves = false;          // Zapisy i kopie…: the game's page in Ustawienia → Zapisy.
    bool restricted = false;     // A child's profile: playing and looking, nothing that changes the game.
    bool app = false;            // A program beside the games (Aplikacje): no Szczegóły.
    int tile_actions = 0;
    bool submenus = false;       // The groups above instead of every row at once.
    int open = -1;               // The group shown (0 data, 1 options, 2 more); -1: the menu itself.
};
constexpr auto order(Rows options) {
    using enum Item;
    if (options.submenus) return options.secondary_only ?
        std::array{studio_earlier, studio_later, studio_hide, details, primary, suspend, close, update, launch, favorite, collections, versions,
                   artwork, crop_cover, find_covers, retry, merge, identify, group_data, sunshine, steam_account, compat, aurelia, extras, saves, shortcuts, folder, manual, plugin, group_options,
                   forget_recent, hide, steam_private, exclude, group_more, uninstall, remove, more} :
        std::array{studio_earlier, studio_later, studio_hide, primary, suspend, close, update, details, launch, favorite, collections, versions,
                   artwork, crop_cover, find_covers, retry, merge, identify, group_data, sunshine, steam_account, compat, aurelia, extras, saves, shortcuts, folder, manual, plugin, group_options,
                   forget_recent, hide, steam_private, exclude, group_more, uninstall, remove, more};
    return options.secondary_only ?
        std::array{studio_earlier, studio_later, studio_hide, details, primary, suspend, close, update, forget_recent, more, uninstall,
                   plugin, artwork, crop_cover, find_covers, retry, folder, hide, steam_private, exclude, launch, merge, aurelia, steam_account, remove, compat, shortcuts, sunshine, identify, collections, favorite, versions, saves, manual, extras,
                   group_data, group_options, group_more} :
        std::array{studio_earlier, studio_later, studio_hide, primary, suspend, close, update, details, forget_recent, more, uninstall,
                   plugin, artwork, crop_cover, find_covers, retry, folder, hide, steam_private, exclude, launch, merge, aurelia, steam_account, remove, compat, shortcuts, sunshine, identify, collections, favorite, versions, saves, manual, extras,
                   group_data, group_options, group_more};
}
// The group a row belongs to, or the group a group's own row opens; -1: neither.
constexpr int submenu(Item entry) {
    switch (entry) {
    case Item::artwork: case Item::crop_cover: case Item::find_covers: case Item::retry: case Item::merge: case Item::identify: return 0;
    case Item::sunshine: case Item::steam_account: case Item::compat: case Item::aurelia: case Item::extras: case Item::shortcuts: case Item::manual: case Item::plugin: return 1;
    case Item::forget_recent: case Item::hide: case Item::steam_private: case Item::exclude: return 2;
    default: return -1;
    }
}
constexpr int opens(Item entry) {
    return entry == Item::group_data ? 0 : entry == Item::group_options ? 1 : entry == Item::group_more ? 2 : -1;
}
// Whether the game has the row at all, wherever it stands.
constexpr bool offered(Item entry, Rows options) {
    if (opens(entry) >= 0) return false;
    const bool studio_item = entry == Item::studio_earlier || entry == Item::studio_later || entry == Item::studio_hide;
    if (options.studio || studio_item) return options.studio && studio_item;
    if (options.restricted) switch (entry) {
        case Item::primary: case Item::suspend: case Item::close: case Item::details: case Item::favorite: case Item::versions: case Item::forget_recent: case Item::manual: case Item::update: case Item::more: break;
        default: return false;
    }
    if (entry == Item::forget_recent) return options.recent && !options.session; // A game in play keeps its place.
    if (entry == Item::collections) return options.full && options.collections; // Details has its own Kolekcje button.
    if (entry == Item::favorite) return options.full && options.favorite;
    if (entry == Item::versions) return options.full && options.versions;
    if (entry == Item::update) return options.update && !options.session;
    if (entry == Item::extras) return (options.full || options.detail_options) && options.extras && !options.session;
    if (entry == Item::manual) return (options.full || options.detail_options) && options.manual;
    if (options.full) switch (entry) {
        case Item::primary: return !options.secondary_only;
        case Item::suspend: return options.suspend;
        case Item::close: return options.session;
        case Item::details: return !options.app;
        case Item::more: return false;
        case Item::uninstall: return options.uninstall && !options.session;
        default: break; // The rest as in Details' "…".
    }
    // Właściwości gry (`launch`) holds the artwork again, another match and the shortcuts, so the menu
    // stays short; a game nothing names yet keeps Zidentyfikuj grę… here too.
    if (options.launch && (entry == Item::retry || entry == Item::shortcuts || (entry == Item::identify && options.identified))) return false;
    if (options.detail_options || options.full) return (entry == Item::aurelia && options.aurelia) || (entry == Item::identify && options.identify) ||
        (entry == Item::steam_account && options.steam_account) ||
        (entry == Item::plugin && options.plugins > 0) || entry == Item::artwork || ((entry == Item::crop_cover || entry == Item::find_covers) && options.metadata && !options.app) || (entry == Item::retry && options.detail_options && options.metadata) ||
        (entry == Item::launch && options.launch) ||
        (entry == Item::compat && options.compat) || (entry == Item::shortcuts && options.shortcuts) || (entry == Item::sunshine && options.sunshine) || (entry == Item::saves && options.saves) ||
        (entry == Item::merge && options.merge) || (entry == Item::folder && options.folder) ||
        (entry == Item::hide && options.hide) || (entry == Item::steam_private && options.steam_private) || (entry == Item::exclude && options.exclude) || (entry == Item::uninstall && options.uninstall) ||
        (entry == Item::remove && options.remove);
    switch (entry) {
    case Item::primary: return !options.secondary_only;
    case Item::suspend: return options.suspend;
    case Item::close: return options.session;
    case Item::details: return true;
    case Item::more: return !options.restricted || options.manual || options.update || options.recent;
    case Item::uninstall: return options.uninstall && !options.session; // Last and red; never while the game runs.
    default: return false;
    }
}
constexpr int groupRows(int group, Rows options) {
    int count = 0;
    for (const auto entry : order(options))
        if (submenu(entry) == group && offered(entry, options)) count += entry == Item::plugin ? options.plugins : 1;
    return count;
}
constexpr bool visible(Item entry, Rows options) {
    if (!options.submenus) return offered(entry, options);
    if (const int group = opens(entry); group >= 0) return options.open < 0 && groupRows(group, options) > 1;
    const int group = submenu(entry);
    if (options.open >= 0) return group == options.open && offered(entry, options);
    return offered(entry, options) && (group < 0 || groupRows(group, options) == 1);
}
constexpr int rows(Rows options);
constexpr Item item(int row, Rows options);
constexpr int rows(Rows options) {
    if (options.tile_actions) return options.tile_actions;
    int count = 0;
    for (const auto entry : order(options)) count += visible(entry, options);
    return count + (visible(Item::plugin, options) ? std::max(0, options.plugins - 1) : 0);
}
constexpr Item item(int row, Rows options) {
    if (options.tile_actions) return Item::plugin;
    Item last = Item::primary;
    int shown = 0;
    for (const auto entry : order(options)) {
        if (!visible(entry, options)) continue;
        const int count = entry == Item::plugin ? options.plugins : 1;
        if (std::max(row, 0) < shown + count) return entry;
        shown += count;
        last = entry;
    }
    return last;
}
constexpr int row(Item entry, Rows options) {
    if (!visible(entry, options)) return -1;
    int result = 0;
    for (const auto current : order(options)) {
        if (current == entry) break;
        result += !visible(current, options) ? 0 : current == Item::plugin ? options.plugins : 1;
    }
    return result;
}
// Rows come in groups (play, how it starts, how it looks and is named, its files, its place in the
// library); a small gap (no line) stands between two groups.
inline constexpr float row_step = 53.0f, group_gap = 10.0f;
constexpr int group(Item entry) {
    switch (entry) {
    case Item::group_data: case Item::group_options: case Item::group_more: return 6;
    case Item::sunshine: case Item::steam_account: case Item::compat: case Item::aurelia: case Item::extras: return 1;
    case Item::crop_cover: case Item::find_covers: case Item::artwork: case Item::merge: case Item::identify: case Item::retry: return 2;
    case Item::folder: case Item::shortcuts: case Item::saves: case Item::manual: case Item::plugin: return 3;
    case Item::hide: case Item::steam_private: case Item::exclude: case Item::uninstall: case Item::remove: return 4;
    case Item::studio_earlier: case Item::studio_later: case Item::studio_hide: return 5;
    default: return 0;
    }
}
// Gaps above `row` (one where its group differs from the row before it).
constexpr int gapsBefore(int row, Rows options) {
    int gaps = 0;
    for (int r = 1; r <= row && r < rows(options); ++r) gaps += group(item(r, options)) != group(item(r - 1, options));
    return gaps;
}
// A row's top from the menu's top (8 px padding), and the row at a height from it (-1: none).
constexpr float rowTop(int row, Rows options) { return 8.0f + row * row_step + gapsBefore(row, options) * group_gap; }
constexpr float rowTop(float row, Rows options) { // A gliding highlight: between two rows' tops.
    const int below = std::clamp(static_cast<int>(row), 0, std::max(0, rows(options) - 1));
    const int above = std::min(below + 1, std::max(0, rows(options) - 1));
    const float t = std::clamp(row - static_cast<float>(below), 0.0f, 1.0f);
    return rowTop(below, options) + (rowTop(above, options) - rowTop(below, options)) * t;
}
constexpr int rowAt(float y, Rows options) {
    for (int r = 0; r < rows(options); ++r) if (y >= rowTop(r, options) && y < rowTop(r, options) + row_step) return r;
    return -1;
}
constexpr float height(Rows options) { return 16.0f + rows(options) * row_step + (rows(options) ? gapsBefore(rows(options) - 1, options) : 0) * group_gap; }
inline float left(const GameCard& card) { return card.x; }
inline float top(const GameCard& card, Rows options) { return std::max(8.0f, card.y - height(options) - 14.0f); }
inline float width(const GameCard& card) { return card.width(); }
// XMB tiles, Flix rows and list rows sit near the top edge or are small, so the menu opens
// beside the card instead of above it (on its left when the right side has no room).
inline float width(const GameCard& card, bool beside) {
    return beside ? std::clamp(card.size * 2.0f, 320.0f, 360.0f) : std::clamp(width(card), 320.0f, 380.0f);
}
inline float left(const GameCard& card, bool beside, float view_width = 1e9f) {
    if (!beside) return std::clamp(left(card), 8.0f, std::max(8.0f, view_width - width(card, false) - 8.0f));
    const float right = card.x + card.width() + 18.0f;
    return right + width(card, true) <= view_width - 8.0f ? right : std::max(8.0f, card.x - 18.0f - width(card, true));
}
inline float top(const GameCard& card, Rows options, bool beside, float view_height) {
    return beside ? std::clamp(card.y, 8.0f, std::max(8.0f, view_height - height(options) - 8.0f)) : top(card, options);
}
inline settings_ui::Rect bounds(const GameCard& card, Rows rows, bool beside, float view_width, float view_height,
                                const std::optional<settings_ui::Rect>& anchor = {}) {
    const float w = anchor ? 320.0f : width(card, beside);
    const float h = height(rows);
    if (anchor) {
        const float x = std::clamp(anchor->left, 8.0f, std::max(8.0f, view_width - w - 8));
        const float y = anchor->bottom + 10 + h <= view_height - 8 ? anchor->bottom + 10 : std::max(8.0f, anchor->top - h - 10);
        return {x, y, x + w, y + h};
    }
    const float x = left(card, beside, view_width);
    const float y = top(card, rows, beside, view_height);
    return {x, y, x + w, y + h};
}
// Menu gry (settings): the same rows as a large dialog in the middle of the screen,
// an icon beside each, the game's name and cover in its header; logical groups separated by a band.
struct TileStrip {
    float width, height;
    float step() const { return std::min(288.0f, width / 3.6f); }
    int hit(float x, float y) const {
        if (std::abs(y - height * 0.5f) > 85) return 2;
        const float dx = x - width * 0.5f;
        return std::abs(dx) < step() / 2 ? 0 : dx < 0 ? -1 : 1;
    }
};
struct Dialog {
    static constexpr float max_width = 760, row_height = 70, row_step = 78, group_band = 14, header = 150, padding = 26;
    settings_ui::Rect panel{};
    int rows = 0, visible = 0;
    Rows options{};
    bool grouped = false;
    // `top`: a band at the top kept free (the walkthrough's card); the panel is centred in the rest.
    // `side`: a column along the right edge instead, from top to bottom (the setting "Menu gry": Z prawej).
    static constexpr float side_width = 460;
    Dialog(float view_width, float view_height, int count, std::optional<Rows> row_options = {}, float top = 0, bool side = false) : rows(count) {
        if (row_options) { options = *row_options; grouped = true; }
        const float w = std::min(max_width, view_width - 96);
        const float max_bands = grouped && count > 1 ? static_cast<float>(gapsBefore(count - 1, options)) * group_band : 0.0f;
        const float full_h = count * row_step + max_bands;
        if (side) {
            const float column = std::max(row_step, view_height - top - header - padding);
            visible = full_h <= column ? std::max(1, count) :
                      std::clamp(static_cast<int>((column - group_band * 2) / row_step), 1, std::max(1, count));
            panel = {std::max(0.0f, view_width - side_width), top, view_width, view_height};
            return;
        }
        const float room = std::max(row_step, view_height - top - (top > 0 ? 48 : 120) - header - padding);
        if (full_h <= room) {
            visible = std::max(1, count);
            const float h = header + full_h + padding;
            panel = {(view_width - w) * 0.5f, top + (view_height - top - h) * 0.5f, (view_width + w) * 0.5f, top + (view_height - top + h) * 0.5f};
        } else {
            visible = std::clamp(static_cast<int>((room - group_band * 2) / row_step), 1, std::max(1, count));
            const float h = header + visible * row_step + group_band * 2 + padding;
            panel = {(view_width - w) * 0.5f, top + (view_height - top - h) * 0.5f, (view_width + w) * 0.5f, top + (view_height - top + h) * 0.5f};
        }
    }
    float rowOffset(int index) const {
        if (index <= 0) return 0.0f;
        return index * row_step + (grouped ? gapsBefore(index, options) * group_band : 0.0f);
    }
    float rowOffset(float index) const {
        if (rows <= 0) return 0.0f;
        const float clamped = std::clamp(index, 0.0f, static_cast<float>(rows - 1));
        const int below = static_cast<int>(clamped), above = std::min(below + 1, rows - 1);
        const float t = clamped - static_cast<float>(below);
        return rowOffset(below) + (rowOffset(above) - rowOffset(below)) * t;
    }
    // The first row shown: the selected one stays in view, a row of context above and below it.
    int first(int selected) const {
        if (rows <= visible) return 0;
        return std::clamp(selected - visible / 2, 0, rows - visible);
    }
    settings_ui::Rect row(int index, int first_row) const {
        const float y = panel.top + header + rowOffset(index) - rowOffset(first_row);
        return {panel.left + padding, y, panel.right - padding, y + row_height};
    }
    int hit(float x, float y, int first_row) const {
        for (int i = first_row; i < std::min(rows, first_row + visible + 1); ++i) {
            const auto r = row(i, first_row);
            if (r.bottom <= panel.bottom - padding + 4 && r.contains(x, y)) return i;
        }
        return -1;
    }
};
} // namespace context_menu
