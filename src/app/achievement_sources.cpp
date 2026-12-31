// Where the achievements earned in a running game come from (achievement_watch.hpp) and which of them get a card
// over it (achievement_toasts.cpp), as chosen in Ustawienia → System → Osiągnięcia. A DRM-free game's saves and the
// Steam client's file are looked at there; here are the lists asked for now and then: Steam's through Aurelia,
// Epic's, RetroAchievements', Xbox Live's and the PlayStation emulators' own trophies. GOG's comet says the name at
// once, its list gives the rest.
#include "launcher.hpp"
#include "../library/achievement_watch.hpp"
#include "../library/emulation_intros.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/unix_time.hpp"

#include <thread>

namespace {
using achievement_watch::Source;
constexpr uint64_t lost_ms = 60000;                  // A list that never came: asked for again.
constexpr uint64_t none_ms = 600000;                 // A game without achievements: hardly ever.
constexpr auto store_settle = std::chrono::seconds(5); // A store hears of the last unlock as the game closes.
constexpr size_t icon_limit = 2 * 1024 * 1024;

// The picture from this computer, the achievements screen's cache, or its address (kept in that cache).
std::shared_ptr<const std::vector<uint8_t>> picture(const std::wstring& icon, const std::filesystem::path& cache) {
    if (icon.empty()) return {};
    const auto share = [](std::vector<uint8_t> bytes) { return bytes.empty() ? nullptr : std::make_shared<const std::vector<uint8_t>>(std::move(bytes)); };
    if (!icon.starts_with(L"https://")) return share(file_io::readBytes(icon, icon_limit));
    const auto file = cache / achievementIconCacheName(icon);
    if (auto kept = file_io::readBytes(file, icon_limit); !kept.empty()) return share(std::move(kept));
    HttpBudget budget(4000);
    auto reply = httpGet(icon, L"Accept: image/jpeg, image/png\r\n", icon_limit);
    const bool usable = reply.status == 200 && reply.body.size() >= 64 &&
        ((reply.body[0] == 0xff && reply.body[1] == 0xd8) || (reply.body[0] == 0x89 && reply.body[1] == 'P'));
    if (!usable) return {};
    std::error_code error;
    std::filesystem::create_directories(cache, error);
    atomic_file::write(file, std::span<const uint8_t>(reply.body));
    return share(std::move(reply.body));
}
}

Source Launcher::achievementSource(const Game& game) const {
    if (!isGame(game) || appEntry(game) || game.kind == GameKind::catalog) return Source::none;
    if (game.source == GameSource::steam && game.kind == GameKind::steam && game.app_id) {
        if (!account_) return Source::none;
        const bool aurelia = aurelia_playing_.contains(game.app_id) || (aurelia_library_source_ && !aurelia_steam_client_);
        return aurelia ? Source::aurelia : Source::steam;
    }
    if (const auto console = emulation_intros::slugForGame(game); !console.empty()) return console == L"ps3" || console == L"ps4" ? Source::trophies : Source::retro;
    if (recompAchievementTarget(game).has_value()) return Source::recomp;
    if (!localAchievementsFolder(game).empty()) return Source::local;
    if (game.source == GameSource::gog) return Source::gog;
    if (game.source == GameSource::epic) return Source::epic;
    return xboxAchievements(game) ? Source::xbox : Source::none;
}

bool Launcher::achievementCardsFor(Source source) const {
    if (!settings_.achievement_cards) return false;
    switch (source) {
    case Source::local: return settings_.achievement_local;
    case Source::recomp: return settings_.achievement_recomp;
    case Source::steam: return settings_.steam_achievement_toasts;
    case Source::aurelia: return settings_.achievement_aurelia;
    case Source::gog: return settings_.achievement_gog;
    case Source::epic: return settings_.achievement_epic;
    case Source::xbox: return settings_.achievement_xbox;
    case Source::retro: return settings_.achievement_retro;
    case Source::trophies: return settings_.achievement_trophies;
    case Source::none: break;
    }
    return false;
}

