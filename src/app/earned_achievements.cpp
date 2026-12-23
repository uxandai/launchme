// Launchme's lasting copy of earned achievements (src/library/earned_achievements.hpp) in the
// running launcher: opened on a worker at the start; every list a store, a plugin, a local save or
// a helper gives goes through keepEarned() before it is shown or counted; Steam's own files are
// looked at once after the start and after each game, so the copy knows them before a store can
// forget them.
#include "launcher.hpp"
#include "../library/earned_achievements.hpp"
#include "../library/steam.hpp"
#include "../library/steam_accounts.hpp"

namespace {
constexpr uint64_t first_look_ms = 30000;             // After the start, once nothing else is read.
constexpr auto steam_settle = std::chrono::seconds(5); // Steam writes the unlocks as a game exits.
}

std::string Launcher::earnedGame(const Game& game) const { return steamArtwork(game) && game.app_id ? earned::steamGame(game.app_id) : gameKey(game); }

// Whose achievements a game's are: the signed-in account's of its store, nobody's for the rest.
std::string Launcher::earnedAccount(const Game& game) const {
    if (steamArtwork(game) && game.app_id) return account_ ? std::to_string(account_) : std::string{};
    if (game.source == GameSource::gog) return gog_state_.account;
    if (game.source == GameSource::epic) return epic_state_.account;
    if (game.source == GameSource::xbox) return xbox_state_.account;
    return {};
}

void Launcher::openEarnedAchievements() {
    earned::book().show(settings_.keep_achievements);
    work_.start([folder = profileDirectory()] {
        earned::book().open(folder / L"earned-achievements.tsv", [&](earned::Book& book) {
            // The first time: what the profile's history had seen. Steam's only when one account uses this computer.
            const auto users = steam_accounts::loginUsers(findSteamRoot());
            earned::seedFromHistory(book, achievement_history::load(folder / L"achievement-history.json"), users.size() == 1 ? users[0].steam_id : 0);
        });
        earned::book().save();
    });
}

uint32_t Launcher::keepEarned(const std::string& key, const std::string& game, const std::string& account, SteamAchievements& list) {
    if (game.empty()) return 0;
    auto& book = earned::book();
    if (book.learn(game, account, list) && runtime_started_) work_.start([] { earned::book().save(); });
    const auto kept = book.apply(game, account, list);
    if (!list.items.empty() || !list.total) return kept;
    // The store has no list at all any more: the names and pictures the history kept.
    loadProfileData();
    const auto known = book.of(game, account);
    for (const auto& item : history_.unlocks) {
        if (item.game != key || !known.contains(item.id)) continue;
        SteamAchievement one;
        one.id = item.id; one.name = item.name; one.description = item.description; one.icon = item.icon;
        one.achieved = one.kept = true; one.unlocked_at = item.at; one.global_percent = item.rarity;
        list.items.push_back(std::move(one));
    }
    list.complete = list.items.size() >= list.total;
    return static_cast<uint32_t>(list.items.size());
}

uint32_t Launcher::keepEarned(const Game& game, SteamAchievements& list) { return keepEarned(gameKey(game), earnedGame(game), earnedAccount(game), list); }

// Steam's files of the whole library, once per account a while after the start; unchanged ones are not read.
void Launcher::tickEarnedAchievements() {
    if (!runtime_started_ || !account_ || earned_looked_ == account_ || scanning_ || anyActiveSession() ||
        GetTickCount64() - game_index_started_ < first_look_ms) return;
    std::vector<uint32_t> apps;
    for (const auto& game : public_library_)
        if (steamArtwork(game) && game.app_id && game.kind == GameKind::steam) apps.push_back(game.app_id);
    if (apps.empty()) return;
    earned_looked_ = account_;
    work_.start([apps = std::move(apps), account = account_, alive = alive_] {
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
        earned::learnSteam(earned::book(), findSteamRoot(), account, apps, [&] { return !alive->load(); });
        earned::book().save();
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
    });
}

void Launcher::earnedSessionEnded(const Game& game) {
    if (!runtime_started_ || game.visibility != GameVisibility::public_game) return;
    if (!steamArtwork(game) || !game.app_id) { requestLocalAchievements(game, true); return; } // Its answer comes through keepEarned.
    if (!account_) return;
    work_.start([app = game.app_id, account = account_, alive = alive_] {
        for (auto waited = std::chrono::milliseconds(0); waited < steam_settle && alive->load(); waited += std::chrono::milliseconds(100))
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!alive->load()) return;
        earned::learnSteam(earned::book(), findSteamRoot(), account, {app}, {});
        earned::book().save();
    });
}

void Launcher::showKeptAchievements(bool on) {
    settings_.keep_achievements = on;
    earned::book().show(on);
    // Lists read with the other answer are asked for again.
    local_achievements_.clear(); plugin_achievements_.clear(); plugin_achievements_focus_.clear();
    desktop_details_key_.clear();
    // The counts beside the games.
    std::vector<std::string> steam;
    for (const auto& game : public_library_) if (steamArtwork(game) && game.app_id) steam.push_back(gameKey(game));
    gameIndexTouch(std::move(steam));
}
