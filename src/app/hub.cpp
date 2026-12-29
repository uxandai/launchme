// The Blades home (src/ui/hub_layout.hpp, hub_renderer.cpp). The categories are the blades: LB and RB, Page Up and Down
// or a click go between them. The home is in the middle, with the recent games and the places' tiles under them
// (src/app/places.cpp); the categories are at its left, the friends, the player and the settings at its right (blade_pages.cpp). A
// console's, a store's or a collection's tile opens a further blade with its games (home_inside.cpp), and Back closes it.
#include "launcher.hpp"
#include "../ui/drawer_clock.hpp"
#include "../ui/ui_motion.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

using Kind = hub_layout::Kind;

bool Launcher::bladesActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::blades && screen_ == ScreenMode::shelves && !desktop_mode_;
}

// A console's games stand on a blade of their own, right after the one with its tile.
std::vector<Launcher::Blade> Launcher::blades() const {
    std::vector<Blade> list;
    for (size_t i = categories_.size(); i-- > 0;) { // The first category stands the nearest the home.
        const auto& category = categories_[i];
        const bool opened = homeInsideOpen() && category.id == home_inside_.category;
        if (opened) list.push_back({category.id, home_inside_.title, i, true});
        list.push_back({opened ? category.id + "/inside" : category.id, i ? category.title : std::wstring(tr(L"Gry")), i, false});
    }
    for (const auto page : bladePages()) {
        if (page == places::Page::friends) list.push_back({"page/friends", tr(L"Znajomi"), 0, false, page});
        else if (page == places::Page::profile) list.push_back({"page/profile", tr(L"Profil"), 0, false, page});
        else list.push_back({"page/settings", tr(L"Ustawienia"), 0, false, page});
    }
    return list;
}
std::vector<places::Page> Launcher::bladePages() const {
    std::vector<places::Page> pages;
    if (profileAllows(profiles::Action::friends)) pages.push_back(places::Page::friends);
    pages.push_back(places::Page::profile);
    pages.push_back(places::Page::settings);
    return pages;
}
int Launcher::bladeIndex() const {
    if (categories_.empty()) return 0;
    const size_t shown = blade_page_ == places::Page::home ? std::min(category_, categories_.size() - 1) : 0;
    int at = static_cast<int>(categories_.size() - 1 - shown);
    for (size_t i = shown; homeInsideOpen() && i < categories_.size(); ++i) if (categories_[i].id == home_inside_.category) ++at; // The one with its tile, further left.
    if (blade_page_ == places::Page::home) return at;
    const auto pages = bladePages();
    return at + 1 + static_cast<int>(std::find(pages.begin(), pages.end(), blade_page_) - pages.begin());
}
blade_layout::Layout Launcher::bladeLayout() const {
    const auto view = renderer_.viewport();
    return {view.width, view.height, static_cast<int>(categories_.size() + bladePages().size()) + (homeInsideOpen() ? 1 : 0), bladeIndex(),
            static_cast<blade_layout::Shape>(settings_.blade_shape)};
}
hub_layout::Layout Launcher::hubLayout() const {
    const auto blade = bladeLayout();
    hub_layout::Layout layout{blade.width, blade.height, blade.left(), blade.right()};
    layout.art = static_cast<hub_layout::Art>(settings_.blades_art);
    if (bladePageOpen()) layout.kind = Kind::board;
    else if (category_ && category_ < categories_.size()) {
        const auto& games = categories_[category_].games;
        const auto first = std::find_if(games.begin(), games.end(), [](const Game& game) { return game.kind != GameKind::back; });
        layout.kind = first != games.end() && isGame(*first) && !logoTile(*first) && !appEntry(*first) ? Kind::posters : Kind::tiles;
    }
    layout.count = layout.kind == Kind::games_and_places || layout.kind == Kind::board ? places_.size() : cards_.size();
    return layout;
}

