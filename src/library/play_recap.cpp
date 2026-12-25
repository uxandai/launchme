#include "play_recap.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace play_recap {
namespace {
int daysBetween(int from, int to) { // Both counted.
    int days = 1;
    for (; from < to; from = play_journal::addDays(from, 1)) ++days;
    return days;
}
}

int firstDay(Period period) { return period.year * 10000 + (period.month ? period.month : 1) * 100 + 1; }
int lastDay(Period period) {
    const bool wraps = !period.month || period.month == 12;
    return play_journal::addDays(wraps ? (period.year + 1) * 10000 + 101 : period.year * 10000 + (period.month + 1) * 100 + 1, -1);
}
Period previous(Period period) {
    if (!period.month) return {period.year - 1, 0};
    return period.month == 1 ? Period{period.year - 1, 12} : Period{period.year, period.month - 1};
}

Recap of(const play_journal::Journal& journal, Period period, int today, const std::function<bool(const std::string&)>& shown) {
    Recap out;
    out.period = period;
    const int first = firstDay(period), whole = lastDay(period), last = std::min(whole, today);
    if (last < first) return out;
    out.days = daysBetween(first, last);
    out.bars.assign(period.month ? static_cast<size_t>(whole % 100) : 12, 0);
    std::map<std::string, uint64_t> games;
    std::set<std::string> earlier;
    std::array<uint64_t, 7> weekdays{};
    int run = 0, previous_day = 0;
    for (const auto& [date, entries] : journal.days) {
        if (date > last) break;
        if (date < first) {
            for (const auto& [key, entry] : entries) if (entry.ms) earlier.insert(key);
            continue;
        }
        uint64_t day = 0;
        for (const auto& [key, entry] : entries) {
            if (!shown(key)) continue;
            out.launches += entry.launches;
            if (!entry.ms) continue;
            games[key] += entry.ms; day += entry.ms;
        }
        if (!day) continue;
        out.total_ms += day;
        ++out.active_days;
        run = previous_day && play_journal::addDays(previous_day, 1) == date ? run + 1 : 1;
        previous_day = date;
        out.longest_run = std::max(out.longest_run, run);
        if (day > out.best_day_ms) { out.best_day_ms = day; out.best_day = date; }
        weekdays[static_cast<size_t>(play_journal::weekday(date))] += day;
        out.bars[static_cast<size_t>(period.month ? date % 100 : date / 100 % 100) - 1] += day;
    }
    out.best_weekday = static_cast<int>(std::max_element(weekdays.begin(), weekdays.end()) - weekdays.begin());
    out.top.assign(games.begin(), games.end());
    std::stable_sort(out.top.begin(), out.top.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    const int known = journal.days.empty() ? 0 : journal.days.begin()->first;
    // New games can be told only when the journal is older than the period.
    if (known && known < first) out.fresh = static_cast<size_t>(std::count_if(out.top.begin(), out.top.end(), [&](const auto& game) { return !earlier.contains(game.first); }));
    const auto back = previous(period);
    const int from = firstDay(back);
    out.compared = known && known <= from;
    if (out.compared) {
        // A month still running is compared with as many days of the last one.
        const int until = last == whole ? lastDay(back) : std::min(lastDay(back), play_journal::addDays(from, out.days - 1));
        for (auto day = journal.days.lower_bound(from); day != journal.days.end() && day->first <= until; ++day)
            for (const auto& [key, entry] : day->second) if (shown(key)) out.previous_ms += entry.ms;
    }
    return out;
}

std::vector<Period> periods(const play_journal::Journal& journal, int today, const std::function<bool(const std::string&)>& shown) {
    std::map<std::pair<int, int>, uint64_t> months;
    for (const auto& [date, entries] : journal.days) {
        if (date > today) break;
        for (const auto& [key, entry] : entries) if (entry.ms && shown(key)) months[{date / 10000, date / 100 % 100}] += entry.ms;
    }
    std::vector<Period> out;
    int year = 0;
    for (auto month = months.rbegin(); month != months.rend(); ++month) {
        const auto [y, m] = month->first;
        if (y != year) {
            year = y;
            uint64_t total = 0; int played = 0;
            for (const auto& [at, ms] : months) if (at.first == y) { total += ms; ++played; }
            if (played > 1 && total >= 3'600'000) out.push_back({y, 0});
        }
        if (month->second >= 3'600'000) out.push_back({y, m});
    }
    return out;
}
}
