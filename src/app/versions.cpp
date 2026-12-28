#include "launcher.hpp"
#include "../library/search.hpp"
#include <algorithm>
#include <set>

void Launcher::indexVersions() {
    const auto& links = library_state_.merged_games;
    versions_ = settings_.merge_versions || !links.empty() ? versions::Index(public_library_, true, links, settings_.merge_versions, settings_.split_games) : versions::Index{};
}

namespace {
// Words of a folded title that say which game it is (not "the", "of", a lone letter).
std::set<std::wstring> titleWords(const std::wstring& title) {
    static const std::set<std::wstring> common{L"the", L"of", L"and", L"a", L"an", L"in", L"to", L"for", L"on", L"edition", L"hd", L"remastered", L"deluxe"};
    std::set<std::wstring> words;
    std::wstring word;
    const auto flush = [&] {
        if (!word.empty() && (word.size() > 1 || iswdigit(word[0])) && !common.contains(word)) words.insert(word);
        word.clear();
    };
    for (const auto ch : foldGameTitle(title)) { if (ch == L' ') flush(); else word += ch; }
    flush();
    return words;
}
}

void Launcher::openMergeDialog(const Game& game) {
    if (!profileMay(profiles::Action::game_properties)) return;
    if (!versions::linkable(game) || game.visibility != GameVisibility::public_game) return;
    auto& ui = library_dialog_;
    ui = {}; ui.open = true; ui.page = library_manager_ui::Page::merge; ui.account = account_; ui.game = game;
    ui.focus = 0;
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu();
    rebuildCollectionDialog(); audio_.drawer();
}

// The merge page's rows: Rozłącz (a game the player joined), Rozdziel (copies joined by themselves), then the games to join it to: with a query its
// matches, else those sharing a word of its title, the most shared first.
void Launcher::rebuildMergeRows() {
    auto& ui = library_dialog_;
    const auto key = gameKey(ui.game);
    ui.title = tr(L"Połącz z inną grą") + (L" · " + ui.game.name);
    std::set<std::string> group{key};
    if (const auto* copies = versions_.find(ui.game)) for (const auto& copy : *copies) group.insert(gameKey(copy));
    const auto& links = library_state_.merged_games;
    const bool joined = links.contains(key) || std::any_of(links.begin(), links.end(), [&](const auto& link) { return link.second == key; });
    if (joined && versions_.linked(ui.game)) {
        std::wstring others;
        if (const auto* copies = versions_.find(ui.game))
            for (const auto& copy : *copies) if (gameKey(copy) != key) others += (others.empty() ? L"" : L" · ") + copy.name;
        ui.rows.push_back({tr(L"Rozłącz gry"), tr(L"Połączona z: ") + others, "@unmerge"});
    }
    // Copies Launchme joined by itself: each can be taken out for good (Połącz z inną grą… brings it back).
    if (const auto* copies = versions_.find(ui.game); copies && !joined)
        for (const auto& copy : *copies) {
            const auto other = gameKey(copy);
            if (other == key || links.contains(other) || std::any_of(links.begin(), links.end(), [&](const auto& link) { return link.second == other; })) continue;
            ui.rows.push_back({tr(L"Rozdziel: ") + copy.name,
                               (versions::emulatedCopy(copy) ? effectiveConsolePlatform(copy) + L" · " + sourceName(copy.source) : std::wstring(sourceName(copy.source))) + L" · " + tr(L"to inna gra, osobny kafel"),
                               "@split:" + other});
        }
    const auto own = titleWords(ui.game.name);
    const auto query = foldGameTitle(ui.input);
    struct Candidate { int score; const Game* game; };
    std::vector<Candidate> found;
    std::set<std::string> seen;
    for (const auto& game : public_library_) {
        const auto other = gameKey(game);
        if (!versions::linkable(game) || group.contains(other) || !seen.insert(other).second) continue;
        int score = 0;
        for (const auto& word : titleWords(game.name)) score += own.contains(word);
        if (!query.empty()) { if (!titleMatch(foldGameTitle(game.name), query)) continue; }
        else if (score == 0) continue;
        found.push_back({score, &game});
    }
    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        if (a.score != b.score) return a.score > b.score;
        return compareTitles(a.game->name, b.game->name) < 0;
    });
    if (found.size() > 200) found.resize(200);
    for (const auto& [score, game] : found) {
        std::wstring where = versions::emulatedCopy(*game) ? effectiveConsolePlatform(*game) + L" · " + sourceName(game->source) : std::wstring(sourceName(game->source));
        if (versions_.find(*game)) where += L" · " + std::wstring(tr(L"ma już inne wersje"));
        ui.rows.push_back({game->name, std::move(where), gameKey(*game)});
    }
}

