// The profile's data (src/library/play_journal.hpp, achievement_history.hpp) and the player's own
// play time (metadata_overrides.hpp): day arithmetic, the week, files that survive a round trip and
// damage, unlocks without duplicates, months and completion order.
#include "../src/library/achievement_history.hpp"
#include "../src/library/metadata_overrides.hpp"
#include "../src/library/past_games.hpp"
#include "../src/library/play_journal.hpp"
#include "../src/library/play_recap.hpp"

#include <Windows.h>
#include <fstream>
#include <iostream>

#define CHECK(value) do { if (!(value)) { std::cerr << "Profile data check failed at line " << __LINE__ << ": " << #value << '\n'; return 1; } } while (false)

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / (L"launchme-profile-tests-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};

    // ---- Days.
    using namespace play_journal;
    CHECK(addDays(20261027, 1) == 20261028 && addDays(20261031, 1) == 20261101 && addDays(20261231, 1) == 20270101);
    CHECK(addDays(20240301, -1) == 20240229 && addDays(20230301, -1) == 20230228 && addDays(20261027, -7) == 20261020);
    CHECK(weekday(20261026) == 0 && weekday(20261027) == 1 && weekday(20261101) == 6); // Monday, Tuesday, Sunday.
    CHECK(dateOf(0) >= 19691231 && dateOf(0) <= 19700101);

    // ---- The journal and its week.
    Journal journal;
    const int today = 20261027;
    played(journal, today, "steam:620", L"Portal 2", 90 * 60000);
    launched(journal, today, "steam:620", L"Portal 2");
    played(journal, addDays(today, -1), "gog:1", L"Witcher\t3", 30 * 60000);
    played(journal, addDays(today, -2), "steam:620", L"Portal 2", 10 * 60000);
    played(journal, addDays(today, -9), "steam:620", L"Portal 2", 60 * 60000); // The week before.
    played(journal, today, "", L"Nobody", 1000);         // No key: nothing.
    played(journal, 20261399, "steam:1", L"Bad day", 1); // No such date.
    CHECK(journal.days.size() == 4 && journal.names.at("gog:1") == L"Witcher 3");
    // ---- A month and a year of it.
    {
        using play_recap::Period;
        const auto any = [](const std::string&) { return true; };
        constexpr uint64_t hour = 3'600'000;
        Journal year;
        played(year, 20260930, "old", L"Old", 3 * hour);
        played(year, 20261001, "old", L"Old", 2 * hour);
        played(year, 20261102, "a", L"A", 2 * hour); launched(year, 20261102, "a", L"A");
        played(year, 20261103, "a", L"A", hour); played(year, 20261103, "old", L"Old", 4 * hour);
        played(year, 20261104, "secret", L"Secret", 9 * hour);
        played(year, 20261130, "b", L"B", hour); played(year, 20261201, "b", L"B", 10 * 60000);
        CHECK(play_recap::lastDay({2026, 2}) == 20260228 && play_recap::lastDay({2024, 2}) == 20240229 && play_recap::lastDay({2026, 12}) == 20261231 && play_recap::lastDay({2026, 0}) == 20261231);
        CHECK(play_recap::previous({2026, 1}) == (Period{2025, 12}) && play_recap::previous({2026, 0}) == (Period{2025, 0}));
        const auto shown = [](const std::string& key) { return key != "secret"; };
        const auto month = play_recap::of(year, {2026, 11}, 20261225, shown);
        CHECK(month.total_ms == 8 * hour && month.days == 30 && month.active_days == 3 && month.longest_run == 2 && month.launches == 1 && month.worth());
        CHECK(month.top.size() == 3 && month.top[0].first == "old" && month.top[0].second == 4 * hour && month.fresh == 2);
        CHECK(month.best_day == 20261103 && month.best_day_ms == 5 * hour && month.best_weekday == weekday(20261103) && month.bars.size() == 30 && month.bars[2] == 5 * hour && !month.bars[3]);
        CHECK(month.compared && month.previous_ms == 2 * hour);
        CHECK(!play_recap::of(year, {2026, 10}, 20261225, shown).compared); // The journal began on the last day of September.
        // A month that still runs: as many days of the last one.
        const auto running = play_recap::of(year, {2026, 11}, 20261102, any);
        CHECK(running.previous_ms == 2 * hour && running.days == 2 && running.total_ms == 2 * hour && running.best_day == 20261102);
        const auto whole = play_recap::of(year, {2026, 0}, 20261225, shown);
        CHECK(whole.bars.size() == 12 && whole.bars[10] == 8 * hour && whole.bars[8] == 3 * hour && whole.fresh == 0 && whole.launches == 1);
        CHECK(play_recap::of(year, {2027, 1}, 20261225, any).total_ms == 0);
        const auto list = play_recap::periods(year, 20261225, shown); // December has ten minutes: nothing to tell.
        CHECK(list == (std::vector<Period>{{2026, 0}, {2026, 11}, {2026, 10}, {2026, 9}}));
        CHECK(play_recap::periods({}, 20261225, any).empty());
    }
    const auto week = play_journal::week(journal, today);
    CHECK(week.dates[6] == today && week.dates[0] == addDays(today, -6));
    CHECK(week.total_ms == 130ull * 60000 && week.previous_ms == 60ull * 60000 && week.games == 2 && week.launches == 1 && week.active_days == 3);
    CHECK(week.day_ms[6] == 90ull * 60000 && week.top.front().first == "steam:620" && week.top.front().second == 100ull * 60000);
    CHECK(streak(journal, today) == 3 && streak(journal, addDays(today, 1)) == 3 && streak(journal, addDays(today, 3)) == 0);
    // Round trip, and a damaged file reads as empty instead of failing.
    const auto file = root / L"play-journal.tsv";
    CHECK(save(journal, file) && load(file) == journal);
    CHECK(parse("launchme-journal\t1\nd\t20261027\tsteam:1\tnot-a-number\t0\nn\tsteam:1\tOk\n").days.empty());
    CHECK(parse("garbage").days.empty() && parse("").names.empty());
    // A missing file is an empty journal; a damaged or newer one is not (it must not be saved over).
    CHECK(read(root / L"no-journal.tsv") == Journal{});
    const auto damaged = root / L"damaged-journal.tsv";
    { std::ofstream(damaged, std::ios::binary) << "launchme-journal\t2\nd\t20261027\tsteam:1\t1\t1\n"; }
    CHECK(!read(damaged) && load(damaged).days.empty());
    { std::ofstream(damaged, std::ios::binary) << "\x89PNG"; }
    CHECK(!read(damaged));
    Journal session_play, stored = journal;
    played(session_play, today, "steam:620", L"Portal 2", 5 * 60000);
    merge(stored, session_play);
    CHECK(stored.days.at(today).at("steam:620").ms == 95ull * 60000 && stored.days.at(today).at("steam:620").launches == 1);
    Journal long_one;
    for (int i = 0; i < 500; ++i) played(long_one, addDays(today, -i), "steam:1", L"Old", 60000);
    CHECK(long_one.days.size() == max_days && long_one.days.rbegin()->first == today);

    // ---- Achievements.
    using namespace achievement_history;
    History history;
    std::vector<Unlock> portal{{{}, "first", L"First", L"", L"https://cdn/icon.jpg", 1790000000, 52.5f},
                               {{}, "rare", L"Rare one", L"", {}, 1792000000, 3.2f},
                               {{}, "locked", L"Not yet", L"", {}, 0, -1}};
    CHECK(merge(history, "steam:620", L"Portal 2", portal, {2, 51}) == 2);
    CHECK(merge(history, "steam:620", L"Portal 2", portal, {2, 51}) == 0); // Known ones are not added twice.
    portal[0].at = 1799999999; portal[0].name = L"First (renamed)";
    CHECK(merge(history, "steam:620", L"Portal 2", portal, {2, 51}) == 0 && history.unlocks.back().at == 1790000000 &&
          history.unlocks.back().name == L"First (renamed)"); // Its first time stays.
    CHECK(merge(history, "gog:1", L"Witcher 3", {{{}, "all", L"All", L"", {}, 1795000000, -1}}, {78, 78}) == 1);
    CHECK(history.unlocks.size() == 3 && history.unlocks.front().game == "gog:1" && history.unlocks[1].id == "rare");
    CHECK(since(history, 1792000000) == 2 && since(history, 0) == 3);
    const auto order = completion(history.progress);
    CHECK(order.size() == 2 && order[0].game == "gog:1" && order[0].share() == 1.0f && order[1].unlocked == 2);
    history.scanned["steam:620"] = 133;
    const auto history_file = root / L"achievement-history.json";
    CHECK(achievement_history::save(history, history_file) && achievement_history::load(history_file) == history);
    CHECK(achievement_history::parse("{\"version\":2}").unlocks.empty() && achievement_history::parse("not json").progress.empty());
    // Months: the last twelve, oldest first, the year turning over.
    const auto months = monthly(history, 2027, 2);
    CHECK(months[11].year == 2027 && months[11].month == 2 && months[10].month == 1 && months[9].year == 2026 && months[9].month == 12 && months[0].month == 3);
    uint32_t counted = 0;
    for (const auto& month : months) counted += month.count;
    CHECK(counted == 3);

    // ---- The player's own play time (Edytuj metadane → Czas gry).
    using metadata::parsePlaytime;
    CHECK(parsePlaytime(L"12") == 720u && parsePlaytime(L"12,5") == 750u && parsePlaytime(L"1.5 h") == 90u);
    CHECK(parsePlaytime(L"12:30") == 750u && parsePlaytime(L"12 godz. 30 min") == 750u && parsePlaytime(L"45 min") == 45u);
    CHECK(parsePlaytime(L"0:05") == 5u && !parsePlaytime(L"") && !parsePlaytime(L"abc") && !parsePlaytime(L"12:75") && !parsePlaytime(L"1 2 3"));
    CHECK(metadata::playtimeText(750) == L"12:30" && metadata::playtimeText(5) == L"0:05");
    metadata::Override own;
    CHECK(metadata::playtime(own, 300) == 300); // Nothing set: the automatic value.
    own.playtime = 1200; own.playtime_base = 300;
    CHECK(metadata::playtime(own, 300) == 1200 && metadata::playtime(own, 360) == 1260 && metadata::playtime(own, 100) == 1200);
    CHECK(!own.empty());
    metadata::Overrides overrides;
    overrides.set("steam:620", own);
    const auto overrides_file = root / L"metadata_overrides.json";
    CHECK(overrides.save(overrides_file));
    metadata::Overrides loaded;
    CHECK(loaded.load(overrides_file) && loaded.find("steam:620") && loaded.find("steam:620")->playtime == 1200u &&
          loaded.find("steam:620")->playtime_base == 300u);
#ifdef _WIN32
    // Locked while loading: empty, but the next save reads the file again and keeps its entries.
    {
        const HANDLE lock = CreateFileW(overrides_file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        CHECK(lock != INVALID_HANDLE_VALUE);
        metadata::Overrides locked;
        const bool read_while_locked = locked.load(overrides_file);
        CloseHandle(lock);
        CHECK(!read_while_locked && locked.items().empty());
        metadata::Override other; other.title = L"Edited meanwhile";
        locked.set("gog:1", other);
        CHECK(locked.save(overrides_file) && locked.find("steam:620") && locked.find("gog:1"));
        metadata::Overrides again;
        CHECK(again.load(overrides_file) && again.items().size() == 2);
    }
#endif
    // Damaged: kept as metadata_overrides.unreadable.json before the new file replaces it.
    { std::ofstream(overrides_file, std::ios::binary | std::ios::trunc) << "{\"games\":[]}"; }
    metadata::Overrides damaged_overrides;
    CHECK(!damaged_overrides.load(overrides_file));
    damaged_overrides.set("steam:1", own);
    CHECK(damaged_overrides.save(overrides_file) && fs::exists(root / L"metadata_overrides.unreadable.json"));
    CHECK(loaded.load(overrides_file) && loaded.items().size() == 1);

    // ---- Dawniej grane: what was played is kept, whatever store it was from, and comes back under its own key.
    {
        Game kite{620, L"Portal 2"}; kite.last_played = 50;
        Game own; own.source = GameSource::custom; own.kind = GameKind::store; own.source_id = "abc"; own.name = L"Zażółć"; own.last_played = 90;
        Game rom; rom.kind = GameKind::nonsteam; rom.shortcut_id = 0xF000000000000001ull; rom.name = L"Latawce"; rom.platform = L"N64";
        Game fresh{1, L"Never played"};
        past_games::Records records;
        for (const auto* game : {&kite, &own, &rom}) { auto record = past_games::record(*game, 75); CHECK(record.has_value()); records[gameKey(*game)] = *record; }
        CHECK(!past_games::record(fresh, 0) && past_games::parse(past_games::format(records)) == records);
        CHECK(past_games::parse("nope").empty() && past_games::parse(R"({"games":{"steam:1":{"name":"X","kind":"steam","source":"steam","app":"2"},"a":3}})").empty());
        const auto gone = past_games::gone(records, {"steam:620"}, {past_games::foldName(L"LATAWCE")}); // Here; here under another key.
        CHECK(gone.size() == 1 && gone[0].name == L"Zażółć" && !gone[0].installed && gone[0].store_playtime_minutes == 75);
    }
    std::cout << "Play journal, achievement history and own play time passed\n";
    return 0;
}
