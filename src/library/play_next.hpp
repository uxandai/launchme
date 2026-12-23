#pragma once
// "Zagraj w to" on the home screen: games of the library not played yet, each with the reason it is there.
// A pure choice over the game index; the launcher runs it on a worker (src/app/play_next.cpp).
#include "game_index.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace play_next {
enum class Reason {
    like,     // Much like `like`, a game played lately.
    brief,    // `value`: minutes of its main story.
    loved,    // `value`: the share of positive reviews.
    waiting,  // `value`: the year it joined the library.
    unplayed, // Nothing more is known of it.
};
struct Pick {
    std::string key;
    Reason reason = Reason::unplayed;
    std::wstring like;
    int value = 0;
    bool operator==(const Pick&) const = default;
};
struct Candidate { std::string key; bool installed = false; };
inline constexpr size_t limit = 8;

// `recent`: the games played lately, the latest first. `day` (yyyymmdd) turns the choice a little every
// day; within one day it stays. `now`: Unix seconds.
std::vector<Pick> choose(const game_index::Index& index, const std::vector<Candidate>& candidates, const std::vector<std::string>& recent,
                         int day, uint64_t now, size_t most = limit);
// The reason in the interface's language; empty for `unplayed`.
std::wstring text(const Pick& pick);
}
