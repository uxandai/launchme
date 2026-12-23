#pragma once
// Games that were played here and are in the library no more: what is left of them (the name, the last day,
// the play time) so that Profil → Dawniej grane can still open their page. A record is written while the
// game is present; hidden, private and excluded games have none. past-games.json in the profile's folder.
#include "../model/game.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace past_games {
inline constexpr size_t max_records = 5000;

struct Record {
    std::wstring name, platform;
    GameKind kind = GameKind::store;
    GameSource source = GameSource::custom;
    std::string source_id;
    uint32_t app_id = 0;
    uint64_t shortcut_id = 0;
    uint64_t last_played = 0;
    uint32_t minutes = 0;
    bool operator==(const Record&) const = default;
};
using Records = std::map<std::string, Record>; // By gameKey().

// Only a game that was played and whose key the record gives back.
std::optional<Record> record(const Game& game, uint32_t minutes);
Game game(const Record& record); // Not installed and with nothing to start.
// Those neither in `present` nor there under another key by the same name; the last played first.
std::vector<Game> gone(const Records& records, const std::set<std::string>& present, const std::set<std::wstring>& names);
std::wstring foldName(std::wstring_view name);

std::string format(const Records& records);
Records parse(std::string_view text); // Never throws; damaged entries are skipped.
}
