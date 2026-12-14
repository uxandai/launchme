// Aktualizuj for the games Launchme installed from Epic (Legendary), GOG (offline installers) and
// Amazon (Nile), next to Xbox's own (xbox.cpp), and a Steam update the client holds back.
// Epic and GOG are asked through their account workers (store_gateway_: the token stays there),
// read-only; Amazon's answer comes with its sync (`nile list-updates`). The update itself is the
// same install window, in the game's own folder: Legendary repairs and updates, Nile downloads the
// changed files, GOG runs the newer offline installer over the installation.
#include "launcher.hpp"
#include "../store/epic_legendary.hpp"
#include "../store/store_updates.hpp"

#include <algorithm>
#include <future>

namespace {
constexpr uint64_t recheck_ms = 6ull * 60 * 60 * 1000; // The same accounts and games: asked again after 6 h.
constexpr auto answer_wait = std::chrono::seconds(25);

std::optional<HttpResponse> await(std::future<std::optional<HttpResponse>> pending) {
    if (!pending.valid() || pending.wait_for(answer_wait) != std::future_status::ready) return {};
    try { return pending.get(); } catch (...) { return {}; } // The account service closed.
}
std::string_view body(const HttpResponse& response) {
    return {reinterpret_cast<const char*>(response.body.data()), response.body.size()};
}
}

bool Launcher::gameUpdateAvailable(const Game& game) const {
    if (!game.installed || game.install_directory.empty()) return false;
    switch (game.source) {
    case GameSource::xbox: return xboxUpdateAvailable(game);
    case GameSource::epic: return game.epic_managed && !epic_state_.account.empty() && store_updates_.contains(store_updates::key("epic", game.source_id));
    case GameSource::gog: return !gog_state_.account.empty() && store_updates_.contains(store_updates::key("gog", game.source_id));
    case GameSource::amazon:
        return !amazon_state_.account.empty() && std::find(amazon_state_.updates.begin(), amazon_state_.updates.end(), game.source_id) != amazon_state_.updates.end();
    case GameSource::steam: return game.steam_update_waiting && !aureliaManaged(game); // Aurelia's page has its own Aktualizuj.
    default: return false;
    }
}

void Launcher::openGameUpdate(const Game& game) {
    if (!gameUpdateAvailable(game)) return;
    switch (game.source) {
    case GameSource::xbox: openXboxUpdate(game); return;
    case GameSource::steam:
        // Steam has no address that starts an update: its Downloads page, where it waits.
        dismissMenu();
        if (execute_(hwnd_, {L"steam://open/downloads", {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, L"Steam", tr(L"Nie można otworzyć Steama."));
        return;
    case GameSource::epic: openEpicInstall(game); break;
    case GameSource::gog: openGogInstall(game); break;
    case GameSource::amazon: openAmazonInstall(game); break;
    default: return;
    }
    // The same folder: each store's helper updates the installation where it is. GOG's window first
    // loads its installers (busy, nothing downloaded yet): the folder is set then too.
    const auto& ui = gog_install_ui_;
    const bool transfer = ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::loading;
    if (ui.open && ui.game.source == game.source && ui.game.source_id == game.source_id && !transfer) {
        gog_install_ui_.request.install_directory = game.install_directory;
        gog_install_ui_.update = true;
    }
}

void Launcher::storeUpdateInstalled(const Game& game) {
    if (game.source == GameSource::epic) store_updates_.erase(store_updates::key("epic", game.source_id));
    else if (game.source == GameSource::gog) store_updates_.erase(store_updates::key("gog", game.source_id));
    else if (game.source == GameSource::amazon) std::erase(amazon_state_.updates, game.source_id);
}

void Launcher::checkStoreUpdates() {
    if (!runtime_started_ || store_updates_running_) return;
    const bool epic = epic_service_ && !epic_state_.account.empty();
    const bool gog = gog_service_ && !gog_state_.account.empty();
    std::vector<std::string> gog_games;
    bool epic_games = false;
    for (const auto* list : {&store_library_, &store_private_library_}) for (const auto& game : *list) {
        if (!game.installed) continue;
        if (gog && game.source == GameSource::gog) gog_games.push_back(game.source_id);
        epic_games |= epic && game.source == GameSource::epic && game.epic_managed;
    }
    std::sort(gog_games.begin(), gog_games.end());
    gog_games.erase(std::unique(gog_games.begin(), gog_games.end()), gog_games.end());
    // Asked again when the accounts or the installed games change, otherwise every few hours.
    std::string signature = (epic_games ? epic_state_.account : std::string{}) + "|" + (gog ? gog_state_.account : std::string{});
    for (const auto& id : gog_games) signature += "|" + id;
    const auto now = GetTickCount64();
    if (signature == store_updates_signature_ && now - store_updates_at_ < recheck_ms) return;
    store_updates_signature_ = signature; store_updates_at_ = now;
    if (!epic_games && gog_games.empty()) { store_updates_.clear(); return; }
    store_updates_running_ = true;
    const auto generation = ++store_updates_generation_;
    const auto deliver = [post = uiPost(), generation](std::set<std::string> keys) {
        post([generation, keys = std::move(keys)](Launcher& app) mutable { app.storeUpdatesFinished(generation, std::move(keys)); });
    };
    const bool started = work_.start([gateway = store_gateway_, config = userConfigDirectory(), epic_games, gog_games, deliver] {
        std::set<std::string> keys;
        if (epic_games) {
            const auto installed = epic::installedVersions(config);
            std::future<std::optional<HttpResponse>> pending;
            if (!installed.empty()) { std::lock_guard lock(gateway->mutex); if (gateway->epic) pending = gateway->epic->request({store_updates::epic_assets_url}); }
            if (const auto answer = await(std::move(pending)); answer && answer->status == 200)
                for (const auto& app : store_updates::epicUpdates(installed, store_updates::epicBuilds(body(*answer)))) keys.insert(store_updates::key("epic", app));
        }
        // GOG: only the games installed through Launchme with a known installer (its .version marker).
        size_t asked = 0;
        for (const auto& id : gog_games) {
            const auto installed = store_updates::readGogInstalled(config, id);
            if (!installed || ++asked > 64) continue;
            std::future<std::optional<HttpResponse>> pending;
            { std::lock_guard lock(gateway->mutex); if (gateway->gog) pending = gateway->gog->request({store_updates::gogProductsUrl(id)}); }
            const auto answer = await(std::move(pending));
            if (!answer || answer->status != 200) continue;
            if (const auto variants = gog::parseInstallers(body(*answer), id); variants && store_updates::gogUpdate(*installed, *variants))
                keys.insert(store_updates::key("gog", id));
        }
        deliver(std::move(keys));
    }, [deliver](std::exception_ptr) { deliver({}); });
    if (!started) store_updates_running_ = false;
}

void Launcher::storeUpdatesFinished(uint32_t generation, std::set<std::string> keys) {
    if (generation != store_updates_generation_) return;
    store_updates_running_ = false;
    if (keys == store_updates_) return;
    store_updates_ = std::move(keys);
    InvalidateRect(hwnd_, nullptr, FALSE);
}
