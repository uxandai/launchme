// Profil → Dawniej grane (src/library/past_games.hpp): the records of played games are kept up while the games
// are here; those whose game is gone open its page again, with its play time and achievements.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"

#include <algorithm>

namespace {
std::filesystem::path pastFile() { return profileDirectory() / L"past-games.json"; }
}

void Launcher::loadPastGames() {
    if (past_games_loaded_) return;
    past_games_ = past_games::parse(file_io::readText(pastFile(), 8 * 1024 * 1024));
    past_games_loaded_ = true;
}

void Launcher::savePastGames() { atomic_file::write(pastFile(), past_games::format(past_games_)); }

// Every game the scans found, the hidden and private ones too: none of those is "gone".
void Launcher::eachKnownGame(const std::function<void(const Game&)>& visit) const {
    for (const auto* list : {&public_library_, &installed_library_, &uninstalled_library_, &store_library_, &store_private_library_, &pc_library_,
                             &custom_library_, &rom_library_, &drm_library_, &itch_library_, &shortcut_library_, &private_category_.games})
        for (const auto& game : *list) visit(game);
}

// The library has settled: what was played is written down, what the player hid is forgotten.
void Launcher::notePastGames() {
    if (currentProfile().kind == profiles::Kind::child) return; // Their library is a part of it: nothing is gone.
    loadPastGames();
    auto next = past_games_;
    for (const auto& game : public_library_) {
        const auto key = gameKey(game);
        if (game.visibility != GameVisibility::public_game || locallyHidden(game)) { next.erase(key); continue; }
        if (!isGame(game) || (!game.last_played && !gamePlaytime(game).value_or(0))) continue;
        if (auto record = past_games::record(game, gamePlaytime(game).value_or(0)); record && (next.size() < past_games::max_records || next.contains(key))) next[key] = std::move(*record);
    }
    for (const auto& game : private_category_.games) next.erase(gameKey(game));
    for (const auto& [key, name] : library_state_.excluded_games) { (void)name; next.erase(key); }
    if (next == past_games_) return;
    past_games_ = std::move(next);
    savePastGames();
}

std::vector<Game> Launcher::pastGames() const {
    if (past_games_.empty() || scanning_ || currentProfile().kind == profiles::Kind::child) return {};
    std::set<std::string> present;
    std::set<std::wstring> names;
    std::set<GameSource> stores;
    eachKnownGame([&](const Game& game) { present.insert(gameKey(game)); names.insert(past_games::foldName(game.name)); stores.insert(game.source); });
    auto games = past_games::gone(past_games_, present, names);
    // A store with no games at all is signed out or switched off, or was not read yet: its games are not gone.
    std::erase_if(games, [&](const Game& game) { return !localFileGame(game.source) && !stores.contains(game.source); });
    return games;
}

void Launcher::forgetPastGame(const Game& game) {
    const auto key = gameKey(game);
    const auto found = past_games_.find(key);
    if (found == past_games_.end()) return;
    const auto record = found->second;
    past_games_.erase(found);
    savePastGames();
    dismissMenu();
    if (screen_ == ScreenMode::details && !detail_games_.empty() && gameKey(detail_games_[0]) == key) back();
    if (profile_.open) rebuildProfile();
    showUndo(tr(L"Zapomniano grę"), record.name, [this, key, record] {
        past_games_[key] = record;
        savePastGames();
        if (profile_.open) rebuildProfile();
    });
}
