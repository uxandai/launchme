// Aktualizuj for the games Launchme installed from Epic (Legendary), GOG (offline installers) and
// Amazon (Nile), next to Xbox's own (xbox.cpp), and a Steam update the client holds back.
// Epic and GOG are asked through their account workers (store_gateway_: the token stays there),
// read-only; Amazon's answer comes with its sync (`nile list-updates`). The update itself is the
// itch.io is asked with the account's API key. The update itself is the
// same install window, in the game's own folder: Legendary repairs and updates, Nile downloads the
// changed files, GOG runs the newer offline installer over the installation.
#include "launcher.hpp"
#include "../store/epic_legendary.hpp"
#include "../store/store_updates.hpp"
#include "../library/openbnet.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <future>

namespace {
constexpr uint64_t recheck_ms = 6ull * 60 * 60 * 1000; // The same accounts and games: asked again after 6 h.
constexpr uint64_t retry_ms = 5 * 60 * 1000;
constexpr uint64_t next_batch_ms = 30000;
constexpr size_t gog_batch_size = 64;
constexpr size_t itch_batch_size = 24;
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
#ifdef _WIN32
    case GameSource::ubisoft: return settings_.ubisoft_method == AppSettings::UbisoftMethod::direct && game.client_update_waiting;
#endif
    case GameSource::xbox: return xboxUpdateAvailable(game);
    case GameSource::battlenet: return game.client_update_waiting || (settings_.openbnet_enabled && game.openbnet_managed && store_updates_.contains(store_updates::key("bnet", game.source_id)));
    case GameSource::epic: return game.epic_managed && !epic_state_.account.empty() && store_updates_.contains(store_updates::key("epic", game.source_id));
    case GameSource::gog: return !gog_state_.account.empty() && store_updates_.contains(store_updates::key("gog", game.source_id));
    case GameSource::itch: return store_updates_.contains(store_updates::key("itch", game.source_id));
    case GameSource::amazon:
        return !amazon_state_.account.empty() && std::find(amazon_state_.updates.begin(), amazon_state_.updates.end(), game.source_id) != amazon_state_.updates.end();
    case GameSource::steam: return game.client_update_waiting && !aureliaManaged(game); // Aurelia's page has its own Aktualizuj.
    default: return false;
    }
}

