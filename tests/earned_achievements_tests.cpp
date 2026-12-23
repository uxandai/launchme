// Launchme's lasting copy of earned achievements (src/library/earned_achievements.hpp): a store
// that starts over loses nothing, accounts stay apart, the file survives a round trip and damage,
// and Steam's own files are read only where they changed. Fixture files; no real account.
#include "../src/library/achievement_history.hpp"
#include "../src/library/earned_achievements.hpp"

#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>

#define CHECK(value) do { if (!(value)) { std::cerr << "Earned achievements check failed at line " << __LINE__ << ": " << #value << '\n'; return 1; } } while (false)

namespace {
namespace fs = std::filesystem;
struct Kv { // Steam's binary KeyValues.
    std::string bytes;
    void name(char type, const std::string& key) { bytes += type; bytes += key; bytes += '\0'; }
    Kv& begin(const std::string& key) { name(0, key); return *this; }
    Kv& end() { bytes += '\x08'; return *this; }
    Kv& text(const std::string& key, const std::string& value) { name(1, key); bytes += value; bytes += '\0'; return *this; }
    Kv& number(const std::string& key, int32_t value) { name(2, key); bytes.append(reinterpret_cast<const char*>(&value), 4); return *this; }
};
void put(const fs::path& file, const std::string& bytes) { fs::create_directories(file.parent_path()); std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }
std::string read(const fs::path& file) { std::ifstream in(file, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }

SteamAchievements list(std::initializer_list<std::pair<const char*, uint64_t>> items, bool complete = true, uint32_t total = 0) {
    SteamAchievements out;
    for (const auto& [id, at] : items) {
        SteamAchievement item; item.id = id; item.achieved = at != 0; item.unlocked_at = at == 1 ? 0 : at;
        item.icon = at ? L"https://cdn/colour.jpg" : L"https://cdn/grey.jpg"; if (!at) item.earned_icon = L"https://cdn/colour.jpg";
        out.unlocked += item.achieved; out.items.push_back(item);
    }
    out.total = total ? total : static_cast<uint32_t>(out.items.size()); out.complete = complete;
    return out;
}
const SteamAchievement& at(const SteamAchievements& list, const std::string& id) { return *std::find_if(list.items.begin(), list.items.end(), [&](const auto& item) { return item.id == id; }); }
constexpr uint64_t steam_id = 76561197960265728ULL + 42;
const std::string me = std::to_string(steam_id), other = std::to_string(steam_id + 1), game = "steam:620";

int copy(const fs::path& root) {
    earned::Book book;
    // Earned, then the store starts over: the list keeps them, with their first times and colour icons.
    CHECK(book.learn(game, me, list({{"A", 100}, {"B", 200}, {"C", 0}, {"D", 1}})) && !book.learn(game, me, list({{"A", 100}, {"B", 200}, {"C", 0}, {"D", 1}})));
    auto now = list({{"A", 0}, {"B", 0}, {"C", 0}, {"D", 0}});
    CHECK(book.apply(game, me, now) == 3 && now.unlocked == 3 && now.total == 4 && now.items[0].id == "B" && at(now, "A").kept && at(now, "A").unlocked_at == 100 &&
          at(now, "D").achieved && !at(now, "D").unlocked_at && at(now, "A").icon == L"https://cdn/colour.jpg" && !at(now, "C").achieved && at(now, "C").icon == L"https://cdn/grey.jpg");
    // What it gave back is not learned from itself; earned again there, the first time stays; a new one joins.
    CHECK(!book.learn(game, me, now) && book.learn(game, me, list({{"A", 900}, {"B", 0}, {"C", 950}, {"D", 960}})));
    CHECK((book.of(game, me) == std::map<std::string, uint64_t>{{"A", 100}, {"B", 200}, {"C", 950}, {"D", 960}}));
    // Another account of the same store sees none of it, nor does another game.
    auto theirs = list({{"A", 0}, {"B", 0}});
    CHECK(!book.apply(game, other, theirs) && !theirs.unlocked && !book.apply("steam:621", me, theirs) && !book.apply(game, {}, theirs));
    // Counts alone, a part of the list, and no list at all: never fewer than are remembered, never more than there are.
    uint32_t unlocked = 1, total = 50;
    book.counts(game, me, unlocked, total); CHECK(unlocked == 4 && total == 50);
    unlocked = 30; book.counts(game, me, unlocked, total); CHECK(unlocked == 30);
    unlocked = 0; total = 0; book.counts(game, me, unlocked, total); CHECK(unlocked == 4 && total == 4);
    unlocked = 0; total = 2; book.counts(game, me, unlocked, total); CHECK(unlocked == 2 && total == 2);
    auto part = list({{"A", 0}}, false, 50); CHECK(book.apply(game, me, part) == 1 && part.unlocked == 4 && part.total == 50);
    SteamAchievements none; CHECK(!book.apply(game, me, none) && none.total == 4 && none.unlocked == 4);
    // An achievement the game no longer has is not counted in its list.
    auto shorter = list({{"A", 0}, {"B", 0}}); CHECK(book.apply(game, me, shorter) == 2 && shorter.unlocked == 2 && shorter.total == 2);
    // Switched off: the store's own state; it still learns.
    book.show(false);
    auto plain = list({{"A", 0}, {"E", 5}}); unlocked = 0; total = 9; book.counts(game, me, unlocked, total);
    CHECK(book.learn(game, me, plain) && !book.apply(game, me, plain) && plain.unlocked == 1 && !unlocked && total == 9);
    book.show(true);

    // The file: no account's number in it, the same after a round trip, and what was learned meanwhile joins it.
    CHECK(!book.save()); // Nowhere to write yet.
    const auto file = root / L"profile" / L"earned-achievements.tsv";
    book.learn("custom:a b", {}, "With a space", 7); book.learn("custom:a b", {}, std::string("bad\nline"), 7);
    book.stamp(game, me, 77);
    book.open(file); CHECK(book.save() && !book.save());
    const auto text = read(file);
    CHECK(text.starts_with("launchme-earned-achievements 1\n") && text.find(me) == text.npos && text.find("\n7 With a space\n") != text.npos && text.find("bad") == text.npos);
    earned::Book again; again.learn(game, me, "Z", 8); again.learn(game, me, "A", 50);
    bool seeded = false; again.open(file, [&](earned::Book&) { seeded = true; });
    CHECK(!seeded && again.stamp(game, me) == 77 && again.of(game, me).size() == 6 && again.of(game, me).at("A") == 50 && again.of("custom:a b", {}).size() == 1);
    // Damaged lines are left out one by one; a file that is something else is kept beside the new one.
    put(file, "launchme-earned-achievements 1\r\n[steam:1] 5 0\r\n10 X\r\nnonsense\n 5\n[broken\n9 lost\n");
    earned::Book damaged; damaged.open(file); CHECK((damaged.of("steam:1", {}) == std::map<std::string, uint64_t>{{"X", 10}}));
    put(file, "launchme-earned-achievements 2\nsomething newer");
    earned::Book newer; newer.open(file, [&](earned::Book& fresh) { fresh.learn(game, me, "A", 1000); });
    CHECK(newer.save() && read(root / L"profile" / L"earned-achievements.unreadable.tsv").ends_with("something newer") && read(file).ends_with("1000 A\n"));

    // The history kept before this copy: Steam's to the only account, nothing for stores whose account is not known.
    achievement_history::History history;
    history.unlocks = {{"steam:620", "A", L"", L"", L"", 100, -1}, {"gog:1", "G", L"", L"", L"", 100, -1}, {"drmfree:x", "L", L"", L"", L"", 100, -1}};
    earned::Book first; earned::seedFromHistory(first, history, steam_id);
    CHECK(first.of(game, me).size() == 1 && first.of("gog:1", {}).empty() && first.of("drmfree:x", {}).size() == 1);
    earned::Book several; earned::seedFromHistory(several, history, 0); CHECK(several.of(game, me).empty() && several.of("drmfree:x", {}).size() == 1);
    return 0;
}

int steam(const fs::path& root) {
    const auto stats = root / L"steam" / L"appcache" / L"stats";
    Kv schema;
    schema.begin("620").begin("stats").begin("1").text("type", "ACHIEVEMENTS").begin("bits");
    for (int i = 0; i < 4; ++i) schema.begin(std::to_string(i)).text("name", "ACH_" + std::to_string(i)).begin("display").begin("name").text("english", "One").end()
        .text("icon", "c.jpg").text("icon_gray", "g.jpg").end().end();
    schema.end().end().end().end().end();
    put(stats / L"UserGameStatsSchema_620.bin", schema.bytes);
    const auto account = [&](int32_t bits, int age) {
        Kv user; user.begin("cache").begin("1").number("data", bits).begin("AchievementTimes").number("0", 100).number("1", 200).number("3", 300).end().end().end().end();
        const auto file = stats / L"UserGameStats_42_620.bin"; put(file, user.bytes);
        fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(age));
    };
    earned::Book book;
    account(0b0011, 3);
    const auto look = [&] { return earned::learnSteam(book, root / L"steam", steam_id, {620, 621, 0}, {}); };
    CHECK(look() && !look() && book.of(game, me).size() == 2 && !earned::learnSteam(book, {}, steam_id, {620}, {}));
    CHECK(earned::steamStats(book, root / L"steam", steam_id, 620) == readSteamStats(root / L"steam", steam_id, 620)); // The same as Steam's while it knows them all.
    // Installed again: Steam starts from nothing, then one more is earned.
    account(0, 2);
    CHECK(!look() && readSteamStats(root / L"steam", steam_id, 620).achievements_unlocked == 0);
    auto shown = earned::steamStats(book, root / L"steam", steam_id, 620); CHECK(shown.achievements_unlocked == 2 && shown.achievements_total == 4);
    account(0b1000, 1); // Before the copy has looked again, too.
    shown = earned::steamStats(book, root / L"steam", steam_id, 620); CHECK(shown.achievements_unlocked == 3);
    CHECK(look() && book.of(game, me).size() == 3);
    CHECK(earned::steamStats(book, root / L"steam", steam_id + 1, 620).achievements_unlocked == 0);
    auto current = readLocalAchievements(root / L"steam", steam_id, 620, "english");
    CHECK(book.apply(game, me, current) == 2 && current.unlocked == 3 && at(current, "ACH_0").icon.ends_with(L"/c.jpg") && at(current, "ACH_2").icon.ends_with(L"/g.jpg"));
    // Stopped halfway: nothing is read.
    earned::Book stopped; CHECK(!earned::learnSteam(stopped, root / L"steam", steam_id, {620}, [] { return true; }) && !stopped.stamp(game, me));
    return 0;
}
}
int main() {
    const auto root = fs::temp_directory_path() / (L"launchme-earned-tests-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    if (copy(root) || steam(root)) return 1;
    std::cout << "Earned achievements: kept after a reset, apart by account, file round trip and damage, first copy and Steam's files passed\n";
    return 0;
}
