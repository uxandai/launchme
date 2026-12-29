#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/collections.hpp"
#include "../ui/brand_icons.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Page;
using settings_ui::Row;
using desktop_ui::MenuItem;

namespace {
enum Command { move_tile, move_up, move_down, background, random_art, logo, member, mosaic, visibility, configure, games };
enum Place { home, tab, band, sidebar };
constexpr std::string_view collection_prefix = "collection:";
std::string collectionId(const std::string& key) {
    return key.starts_with(collection_prefix) ? key.substr(collection_prefix.size()) : std::string{};
}
}

std::string Launcher::tileKey(const Game& tile) const {
    if (tile.kind == GameKind::pc_platform) return std::string("source:") + sourceSlug(tile.source);
    if (tile.kind == GameKind::platform && !studioMenuTile(tile)) return "console:" + text_encoding::utf8(tile.platform);
    if (tile.kind == GameKind::category && tile.app_id < categories_.size()) {
        const auto& id = categories_[tile.app_id].id;
        if (homeRowCollection(id)) return "collection:" + id;
    }
    return {};
}

std::string Launcher::focusedTileKey() const {
    if (libraryBandFocused()) {
        const auto tiles = libraryBandTiles();
        if (static_cast<size_t>(band_focus_) < tiles.size()) return "collection:" + tiles[band_focus_].id;
    }
    if (screen_ != ScreenMode::shelves || selected_ >= cards_.size()) return {};
    return tileKey(cards_[selected_].game);
}

// Desktop IDs identify the same item on both screens. Collection settings also include the account.
std::string Launcher::tileScope(const std::string& key) const {
    if (key.starts_with(collection_prefix))
        if (const auto* c = homeRowCollection(collectionId(key))) return collectionKey(account_, *c);
    return key;
}

std::wstring Launcher::tileTitle(const std::string& key) const {
    if (key.starts_with(collection_prefix)) return homeRowTitle(collectionId(key));
    if (key.starts_with("console:")) return text_encoding::wideLenient(key.substr(8));
    for (const auto source : platformOrder()) if (key == std::string("source:") + sourceSlug(source)) return sourceName(source);
    return {};
}

// Keep the complete ordered lists for tabs and Settings, even if the last home tile is hidden.
void Launcher::preparePlatformTiles() {
    library_tabs_memo_ = {}; home_tabs_memo_ = {};
    pc_tiles_.clear(); console_tiles_.clear();
    // Discard a previous account's badges, including stale reads still on the way.
    for (auto& [key, generation] : tile_logo_generations_) {
        const auto scope = tileScope(key);
        if (!loaded_tile_logos_.contains(scope) || !settings_.tile_logos.contains(scope)) {
            ++generation;
            renderer_.setPlatformBadge(text_encoding::wide(key), {});
        }
    }
    std::unordered_set<std::string> active;
    for (const auto& c : settings_collections_) {
        const auto scope = collectionKey(account_, c);
        if (settings_.tile_logos.contains(scope)) active.insert(scope);
    }
    std::erase_if(loaded_tile_logos_, [&](const auto& scope) { return !active.contains(scope); });
    const auto rank = [&](const Game& tile) {
        return std::find(settings_.sidebar_order.begin(), settings_.sidebar_order.end(), tileKey(tile));
    };
    for (auto& row : categories_) {
        if (row.id != "pc-platforms" && row.id != "emulation") continue;
        if (!settings_.sidebar_order.empty())
            std::stable_sort(row.games.begin(), row.games.end(), [&](const Game& a, const Game& b) { return rank(a) < rank(b); });
        (row.id == "pc-platforms" ? pc_tiles_ : console_tiles_) = row.games;
        std::erase_if(row.games, [&](const Game& tile) { return settings_.hidden_home_sections.contains(tileKey(tile)); });
    }
    std::erase_if(categories_, [](const Category& row) { return (row.id == "pc-platforms" || row.id == "emulation") && row.games.empty(); });
}

