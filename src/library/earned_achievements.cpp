#include "earned_achievements.hpp"
#include "achievement_history.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <span>

namespace earned {
namespace {
constexpr std::string_view header = "launchme-earned-achievements 1";
constexpr size_t max_file = 128 * 1024 * 1024, max_id = 256, max_per_game = 20000;
constexpr uint64_t steam_id_offset = 76561197960265728ULL;

// One line of the file: nothing that would break it.
bool usable(std::string_view text, size_t limit) {
    return !text.empty() && text.size() <= limit && std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}
bool number(std::string_view text, uint64_t& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size();
}
std::string_view word(std::string_view& rest) {
    const auto space = rest.find(' ');
    const auto first = rest.substr(0, space);
    rest = space == rest.npos ? std::string_view{} : rest.substr(space + 1);
    return first;
}
}

std::string steamGame(uint32_t app_id) { return "steam:" + std::to_string(app_id); }

std::string slot(const std::string& game, std::string_view account) {
    if (account.empty()) return game;
    uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char c : account) { hash ^= c; hash *= 1099511628211ULL; }
    char text[24]{};
    std::snprintf(text, sizeof(text), "@%016llx", static_cast<unsigned long long>(hash));
    return game + text;
}

Book& book() {
    static Book one;
    return one;
}

const Book::Slot* Book::find(const std::string& game, std::string_view account) const {
    const auto found = slots_.find(slot(game, account));
    return found == slots_.end() ? nullptr : &found->second;
}

bool Book::add(Slot& slot, const std::string& id, uint64_t at) {
    if (!usable(id, max_id)) return false;
    if (const auto known = slot.earned.find(id); known != slot.earned.end()) {
        // The first time it was earned stays, however often a store starts over.
        if (!at || (known->second && known->second <= at)) return false;
        known->second = at;
        return true;
    }
    if (slot.earned.size() >= max_per_game) return false;
    slot.earned.emplace(id, at);
    return true;
}

void Book::read(std::string_view text) {
    Slot* current = nullptr;
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text = end == text.npos ? std::string_view{} : text.substr(end + 1);
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.starts_with('[')) {
            current = nullptr;
            const auto close = line.rfind(']');
            if (close == line.npos || !usable(line.substr(1, close - 1), 400)) continue;
            current = &slots_[std::string(line.substr(1, close - 1))];
            auto rest = line.substr(close + 1);
            if (rest.starts_with(' ')) rest.remove_prefix(1);
            uint64_t total = 0, stamp = 0;
            if (number(word(rest), total) && !current->total) current->total = static_cast<uint32_t>(std::min<uint64_t>(total, 100000));
            if (number(word(rest), stamp) && !current->stamp) current->stamp = stamp;
            continue;
        }
        uint64_t at = 0;
        if (current && number(word(line), at)) add(*current, std::string(line), at);
    }
}

void Book::open(const std::filesystem::path& file, const std::function<void(Book&)>& seed) {
    bool fresh = false;
    {
        std::lock_guard lock(mutex_);
        file_ = file;
        const auto text = file_io::readText(file, max_file);
        auto first = std::string_view(text).substr(0, text.find('\n'));
        if (first.ends_with('\r')) first.remove_suffix(1);
        if (first == header) read(std::string_view(text).substr(header.size()));
        else {
            fresh = true;
            // Damaged, or from a newer version: kept beside the new one, not written over.
            std::error_code error;
            if (std::filesystem::exists(file, error)) {
                auto kept = file; kept.replace_extension(L".unreadable.tsv");
                std::filesystem::copy_file(file, kept, std::filesystem::copy_options::overwrite_existing, error);
                if (error) file_.clear(); // Neither read nor kept: this run writes nothing.
            }
        }
    }
    if (fresh && seed) seed(*this);
}

bool Book::save() {
    std::lock_guard writing(writing_);
    std::string text;
    std::filesystem::path file;
    {
        std::lock_guard lock(mutex_);
        if (!dirty_ || file_.empty()) return false;
        text = std::string(header) + '\n';
        for (const auto& [key, slot] : slots_) {
            if (slot.earned.empty() && !slot.stamp) continue;
            text += '[' + key + "] " + std::to_string(slot.total) + ' ' + std::to_string(slot.stamp) + '\n';
            for (const auto& [id, at] : slot.earned) text += std::to_string(at) + ' ' + id + '\n';
        }
        file = file_;
        dirty_ = false;
    }
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (atomic_file::write(file, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()))) return true;
    std::lock_guard lock(mutex_);
    dirty_ = true;
    return false;
}

bool Book::learn(const std::string& game, std::string_view account, const SteamAchievements& list) {
    const auto key = slot(game, account);
    if (!usable(key, 400) || (!list.total && list.items.empty())) return false;
    std::lock_guard lock(mutex_);
    bool added = false;
    Slot* target = nullptr;
    if (const auto known = slots_.find(key); known != slots_.end()) target = &known->second;
    for (const auto& item : list.items) {
        if (!item.achieved || item.kept) continue;
        if (!target) target = &slots_[key];
        added |= add(*target, item.id, item.unlocked_at);
    }
    if (target && list.total && target->total != list.total) { target->total = list.total; dirty_ = true; }
    dirty_ |= added;
    return added;
}

