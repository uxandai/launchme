#pragma once
#include "../model/game.hpp"
#include <map>
#include <set>
#include <vector>

namespace versions {
// Conservative matching: case, whitespace and trademark marks only. Editions, remasters and
// sequels keep their identities; emulated copies (a ROM with its console) join the same title
// only with `emulated`. Besides the title, entries starting the very same .exe (same
// visibility) join one group whatever their names.
std::string identity(const Game& game, bool emulated = false);
// A ROM or a Steam shortcut of a console's game (not a PC program).
bool emulatedCopy(const Game& game);
// A game the player can join to another by hand (Połącz z inną grą…): a game of its own, not a store's offer.
bool linkable(const Game& game);
// The player's own joins (Połącz z inną grą…): gameKey -> the gameKey it was joined to.
using Links = std::map<std::string, std::string>;
// What `links` holds once `key` leaves its group: its own joins go; the games joined to it stay together.
Links unlinked(Links links, const std::string& key);
// `links` with `key` and `other` (and the games already joined to either) in one group.
Links linked(Links links, const std::string& key, const std::string& other);
struct Index {
    std::map<std::string, std::vector<Game>> groups;
    std::map<std::string, std::string> by_game;
    std::set<std::string> joined; // Groups the player's links made or grew.
    // A group needs two kinds of copy: two stores, or a store and a console (two consoles count too);
    // one the player joined stands whatever its titles and copies. automatic: the matching above.
    // apart: games (their keys) the matching leaves alone; the player's own joins still take them.
    explicit Index(const std::vector<Game>& games = {}, bool emulated = false, const Links& links = {}, bool automatic = true, const std::set<std::string>& apart = {});
    const std::vector<Game>* find(const Game& game) const;
    bool linked(const Game& game) const; // In a group the player joined.
    std::vector<Game> collapse(const std::vector<Game>& games, const std::map<std::string, std::string>& preferred,
                               const std::map<std::string, uint64_t>& first_seen = {}) const;
};
}
