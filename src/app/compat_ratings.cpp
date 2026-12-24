// Linux: how a game runs through Proton and on the Steam Deck (src/net/protondb.hpp): ProtonDB's tier
// and Valve's Deck rating for a Steam game, or a Windows game whose umu-database ID is a Steam app
// (umu-<app ID>). Shown in the desktop window's details pane and on the game's Proton / Wine page.
#include "launcher.hpp"
#include "../library/game_log.hpp"
#include "../platform/user_config.hpp"

#ifndef _WIN32
#include "../i18n/i18n.hpp"
#include "../library/compat_tools.hpp"
#include "../library/launch_options_store.hpp"
#include "../net/http.hpp"
#include "../net/url_encoding.hpp"

#include <ctime>
#endif

#ifdef _WIN32
std::vector<GameBadge> Launcher::protonDbBadges(const Game&) { return {}; }
void Launcher::openProtonDb(const Game&) {}
#else
std::vector<GameBadge> Launcher::protonDbBadges(const Game& game) {
#ifdef __APPLE__ // They rate Proton on Linux: "Platinum" there says nothing of Apple's toolkit.
    (void)game;
    return {};
#else
    if (!settings_.protondb) return {}; // Media i dane → ProtonDB off: neither asked nor shown.
    const auto key = gameKey(game);
    if (key.empty() || !isGame(game)) return {};
    if (const auto found = protondb_.find(key); found != protondb_.end()) return protondb::badges(found->second.summary);
    if (!protondb_requested_.insert(key).second) return {};
    // Which Steam app it is: its own, else the one umu-database names for the store's game.
    const uint32_t steam = game.source == GameSource::steam ? game.app_id : 0;
    const auto launch = !steam && compatGame(game) ? launch_options_store::compatLaunch(game) : nullptr;
    if (!steam && !launch) return {};
    const auto alive = alive_; const auto hwnd = hwnd_;
    work_.start([alive, hwnd, key, steam, launch] {
        uint32_t app = steam;
        if (!app && launch) app = launch->steam_app_id ? launch->steam_app_id : protondb::steamAppOf(compat_tools::gameId(*launch, compat_tools::systemRoots().config));
        if (!app || !alive->load()) return;
        const auto folder = userConfigDirectory() / L"protondb";
        const auto now = static_cast<uint64_t>(std::time(nullptr));
        auto summary = protondb::cached(folder, app, now);
        if (!summary) {
            summary = protondb::fetch(app, [](const std::wstring& url) { return httpGet(url, L"", 256 * 1024); });
            if (summary) protondb::store(folder, app, *summary, now);
        }
        if (!summary || !alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [key, app, summary = *summary](Launcher& launcher) {
            launcher.protondb_[key] = {app, summary};
            if (launcher.settingsOpen() && launcher.compatSettingsPage()) launcher.buildSettingsRows();
            InvalidateRect(launcher.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
    return {};
#endif
}

void Launcher::openProtonDb(const Game& game) {
    if (!profileMay(profiles::Action::browse_web)) return;
#ifdef __APPLE__
    const auto page = L"https://www.applegamingwiki.com/w/index.php?search=" + url_encoding::component(game.name);
#else
    const auto found = protondb_.find(gameKey(game));
    if (found == protondb_.end() || !found->second.app) return;
    const auto page = protondb::page(found->second.app);
#endif
    if (execute_(hwnd_, GameAction{page, {}, {}, ActionKind::open_client}) <= 32)
        showNotification(NotificationKind::error, tr(L"Nie można otworzyć strony"), page);
}
#endif

const pcgamingwiki::Facts* Launcher::pcgwFacts(const Game& game) {
    if (!settings_.pcgw_enabled) return nullptr;
    const auto key = gameKey(game);
    if (key.empty() || !isGame(game)) return nullptr;
    if (const auto found = pcgw_facts_.find(key); found != pcgw_facts_.end())
        return found->second.hasAny() ? &found->second : nullptr;
    if (!runtime_started_ || game.kind == GameKind::nonsteam && !game.rom.empty()) return nullptr;
    if (!pcgw_requested_.insert(key).second) return nullptr;
    const uint32_t steam = game.source == GameSource::steam ? game.app_id : 0;
    const std::wstring title = game.name;
    const auto cache_file = userConfigDirectory() / L"cache" / L"pcgamingwiki" /
                            (game_log::slug(title, key) + ".pcgw.json");
    auto post = uiPost();
    work_.start([post, alive = alive_, key, steam, title, cache_file] {
        if (!alive->load()) return;
        auto facts = pcgamingwiki::fetch(steam, title, cache_file);
        if (!alive->load()) return;
        pcgamingwiki::Facts stored = facts ? std::move(*facts) : pcgamingwiki::Facts{};
        post([key, stored = std::move(stored)](Launcher& self) mutable {
            self.pcgw_facts_[key] = std::move(stored);
            InvalidateRect(self.hwnd_, nullptr, FALSE);
        });
    });
    return nullptr;
}

std::wstring Launcher::protonDbLabel(const Game& game) {
    std::wstring result;
    for (const auto& badge : protonDbBadges(game)) result += (result.empty() ? L"" : L" · ") + badge.text;
    return result;
}

GameBadge Launcher::antiCheatBadge(const Game& game) {
    if (!isGame(game)) return {};
#if (defined(_WIN32) || defined(__APPLE__)) && !defined(LAUNCHME_UI_TEST)
    return {}; // AreWeAntiCheatYet tells of Linux and Proton: elsewhere "does not work" would be wrong.
#else
    if (!anticheat_db_) {
        if (!runtime_started_ || anticheat_requested_) return {};
        anticheat_requested_ = true;
        const auto cache_file = userConfigDirectory() / L"cache" / L"anticheat.json";
        auto post = uiPost();
        work_.start([post, alive = alive_, cache_file] {
            if (!alive->load()) return;
            auto db = compat_intel::loadAntiCheatDb(cache_file, true);
            if (!alive->load() || !db) return;
            post([db = std::move(*db)](Launcher& self) mutable {
                self.anticheat_db_ = std::move(db);
                InvalidateRect(self.hwnd_, nullptr, FALSE);
            });
        });
        return {};
    }
    const compat_intel::AntiCheatQuery q{
        game.source == GameSource::steam ? game.app_id : 0u,
        game.epic_namespace,
        game.name,
    };
    const auto info = anticheat_db_->resolve(q);
    if (!info) return {};
    return {compat_intel::statusBadgeLabel(*info), compat_intel::blocked(*info) ? GameBadge::Mark::blocked : GameBadge::Mark::allowed};
#endif
}