void Launcher::openGameUpdate(const Game& game) {
    if (!profileMay(profiles::Action::install)) return;
    if (gameInUse(game) || !gameUpdateAvailable(game)) return;
    switch (game.source) {
#ifdef _WIN32
    case GameSource::ubisoft: ubiInstall(game); return;
#endif
    case GameSource::xbox: openXboxUpdate(game); return;
    case GameSource::battlenet:
        if (!game.client_update_waiting) { openBnetInstall(game); return; }
        dismissMenu(); // Battle.net's own installation: its page of the game, where the update is.
        if (execute_(hwnd_, primaryGameAction(game)) <= 32) showNotification(NotificationKind::error, L"Battle.net", tr(L"Nie można otworzyć Battle.net."));
        return;
    case GameSource::steam:
        // Steam has no address that starts an update: its Downloads page, where it waits.
        dismissMenu();
        if (execute_(hwnd_, {L"steam://open/downloads", {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, L"Steam", tr(L"Nie można otworzyć Steama."));
        return;
    case GameSource::epic: openEpicInstall(game); break;
    case GameSource::gog: openGogInstall(game); break;
    case GameSource::amazon: openAmazonInstall(game); break;
    case GameSource::itch: openItchInstall(game); break;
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

void Launcher::resetStoreUpdates(GameSource source) {
    if (store_update_job_) { store_update_job_->store(false); store_update_job_.reset(); }
    const std::string_view prefix = source == GameSource::epic ? "epic:" : source == GameSource::itch ? "itch:" : "gog:";
    std::erase_if(store_updates_, [&](const auto& key) { return key.starts_with(prefix); });
    std::erase_if(store_update_due_, [&](const auto& entry) { return entry.first.starts_with(prefix); });
    store_updates_at_ = 0; // The new account's library starts the next check.
}

void Launcher::storeUpdateInstalled(const Game& game) {
    if (game.source == GameSource::amazon) { std::erase(amazon_state_.updates, game.source_id); return; }
    if (game.source != GameSource::epic && game.source != GameSource::gog && game.source != GameSource::itch && !game.openbnet_managed) return;
    const auto key = store_updates::key(game.openbnet_managed ? "bnet" : game.source == GameSource::epic ? "epic" : game.source == GameSource::itch ? "itch" : "gog", game.source_id);
    store_updates_.erase(key);
    // A check may have read the previous version before the installer finished.
    if (store_update_job_) { store_update_job_->store(false); store_update_job_.reset(); }
    store_update_due_.erase(key);
    store_updates_at_ = GetTickCount64() + next_batch_ms;
}

void Launcher::checkStoreUpdates() {
    if (!runtime_started_) return;
    const auto now = GetTickCount64();
    const bool epic = epic_service_ && !epic_state_.account.empty();
    const bool gog = gog_service_ && !gog_state_.account.empty();
    std::set<std::string> active;
    for (const auto* list : {&store_library_, &store_private_library_}) for (const auto& game : *list) {
        if (!game.installed) continue;
        if (settings_.openbnet_enabled && game.openbnet_managed) active.insert(store_updates::key("bnet", game.source_id));
        if (gog && game.source == GameSource::gog) active.insert(store_updates::key("gog", game.source_id));
        if (epic && game.source == GameSource::epic && game.epic_managed) active.insert(store_updates::key("epic", game.source_id));
    }
    // A key typed in Settings, or the tests' own service.
    const bool itch = std::any_of(itch_library_.begin(), itch_library_.end(), [](const Game& game) { return game.installed; });
    const auto itch_key = !itch ? std::string{} : itch_operations_ ? std::string("test") : text_encoding::utf8Lenient(userSecret(L"ITCH_API_KEY", L"itch_api_key.txt"));
    if (!itch_key.empty()) for (const auto& game : itch_library_) if (game.installed) active.insert(store_updates::key("itch", game.source_id));
    std::erase_if(store_updates_, [&](const auto& key) { return !active.contains(key); });
    std::erase_if(store_update_due_, [&](const auto& entry) { return !active.contains(entry.first); });
    for (const auto& key : active) store_update_due_.try_emplace(key, 0);
    store_updates_at_ = 0;
    if (store_update_job_) return; // Completion also schedules games added during this check.

    std::vector<std::string> epic_games;
    std::vector<std::string> bnet_games;
    std::vector<std::pair<uint64_t, std::string>> gog_games;
    std::map<std::string, uint64_t> itch_games; // Each with its download key (paid games).
    for (const auto& [key, due] : store_update_due_) {
        if (due > now) {
            if (!store_updates_at_ || due < store_updates_at_) store_updates_at_ = due;
        } else if (key.starts_with("epic:")) epic_games.push_back(key.substr(5));
        else if (key.starts_with("bnet:")) bnet_games.push_back(key.substr(5));
        else if (key.starts_with("itch:")) {
            const auto id = key.substr(5);
            const auto found = itch_keys_.find(id);
            if (itch_games.size() < itch_batch_size) itch_games.emplace(id, found == itch_keys_.end() ? 0 : found->second);
        } else gog_games.emplace_back(due, key.substr(4));
    }
    if (epic_games.empty() && gog_games.empty() && bnet_games.empty() && itch_games.empty()) return;
    // Oldest deadlines first: a failing first page must not starve the rest.
    std::sort(gog_games.begin(), gog_games.end());
    store_updates_at_ = 0;
    auto job = store_update_job_ = std::make_shared<std::atomic_bool>(true);
    const auto deliver = [post = uiPost(), job](UpdateAnswers answers) {
        post([job, answers = std::move(answers)](Launcher& app) { app.storeUpdatesFinished(job, answers); });
    };
    const auto itch_operations = itch_operations_ ? itch_operations_() : itch::nativeInstallOperations(itch_key);
    const bool started = work_.start([itch_games = std::move(itch_games), itch_operations, gateway = store_gateway_, config = userConfigDirectory(), epic_games = std::move(epic_games),
                                      gog_games = std::move(gog_games), bnet_games = std::move(bnet_games), deliver, job, alive = alive_] {
        UpdateAnswers answers;
        if (!*job || !*alive) return;
        if (!epic_games.empty()) for (const auto system : {GameSystem::windows, GameSystem::mac}) {
            const auto installed = epic::installedVersions(config, system);
            if (installed.empty()) continue;
            std::future<std::optional<HttpResponse>> pending;
            { std::lock_guard lock(gateway->mutex); if (gateway->epic) pending = gateway->epic->request({system == GameSystem::mac ? store_updates::epic_mac_assets_url : store_updates::epic_assets_url}); }
            const auto answer = await(std::move(pending));
            const auto builds = store_updates::epicBuilds(answer && answer->status == 200 && !answer->truncated ? body(*answer) : "[]");
            const auto updates = store_updates::epicUpdates(installed, builds);
            for (const auto& app : epic_games)
                if (installed.contains(app) && builds.contains(app)) answers[store_updates::key("epic", app)] = updates.contains(app);
        }
        // A game with no known version waits its turn as well, instead of being asked for again at once.
        for (const auto& app : epic_games) answers.try_emplace(store_updates::key("epic", app), std::nullopt);
        size_t asked = 0;
        const auto deadline = std::chrono::steady_clock::now() + answer_wait;
        for (const auto& entry : gog_games) {
            if (!*job || !*alive) return;
            if (asked == gog_batch_size || std::chrono::steady_clock::now() >= deadline) break;
            const auto& id = entry.second;
            auto& result = answers[store_updates::key("gog", id)];
            const auto installed = store_updates::readGogInstalled(config, id);
            if (!installed) { result = false; continue; }
            ++asked;
            std::future<std::optional<HttpResponse>> pending;
            { std::lock_guard lock(gateway->mutex); if (gateway->gog) pending = gateway->gog->request({store_updates::gogProductsUrl(id)}); }
            const auto answer = await(std::move(pending));
            if (answer && answer->status == 429) {
                // Back off for the rest of the batch as well.
                for (const auto& game : gog_games) answers.try_emplace(store_updates::key("gog", game.second), std::nullopt);
                break;
            }
            if (!answer || answer->status != 200 || answer->truncated) continue;
            if (const auto variants = gog::parseInstallers(body(*answer), id))
                result = store_updates::gogUpdate(*installed, *variants);
        }
        if (!itch_games.empty()) for (const auto& item : itch::installedGames(config)) {
            if (!*job || !*alive || std::chrono::steady_clock::now() >= deadline) break;
            const auto wanted = itch_games.find(std::to_string(item.game));
            if (wanted == itch_games.end()) continue;
            itch::ApiError error;
            const auto uploads = itch_operations.uploads(item.game, wanted->second, error);
            if (error.rate_limited || error.unauthorized) break;
            // An empty list is an answer that could not be read, never "taken away".
            if (error.ok() && !uploads.empty()) answers[store_updates::key("itch", wanted->first)] = itch::updated(item, uploads).value_or(false);
        }
        for (const auto& game : itch_games) answers.try_emplace(store_updates::key("itch", game.first), std::nullopt);
#if (defined(_WIN32) || defined(__APPLE__)) && !defined(LAUNCHME_UI_TEST)
        for (const auto& id : bnet_games) {
            if (!*job || !*alive) return;
            auto& result = answers[store_updates::key("bnet", id)];
            Game game;
            game.source = GameSource::battlenet;
            game.source_id = id;
            const auto code = openbnet::product(game);
            const auto exe = openbnet::locations().program;
            const auto folder = openbnet::savedFolder(config / "installed/openbnet", code);
            if (exe.empty() || folder.empty()) continue;
            const auto answer = helper_process::run(exe, exe.parent_path(),
                {L"--check", text_encoding::wide(code), L"--root", folder.wstring()}, {},
                [&] { return !*job || !*alive || std::chrono::steady_clock::now() >= deadline; });
            if (answer.ok || answer.exit_code == 10) result = !answer.ok;
        }
#endif
        // Nobody to ask (Linux: the upstream client updates its games itself): not again before the next round.
        for (const auto& id : bnet_games) answers.try_emplace(store_updates::key("bnet", id), false);
        deliver(std::move(answers));
    }, [deliver](std::exception_ptr) { deliver({}); });
    if (!started) { store_update_job_.reset(); store_updates_at_ = now + retry_ms; }
}

void Launcher::storeUpdatesFinished(const std::shared_ptr<std::atomic_bool>& job, const UpdateAnswers& answers) {
    if (job != store_update_job_) return;
    store_update_job_.reset();
    const uint64_t now = GetTickCount64();
    bool changed = false;
    for (auto& [key, due] : store_update_due_) {
        if (const auto it = answers.find(key); it != answers.end()) {
            // Unknown is not "up to date": keep the badge and retry sooner.
            due = now + (it->second ? recheck_ms : retry_ms);
            if (it->second) {
                if (*it->second) changed |= store_updates_.insert(key).second;
                else changed |= store_updates_.erase(key) != 0;
            }
        }
        const auto next = std::max(due, now + (answers.empty() ? retry_ms : next_batch_ms));
        if (!store_updates_at_ || next < store_updates_at_) store_updates_at_ = next;
    }
    if (changed) InvalidateRect(hwnd_, nullptr, FALSE);
}