void Launcher::hubTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const auto layout = hubLayout();
    if (layout.kind == Kind::games_and_places || layout.kind == Kind::board) layout.row(index, selected_, x, y, size, aspect);
    else layout.cell(index, layout.scroll(selected_), x, y, size, aspect);
    delay = static_cast<float>(std::min<size_t>(index, 8)) * 0.025f;
}
// The collections, one tile each: their own rows stay behind the tiles (and as the library's tabs). A plugin's lists
// (Backlog) are tiles of their own page, not among the player's collections.
void Launcher::foldCollections() {
    std::unordered_map<std::string, std::string> pages; // A collection's page.
    for (const auto& collection : settings_collections_)
        pages.emplace(collection.id, pluginCollection(collection) ? "lists:" + collection.id.substr(7, collection.id.find('/') - 7) : std::string("collections"));
    std::unordered_map<std::string, size_t> rows, at;
    for (size_t i = 1; i < categories_.size(); ++i) if (const auto page = pages.find(categories_[i].id); page != pages.end()) ++rows[page->second];
    std::vector<Category> kept;
    for (size_t i = 0; i < categories_.size(); ++i) {
        auto& category = categories_[i];
        const auto page = pages.find(category.id);
        if (!i || page == pages.end() || rows[page->second] < 2) { kept.push_back(std::move(category)); continue; }
        if (std::none_of(category.games.begin(), category.games.end(), [](const Game& game) { return isGame(game); })) continue;
        auto folded = at.find(page->second);
        if (folded == at.end()) {
            Category one{page->second == "collections" ? std::wstring(tr(L"Kolekcje")) : pluginCollectionOwner(category.id)};
            one.id = page->second;
            folded = at.emplace(page->second, kept.size()).first;
            kept.push_back(std::move(one));
        }
        Game tile;
        tile.kind = GameKind::category;
        tile.name = category.title;
        tile.source_id = category.id;
        kept[folded->second].games.push_back(std::move(tile));
        library_categories_.push_back(std::move(category));
    }
    categories_ = std::move(kept);
}
void Launcher::bindCollectionTile(size_t index) {
    const auto* category = findCategory(cards_[index].game.source_id);
    if (!category) return;
    int slot = 0;
    for (const auto& game : category->games) {
        if (slot == 4) break;
        if (!isGame(game)) continue;
        if (const auto* found = art_.find(gameKey(game)); found && found->cover) renderer_.setTileThumbnail(index, slot, found->cover, found->focus);
        else requestArt(game, CoverMessage::Kind::cover);
        ++slot;
    }
}

// The cards on the screen: the first and one past the last.
std::pair<size_t, size_t> Launcher::hubVisible() const {
    const auto layout = hubLayout();
    if (layout.kind == Kind::games_and_places || layout.kind == Kind::board) return {selected_ > 1 ? selected_ - 1 : 0, std::min(cards_.size(), selected_ + static_cast<size_t>(layout.room() / (layout.poster() + layout.gap)) + 2)};
    const auto across = static_cast<size_t>(layout.columns());
    const auto first_row = static_cast<size_t>(layout.scroll(selected_) / layout.rowStep()), rows = static_cast<size_t>((layout.bottom() - layout.top()) / layout.rowStep()) + 2;
    return {std::min(cards_.size(), first_row * across), std::min(cards_.size(), (first_row + rows) * across)};
}

// ---- Going around ---------------------------------------------------------------------------------

