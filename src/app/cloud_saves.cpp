// Cloud saves of GOG and Epic games without the stores' clients (src/store/cloud_saves.hpp): brought together
// before a game starts and after it ends, when Zapisy says so. GOG's through its cloud storage with the game's own
// token from the account worker, Epic's through Legendary on its account worker. A start waits for them; pressing
// the game again starts it without waiting. Both sides changed: the player is asked, before the game starts.
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../library/save_snapshots.hpp"
#include "../platform/unix_time.hpp"
#include "../platform/user_config.hpp"
#include "../store/gog_cloud_saves.hpp"

#include <algorithm>
#include <chrono>
#include <cwctype>

using cloud_saves::Outcome;
using cloud_saves::Side;

namespace {
constexpr uint64_t fresh_ms = 60000; // Synced a moment ago: a start (asked for again after a picker) does not wait twice.

// What is here now, copied into the game's Launchme backups before the cloud's version replaces it.
cloud_saves::Safety safety(const std::string& key, const std::wstring& name, int keep) {
    const auto bucket = save_snapshots::bucketFor(save_center::gamesRoot(), key);
    cloud_saves::Safety result;
    result.backup = [bucket, key, name, keep](const std::vector<std::filesystem::path>& folders) {
        return save_snapshots::create(bucket, folders, std::max(keep, 3), name, key).ok;
    };
    result.undo = [bucket] {
        for (const auto& snapshot : save_snapshots::list(bucket)) if (!snapshot.undo) { save_snapshots::restore(bucket, snapshot.name); return; }
    };
    return result;
}
}

// Its store can keep its saves, and Launchme (not Galaxy) starts it. Linux builds have no cloud at GOG.
bool Launcher::storeCloudGame(const Game& game) const {
    if (!game.installed) return false;
    if (game.source == GameSource::epic) return game.epic_managed && epic_service_ && !epic_state_.account.empty();
    if (game.source != GameSource::gog || !gog_service_ || gog_state_.account.empty()) return false;
#if !defined(_WIN32) && !defined(__APPLE__)
    if (!compatGame(game)) return false;
#endif
    auto program = std::filesystem::path(primaryGameAction(game).target).filename().wstring();
    std::transform(program.begin(), program.end(), program.begin(), towlower);
    return program != L"galaxyclient.exe";
}
bool Launcher::storeCloudWanted(const Game& game) const {
    return settings_.store_cloud && storeCloudGame(game) && !settings_.store_cloud_skip.contains(gameKey(game));
}