void Launcher::askAchievementList(const std::string& key, const Game& game, Source source) {
    if (source == Source::aurelia) {
        aurelia::Request request{aurelia::Command::achievements, game.app_id};
        request.language = i18n::steamLanguage();
        aureliaRequest(std::move(request), [key, game](Launcher& app, aurelia::Reply reply) {
            if (!reply.ok) return;
            auto list = aurelia::achievements(reply.data);
            app.keepEarned(game, list);
            app.achievementListSeen(key, list);
        });
        return;
    }
    // Its answer passes achievementsArrived. Not `refresh`: that would look the game itself up again (a ROM's hash).
    if (const auto known = plugin_achievements_.find(key); known != plugin_achievements_.end() && known->second.pending &&
        GetTickCount64() - known->second.checked_at < lost_ms) return;
    requestPluginAchievements(game, true, false, false);
}

void Launcher::watchAchievementList(const std::string& key, AchievementWatch& watch) {
    const auto now = GetTickCount64();
    if (now < watch.next_at) return;
    const auto every = achievement_watch::every(watch.source);
    if (!every && watch.baseline) return;
    watch.next_at = now + (every ? every : lost_ms);
    askAchievementList(key, watch.game, watch.source); // May answer at once: `watch` is not used after it.
}

// The game is over: one more look, once the store has heard of its last unlock.
void Launcher::lastAchievementLook(const std::string& key, AchievementWatch& watch) {
    watch.ended_at = GetTickCount64();
    work_.start([key, generation = watch.generation, alive = alive_, post = uiPost()] {
        for (auto waited = std::chrono::milliseconds(0); waited < store_settle && alive->load(); waited += std::chrono::milliseconds(100))
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!alive->load()) return;
        post([key, generation](Launcher& app) {
            const auto found = app.achievement_watch_.find(key);
            if (found == app.achievement_watch_.end() || found->second.generation != generation || !found->second.ended_at) return;
            found->second.asked_last = true;
            app.askAchievementList(key, found->second.game, found->second.source);
        });
    });
}

// A running game's list came: what is new in it is shown.
void Launcher::achievementListSeen(const std::string& key, const SteamAchievements& list) {
    const auto found = achievement_watch_.find(key);
    if (found == achievement_watch_.end() || !achievement_watch::byList(found->second.source)) return;
    auto& watch = found->second;
    const auto since = watch.baseline ? watch.since - std::min(watch.since, achievement_watch::clock_slack) : watch.since;
    std::vector<SteamAchievement> earned;
    for (const auto* item : achievement_watch::fresh(list, watch.unlocked, since, watch.baseline)) earned.push_back(*item);
    for (const auto& item : list.items) if (item.achieved && !item.kept) watch.unlocked.insert(item.id);
    watch.baseline = true;
    if (list.items.empty()) watch.next_at = GetTickCount64() + none_ms;
    const auto game = watch.game;
    const bool told = watch.source == Source::gog; // comet has announced them.
    if (watch.ended_at && watch.asked_last) achievement_watch_.erase(found);
    if (!told) showEarnedAchievements(game, std::move(earned), list.unlocked, list.total);
}

void Launcher::showEarnedAchievements(const Game& game, std::vector<SteamAchievement> earned, uint32_t unlocked, uint32_t total) {
    if (earned.empty()) return;
    const auto cache = userConfigDirectory() / L"achievements" / text_encoding::wideLenient(gameCacheKey(game));
    work_.start([earned = std::move(earned), cache, unlocked, total, alive = alive_, post = uiPost()] {
        std::vector<AchievementToast> toasts;
        for (const auto& item : earned) {
            if (!alive->load()) return;
            toasts.push_back({item.name, item.description, picture(item.icon, cache), item.global_percent, unlocked, total});
        }
        post([toasts = std::move(toasts)](Launcher& app) mutable { for (auto& toast : toasts) app.queueAchievementToast(std::move(toast)); });
    });
}

// comet's word: a name, and whatever the game's list knows of it.
void Launcher::gogAchievementEarned(const std::wstring& name) {
    if (!settings_.gog_comet || !achievementCardsFor(Source::gog)) return;
    for (auto& [key, watch] : achievement_watch_) {
        if (watch.source != Source::gog || watch.ended_at) continue;
        const auto known = plugin_achievements_.find(key);
        if (known == plugin_achievements_.end()) continue;
        for (const auto& item : known->second.list.items)
            if (item.name == name || item.id == text_encoding::utf8Lenient(name)) {
                auto earned = item;
                if (!item.earned_icon.empty()) earned.icon = item.earned_icon;
                watch.unlocked.insert(item.id);
                showEarnedAchievements(watch.game, {std::move(earned)}, static_cast<uint32_t>(watch.unlocked.size()), known->second.list.total);
                return;
            }
    }
    queueAchievementToast({name, L"GOG", {}});
}