bool Launcher::placesFocused() const { return bladesActive() && category_ == 0 && place_focus_ >= 0 && place_focus_ < static_cast<int>(places_.size()); }
void Launcher::placeFocus(int index) {
    const int next = index >= 0 && index < static_cast<int>(places_.size()) ? index : -1;
    if (next == place_focus_ || (next < 0 && bladePageOpen())) return; // A page of tiles has nothing else to focus.
    place_focus_ = next;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::hubHorizontal(int amount) {
    if (!bladesActive() || !amount) return false;
    dismissMenu();
    if (placesFocused()) {
        const auto cells = hubLayout().grid().cells(places_.size());
        const int next = places::move(cells, place_focus_, amount, 0);
        if (next == place_focus_) { navigationBoundary(); return true; }
        placeFocus(next);
        audio_.navigate();
        return true;
    }
    if (cards_.empty()) { navigationBoundary(); return true; }
    const auto layout = hubLayout();
    const auto across = static_cast<size_t>(layout.columns());
    const bool grid = layout.kind != Kind::games_and_places;
    if (amount < 0 ? selected_ == 0 || (grid && selected_ % across == 0) : selected_ + 1 >= cards_.size() || (grid && selected_ % across + 1 == across)) { navigationBoundary(); return true; }
    focusCard(selected_ + static_cast<size_t>(amount < 0 ? -1 : 1));
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// The first blade: the games, the tiles in two rows, the bar at the foot. A grid: its rows, then the bar.
void Launcher::hubVertical(int amount) {
    if (!amount) return;
    if (category_ == 0) {
        if (!placesFocused()) {
            if (amount < 0) { navigationBoundary(); return; }
            if (places_.empty()) { openQuick(); return; }
            const auto cells = hubLayout().grid().cells(places_.size());
            int best = 0; // The tile under the game.
            for (size_t i = 1; i < cells.size(); ++i)
                if (cells[i].top < cells[0].top + 4 && cells[i].left <= cells[0].left + 4) best = static_cast<int>(i);
            placeFocus(place_last_ >= 0 && place_last_ < static_cast<int>(cells.size()) && cells[static_cast<size_t>(place_last_)].top < cells[0].top + 4 ? place_last_ : best);
        } else {
            const auto cells = hubLayout().grid().cells(places_.size());
            const int next = places::move(cells, place_focus_, 0, amount);
            if (next == place_focus_) { openQuick(); return; }
            if (next < 0 && bladePageOpen()) { navigationBoundary(); return; }
            place_last_ = place_focus_;
            placeFocus(next);
        }
        audio_.navigate();
        return;
    }
    if (cards_.empty()) { if (amount > 0) openQuick(); else navigationBoundary(); return; }
    const auto across = static_cast<size_t>(hubLayout().columns());
    if (amount < 0) {
        if (selected_ < across) { navigationBoundary(); return; }
        focusCard(selected_ - across);
    } else {
        if (selected_ / across == (cards_.size() - 1) / across) { openQuick(); return; }
        focusCard(std::min(cards_.size() - 1, selected_ + across));
    }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// LB, RB, Page Up and Down: a blade further or back.
bool Launcher::hubPage(int amount) {
    if (!bladesActive() || !amount) return false;
    bladeOpen(bladeIndex() + (amount < 0 ? -1 : 1));
    return true;
}
void Launcher::bladeOpen(int index) {
    const auto list = blades();
    if (pending_launch_ || friends_open_ || category_menu_open_ || quick_open_ || index < 0 || index >= static_cast<int>(list.size()) || index == bladeIndex()) { navigationBoundary(); return; }
    dismissMenu();
    place_focus_ = -1;
    const auto to = list[static_cast<size_t>(index)];
    if (to.parent) { homeInsideLeave(); audio_.navigate(); return; }
    audio_.navigate();
    if (to.page == places::Page::home) { showCategory(to.category); return; }
    if (category_ || homeInsideOpen()) showCategory(0);
    blade_page_ = to.page;
    place_last_ = -1;
    if (to.page == places::Page::friends && runtime_started_ && !friends_open_ && (friends_.friends.empty() || GetTickCount64() - blade_friends_at_ > 60000)) {
        blade_friends_at_ = GetTickCount64();
        loadFriends();
    }
    refreshPlaces(true);
    place_focus_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Back, one step at a time: the tiles, a console's blade (home_inside.cpp), another blade.
bool Launcher::hubBack() {
    if (!bladesActive()) return false;
    if (placesFocused() && !bladePageOpen()) { place_last_ = place_focus_; placeFocus(-1); audio_.navigate(); return true; }
    if (category_ == 0 && !bladePageOpen()) return false;
    showCategory(0);
    audio_.navigate();
    return true;
}

bool Launcher::hubClick(float x, float y) {
    if (!bladesActive() || quick_open_ || friends_open_ || category_menu_open_ || pending_launch_) return false;
    if (const int blade = bladeLayout().hit(x, y); blade >= 0) { bladeOpen(blade); return true; }
    if (category_ == 0) {
        const auto cells = hubLayout().grid().cells(places_.size());
        if (const int place = places::hit(cells, x, y); place >= 0) { placeFocus(place); placeRun(places_[static_cast<size_t>(place)]); return true; }
        if (bladePageOpen()) return true;
        placeFocus(-1); // The games take the focus back.
    }
    return false;
}
bool Launcher::hubHover(float x, float y) {
    if (!bladesActive() || category_ != 0 || quick_open_ || friends_open_ || menu_open_) return false;
    const int place = places::hit(hubLayout().grid().cells(places_.size()), x, y);
    if (place < 0) return bladePageOpen();
    placeFocus(place);
    return true;
}

// ---- The blades' motion ---------------------------------------------------------------------------

// Where each blade's edge stands now. A blade that opens uncovers its page: the one it replaces is drawn aside over it,
// from the far side of the screen to its place among the tabs.
bool Launcher::tickBlades(float dt) {
    if (!bladesActive()) { blade_motion_ = {}; return false; }
    auto& motion = blade_motion_;
    const auto list = blades();
    const auto layout = bladeLayout();
    std::vector<BladeMotion::Tab> tabs;
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        const auto& blade = list[static_cast<size_t>(i)];
        BladeMotion::Tab tab{blade.key, blade.title, blade.category, i < layout.current, layout.shown(i), 0, 0, blade.page};
        tab.to = i == layout.current ? layout.width + 60 : layout.shown(i) ? layout.base(i) : tab.left ? -60.0f : layout.width + 60;
        tab.from = tab.to;
        tabs.push_back(std::move(tab));
    }
    const std::string open = layout.current < static_cast<int>(list.size()) ? list[static_cast<size_t>(layout.current)].key : std::string{};
    const auto same = [&] {
        return motion.width == layout.width && motion.tabs.size() == tabs.size() && motion.open == open &&
            std::equal(tabs.begin(), tabs.end(), motion.tabs.begin(), [](const auto& a, const auto& b) { return a.key == b.key; });
    };
    if (motion.tabs.empty() || motion.width != layout.width || settings_.less_motion) motion = {std::move(tabs), {}, open, layout.width, 1};
    else if (!same()) {
        const auto was = std::exchange(motion.tabs, {});
        const auto at = [&](const std::string& key) { return std::find_if(was.begin(), was.end(), [&](const auto& tab) { return tab.key == key; }); };
        const auto now = [&](const std::string& key) { return static_cast<int>(std::find_if(tabs.begin(), tabs.end(), [&](const auto& tab) { return tab.key == key; }) - tabs.begin()); };
        for (auto& tab : tabs) {
            const auto old = at(tab.key);
            if (old != was.end() && old->key != motion.open && old->left == tab.left) tab.from = motion.x(*old);
            else if (tab.key == motion.open) tab.from = tab.left ? layout.width + 60 : -60.0f; // The page that closes, across the screen.
            else tab.from = tab.left ? -60.0f : layout.width + 60;
        }
        motion.leaving.reset(); // A console's blade that is gone: out to the right.
        if (now(motion.open) == static_cast<int>(tabs.size()))
            if (const auto old = at(motion.open); old != was.end()) { motion.leaving = *old; motion.leaving->left = false; motion.leaving->shown = true; motion.leaving->from = -60; motion.leaving->to = layout.width + 60; }
        motion.tabs = std::move(tabs); motion.open = open; motion.progress = 0;
    } else for (size_t i = 0; i < tabs.size(); ++i) { motion.tabs[i].title = tabs[i].title; motion.tabs[i].category = tabs[i].category; }
    if (motion.progress >= 1) return false;
    motion.progress = std::min(1.0f, motion.progress + ui_motion::part(dt, 0.34f));
    if (motion.progress >= 1) motion.leaving.reset();
    return true;
}
float Launcher::BladeMotion::x(const Tab& tab) const {
    // Crisp exponential deceleration: fast decisive glide with a silky settle.
    const float p = std::clamp(progress, 0.0f, 1.0f);
    constexpr float norm = 1.0f / (1.0f - 0.001953125f); // 1 / (1 - 2^-9)
    const float t = p >= 1.0f ? 1.0f : (1.0f - std::pow(2.0f, -9.0f * p)) * norm;
    return tab.from + (tab.to - tab.from) * t;
}

void Launcher::hubContext(ViewContext& context) {
    if (!bladesActive()) return;
    context.hub = true;
    context.hub_page = hubLayout();
    context.blade_shape = static_cast<blade_layout::Shape>(settings_.blade_shape);
    context.hub_tabs = settings_.blades_categories;
    context.home_clock = drawer_clock::time(local_time_(), i18n::localeName());
    clock_minute_ = drawer_clock::minute(local_time_());
    if (category_ == 0) { context.places = places_; context.place_focus = placesFocused() && !quick_open_ ? place_focus_ : -1; }
    const auto layout = bladeLayout();
    const auto icon = [&](size_t category, places::Page page) -> wchar_t {
        namespace glyph = desktop_ui::glyph;
        if (page != places::Page::home) return page == places::Page::friends ? glyph::people : page == places::Page::profile ? glyph::profile : glyph::settings;
        if (!category || category >= categories_.size()) return glyph::game;
        if (const auto known = categoryGlyph(category)) return known;
        const auto& id = categories_[category].id;
        return id == "collections" ? glyph::folder : id == "launchers" ? glyph::shop : id == "updated" ? glyph::refresh : id == "private" ? glyph::hide : glyph::library;
    };
    const auto add = [&](const BladeMotion::Tab& tab) {
        const float x = blade_motion_.x(tab);
        if (x < -58 || x > layout.width + 58) return;
        context.blades.push_back({tab.title, icon(tab.category, tab.page), x, tab.left});
    };
    // The nearest the page first: each further one lies over it... at both sides.
    const auto& tabs = blade_motion_.tabs;
    for (int i = layout.current - 1; i >= 0; --i) if (i < static_cast<int>(tabs.size())) add(tabs[static_cast<size_t>(i)]);
    for (int i = layout.current + 1; i < static_cast<int>(tabs.size()); ++i) add(tabs[static_cast<size_t>(i)]);
    if (blade_motion_.leaving) add(*blade_motion_.leaving);
    const auto list = blades();
    if (layout.current < static_cast<int>(list.size())) context.blade_title = list[static_cast<size_t>(layout.current)].title;
    context.blade_back = layout.current > 0; context.blade_next = layout.current + 1 < layout.count;
    context.hints_inset = std::max(0.0f, layout.right() - 72);
}