std::vector<MenuItem> Launcher::tileOptions(const std::string& key, bool desktop) const {
    namespace glyph = desktop_ui::glyph;
    std::vector<MenuItem> items;
    const auto add = [&](Command command, std::wstring name, wchar_t icon) -> MenuItem& {
        auto& item = items.emplace_back(MenuItem{desktop_ui::Action::tile_option, std::move(name), {}, icon});
        item.key = key; item.value = command;
        return item;
    };
    const auto id = collectionId(key), scope = tileScope(key);
    const bool collection = !id.empty();
    if (collection && !desktop) add(games, tr(L"Wybierz gry…"), glyph::check);
    add(background, tr(L"Zmień tło…"), glyph::picture);
    if (settings_.tile_backgrounds.contains(scope)) add(random_art, tr(L"Tło losowe"), glyph::refresh);
    if (collection) {
        add(logo, tr(L"Zmień logo…"), glyph::tag);
        if (const auto* row = findCategory(id); row && !row->games.empty()) add(member, tr(L"Logo z gry"), glyph::game);
        if (settings_.tile_logos.contains(scope)) add(mosaic, tr(L"Domyślna mozaika"), glyph::library);
    }
    if (!desktop) {
        const auto* row = findCategory(key.starts_with("source:") ? "pc-platforms" : "emulation");
        if (collection ? settings_collections_.size() > 1 : row && row->games.size() > 1) add(move_tile, tr(L"Przesuń"), glyph::swap);
    } else if (!collection) {
        std::vector<std::string> group;
        for (const auto& entry : desktop_entries_) if (entry.id.starts_with(key.substr(0, key.find(':') + 1))) group.push_back(entry.id);
        const auto it = std::find(group.begin(), group.end(), key);
        add(move_up, tr(L"Przenieś wyżej"), glyph::chevron_up).enabled = it != group.begin();
        add(move_down, tr(L"Przenieś niżej"), glyph::chevron_down).enabled = it != group.end() && it + 1 != group.end();
    }
    add(visibility, tr(L"Widoczność…"), glyph::view);
    if (!collection) add(configure, tr(L"Ustawienia platformy"), glyph::settings);
    return items;
}

