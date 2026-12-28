// Katalog: the library with its collections, stores and consoles as a list on the left (src/ui/catalog_layout.hpp).
// Up and Down walk the list and what is under the focus opens after a short rest; Right goes to the games, Left from
// their first column comes back; LB/RB step through the list from anywhere.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/collections.hpp"
#include "../library/organization.hpp"
#include "../ui/brand_icons.hpp"
#include "../ui/desktop_view.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>

namespace {
constexpr uint64_t rest = 170; // ms on an entry before its games open.
}

bool Launcher::catalogShown() const {
    return screen_ == ScreenMode::library && libraryView() == library_view::View::catalog && !desktopActive();
}

bool Launcher::catalogFocused() const {
    return catalog_.focus >= 0 && catalogShown() && library_controls_.focus < 0 && !library_controls_.open();
}

// The list, built again at most four times a second (as the tabs').
const std::vector<catalog_layout::Entry>& Launcher::catalogEntries() const {
    const auto now = GetTickCount64();
    auto key = tabsKey(false);
    key.push_back(pc_tiles_.size()); key.push_back(console_tiles_.size()); key.push_back(settings_collections_.size());
    if (catalog_.built && now - catalog_.built < 250 && key == catalog_.key) return catalog_.entries;
    namespace glyph = desktop_ui::glyph;
    using catalog_layout::Kind;
    std::vector<catalog_layout::Entry> entries, own;
    std::vector<std::pair<std::wstring, std::vector<catalog_layout::Entry>>> lists; // A plugin's under its name (Backlog).
    for (auto& tab : collectionTabs()) {
        catalog_layout::Entry entry{Kind::category, tab.id, tab.title, tab.count, {}, glyph::library, {}};
        const bool steam = std::any_of(settings_collections_.begin(), settings_collections_.end(), [&](const auto& c) { return c.id == tab.id; });
        for (size_t i = 0; i < categories_.size(); ++i) if (!tab.id.empty() && categories_[i].id == tab.id)
            if (const auto known = categoryGlyph(i)) entry.icon = known;
        if (tab.id == "recent") entry.icon = L'\uE81C';
        if (tab.id == "private") entry.icon = glyph::hide;
        if (tab.id == "updated") entry.icon = glyph::refresh;
        if (const auto own_icon = pluginCollectionGlyph(tab.id)) entry.icon = own_icon; // Also one kept off the home screen.
        if (steam && entry.icon == glyph::library) entry.icon = glyph::folder;
        if (auto owner = pluginCollectionOwner(tab.id); !owner.empty()) {
            auto found = std::find_if(lists.begin(), lists.end(), [&](const auto& list) { return list.first == owner; });
            if (found == lists.end()) found = lists.insert(lists.end(), {std::move(owner), {}});
            found->second.push_back(std::move(entry));
        } else (steam && entry.icon == glyph::folder ? own : entries).push_back(std::move(entry));
    }
    const auto section = [&](std::vector<catalog_layout::Entry>& rows, std::wstring heading) {
        if (rows.empty()) return;
        rows.front().heading = std::move(heading);
        for (auto& row : rows) entries.push_back(std::move(row));
        rows.clear();
    };
    for (auto& [owner, rows] : lists) section(rows, owner);
    section(own, tr(L"Kolekcje"));
    for (const auto& tile : pc_tiles_) {
        if (tile.kind != GameKind::pc_platform) continue;
        const auto found = pc_source_counts_.find(tile.source);
        const bool current = pc_source_ && *pc_source_ == tile.source;
        if (!current && (found == pc_source_counts_.end() || !found->second || settings_.hidden_library_tabs.contains(tileKey(tile)))) continue;
        own.push_back({Kind::source, sourceSlug(tile.source), tile.name, found == pc_source_counts_.end() ? 0 : found->second, {},
                       tile.source == GameSource::drmfree ? glyph::folder : glyph::shop, std::string(brand_icons::sourceKey(tile.source)), tile.source});
    }
    section(own, tr(L"Sklepy"));
    if (settings_.show_emulation) for (const auto& tile : console_tiles_) {
        if (tile.kind != GameKind::platform) continue;
        const auto found = platform_games_.find(tile.platform);
        if (found == platform_games_.end() || found->second.empty()) continue;
        if (tile.platform != library_console_ && settings_.hidden_library_tabs.contains(tileKey(tile))) continue;
        own.push_back({Kind::console, text_encoding::utf8(tile.platform), tile.name, found->second.size(), {}, glyph::game, std::string(brand_icons::consoleKey(tile.platform))});
    }
    section(own, tr(L"Emulacja"));
    catalog_.entries = std::move(entries);
    catalog_.key = std::move(key);
    catalog_.built = now;
    return catalog_.entries;
}

// The entry whose games are shown; -1: none of them (a publisher's games, say).
int Launcher::catalogActive() const {
    using catalog_layout::Kind;
    const auto kind = pc_source_ ? Kind::source : !library_console_.empty() ? Kind::console : Kind::category;
    const std::string id = pc_source_ ? std::string(sourceSlug(*pc_source_)) : !library_console_.empty() ? text_encoding::utf8(library_console_) : library_category_;
    const auto& entries = catalogEntries();
    for (size_t i = 0; i < entries.size(); ++i) if (entries[i].kind == kind && entries[i].id == id) return static_cast<int>(i);
    return -1;
}

