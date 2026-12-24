// Launchme's own backups of saves (src/library/save_snapshots.cpp): made, not repeated, put back whole, and never
// at the price of the saves that are there. Temporary folders only.
#include "../src/library/save_snapshots.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

namespace {
void put(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
std::string get(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
size_t count(const fs::path& folder) {
    size_t n = 0;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) ++n;
    return n;
}
} // namespace

int main() {
    const auto root = fs::temp_directory_path() / "launchme_save_snapshots_tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    const auto saves = root / "saves", bucket = root / "backups" / "game", card = root / "card.mcd";
    const std::vector<fs::path> items{saves, card};

    if (save_snapshots::create(bucket, items, 3, L"Game", "k").ok) return 1; // Nothing to copy yet.
    put(saves / "slot1.sav", "one");
    put(saves / "deep" / "slot2.sav", "two");
    put(card, "card one");
    const auto first = save_snapshots::create(bucket, items, 3, L"Game", "k");
    if (!first.ok || first.unchanged || first.files != 3) return 2;
    if (const auto again = save_snapshots::create(bucket, items, 3, L"Game", "k"); !again.ok || !again.unchanged || again.name != first.name) return 3;

    // Put back whole: many files the backup does not have all go, and the way back holds them.
    put(saves / "slot1.sav", "newer one");
    put(card, "card newer");
    for (int i = 0; i < 400; ++i) put(saves / ("extra" + std::to_string(i) + ".sav"), "x");
    if (const auto back = save_snapshots::restore(bucket, first.name); !back.ok) return 4;
    if (count(saves) != 2 || get(saves / "slot1.sav") != "one" || get(saves / "deep" / "slot2.sav") != "two" || get(card) != "card one") return 5;
    auto listed = save_snapshots::list(bucket);
    if (listed.size() != 2 || !listed.back().undo || listed.back().files != 403) return 6;
    if (const auto undone = save_snapshots::restore(bucket, listed.back().name); !undone.ok) return 7;
    if (count(saves) != 402 || get(saves / "slot1.sav") != "newer one" || get(card) != "card newer") return 8;

    // A second restore replaces the way back; nothing of the exchange stays.
    if (!save_snapshots::restore(bucket, first.name).ok) return 9;
    if (fs::exists(bucket / "_undo.old") || fs::exists(bucket / "_undo.new") || save_snapshots::list(bucket).size() != 2) return 10;

    // A backup that lost its files leaves the saves alone.
    fs::remove_all(bucket / first.name / "data" / "0");
    if (save_snapshots::restore(bucket, first.name).ok || get(saves / "slot1.sav") != "one" || get(card) != "card one") return 11;
    if (save_snapshots::restore(bucket, L"20000101-000000").ok || get(saves / "slot1.sav") != "one") return 12;

    // The oldest go beyond the number kept.
    std::wstring newest;
    for (int i = 0; i < 5; ++i) {
        put(saves / "slot1.sav", std::string(static_cast<size_t>(10 + i), 'a'));
        const auto made = save_snapshots::create(bucket, items, 3, L"Game", "k");
        if (!made.ok || made.unchanged) return 13;
        newest = made.name;
    }
    listed = save_snapshots::list(bucket);
    if (listed.size() != 4 || listed.front().name != newest) return 14; // Three and the way back.

    // Clocks back an hour: a backup whose name says later, made earlier, is not the newest.
    {
        const auto later = root / "backups" / "clocks", old = later / "20991231-235959";
        put(old / "snapshot.tsv", "launchme-saves\t1\nwhen\t1000\nfiles\t1\nbytes\t1\nsig\t0\nitem\tF\t" + card.string() + "\n");
        put(old / "data" / "0" / "card.mcd", "c");
        const auto made = save_snapshots::create(later, items, 1, L"Clocks", "c");
        if (!made.ok || fs::exists(old) || !fs::exists(later / made.name)) return 18;
    }

#ifndef _WIN32
    // A link to a folder elsewhere: not emptied, not replaced by an empty folder.
    put(root / "elsewhere" / "shared.dat", "shared");
    fs::create_directory_symlink(root / "elsewhere", saves / "linked");
    put(saves / "slot1.sav", "with a link");
    const auto linked = save_snapshots::create(bucket, items, 3, L"Game", "k");
    put(saves / "slot1.sav", "later");
    if (!linked.ok || !save_snapshots::restore(bucket, linked.name).ok) return 15;
    if (!fs::is_symlink(saves / "linked") || get(root / "elsewhere" / "shared.dat") != "shared" || get(saves / "slot1.sav") != "with a link") return 16;

    // Where no way back can be written, the saves are not touched.
    put(saves / "slot1.sav", "precious");
    fs::permissions(bucket, fs::perms::owner_read | fs::perms::owner_exec, ec);
    const bool restored = save_snapshots::restore(bucket, linked.name).ok;
    fs::permissions(bucket, fs::perms::owner_all, ec);
    if (restored || get(saves / "slot1.sav") != "precious") return 17;
#endif

    fs::remove_all(root, ec);
    std::cout << "save_snapshots passed\n";
    return 0;
}