// The network and the files: a worker finds the folders (and GOG's client), the account worker gives the token or
// runs Legendary, `done` gets the outcome on the UI thread.
void Launcher::storeCloudRun(const Game& game, Side side, std::shared_ptr<std::atomic_bool> stop, std::function<void(Launcher&, const cloud_saves::Result&)> done) {
    const auto alive = alive_; const auto hwnd = hwnd_;
    const auto key = gameKey(game);
    const auto expected = side == Side::automatic ? std::string{} : store_cloud_.at(key).revision;
    const auto prefix = saveWinePrefix(game);
    const auto safe = safety(key, game.name, save_center::keepCount(settings_));
    const auto folder = userConfigDirectory() / L"cloud-saves";
    const auto cancel = [alive, stop] { return !alive->load() || stop->load(); };
    const auto finish = [hwnd, alive, done](const cloud_saves::Result& result) { UiPost{hwnd, alive}([done, result](Launcher& app) { done(app, result); }); };
    const auto install = game.install_directory;
#ifdef _WIN32
    const auto folders = [install] { return cloud_saves::systemFolders(install); };
#else
    const bool windows = compatGame(game);
    const auto folders = [install, prefix, windows] { return windows ? cloud_saves::prefixFolders(install, prefix) : cloud_saves::systemFolders(install); };
#endif
    const auto broken = workFailed([done](Launcher& app) { done(app, {Outcome::failed}); });
    if (game.source == GameSource::epic) {
        work_.start([=] {
            cloud_saves::EpicRequest request;
            request.folders = folders();
            request.state = folder / (L"epic-" + text_encoding::wideLenient(key_codec::encode(game.source_id)) + L".state");
            request.side = side; request.safety = safe;
            request.expected_revision = expected;
            UiPost{hwnd, alive}([=, request = std::move(request)](Launcher& app) mutable {
                if (!app.epic_service_) { done(app, {Outcome::unreachable}); return; }
                auto answer = std::make_shared<std::future<cloud_saves::Result>>(app.epic_service_->saves(game, std::move(request), stop));
                app.work_.start([=] {
                    cloud_saves::Result result{Outcome::unreachable};
                    try { result = answer->get(); } catch (...) {} // The account worker shut down.
                    finish(result);
                }, broken);
            });
        }, broken);
        return;
    }
    work_.start([=] {
        gog_cloud::Request request;
        request.folders = folders();
        request.state = folder / (L"gog-" + text_encoding::wideLenient(key_codec::encode(game.source_id)) + L".state");
        request.side = side; request.safety = safe;
        request.expected_revision = expected;
        const auto client = gog_cloud::client(game.source_id, !request.folders.windows, gog_cloud::send, cancel);
        if (!client) { finish({cancel() ? Outcome::cancelled : Outcome::unreachable}); return; }
        if (!client->enabled) { finish({Outcome::unsupported}); return; }
        request.game = *client;
        UiPost{hwnd, alive}([=, request = std::move(request)](Launcher& app) mutable {
            if (!app.gog_service_) { done(app, {Outcome::unreachable}); return; }
            using Token = std::optional<gog::Service::GameToken>;
            auto answer = std::make_shared<std::future<Token>>(app.gog_service_->gameToken(request.game.id, request.game.secret));
            app.work_.start([=, request = std::move(request)]() mutable {
                Token token;
                try { if (answer->wait_for(std::chrono::seconds(60)) == std::future_status::ready) token = answer->get(); } catch (...) {}
                if (!token) { finish({cancel() ? Outcome::cancelled : Outcome::unreachable}); return; }
                request.user = token->user; request.token = std::move(token->access);
                finish(gog_cloud::sync(request, gog_cloud::send, cancel));
            }, broken);
        });
    }, broken);
}