void Launcher::catalogFocus(int index) {
    const auto& entries = catalogEntries();
    if (entries.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(entries.size()) - 1);
    library_controls_.focus = library_controls_.action = -1;
    if (catalog_.focus != index) audio_.navigate();
    catalog_.focus = index;
    catalog_.open_at = index == catalogActive() ? 0 : GetTickCount64() + rest;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Shows an entry's games beside the list; the focus stays where it is.
void Launcher::catalogOpen(int index) {
    const auto entries = catalogEntries(); // A copy: opening builds the list again.
    catalog_.open_at = 0;
    if (index < 0 || index >= static_cast<int>(entries.size()) || index == catalogActive()) return;
    const auto& entry = entries[static_cast<size_t>(index)];
    const int focus = catalog_.focus;
    using catalog_layout::Kind;
    if (entry.kind == Kind::category) {
        pc_source_.reset(); library_console_.clear(); nested_platform_.clear(); studio_board_return_.clear();
        showLibraryCategory(entry.id, library_view::View::catalog);
    } else {
        if (entry.kind == Kind::source) openPcLibrary(entry.source); else openPlatform(text_encoding::wide(entry.id));
        keepLibraryView(library_view::View::catalog);
    }
    catalog_.focus = focus;
}

bool Launcher::catalogMove(int amount) {
    const int next = catalog_.focus + amount;
    if (next < 0) { // Above the first: the top bar.
        catalog_.focus = -1;
        library_controls_.focus = library_ui::filters_button;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (next >= static_cast<int>(catalogEntries().size())) { navigationBoundary(); return true; }
    catalogFocus(next);
    return true;
}

// Right or A: over to the games of the entry under the focus.
void Launcher::catalogEnter() {
    if (catalog_.focus != catalogActive()) catalogOpen(catalog_.focus);
    if (cards_.empty()) { navigationBoundary(); return; }
    catalog_.focus = -1;
    focusCard(selected_);
    audio_.navigate();
}

// LB/RB: the next entry's games, the focus staying on its side.
void Launcher::catalogStep(int amount) {
    if (menu_open_ || pending_launch_ || library_controls_.open() || !amount) return;
    const int count = static_cast<int>(catalogEntries().size()), current = catalog_.open_at ? catalog_.focus : catalogActive();
    const int next = std::clamp(current + amount, 0, std::max(0, count - 1));
    if (!count || next == current) { navigationBoundary(); return; }
    if (catalog_.focus >= 0) catalog_.focus = next;
    catalogOpen(next);
}

int Launcher::catalogHit(float x, float y) const {
    if (!catalogShown() || library_controls_.open() || menu_open_ || friends_open_ || quick_open_) return -1;
    return catalog_layout::Layout{renderer_.viewport().height, catalogEntries()}.hit(x, y, catalog_.scroll);
}

// A click, or a wheel's notch over the list.
bool Launcher::catalogClick(float x, float y) {
    const int index = catalogHit(x, y);
    if (index < 0) return false;
    catalog_.focus = -1;
    library_controls_.focus = library_controls_.action = -1;
    catalogOpen(index);
    return true;
}

bool Launcher::catalogWheel(float x, float y, int amount) {
    if (!catalogShown() || library_controls_.open() || menu_open_ || friends_open_ || quick_open_) return false;
    const catalog_layout::Layout list{renderer_.viewport().height, catalogEntries()};
    if (!list.over(x, y)) return false;
    catalog_.scroll_target = std::clamp(catalog_.scroll_target + static_cast<float>(amount) * 96, 0.0f, list.maxScroll());
    catalog_.wheeled = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// Opens what the focus rests on and moves the list; true while it moves.
bool Launcher::tickCatalog(float dt) {
    if (!catalogShown()) { catalog_.focus = -1; catalog_.open_at = 0; catalog_.settled = false; return false; }
    if (catalog_.open_at && GetTickCount64() >= catalog_.open_at) catalogOpen(catalog_.focus);
    const auto& entries = catalogEntries();
    const catalog_layout::Layout list{renderer_.viewport().height, entries};
    if (catalog_.focus >= static_cast<int>(entries.size())) catalog_.focus = static_cast<int>(entries.size()) - 1;
    const int shown = catalog_.focus >= 0 ? catalog_.focus : catalogActive();
    if (shown != catalog_.shown) { catalog_.shown = shown; catalog_.wheeled = false; }
    if (!catalog_.wheeled && shown >= 0) catalog_.scroll_target = list.reveal(shown, catalog_.scroll_target);
    catalog_.scroll_target = std::clamp(catalog_.scroll_target, 0.0f, list.maxScroll());
    if (!catalog_.settled) { catalog_.scroll = catalog_.scroll_target; catalog_.settled = true; }
    catalog_.scroll += (catalog_.scroll_target - catalog_.scroll) * std::min(1.0f, ui_motion::part(dt, 1.0f / 14));
    if (std::abs(catalog_.scroll - catalog_.scroll_target) < 0.5f) catalog_.scroll = catalog_.scroll_target;
    return catalog_.scroll != catalog_.scroll_target || catalog_.open_at;
}

void Launcher::catalogContext(ViewContext& context) {
    if (!catalogShown()) return;
    context.catalog_shown = true;
    context.catalog = catalogEntries();
    context.catalog_active = catalogActive();
    context.catalog_focus = catalogFocused() ? catalog_.focus : -1;
    context.catalog_hover = catalog_.hover;
    context.catalog_scroll = catalog_.scroll;
    if (catalog_glide_.valid) context.catalog_glide = catalog_glide_.value.value;
}