bool Book::learn(const std::string& game, std::string_view account, const std::string& id, uint64_t at) {
    const auto key = slot(game, account);
    if (!usable(key, 400) || !usable(id, max_id)) return false;
    std::lock_guard lock(mutex_);
    const bool added = add(slots_[key], id, at);
    dirty_ |= added;
    return added;
}

uint32_t Book::apply(const std::string& game, std::string_view account, SteamAchievements& list) const {
    if (!shown_) return 0;
    uint32_t kept = 0;
    {
        std::lock_guard lock(mutex_);
        const auto* known = find(game, account);
        if (!known || known->earned.empty()) return 0;
        uint32_t achieved = 0;
        for (auto& item : list.items) {
            if (!item.achieved)
                if (const auto found = known->earned.find(item.id); found != known->earned.end()) {
                    item.achieved = item.kept = true;
                    item.unknown = false;
                    item.unlocked_at = found->second;
                    if (!item.earned_icon.empty()) item.icon = item.earned_icon;
                    ++kept;
                }
            achieved += item.achieved;
        }
        if (!list.total) list.total = std::max(known->total, static_cast<uint32_t>(known->earned.size()));
        // The whole list says how many; a part of it, or none, at least as many as are remembered.
        if (list.items.size() >= list.total && std::none_of(list.items.begin(), list.items.end(),
                [](const auto& item) { return item.unknown; })) list.unlocked = achieved;
        else list.unlocked = std::min(list.total, std::max({list.unlocked, achieved, static_cast<uint32_t>(known->earned.size())}));
    }
    if (kept) sortAchievements(list.items);
    return kept;
}

void Book::counts(const std::string& game, std::string_view account, uint32_t& unlocked, uint32_t& total) const {
    if (!shown_) return;
    std::lock_guard lock(mutex_);
    const auto* known = find(game, account);
    if (!known || known->earned.empty()) return;
    const auto count = static_cast<uint32_t>(known->earned.size());
    if (!total) total = std::max(known->total, count);
    unlocked = std::min(total, std::max(unlocked, count));
}

std::map<std::string, uint64_t> Book::of(const std::string& game, std::string_view account) const {
    std::lock_guard lock(mutex_);
    const auto* known = find(game, account);
    return known ? known->earned : std::map<std::string, uint64_t>{};
}

uint64_t Book::stamp(const std::string& game, std::string_view account) const {
    std::lock_guard lock(mutex_);
    const auto* known = find(game, account);
    return known ? known->stamp : 0;
}

void Book::stamp(const std::string& game, std::string_view account, uint64_t value) {
    std::lock_guard lock(mutex_);
    auto& target = slots_[slot(game, account)];
    if (target.stamp == value) return;
    target.stamp = value;
    dirty_ = true;
}

void seedFromHistory(Book& book, const achievement_history::History& history, uint64_t steam_id) {
    const auto steam = steam_id ? std::to_string(steam_id) : std::string{};
    for (const auto& item : history.unlocks) {
        const std::string_view store = std::string_view(item.game).substr(0, item.game.find(':'));
        if (store == "gog" || store == "epic" || store == "xbox") continue;
        if (store == "steam" && steam.empty()) continue;
        book.learn(item.game, store == "steam" ? std::string_view(steam) : std::string_view{}, item.id, item.at);
    }
}

SteamStats steamStats(const Book& book, const std::filesystem::path& steam_root, uint64_t steam_id, uint32_t app_id) {
    auto stats = readSteamStats(steam_root, steam_id, app_id);
    if (!steam_id || !app_id || !book.shown()) return stats;
    const auto game = steamGame(app_id), account = std::to_string(steam_id);
    auto unlocked = stats.achievements_unlocked, total = stats.achievements_total;
    book.counts(game, account, unlocked, total);
    if (unlocked == stats.achievements_unlocked && total == stats.achievements_total) return stats; // Steam knows them all.
    // Some are remembered only here: counted by the game's own list, when there is one (it may have dropped some since).
    if (auto list = readLocalAchievements(steam_root, steam_id, app_id, "english"); !list.items.empty()) {
        book.apply(game, account, list);
        unlocked = list.unlocked; total = list.total;
    }
    stats.achievements_unlocked = unlocked; stats.achievements_total = total;
    return stats;
}

bool learnSteam(Book& book, const std::filesystem::path& steam_root, uint64_t steam_id, const std::vector<uint32_t>& apps, const std::function<bool()>& cancelled) {
    if (steam_root.empty() || steam_id <= steam_id_offset) return false;
    const auto folder = steam_root / L"appcache" / L"stats";
    const auto user = std::to_wstring(steam_id - steam_id_offset);
    const auto account = std::to_string(steam_id);
    bool learned = false;
    for (const auto app : apps) {
        if (cancelled && cancelled()) break;
        if (!app) continue;
        std::error_code error;
        const auto time = std::filesystem::last_write_time(folder / (L"UserGameStats_" + user + L"_" + std::to_wstring(app) + L".bin"), error);
        if (error) continue;
        const auto stamp = static_cast<uint64_t>(time.time_since_epoch().count());
        const auto game = steamGame(app);
        if (book.stamp(game, account) == stamp) continue;
        auto list = readLocalAchievements(steam_root, steam_id, app, "english");
        if (list.items.empty()) list = readCachedAchievements(steam_root, steam_id, app);
        if (list.items.empty()) continue; // The game's own list has not come yet: looked at again next time.
        learned |= book.learn(game, account, list);
        book.stamp(game, account, stamp);
    }
    return learned;
}
}
