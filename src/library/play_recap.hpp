#pragma once
// A month or a year of play, added up from the journal (play_journal.hpp) for the profile's recap. Pure: the launcher
// says which games may be shown, the renderer draws what is here.
#include "play_journal.hpp"

#include <functional>

namespace play_recap {
struct Period {
    int year = 0, month = 0; // month 0: the whole year.
    bool operator==(const Period&) const = default;
};
int firstDay(Period period); // yyyymmdd
int lastDay(Period period);
Period previous(Period period); // The month or the year ahead of it.

struct Recap {
    Period period;
    uint64_t total_ms = 0;
    uint64_t previous_ms = 0;    // The period before, over as many days when this one is not over yet; 0: nothing to compare with.
    bool compared = false;       // The journal knows that whole period.
    uint32_t launches = 0;
    int days = 0;                // Of the period, up to today.
    int active_days = 0;         // With any play.
    int longest_run = 0;         // Of them in a row.
    int best_day = 0;            // yyyymmdd of the longest one.
    uint64_t best_day_ms = 0;
    int best_weekday = 0;        // 0 Monday … 6 Sunday: the most played.
    std::vector<uint64_t> bars;  // The days of a month, the months of a year.
    std::vector<std::pair<std::string, uint64_t>> top; // Every game, most played first.
    size_t fresh = 0;            // Games never played before it, as far as the journal goes back.
    // Under an hour there is nothing to tell.
    bool worth() const { return total_ms >= 3'600'000 && !top.empty(); }
};
// `shown`: whether a game may appear; the others count for nothing at all.
Recap of(const play_journal::Journal& journal, Period period, int today, const std::function<bool(const std::string&)>& shown);
// The years and months worth a recap, newest first; a year before its months, and only one with two months of play.
std::vector<Period> periods(const play_journal::Journal& journal, int today, const std::function<bool(const std::string&)>& shown);
}