void Launcher::mergeDialogAccept(const std::string& other) {
    auto& ui = library_dialog_;
    if (!library_state_readable_) return;
    const auto key = gameKey(ui.game);
    if (other == "@unmerge") library_state_.merged_games = versions::unlinked(library_state_.merged_games, key);
    else if (other.starts_with("@split:")) {
        settings_.split_games.insert(other.substr(7));
        settings_dirty_ = true; saveSettings();
        showNotification(NotificationKind::launch, tr(L"Rozdzielono gry"), ui.game.name);
    } else {
        const auto found = std::find_if(public_library_.begin(), public_library_.end(), [&](const Game& game) { return gameKey(game) == other; });
        if (found == public_library_.end()) return;
        library_state_.merged_games = versions::linked(library_state_.merged_games, key, other);
        if (settings_.split_games.erase(key) + settings_.split_games.erase(other)) { settings_dirty_ = true; saveSettings(); }
        showNotification(NotificationKind::launch, tr(L"Połączono gry"), ui.game.name + L" + " + found->name);
    }
    ui = {}; mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    versionsChanged();
}

// After a join or Rozłącz: the tiles regroup (buildShelves indexes the versions again), Szczegóły too.
void Launcher::versionsChanged() {
    library_state_dirty_ = true;
    refreshRecentGames();
    // refreshRecentGames already rebuilds the active library. Keep an open details page intact.
    InvalidateRect(hwnd_, nullptr, FALSE);
}
int Launcher::versionsDetailAction() const {
    const auto* group = screen_ == ScreenMode::details && !cards_.empty() ? versions_.find(cards_[0].game) : nullptr;
    return group && group->size() > 1 ?
        std::max({1, identifyDetailAction(), favoriteDetailAction(), collectionsDetailAction()}) + 1 : -2;
}
void Launcher::openVersions(const Game& game, bool launch) {
    const auto* group = versions_.find(game);
    if (!group || group->size() < 2) return;
    auto& ui = library_dialog_;
    ui = {}; ui.open = true; ui.page = library_manager_ui::Page::versions;
    ui.account = account_; ui.game = game; ui.title = tr(L"Wybierz wersję") + (L" · " + game.name); ui.launch_version = launch;
    // Re-resolve by identity so progress-only updates cannot leave stale launch actions in the picker.
    for (const auto& copy : *group)
        if (const auto it = std::find_if(public_library_.begin(), public_library_.end(), [&](const Game& g) { return gameKey(g) == gameKey(copy); }); it != public_library_.end()) ui.versions.push_back(*it);
    if (ui.versions.size() < 2) { ui = {}; return; }
    ui.collection = versions_.by_game.at(gameKey(game));
    // The last pick is always remembered (it becomes the tile's); the focus starts on it, else on the copy shown.
    ui.remember = true;
    const auto preferred = library_state_.preferred_versions.find(ui.collection);
    const auto start = preferred != library_state_.preferred_versions.end() ? preferred->second : gameKey(game);
    for (size_t i = 0; i < ui.versions.size(); ++i) if (gameKey(ui.versions[i]) == start) ui.focus = static_cast<int>(i);
    for (const auto& copy : ui.versions) {
        Game tile; tile.source = copy.source;
        if (versions::emulatedCopy(copy)) { tile.kind = GameKind::platform; tile.platform = effectiveConsolePlatform(copy); } // Its console's logo.
        else tile.kind = GameKind::pc_platform;
        requestArt(tile, CoverMessage::Kind::badge);
    }
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::chooseVersion() {
    auto& ui = library_dialog_;
    if (ui.focus == -1) { collectionDialogBack(); return; }
    if (ui.focus < 0 || ui.focus >= static_cast<int>(ui.versions.size())) return;
    auto game = ui.versions[ui.focus];
    const auto current = std::find_if(public_library_.begin(), public_library_.end(), [&](const Game& item) { return gameKey(item) == gameKey(game); });
    if (current == public_library_.end()) { collectionDialogBack(); return; }
    game = *current;
    const bool launch = ui.launch_version;
    const auto group = ui.collection;
    bool switched = false;
    if (ui.remember && game.visibility == GameVisibility::public_game) {
        const auto old = library_state_.preferred_versions.find(group);
        switched = old == library_state_.preferred_versions.end() || old->second != gameKey(game);
        library_state_.preferred_versions[group] = gameKey(game); library_state_dirty_ = true; saveLibraryPreferences();
    }
    ui = {}; mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    // The tile (shelves, grids, search, the desktop's cards) shows the chosen copy from now on.
    if (switched && screen_ != ScreenMode::details) { buildShelves(); rebuildCards(true); }
    if (launch) launchGame(game);
    else if (screen_ == ScreenMode::details) {
        if (switched) buildShelves(); // Back from Szczegóły finds the tile switched.
        suspendDetails(); game.version_group = group;
        if (const auto pref = library_state_.preferred_versions.find(group); pref != library_state_.preferred_versions.end()) game.version_chosen = pref->second == gameKey(game);
        detail_games_ = {game}; detail_version_selected_ = true;
        details_ = {}; details_requested_ = false; detail_action_ = 0;
        rebuildCards(false); requestDetails();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