void Launcher::tileAction(const MenuItem& item) {
    if (!item.enabled) return;
    const auto key = item.key, id = collectionId(key);
    switch (item.value) {
    case games: desktopCollectionDialog(id, library_manager_ui::Page::games); break;
    case background: case logo: openArtworkBrowser(tileArtworkGame(key), item.value == logo ? ArtworkKind::logo : ArtworkKind::hero, key); break;
    case random_art: case mosaic: setTileArtwork(key, item.value == mosaic, {}); break;
    case visibility: openTileSettings(key, Page::tile_places); break;
    case member: openTileSettings(key, Page::tile_members); break;
    case configure: openTileSettings(key, key.starts_with("console:") ? Page::emulation_system : Page::platform); break;
    case move_up: case move_down: {
        int index = 0;
        for (const auto& entry : desktop_entries_) {
            if (entry.id == key) { desktopReorderSidebar(key, index + (item.value == move_up ? -1 : 2)); return; }
            if (entry.id.starts_with(key.substr(0, key.find(':') + 1))) ++index;
        }
        break;
    }
    case move_tile: {
        // The preview owns its order until A confirms it. Back simply closes it.
        const auto append = [&](const std::string& k, const std::wstring& name) {
            MenuItem option;
            option.label = name; option.key = k;
            tile_menu_.push_back(std::move(option));
        };
        if (!id.empty()) {
            for (const auto& c : settings_collections_) {
                if (srmCollectionsHidden() && srmCollection(c)) continue;
                if (libraryBandFocused() ? settings_.hidden_band.contains(collectionKey(account_, c)) : !homeRowOnHome(c.id)) continue;
                if (findCategory(c.id)) append("collection:" + c.id, c.name);
            }
        } else if (const auto* row = findCategory(key.starts_with("source:") ? "pc-platforms" : "emulation")) {
            for (const auto& tile : row->games) {
                append(tileKey(tile), tile.name);
                tile_menu_.back().shortcut = text_encoding::wide(std::string(tile.kind == GameKind::pc_platform ?
                    brand_icons::sourceKey(tile.source) : brand_icons::consoleKey(tile.platform)));
            }
        }
        std::unordered_map<std::string, int> slots;
        for (size_t i = 0; i < cards_.size(); ++i)
            if (const auto k = tileKey(cards_[i].game); !k.empty()) slots.emplace(k, static_cast<int>(i));
        for (auto& option : tile_menu_) {
            const auto slot = slots.find(option.key);
            option.value = slot == slots.end() ? -1 : slot->second;
        }
        const auto it = std::find_if(tile_menu_.begin(), tile_menu_.end(), [&](const auto& entry) { return entry.key == key; });
        if (it == tile_menu_.end() || tile_menu_.size() < 2) { dismissMenu(); navigationBoundary(); return; }
        menu_selected_ = static_cast<int>(it - tile_menu_.begin());
        tile_title_ = it->label;
        menu_open_ = moving_tile_ = true;
        menu_progress_ = 1;
        audio_.context();
        break;
    }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::moveTile(int amount) {
    const int next = menu_selected_ + (amount < 0 ? -1 : 1);
    if (next < 0 || next >= static_cast<int>(tile_menu_.size())) { navigationBoundary(); return; }
    std::swap(tile_menu_[menu_selected_], tile_menu_[next]);
    menu_selected_ = next;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::commitTileMove() {
    const auto key = tile_menu_[menu_selected_].key;
    const bool collections = key.starts_with(collection_prefix);
    const bool in_band = libraryBandFocused();
    auto& order = collections ? settings_.collection_order : settings_.sidebar_order;
    std::vector<std::string> shown;
    for (const auto& item : tile_menu_) shown.push_back(tileScope(item.key));
    for (const auto& scope : shown) std::erase(order, scope);
    order.insert(order.end(), shown.begin(), shown.end());
    dismissMenu();
    settingsChanged(true);
    if (collections && !in_band && !xmbActive() && !flixActive() && !metroActive()) {
        for (size_t i = 0; i < categories_.size(); ++i) if (categories_[i].id == collectionId(key)) { category_ = i; break; }
    }
    rebuildCards(true);
    if (in_band) {
        const auto tiles = libraryBandTiles();
        for (size_t i = 0; i < tiles.size(); ++i) if (tiles[i].id == collectionId(key)) libraryBandFocus(static_cast<int>(i));
    } else {
        for (size_t i = 0; i < cards_.size(); ++i) if (tileKey(cards_[i].game) == key) { focusCard(i); break; }
    }
    audio_.context();
}

void Launcher::openTileSettings(const std::string& key, Page page) {
    if (!profileMay(profiles::Action::settings)) return;
    const int band_index = libraryBandFocused() ? band_focus_ + 1 : 0;
    openSettings();
    if (!settingsOpen()) return;
    if (page == Page::emulation_system) {
        openSettingsPage(Page::emulation);
        if (emulation_setup_) for (const auto& rule : emulation_setup_->rules) {
            if (rule.platform != tileTitle(key)) continue;
            openSettingsPage(page, text_encoding::utf8(rule.system));
            settings_page_exits_ = true;
            break;
        }
        return;
    }
    settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library));
    settings_state_.options = true;
    if (page == Page::platform) {
        for (const auto source : platformOrder()) if (key == std::string("source:") + sourceSlug(source)) openPlatformSettings(source);
    } else openSettingsPage(page, key, band_index);
    settings_page_exits_ = true;
}

void Launcher::tileSettingsRows(const std::function<void(Row)>& add) {
    const auto key = settings_state_.top()->key;
    if (settings_state_.at(Page::tile_visibility)) {
        std::wstring section;
        const auto entry = [&](const std::string& k, const std::wstring& name) {
            const auto id = collectionId(k), scope = tileScope(k);
            const bool hidden = !homeRowOnHome(id.empty() ? k : id) || settings_.hidden_library_tabs.contains(id.empty() ? k : id) ||
                settings_.hidden_sidebar.contains(scope) || settings_.hidden_band.contains(scope);
            Row row{Id::tile_place, Control::page, name, {}, hidden ? tr(L"Dostosowano") : tr(L"Wszędzie")};
            row.key = k; row.page = Page::tile_places;
            row.section = std::exchange(section, {});
            add(std::move(row));
        };
        section = tr(L"Platformy PC");
        std::unordered_set<std::string> listed;
        for (const auto& tile : pc_tiles_) { listed.insert(tileKey(tile)); entry(tileKey(tile), tile.name); }
        for (const auto& [source, count] : pc_source_counts_) {
            const auto k = std::string("source:") + sourceSlug(source);
            if (count && !listed.contains(k)) entry(k, sourceName(source));
        }
        section = tr(L"Emulacja");
        for (const auto& tile : console_tiles_) entry(tileKey(tile), tile.name);
        return;
    }
    const auto id = collectionId(key), scope = tileScope(key);
    if (settings_state_.at(Page::tile_members)) {
        if (const auto* row = findCategory(id)) for (const auto& game : row->games) if (isGame(game)) {
            Row pick{Id::tile_member, Control::action, game.name, {}, tr(L"Wybierz")};
            pick.key = gameKey(game);
            add(std::move(pick));
        }
        return;
    }
    bool any = false, every = true;
    const auto toggle = [&](Place place, const wchar_t* name, bool on) {
        any |= on; every &= on;
        Row row{Id::tile_place, Control::toggle, name, {}, {}, on};
        row.choice = place; row.key = key; row.plugin_setting = std::to_string(place);
        add(std::move(row));
    };
    toggle(home, tr(L"Na ekranie głównym (TV)"), homeRowOnHome(id.empty() ? key : id));
    toggle(tab, tr(L"Zakładka w bibliotece"), !settings_.hidden_library_tabs.contains(id.empty() ? key : id));
    if (!id.empty()) toggle(band, tr(L"Kafel nad grami w siatce"), !settings_.hidden_band.contains(scope));
    toggle(sidebar, tr(L"Pasek boczny na pulpicie"), !settings_.hidden_sidebar.contains(scope));
    for (bool show : {false, true}) {
        if (show ? every : !any) continue;
        Row row{Id::tile_all, Control::action, show ? tr(L"Pokaż wszędzie") : tr(L"Ukryj wszędzie"),
                tr(L"Gry pozostaną we Wszystkich grach."), show ? tr(L"Pokaż") : tr(L"Ukryj")};
        row.key = key; row.choice = show; row.plugin_setting = show ? "show" : "hide";
        add(std::move(row));
    }
}

// Ekran główny i kolekcje → a collection: the places its own page adds to the home row and the tab.
void Launcher::collectionPlaceRows(const std::string& id, const std::function<void(Row)>& add) {
    const auto key = "collection:" + id, scope = tileScope(key);
    const auto toggle = [&](Place place, const wchar_t* name, bool on) {
        Row row{Id::tile_place, Control::toggle, name, {}, {}, on};
        row.choice = place; row.key = key; row.plugin_setting = std::to_string(place);
        add(std::move(row));
    };
    toggle(band, tr(L"Kafel nad grami w siatce"), !settings_.hidden_band.contains(scope));
    toggle(sidebar, tr(L"Pasek boczny na pulpicie"), !settings_.hidden_sidebar.contains(scope));
}

bool Launcher::tileSettingsActivate(const Row& row) {
    if (row.id == Id::tile_member) {
        const auto key = settings_state_.top()->key;
        if (const auto* category = findCategory(collectionId(key))) for (const auto& game : category->games) {
            if (gameKey(game) != row.key) continue;
            useMemberLogo(key, game);
            break;
        }
        return true;
    }
    if (row.id != Id::tile_all && (row.id != Id::tile_place || row.control != Control::toggle)) return false;
    const auto key = row.key, id = collectionId(key), scope = tileScope(key);
    const bool all = row.id == Id::tile_all, show = all ? row.choice != 0 : !row.checked;
    const auto update = [&](Place place, auto& set, const std::string& value) {
        if (!all && place != row.choice) return;
        if (show) set.erase(value); else set.insert(value);
    };
    if (id.empty()) update(home, settings_.hidden_home_sections, key);
    else {
        update(home, settings_.hidden_collections, scope);
        update(band, settings_.hidden_band, scope);
    }
    update(tab, settings_.hidden_library_tabs, id.empty() ? key : id);
    update(sidebar, settings_.hidden_sidebar, scope);
    settingsChanged(true);
    if (!show) showNotification(NotificationKind::launch, tr(L"Ukryto") + std::wstring(L" · ") + tileTitle(key),
        id.empty() ? tr(L"Ustawienia → Biblioteka → Widoczność platform") : tr(L"Ustawienia → Biblioteka → Ekran główny i kolekcje"));
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}