void Launcher::storeCloudSync(const Game& game, Side side, std::function<void(Launcher&, const cloud_saves::Result&)> then) {
    const auto key = gameKey(game);
    auto& state = store_cloud_[key];
    if (state.account != game.epic_player.get()) {
        if (state.running) { if (then) then(*this, {Outcome::cancelled}); return; }
        state = {};
        state.account = game.epic_player.get();
    }
    if (then) state.then.push_back(std::move(then));
    if (state.running) return;
    state.running = true;
    state.stop = std::make_shared<std::atomic_bool>(false);
    if (settingsOpen() && savesPage()) buildSettingsRows();
    store_cloud_run_(*this, game, side, state.stop, [key, name = game.name](Launcher& app, const cloud_saves::Result& result) {
        auto& state = app.store_cloud_[key];
        state.running = false;
        state.outcome = result.outcome;
        state.at = GetTickCount64();
        state.cloud_time = result.cloud_time; state.local_time = result.local_time;
        state.revision = result.revision;
        diagnostics::log("info", "Cloud saves of a store: outcome " + std::to_string(static_cast<int>(result.outcome)) + ", files " + std::to_string(result.files));
        if (result.outcome == Outcome::downloaded || result.outcome == Outcome::uploaded)
            app.showNotification(NotificationKind::download, name,
                                 result.outcome == Outcome::downloaded ? tr(L"Pobrano zapisy z chmury") : tr(L"Zapisy wysłane do chmury"), 0, {NoticeTarget::Action::history});
        if (result.outcome == Outcome::downloaded) app.saveCenterLoad(true); // The copy made before it.
        for (auto& next : std::exchange(state.then, {})) next(app, result);
        if (app.settingsOpen() && app.savesPage()) app.buildSettingsRows();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

// From launchGame: true, the start waits for the saves and comes back by itself.
bool Launcher::storeCloudBefore(const Game& game, bool via_steam) {
    const auto key = gameKey(game);
    if (store_cloud_pass_ == key) return false;
    if (!store_cloud_wait_.empty()) { // Pressed again: it does not wait any longer.
        if (store_cloud_wait_ == key) if (const auto state = store_cloud_.find(key); state != store_cloud_.end() && state->second.stop) state->second.stop->store(true);
        return true;
    }
    // A manual restore may be writing files even when automatic sync is off or Legendary is busy.
    auto state = store_cloud_.find(key);
    if (state != store_cloud_.end() && state->second.account != game.epic_player.get()) {
        if (state->second.running) { navigationBoundary(); return true; }
        store_cloud_.erase(state);
        state = store_cloud_.end();
    }
    if (state == store_cloud_.end() || !state->second.running) {
        if (!storeCloudWanted(game)) return false;
        const bool conflict = state != store_cloud_.end() && state->second.outcome == Outcome::conflict;
        if (game.source == GameSource::epic && epic_service_->busy()) {
            if (conflict) askStoreCloud(game, true, via_steam);
            return conflict;
        }
        if (!conflict && state != store_cloud_.end() && GetTickCount64() - state->second.at < fresh_ms) return false;
    }
    store_cloud_wait_ = key;
    dismissMenu();
    showNotification(NotificationKind::launch, game.name, tr(L"Synchronizacja zapisów w chmurze…"));
    storeCloudSync(game, Side::automatic, [game, via_steam](Launcher& app, const cloud_saves::Result& result) {
        app.store_cloud_wait_.clear();
        if (result.outcome == Outcome::conflict) { app.askStoreCloud(game, true, via_steam); return; }
        // The game still starts: what is played now is told apart at the next sync.
        if (result.outcome == Outcome::unreachable || result.outcome == Outcome::failed) app.storeCloudFailed(game, result);
        app.storeCloudLaunch(game, via_steam);
    });
    return true;
}
void Launcher::storeCloudLaunch(const Game& game, bool via_steam) {
    store_cloud_pass_ = gameKey(game);
    launchGame(game, via_steam);
    store_cloud_pass_.clear();
}
void Launcher::storeCloudFailed(const Game& game, const cloud_saves::Result& result) {
    showNotification(NotificationKind::error, game.name,
                     result.outcome == Outcome::unreachable ? tr(L"Chmura zapisów nie odpowiada. Zapisy zostają na tym komputerze.")
                                                            : tr(L"Synchronizacja zapisów nie powiodła się. Zapisy na tym komputerze są bez zmian."),
                     0, {NoticeTarget::Action::saves, gameKey(game), account_});
}

// A finished game: what it saved goes up.
void Launcher::storeCloudAfter(const Game& game) {
    if (!storeCloudWanted(game)) return;
    storeCloudSync(game, Side::automatic, [game](Launcher& app, const cloud_saves::Result& result) {
        if (result.outcome == Outcome::conflict)
            app.showNotification(NotificationKind::error, game.name, tr(L"Inne zapisy w chmurze i na tym komputerze. Wybierz, które zostają."), 0, {NoticeTarget::Action::saves, gameKey(game), app.account_});
        else if (result.outcome == Outcome::unreachable || result.outcome == Outcome::failed) app.storeCloudFailed(game, result);
    });
}

void Launcher::askStoreCloud(const Game& game, bool launch, bool via_steam) {
    if (exit_prompt_ && (prompt_kind_ != PromptKind::cloud_saves || gameKey(store_cloud_game_) != gameKey(game))) {
        showNotification(NotificationKind::error, game.name, tr(L"Inne zapisy w chmurze i na tym komputerze. Wybierz, które zostają."), 0,
                         {NoticeTarget::Action::saves, gameKey(game), account_});
        return;
    }
    dismissMenu();
    store_cloud_game_ = game;
    store_cloud_launch_ = launch; store_cloud_via_steam_ = via_steam;
    prompt_kind_ = PromptKind::cloud_saves;
    exit_prompt_ = 2; // Anuluj: neither version goes by accident.
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::storeCloudAnswer(int choice) { // 0 the cloud's, 1 this computer's, 2 cancel.
    const auto game = std::exchange(store_cloud_game_, Game{});
    if (choice != 0 && choice != 1) return;
    const auto state = store_cloud_.find(gameKey(game));
    if (state == store_cloud_.end() || state->second.running || state->second.account != game.epic_player.get() || state->second.outcome != Outcome::conflict) return;
    if (sessionState(game) != SessionState::none) { // Started since.
        showNotification(NotificationKind::error, game.name, tr(L"Zamknij grę przed przywróceniem zapisów."), 0, {NoticeTarget::Action::temporary});
        return;
    }
    const bool launch = store_cloud_launch_, via_steam = store_cloud_via_steam_;
    if (launch) store_cloud_wait_ = gameKey(game);
    storeCloudSync(game, choice == 0 ? Side::cloud : Side::local, [game, launch, via_steam](Launcher& app, const cloud_saves::Result& result) {
        if (launch) app.store_cloud_wait_.clear();
        // Not settled: the game does not start over a choice that did not go through.
        if (result.outcome == Outcome::conflict) { app.askStoreCloud(game, launch, via_steam); return; }
        if (result.outcome != Outcome::downloaded && result.outcome != Outcome::uploaded && result.outcome != Outcome::synced) {
            if (result.outcome != Outcome::cancelled) app.storeCloudFailed(game, result);
            return;
        }
        if (launch) app.storeCloudLaunch(game, via_steam);
    });
}
std::array<std::wstring, 2> Launcher::storeCloudDates() const {
    const auto state = store_cloud_.find(gameKey(store_cloud_game_));
    const auto when = [](int64_t time) { return time > 0 ? save_center::whenLabel(static_cast<uint64_t>(time)) : std::wstring(tr(L"nieznana data")); };
    if (state == store_cloud_.end()) return {};
    return {when(state->second.cloud_time), when(state->second.local_time)};
}

std::wstring Launcher::storeCloudLabel(const Game& game) const {
    const auto found = store_cloud_.find(gameKey(game));
    if (found == store_cloud_.end()) return tr(L"Synchronizuj");
    if (found->second.running) return tr(L"Synchronizacja…");
    if (game.source == GameSource::epic) {
        const auto pref = settings_.epic_launch_accounts.find(game.source_id);
        if (found->second.account != epic_state_.resolve(game, pref == settings_.epic_launch_accounts.end() ? std::string{} : pref->second))
            return tr(L"Synchronizuj");
    }
    switch (found->second.outcome) {
    case Outcome::synced: case Outcome::downloaded: case Outcome::uploaded: return tr(L"Zsynchronizowane");
    case Outcome::conflict: return tr(L"Wybierz wersję");
    case Outcome::unsupported: return tr(L"Gra nie ma chmury");
    default: return tr(L"Spróbuj ponownie");
    }
}
// Its row on the game's Zapisy page.
void Launcher::storeCloudActivate(const Game& original) {
    Game game = original;
    if (const auto state = store_cloud_.find(gameKey(game)); state != store_cloud_.end() && state->second.running) { navigationBoundary(); return; }
    if (sessionState(game) != SessionState::none || (game.source == GameSource::epic && epic_service_->busy())) {
        showNotification(NotificationKind::error, game.name, sessionState(game) != SessionState::none ? tr(L"Gra jest uruchomiona") : tr(L"Najpierw dokończ lub anuluj bieżące pobieranie."), 0, {NoticeTarget::Action::temporary});
        return;
    }
    if (chooseEpicAccount(game, library_manager_ui::EpicPick::saves)) return;
    audio_.context();
    storeCloudSync(game, Side::automatic, [game](Launcher& app, const cloud_saves::Result& result) {
        if (result.outcome == Outcome::conflict) app.askStoreCloud(game, false, false);
        else if (result.outcome == Outcome::unreachable || result.outcome == Outcome::failed) app.storeCloudFailed(game, result);
    });
}
