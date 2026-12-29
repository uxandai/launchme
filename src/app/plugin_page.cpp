#include "launcher.hpp"
#include "../ui/friends_layout.hpp"
#include "../ui/grid_layout.hpp"
#include "../ui/quick_menu.hpp"
#include <algorithm>

json::Value Launcher::pluginLibrary(int sdk) const {
    json::Value out; out.type = json::Value::Type::array;
    size_t bytes = 0;
    for (const auto& game : public_library_) if (isGame(game) && game.visibility == GameVisibility::public_game) {
        auto encoded = plugins::gameJson(game, sdk);
        if ((bytes += encoded.size()) > 1500 * 1024) break; // Leave room for the request envelope.
        if (auto value = json::parse(encoded)) out.elements.push_back(std::move(*value));
    }
    return out;
}
// refreshed: the answer to F5 or the page's own periodic refresh. The same page (owner, place
// and title) then keeps its focus, scroll and the text being typed into its search field.
void Launcher::openPluginPage(const std::string& owner, const json::Value& input, bool drawer, bool refreshed) {
    if (!profileMay(profiles::Action::plugins)) return;
    showPluginPage(owner, plugin_ui::parse(input, owner), drawer, refreshed);
}
void Launcher::showPluginPage(const std::string& owner, plugin_ui::Page page, bool drawer, bool refreshed) {
    // A page opened from outside the plugin pages through the Stores entry belongs to the Stores tabs; one reached
    // from inside them (a tab, a row, back) stays theirs.
    if (!drawer) {
        if (screen_ != ScreenMode::plugin_page && screen_ != ScreenMode::store) stores_open_ = stores_opening_;
        stores_opening_ = false;
        if (screen_ != ScreenMode::plugin_page) plugin_catalogue_.page.clear();
        // A plugin's own page opened from the shop stays under the shop's tab.
        const int tab = storeHubTabs() && !owner.empty() && plugin_catalogue_.page == owner && storeTabOf(owner) < 0 ? store_hub::plugins_tab : storeTabOf(owner);
        if (stores_open_ && !owner.empty() && tab != storeTabIndex()) store_tab_ = std::max(0, tab);
    }
    if (drawer && !page.rows.empty() && page.rows.front().input) {
        // The drawer has no text entry: its pages list results only.
        page.rows.erase(page.rows.begin()); page.query.clear();
        page.focus = -1; page.focus = page.next(1);
    }
    const bool shown = drawer ? friends_open_ && plugin_drawer_active_ : screen_ == ScreenMode::plugin_page;
    const bool keep = refreshed && shown && plugin_page_.plugin == owner && plugin_page_.title == page.title;
    if (keep) {
        const int count = static_cast<int>(page.rows.size());
        int focus = std::min(plugin_page_.focus, count - 1);
        if (focus >= 0 && !page.rows[focus].actionable()) {
            // The row lost its action (a finished download, say): the nearest one above, else below.
            int up = focus; while (up >= 0 && !page.rows[up].actionable()) --up;
            int down = focus; while (down < count && !page.rows[down].actionable()) ++down;
            focus = up >= 0 ? up : down < count ? down : page.next(1);
        }
        page.focus = plugin_page_.focus < 0 ? -1 : focus;
        page.scroll = plugin_page_.scroll;
        if (plugin_page_.typing() && page.typing()) page.query = plugin_page_.query; // Typed since the request left.
    }
    std::vector<Game> games;
    for (auto& row : page.rows) {
        Game game; game.kind = GameKind::back; game.name = row.title;
        if (!row.download_id.empty()) if (const auto tasks = plugin_downloads_.find(owner); tasks != plugin_downloads_.end()) {
            const auto task = std::find_if(tasks->second.begin(), tasks->second.end(), [&](const auto& d) { return d.id == row.download_id; });
            if (task != tasks->second.end()) {
                game.kind = GameKind::store; game.source = GameSource::custom; game.installed = false;
                game.source_id = "plugin-download:" + owner + ':' + task->id; game.name = task->title; game.platform = task->platform;
            }
        }
        if (!row.game_key.empty()) {
            const auto found = std::find_if(public_library_.begin(), public_library_.end(), [&](const auto& g) {
                return g.visibility == GameVisibility::public_game && gameKey(g) == row.game_key;
            });
            if (found != public_library_.end()) { game = *found; if (row.tile) row.artwork_name = game.name; }
            // Unknown/private keys never grant a plugin access to artwork or games.
        } else if (row.download_id.empty() && !row.artwork_name.empty()) {
            game.kind = GameKind::store; game.source = GameSource::custom; game.installed = false;
            game.source_id = "plugin-art:" + owner + ':' + text_encoding::utf8(row.artwork_name);
            game.name = row.artwork_name; game.platform = row.platform;
            download_art::Target target;
            target.name = row.artwork_name; target.platform = row.platform;
            target.pc = row.platform.empty() || download_art::pcPlatform(row.platform);
            target.poster = row.tile && page.posters;
            download_art_targets_[gameKey(game)] = std::move(target);
        }
        games.push_back(std::move(game));
    }
    if (!drawer && !page.dialog) {
        if (const auto* owner_plugin = plugins_.find(owner)) page.has_settings = !owner_plugin->manifest.settings.empty() && !page.subpage();
        if (keep && plugin_page_.search_open) page.search_open = true;
    }
    if (!drawer && screen_ != ScreenMode::plugin_page) {
        plugin_return_.reset();
        if (!stores_open_ && (screen_ == ScreenMode::details || (!desktop_mode_ && (screen_ == ScreenMode::library || screen_ == ScreenMode::platform_games))))
            plugin_return_ = PluginReturn{screen_, selected_, grid_scroll_};
    }
    if (drawer) page.asDrawer();
    else if (!keep) { desktopLeaveLibrary(); rememberPlace(); closeFriends(); }
    if (!keep) { dashboardEdit(false); closeQuick(); dismissMenu(); }
    plugin_page_ = std::move(page); plugin_page_games_ = std::move(games);
    plugin_drawer_active_ = drawer;
    if (drawer) drawer_page_ = {};
    arrangeStoreHub(); // A grid page: its tiles placed for the room it has.
    plugin_page_refresh_at_ = plugin_page_.refresh ? GetTickCount64() + plugin_page_.refresh * 1000ull : 0;
    {
        const auto view = drawerViewport();
        const plugin_ui::Layout layout{drawer ? friends_layout::drawer_width : view.width, view.height, drawer, plugin_page_.dialogShape(), plugin_page_.showSearchBar()};
        plugin_page_.scroll = std::clamp(plugin_page_.scroll, 0.0f, layout.maxScroll(plugin_page_));
    }
    if (drawer) {
        friends_open_ = true; friends_list_ = false; if (!keep) drawer_glide_.valid = false;
        if (game_overlay_) game_overlay_->renderer().resetPluginThumbnails(plugin_page_.rows.size());
        renderer_.resetPluginThumbnails(plugin_page_.rows.size()); requestPluginPageArt();
    } else {
        screen_ = ScreenMode::plugin_page; rebuildCards(true);
        selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
        requestPluginPageArt();
    }
    if (!keep) menu_progress_ = 0;
    invalidateGameOverlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
// The Stores entry of the quick bar and the desktop's toolbar: the first store plugin's page (the last tab
// used), under the tabs of all of them; without a store plugin, a page saying so.
void Launcher::openStores() {
    if (!profileMay(profiles::Action::stores)) return;
    if (storeHubTabs()) {
        store_tab_ = std::clamp(store_tab_, 0, storeTabCount() - 1);
        if (store_tab_ < storeHubTabs()) { // A built-in tab needs no plugin and never waits for one.
            stores_opening_ = true;
            openStoreHub(store_tab_);
            stores_open_ = true;
            return;
        }
    }
    if (plugins_busy_ || plugin_command_pending_) return;
    if (plugin_menu_.empty()) {
        using namespace plugins::wire;
        auto section = object();
        section.properties["title"] = string(text_encoding::utf8(tr(L"Brak pluginów sklepu")));
        section.properties["empty"] = string(text_encoding::utf8(tr(L"Zainstaluj lub włącz plugin sklepu w Ustawieniach → Pluginy.")));
        section.properties["items"].type = json::Value::Type::array;
        auto page = object();
        page.properties["title"] = string(text_encoding::utf8(tr(L"Sklepy")));
        page.properties["status"] = string("");
        page.properties["sections"].type = json::Value::Type::array;
        page.properties["sections"].elements.push_back(std::move(section));
        stores_opening_ = true;
        openPluginPage({}, page, false, false);
        stores_open_ = true;
        return;
    }
    store_tab_ = std::clamp(store_tab_, storeHubTabs(), storeTabCount() - 1);
    // The screen opens at once, tabs and all, with a placeholder; the plugin's page replaces it when it answers.
    if (screen_ != ScreenMode::plugin_page || !stores_open_) {
        using namespace plugins::wire;
        auto section = object();
        section.properties["title"] = string(text_encoding::utf8(tr(L"Ładowanie…")));
        section.properties["items"].type = json::Value::Type::array;
        auto page = object();
        page.properties["title"] = string(text_encoding::utf8(tr(L"Sklepy")));
        page.properties["status"] = string("");
        page.properties["sections"].type = json::Value::Type::array;
        page.properties["sections"].elements.push_back(std::move(section));
        stores_opening_ = true;
        openPluginPage({}, page, false, false);
        stores_open_ = true;
    }
    pluginAction(plugin_menu_[static_cast<size_t>(store_tab_ - storeHubTabs())]);
}
// On a store plugin's own page or on the catalog screen (a plugin that opens its catalog), as long as the
// Stores entry brought us there.
bool Launcher::storeTabsShown() const {
    if (!stores_open_ || friends_open_ || !storeTabCount()) return false;
    if (screen_ == ScreenMode::store) return true;
    return screen_ == ScreenMode::plugin_page && !plugin_drawer_active_ && !plugin_page_.dialog && !plugin_page_.subpage();
}
int Launcher::storeTabIndex() const { return std::clamp(store_tab_, 0, std::max(0, storeTabCount() - 1)); }
void Launcher::switchStoreTab(int amount) {
    if (!storeTabsShown() || !amount || menu_open_ || pending_launch_) return;
    const int current = storeTabIndex(), next = std::clamp(current + amount, 0, storeTabCount() - 1);
    if (next == current) { navigationBoundary(); return; }
    if (next >= storeHubTabs() && (plugins_busy_ || plugin_command_pending_)) return;
    dropPluginCommand(); // Leaving a plugin's tab drops its answer.
    closeKeyboard();
    audio_.navigate();
    openStoreTab(next);
    InvalidateRect(hwnd_, nullptr, FALSE);
}
// A neighbouring tab of the strip in the top bar (matching drawCategoryStrip's right-toolbar clearance).
bool Launcher::storeTabClick(float x, float y) {
    if (!storeTabsShown()) return false;
    const auto view = drawerViewport();
    const float width = view.width;
    const float taken = screen_ == ScreenMode::store ? 110.0f : plugin_ui::Layout{width, view.height}.toolbarTaken(plugin_page_);
    std::optional<int> offset;
    if (storeTabCount() <= 3) { // A short strip takes only its own room, centred (Renderer::drawCategoryStrip, fit).
        const float count = static_cast<float>(storeTabCount()), slot = library_tabs::home::slot(width, taken);
        if (y >= library_tabs::top + plugin_ui::Layout::tabs_drop && y < library_tabs::top + plugin_ui::Layout::tabs_drop + library_tabs::height) {
            const float index = (x - library_tabs::home::center(width, taken)) / slot + (count - 1) * 0.5f;
            if (index > -0.5f && index < count - 0.5f) offset = static_cast<int>(std::lround(index)) - storeTabIndex();
        }
    } else offset = library_tabs::home::hit(x, y, width, storeTabIndex(), plugin_ui::Layout::tabs_drop, taken);
    if (!offset) return false;
    if (*offset) switchStoreTab(*offset);
    return true;
}
void Launcher::pluginPageMove(int direction) {
    if (!direction) return;
    if (plugin_page_.menu_open && plugin_page_.hasFilters()) {
        const auto& grp = plugin_page_.filter_groups[static_cast<size_t>(std::clamp(plugin_page_.menu_group, 0, static_cast<int>(plugin_page_.filter_groups.size()) - 1))];
        const int count = static_cast<int>(grp.items.size());
        if (count > 0) {
            int next = plugin_page_.menu_row;
            for (int step = 0; step < count; ++step) {
                next = (next + (direction < 0 ? count - 1 : 1)) % count;
                if (grp.items[static_cast<size_t>(next)].enabled) break;
            }
            plugin_page_.menu_row = next;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (plugin_page_.focus < 0 && direction > 0) {
        plugin_page_.focus = plugin_page_.next(1);
        if (!plugin_drawer_active_ && plugin_page_.focus >= 0) selected_ = static_cast<size_t>(plugin_page_.focus);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const int next = plugin_page_.tiled ? plugin_page_.step(0, direction) : plugin_page_.next(direction < 0 ? -1 : 1);
    if (next == plugin_page_.focus) { navigationBoundary(); return; }
    plugin_page_.focus = next;
    if (desktopStorePage()) desktop_sheet_keyboard_ = true; // Its focus ring shows from the first key.
    if (!plugin_drawer_active_) selected_ = static_cast<size_t>(std::max(0, next));
    const auto view = drawerViewport();
    const plugin_ui::Layout layout{plugin_drawer_active_ ? friends_layout::drawer_width : view.width, view.height, plugin_drawer_active_, plugin_page_.dialogShape(), plugin_page_.showSearchBar()};
    if (next >= 0) {
        const auto& row = plugin_page_.rows[next];
        if (row.top < plugin_page_.scroll) plugin_page_.scroll = row.top;
        if (row.top + row.height() > plugin_page_.scroll + layout.bottom() - layout.top)
            plugin_page_.scroll = row.top + row.height() - (layout.bottom() - layout.top);
    }
    plugin_page_.scroll = std::clamp(plugin_page_.scroll, 0.0f, layout.maxScroll(plugin_page_));
    requestPluginPageArt(); audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
}
// A command of the open page for its owner. The opening contribution stays the page's: F5 and
// the periodic refresh repeat it, never a row's mutation. query: the search field's text.
void Launcher::pluginPageCommand(const std::string& command, const std::wstring* query, const Game* game) {
    if (storeHubPage()) {
        if (plugin_page_.plugin == store_hub::recomps_id || plugin_page_.plugin == store_hub::switch_id) recompsCommand(command, query);
        else if (plugin_page_.plugin == store_hub::romm_id) rommCommand(command, query);
        else if (plugin_page_.plugin == store_hub::promos_id) promosCommand(command, query);
        else if (plugin_page_.plugin == store_hub::plugins_id) pluginShopCommand(command, query);
        else launchersCommand(command);
        return;
    }
    const auto* owner = plugins_.find(plugin_page_.plugin);
    if (!owner || !owner->enabled || plugins_busy_ || plugin_command_pending_) return;
    plugins::Action action; action.plugin = plugin_page_.plugin;
    action.item.id = plugin_page_action_; action.item.command = command;
    pluginAction(action, game ? *game : plugin_page_game_, false, query);
}
// Left and right on a grid page (or across the top bar buttons / multi-column filter menu).
void Launcher::pluginPageSide(int direction) {
    if (plugin_page_.menu_open && plugin_page_.hasFilters()) {
        const int cols = static_cast<int>(std::min(plugin_page_.filter_groups.size(), plugin_ui::Page::max_filter_columns));
        if (cols > 1) {
            const int next_g = std::clamp(plugin_page_.menu_group + (direction > 0 ? 1 : -1), 0, cols - 1);
            if (next_g != plugin_page_.menu_group) {
                plugin_page_.menu_group = next_g;
                const int max_r = std::max(0, static_cast<int>(plugin_page_.filter_groups[static_cast<size_t>(next_g)].items.size()) - 1);
                plugin_page_.menu_row = std::clamp(plugin_page_.menu_row, 0, max_r);
                audio_.navigate();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
        }
        navigationBoundary();
        return;
    }
    if (!plugin_drawer_active_ && !plugin_page_.dialog && plugin_page_.focus < 0) {
        const auto bars = plugin_page_.barButtons();
        if (bars.size() == 1 && bars[0] == plugin_ui::focus_back && direction > 0) {
            pluginPageMove(1);
            return;
        }
        const auto it = std::find(bars.begin(), bars.end(), plugin_page_.focus);
        const int idx = it == bars.end() ? 0 : static_cast<int>(it - bars.begin());
        const int next_idx = std::clamp(idx + (direction > 0 ? 1 : -1), 0, static_cast<int>(bars.size()) - 1);
        if (next_idx == idx) { navigationBoundary(); return; }
        plugin_page_.focus = bars[static_cast<size_t>(next_idx)];
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (const int at = pluginRatingRow(); at >= 0) {
        auto& rating = plugin_page_.rows[static_cast<size_t>(at)].rating;
        const int next = std::clamp(rating + (direction > 0 ? 1 : -1), 0, 10);
        if (next == rating) { navigationBoundary(); return; }
        rating = next;
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const int next = plugin_page_.step(direction, 0);
    if (next == plugin_page_.focus) { navigationBoundary(); return; }
    plugin_page_.focus = next;
    if (desktopStorePage()) desktop_sheet_keyboard_ = true;
    if (next >= 0) selected_ = static_cast<size_t>(next);
    const auto view = drawerViewport();
    const plugin_ui::Layout layout{view.width, view.height, false, plugin_page_.dialogShape(), plugin_page_.showSearchBar()};
    if (next >= 0) {
        const auto& row = plugin_page_.rows[static_cast<size_t>(next)];
        if (row.top < plugin_page_.scroll) plugin_page_.scroll = row.top;
        if (row.top + row.height() > plugin_page_.scroll + layout.bottom() - layout.top) plugin_page_.scroll = row.top + row.height() - (layout.bottom() - layout.top);
    }
    plugin_page_.scroll = std::clamp(plugin_page_.scroll, 0.0f, layout.maxScroll(plugin_page_));
    audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
}
bool Launcher::pluginRatingPress(float x, float y) {
    const auto& stars = renderer_.ratingStars();
    if (screen_ != ScreenMode::plugin_page || plugin_page_.menu_open || stars.row < 0 || stars.row >= static_cast<int>(plugin_page_.rows.size())) return false;
    auto& row = plugin_page_.rows[static_cast<size_t>(stars.row)];
    if (row.rating < 0 || !row.actionable() || x < stars.box.left - 20 || x >= stars.box.right + 12 || y < stars.box.top || y >= stars.box.bottom) return false;
    plugin_page_.focus = stars.row; selected_ = static_cast<size_t>(stars.row);
    plugin_rating_before_ = row.rating; plugin_rating_drag_ = true;
    SetCapture(hwnd_);
    pluginRatingDrag(x);
    return true;
}
void Launcher::pluginRatingDrag(float x) {
    const int at = pluginRatingRow();
    if (at < 0) return;
    const int rating = renderer_.ratingStars().at(x);
    if (auto& row = plugin_page_.rows[static_cast<size_t>(at)]; row.rating != rating) { row.rating = rating; audio_.navigate(); }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::pluginRatingRelease(bool cancelled) {
    if (!std::exchange(plugin_rating_drag_, false)) return;
    if (GetCapture() == hwnd_) ReleaseCapture();
    const int at = pluginRatingRow();
    if (at < 0) return;
    if (cancelled) plugin_page_.rows[static_cast<size_t>(at)].rating = plugin_rating_before_;
    else if (plugin_page_.rows[static_cast<size_t>(at)].rating || plugin_rating_before_) pluginRatingSend();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::pluginRatingSend() {
    const auto& row = plugin_page_.rows[static_cast<size_t>(pluginRatingRow())];
    const auto value = std::to_wstring(row.rating);
    pluginPageCommand(std::string(row.command), &value);
}
void Launcher::pluginPageAccept() {
    if (plugin_page_.menu_open) {
        if (plugin_page_.menu_group >= 0 && plugin_page_.menu_group < static_cast<int>(plugin_page_.filter_groups.size())) {
            const auto& grp = plugin_page_.filter_groups[static_cast<size_t>(plugin_page_.menu_group)];
            if (plugin_page_.menu_row >= 0 && plugin_page_.menu_row < static_cast<int>(grp.items.size())) {
                const auto cmd = grp.items[static_cast<size_t>(plugin_page_.menu_row)].command;
                plugin_page_.menu_open = false;
                if (!cmd.empty()) pluginPageCommand(cmd);
            } else plugin_page_.menu_open = false;
        } else plugin_page_.menu_open = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (plugin_page_.focus == plugin_ui::focus_filters && plugin_page_.hasFilters()) {
        plugin_page_.menu_open = true;
        plugin_page_.menu_group = 0;
        plugin_page_.menu_row = 0;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (plugin_page_.focus == plugin_ui::focus_search_btn && plugin_page_.hasSearch()) {
        plugin_page_.search_open = !plugin_page_.search_open || !plugin_page_.query.empty();
        if (plugin_page_.search_open) plugin_page_.focus = 0;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (plugin_page_.focus == plugin_ui::focus_refresh && plugin_page_.hasRefresh()) {
        audio_.context();
        plugin_page_.loading = true;
        const auto* owner = plugins_.find(plugin_page_.plugin);
        showNotification(NotificationKind::launch, owner ? owner->manifest.name.localized() : plugin_page_.title, tr(L"Odświeżanie sklepu…"));
        pluginPageCommand(plugin_page_.refresh_command);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (plugin_page_.focus == plugin_ui::focus_settings && plugin_page_.has_settings) {
        audio_.context();
        openPluginSettings(plugin_page_.plugin);
        return;
    }
    if (plugin_page_.focus < 0) { if (plugin_drawer_active_) friendsBack(); else back(); return; }
    if (storeHubPage()) { storeHubAccept(); return; }
    const auto* owner = plugins_.find(plugin_page_.plugin);
    if (!owner || !owner->enabled || plugins_busy_) return;
    const auto& row = plugin_page_.rows.at(plugin_page_.focus);
    if (!row.actionable() || plugin_command_pending_) return;
    if (row.rating >= 0) { pluginRatingSend(); return; } // 0: the plugin takes the rating away.
    if (row.input) { closeKeyboard(); const auto query = plugin_page_.query; pluginPageCommand(row.command, &query); return; }
    if (!row.command.empty()) {
        if (!row.tile || storeHubPage()) { pluginPageCommand(row.command); return; }
        const auto index = static_cast<size_t>(plugin_page_.focus); // A tile's command is about its own game, or about none.
        const Game game = !row.game_key.empty() && index < plugin_page_games_.size() && isGame(plugin_page_games_[index]) ? plugin_page_games_[index] : Game{};
        pluginPageCommand(row.command, nullptr, &game);
        return;
    }
    if (!row.uri.empty() && execute_(hwnd_, GameAction{row.uri}) <= 32)
        showNotification(NotificationKind::error, tr(L"Nie można wykonać akcji pluginu"), owner->manifest.name.localized());
}
// Esc/B, Back and Backspace in an empty search field: closes filter dropdown, folds empty search, or goes one level up.
bool Launcher::pluginPageBack() {
    const bool shown = plugin_drawer_active_ ? friends_open_ : screen_ == ScreenMode::plugin_page && !friends_open_;
    if (shown && plugin_page_.menu_open) {
        plugin_page_.menu_open = false;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (shown && !plugin_drawer_active_ && !plugin_page_.dialog && plugin_page_.search_open && plugin_page_.query.empty()) {
        plugin_page_.search_open = false;
        if (plugin_page_.focus == 0) plugin_page_.focus = plugin_page_.next(1);
        closeKeyboard();
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (shown && storeHubPage() && plugin_page_.plugin == store_hub::romm_id && (!plugin_page_.query.empty() || romm_.filter.platform)) {
        // Back leaves a search, then a console, then the page.
        closeKeyboard();
        if (!plugin_page_.query.empty()) { const std::wstring none; plugin_page_.query.clear(); rommCommand("search", &none); }
        else rommCommand("console-0", nullptr);
        audio_.navigate();
        return true;
    }
    if (shown && storeHubPage() && (plugin_page_.plugin == store_hub::recomps_id || plugin_page_.plugin == store_hub::switch_id) && !plugin_page_.query.empty()) {
        // Back leaves a search first, then the page.
        plugin_page_.query.clear(); plugin_page_.search_open = false; closeKeyboard();
        const std::wstring none;
        recompsCommand("search", &none);
        plugin_page_.search_open = false;
        plugin_page_.focus = plugin_page_.next(1);
        audio_.navigate();
        return true;
    }
    if (shown && storeHubPage() && plugin_page_.plugin == store_hub::promos_id && store_hub_.filter.narrowed()) {
        // From a list of results to the shop's front.
        closeKeyboard();
        plugin_page_.query.clear(); plugin_page_.search_open = false;
        promosCommand("show-all");
        plugin_page_.focus = plugin_page_.firstTile();
        selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
        audio_.navigate();
        return true;
    }
    if (shown && storeHubPage() && plugin_page_.plugin == store_hub::plugins_id) return pluginShopBack();
    if (shown && !plugin_drawer_active_ && plugin_page_.back_command.empty() && !plugin_catalogue_.page.empty() && plugin_catalogue_.page == plugin_page_.plugin) {
        openPluginShop(); audio_.navigate(); // A plugin's own page, opened from the shop.
        return true;
    }
    if (shown && storeHubPage() && plugin_page_.dialog) { openStoreHub(store_hub::launchers_tab); audio_.navigate(); return true; }
    if (!shown || plugin_page_.back_command.empty()) return false;
    dropPluginCommand();
    closeKeyboard();
    pluginPageCommand(plugin_page_.back_command);
    audio_.navigate();
    return true;
}
void Launcher::openPluginPageSearch() {
    if (!pluginPageCanSearch()) return;
    plugin_page_.search_open = true;
    plugin_page_.focus = 0;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::pluginPageType(wchar_t character) {
    if (!pluginPageTyping() || character < L' ' || character == 127 || plugin_page_.query.size() >= plugin_ui::query_limit) return;
    plugin_page_.query += character;
    storeHubTyped();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::pluginPageErase() {
    if (!pluginPageTyping()) return;
    if (plugin_page_.query.empty()) { back(); return; }
    plugin_page_.query.pop_back();
    if (!plugin_page_.query.empty() && IS_HIGH_SURROGATE(plugin_page_.query.back())) plugin_page_.query.pop_back();
    storeHubTyped();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
// The page's own refresh period (Page::refresh): the opening command again, in the background:
// a row picked meanwhile goes first and the stale answer is dropped.
void Launcher::pollPluginPageRefresh() {
    const bool shown = plugin_drawer_active_ ? friends_open_ : screen_ == ScreenMode::plugin_page;
    if (!shown || !plugin_page_.refresh || !plugin_page_refresh_at_ || GetTickCount64() < plugin_page_refresh_at_) return;
    if (plugin_command_pending_ || plugin_refresh_pending_ || plugins_busy_ || keyboard_.open || plugin_page_.typing()) return;
    plugin_page_refresh_at_ = GetTickCount64() + plugin_page_.refresh * 1000ull;
    refreshPluginPage(true);
}
bool Launcher::refreshPluginPage(bool background) {
    if (screen_ != ScreenMode::plugin_page && !(friends_open_ && plugin_drawer_active_)) return false;
    if (storeHubPage()) { if (!background) storeHubReload(); return true; }
    if (const auto* plugin = plugins_.find(plugin_page_.plugin))
        for (const auto& c : plugin->manifest.contributions) if (c.id == plugin_page_action_) {
            auto action = plugins::Action{plugin_page_.plugin, c}; action.item.active_game = false;
            pluginAction(action, plugin_page_game_, true, nullptr, background); break;
        }
    return true;
}
void Launcher::pluginPageClick(float x, float y) {
    const auto view = drawerViewport();
    const plugin_ui::Layout layout{plugin_drawer_active_ ? friends_layout::drawer_width : view.width, view.height, plugin_drawer_active_, plugin_page_.dialogShape(), plugin_page_.showSearchBar()};
    if (plugin_page_.menu_open) {
        int mg = 0, mr = 0;
        if (layout.filterMenuHit(plugin_page_, x, y, mg, mr)) {
            plugin_page_.menu_group = mg;
            plugin_page_.menu_row = mr;
            pluginPageAccept();
            return;
        }
        plugin_page_.menu_open = false;
        if (layout.hitTopBar(plugin_page_, x, y) == plugin_ui::focus_filters) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const int bar = layout.hitTopBar(plugin_page_, x, y);
    if (bar == plugin_ui::focus_back) { if (plugin_drawer_active_) friendsBack(); else back(); return; }
    if (bar == plugin_ui::focus_filters) {
        plugin_page_.focus = plugin_ui::focus_filters;
        plugin_page_.menu_open = true;
        plugin_page_.menu_group = 0;
        plugin_page_.menu_row = 0;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (bar == plugin_ui::focus_search_btn) {
        plugin_page_.search_open = !plugin_page_.search_open || !plugin_page_.query.empty();
        plugin_page_.focus = plugin_page_.search_open ? 0 : plugin_page_.next(1);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (bar == plugin_ui::focus_refresh && plugin_page_.hasRefresh()) {
        audio_.context();
        plugin_page_.loading = true;
        const auto* owner = plugins_.find(plugin_page_.plugin);
        showNotification(NotificationKind::launch, owner ? owner->manifest.name.localized() : plugin_page_.title, tr(L"Odświeżanie sklepu…"));
        pluginPageCommand(plugin_page_.refresh_command);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (bar == plugin_ui::focus_settings && plugin_page_.has_settings) {
        audio_.context();
        openPluginSettings(plugin_page_.plugin);
        return;
    }
    if (storeTabClick(x, y)) return;
    if (layout.framed() && plugin_page_.showSearchBar() && !plugin_page_.query.empty() && layout.fieldClear().contains(x, y)) {
        plugin_page_.query.clear();
        plugin_page_.focus = 0;
        const std::wstring empty_q;
        pluginPageCommand(plugin_page_.rows.front().command, &empty_q);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!plugin_drawer_active_ && pluginRatingPress(x, y)) return;
    const auto hit = layout.hit(plugin_page_, x, y);
    if (hit >= 0 && plugin_page_.rows[static_cast<size_t>(hit)].rating >= 0) { // Beside the stars: nothing is given.
        plugin_page_.focus = hit; selected_ = static_cast<size_t>(hit);
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (hit >= 0) {
        const bool field = plugin_page_.rows[hit].input;
        plugin_page_.focus = hit;
        if (!plugin_drawer_active_) selected_ = static_cast<size_t>(hit);
        if (!field) pluginPageAccept();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
void Launcher::requestPluginPageArt() {
    if (plugin_page_.tiled) {
        requestStoreHubArt();
        if (plugin_drawer_active_) return;
        const auto view = drawerViewport();
        const plugin_ui::Layout layout{view.width, view.height, false, plugin_page_.dialogShape()};
        for (size_t i = 0; i < plugin_page_games_.size() && i < plugin_page_.rows.size(); ++i) {
            const auto& row = plugin_page_.rows[i];
            if (!row.tile || !row.image.empty() || row.artwork_name.empty() || !isGame(plugin_page_games_[i])) continue;
            const auto tile = layout.tile(plugin_page_, i);
            const bool visible = tile.bottom >= layout.top - 120 && tile.top <= layout.bottom() + 120;
            if (!visible) continue;
            const auto& game = plugin_page_games_[i];
            const bool own = !row.game_key.empty(); // In the library: the cover it has there.
            const auto key = own ? row.game_key : downloadArtTarget(game).key();
            if (!own) requestDownloadArt(game);
            else if (const auto* art = art_.find(key); !art || !art->cover) requestArt(game, CoverMessage::Kind::cover);
            if (const auto* art = art_.find(key); art && art->cover && i < cards_.size() && !renderer_.hasCover(i)) {
                renderer_.setCover(i, art->cover, art->focus, 400);
                cards_[i].cover_opacity = 1;
            }
        }
        return;
    }
    const auto view = drawerViewport();
    const plugin_ui::Layout layout{plugin_drawer_active_ ? friends_layout::drawer_width : view.width, view.height, plugin_drawer_active_, plugin_page_.dialogShape()};
    for (size_t i = 0; i < plugin_page_games_.size() && i < plugin_page_.rows.size(); ++i) {
        const auto& row = plugin_page_.rows[i];
        if ((row.game_key.empty() && row.download_id.empty()) || !isGame(plugin_page_games_[i])) continue;
        const bool visible = layout.rowTop(plugin_page_, i) + row.height() >= layout.top && layout.rowTop(plugin_page_, i) <= layout.bottom();
        if (!row.download_id.empty()) {
            const auto& game = plugin_page_games_[i];
            const auto key = downloadArtTarget(game).key();
            if (visible) requestDownloadArt(game);
            const auto* art = visible ? art_.find(key) : nullptr;
            if (plugin_drawer_active_) {
                renderer_.setPluginThumbnail(i, art ? art->cover : ImageBytes{}, art ? art->focus : CropFocus{});
                if (game_overlay_) game_overlay_->renderer().setPluginThumbnail(i, art ? art->cover : ImageBytes{}, art ? art->focus : CropFocus{});
            } else if (!visible) renderer_.releaseCover(i);
            else if (art && art->cover && i < cards_.size()) { renderer_.setCover(i, art->cover, art->focus); cards_[i].cover_opacity = 1; }
            continue;
        }
        if (plugin_drawer_active_) {
            if (game_overlay_) {
                if (!visible) game_overlay_->renderer().setPluginThumbnail(i, {}, {});
                else if (const auto* art = art_.find(row.game_key); art && art->cover)
                    game_overlay_->renderer().setPluginThumbnail(i, art->cover, art->focus);
            }
            if (!visible) renderer_.setPluginThumbnail(i, {}, {});
            else if (const auto* art = art_.find(row.game_key); art && art->cover) renderer_.setPluginThumbnail(i, art->cover, art->focus);
            else requestArt(plugin_page_games_[i], CoverMessage::Kind::cover);
            continue;
        }
        if (!visible) { renderer_.releaseCover(i); continue; }
        if (renderer_.hasCover(i)) continue;
        if (const auto* art = art_.find(row.game_key); art && art->cover) { renderer_.setCover(i, art->cover, art->focus); cards_[i].cover_opacity = 1; }
        else requestArt(plugin_page_games_[i], CoverMessage::Kind::cover);
    }
}
