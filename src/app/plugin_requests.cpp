// What a plugin's command asks for before it can answer (SDK 2, docs/plugins/API.md): files and texts from the sites its
// manifest names, fetched on a worker of their own (src/plugins/host_requests.hpp), and mods for an emulated game
// (src/plugins/game_mods.hpp), put into the emulator's folder on the plugins' worker.
#include "launcher.hpp"
#include "../plugins/game_mods.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

using namespace plugins::wire;

// On the plugins' worker (plugins.cpp): the command with what the game's emulator says, and the mod it answers with.
json::Value pluginCommand(plugins::Manager& manager, const plugins::Job& job, const std::filesystem::path& root, plugins::Result& result) {
    namespace mods = plugins::game_mods;
    auto params = job.value;
    mods::Place place;
    if (job.emulated) {
        place = mods::place(emulator_mods::read(*job.emulated, emulator_saves::systemEnvironment(), true, userConfigDirectory() / L"mods" / L"emulator-patches"), job.plugin);
        auto& game = params.properties["game"];
        game.properties["titleId"] = string(place.title_id);
        game.properties["modsReady"] = plugins::wire::boolean(place.ready());
        auto list = json::array();
        for (const auto& mod : place.mods) {
            auto one = object();
            one.properties = {{"name", string(mod.name)}, {"version", string(mod.version)}, {"enabled", plugins::wire::boolean(mod.enabled)}};
            list.elements.push_back(std::move(one));
        }
        game.properties["mods"] = std::move(list);
    }
    auto response = manager.invoke(job.plugin, "command", params, job.locale);
    if (response.get("requests")) { result.asked = job.value; return response; }
    const auto* mod = response.get("mod");
    if (!mod) return response;
    using Outcome = plugins::Result::ModOutcome;
    const auto action = text(*mod, "action"), name = text(*mod, "name"), folder = text(*mod, "folder");
    if ((action != "install" && action != "remove") || !mods::safeName(name) || (action == "install" && !plugins::packagePath(folder)))
        throw std::runtime_error("Invalid mod");
    if (job.playing) { result.mod = Outcome::playing; return response; }
    const auto data = root / L"data" / std::filesystem::path(job.plugin); // ASCII, both (identifier, packagePath).
    const auto error = action == "remove" ? mods::remove(place, job.plugin, name) :
                                            mods::install(place, job.plugin, {name, text(*mod, "version").substr(0, 200), true}, data / std::filesystem::path(folder));
    if (action == "install") { std::error_code ignored; std::filesystem::remove_all(data / std::filesystem::path(folder), ignored); } // Copied, or of no use.
    result.mod = error == mods::Error::none ? Outcome::done : error == mods::Error::no_place ? Outcome::no_place : error == mods::Error::taken ? Outcome::taken : Outcome::failed;
    return response;
}

plugins::host_requests::Transport Launcher::pluginTransport() {
    using plugins::host_requests::Request;
#ifdef LAUNCHME_UI_TEST
    return {[](const Request&) { return std::pair{0, std::string{}}; }, [](const Request&, const std::filesystem::path&, const std::function<void(uint64_t)>&) { return false; }};
#else
    return {[](const Request& one) {
                const auto url = text_encoding::wide(one.url);
                const auto got = one.post ? httpPostPrivate(url, L"Content-Type: application/json\r\n", one.body, plugins::host_requests::max_text) : httpGet(url, L"", plugins::host_requests::max_text);
                return std::pair{static_cast<int>(got.status), std::string(got.body.begin(), got.body.end())};
            },
            [](const Request& one, const std::filesystem::path& file, const std::function<void(uint64_t)>& arrived) {
                const auto most = one.size ? one.size : plugins::host_requests::max_file;
                return httpDownloadFile(text_encoding::wide(one.url), L"", file, static_cast<size_t>(most), 6 * 60 * 60 * 1000, false,
                                        [&](uint64_t now) { arrived(now); return !httpCancelled(); }).status == 200;
            }};
#endif
}

void Launcher::dropPluginCommand() {
    if (!plugin_command_pending_) return;
    ++plugin_command_generation_;
    plugin_command_pending_ = false;
    if (plugin_requests_cancel_) plugin_requests_cancel_->store(true);
    plugin_requests_cancel_.reset();
    pluginWaiting(std::nullopt);
}

void Launcher::pluginWaiting(std::optional<std::wstring> status) {
    if (status) {
        if (!plugin_page_status_) plugin_page_status_ = plugin_page_.status;
        plugin_page_.status = std::move(*status);
        plugin_page_.loading = true;
    } else if (plugin_page_status_) {
        plugin_page_.status = std::move(*plugin_page_status_);
        plugin_page_.loading = false;
        plugin_page_status_.reset();
    } else return;
    invalidateGameOverlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::performPluginRequests(plugins::Result& message) {
    namespace requests = plugins::host_requests;
    const auto* plugin = plugins_.find(message.job.plugin);
    if (!plugin) return;
    const auto name = plugin->manifest.name.localized();
    auto job = std::move(message.job);
    job.value = std::move(message.asked);
    requests::Batch batch;
    std::wstring problem;
    try { batch = requests::parse(message.response, plugin->manifest); }
    catch (const std::exception& error) { problem = text_encoding::wideLenient(error.what()); }
    if (problem.empty() && ++job.round > requests::max_rounds) problem = tr(L"Plugin prosi o kolejne pliki bez końca.");
    if (!problem.empty()) {
        pluginWaiting(std::nullopt);
        showNotification(NotificationKind::error, tr(L"Błąd pluginu"), problem, 0, {NoticeTarget::Action::plugins});
        return;
    }
    (job.background ? plugin_refresh_pending_ : plugin_command_pending_) = true;
    const auto shown = [](const Launcher& app, const std::string& owner) {
        return (app.plugin_drawer_active_ ? app.friends_open_ : app.screen_ == ScreenMode::plugin_page) && app.plugin_page_.plugin == owner;
    };
    if (!job.background && !batch.status.empty()) {
        if (shown(*this, job.plugin)) pluginWaiting(batch.status);
        else if (job.round == 1) showNotification(NotificationKind::download, name, batch.status, 0, {NoticeTarget::Action::temporary}); // Its page comes with the answer.
    }
    auto cancel = std::make_shared<std::atomic_bool>(false);
    if (!job.background) plugin_requests_cancel_ = cancel;
    const auto post = uiPost();
    const auto data = userConfigDirectory() / L"plugins" / L"data" / std::filesystem::path(job.plugin);
    runOnWorker([post, cancel, batch, data, transport = plugin_transport_, status = batch.status, background = job.background, shown, owner = job.plugin] {
        HttpCancellation scope(*cancel);
        int last = -1;
        return requests::perform(batch, data, transport, [&](uint64_t now, uint64_t whole) {
            const int percent = whole ? static_cast<int>(std::min<uint64_t>(100, now * 100 / whole)) : -1;
            if (background || percent == last || status.empty()) return;
            last = percent;
            post([=](Launcher& app) { if (!cancel->load() && shown(app, owner)) app.pluginWaiting(status + L" " + std::to_wstring(percent) + L"%"); });
        });
    }, [job, state = batch.state, cancel](Launcher& app, std::optional<json::Value> responses) mutable {
        const bool wanted = !cancel->load() && job.epoch == app.plugin_epoch_ && job.generation == app.plugin_command_generation_ && !app.plugins_busy_;
        if (job.background && job.generation == app.plugin_refresh_generation_) app.plugin_refresh_pending_ = wanted;
        if (!wanted) {
            if (!job.background && job.generation == app.plugin_command_generation_) { app.plugin_command_pending_ = false; app.pluginWaiting(std::nullopt); }
            return;
        }
        job.value.properties["responses"] = responses ? std::move(*responses) : json::array();
        job.value.properties["state"] = std::move(state);
        app.submitPlugin(std::move(job));
    });
}

void Launcher::pluginModDone(const plugins::Result& message) {
    using Outcome = plugins::Result::ModOutcome;
    const auto* plugin = plugins_.find(message.job.plugin);
    if (!plugin) return;
    const auto name = plugin->manifest.name.localized();
    const auto job = message.job;
    if (message.mod == Outcome::done) {
        forgetModScans(gameKey(job.game));
        const auto note = text_encoding::wideLenient(text(message.response, "message")).substr(0, 1024);
        if (!note.empty()) showNotification(NotificationKind::launch, name, note);
    } else {
        const wchar_t* why = message.mod == Outcome::playing ? tr(L"Zamknij emulator przed zmianą modów.") :
            message.mod == Outcome::no_place ? tr(L"Nie znaleziono folderu modów tej gry. Uruchom ją raz w emulatorze.") :
            message.mod == Outcome::taken ? tr(L"Ta gra ma już mod o tej nazwie, dodany poza pluginem.") : tr(L"Nie udało się zapisać moda. Sprawdź miejsce na dysku.");
        showNotification(NotificationKind::error, name, why, 0, {NoticeTarget::Action::temporary});
    }
    // The page as it is now: its first command again (never a refresh, which would fetch everything anew).
    // Asked after the page below, which tells the plugin what the game has now.
    struct Again { Launcher& app; ~Again() { app.refreshPluginBadges(true); } } again{*this};
    const bool shown = (plugin_drawer_active_ ? friends_open_ : screen_ == ScreenMode::plugin_page) && plugin_page_.plugin == job.plugin;
    if (!shown) return;
    for (const auto& c : plugin->manifest.contributions) if (c.id == job.key) {
        auto action = plugins::Action{job.plugin, c}; action.item.active_game = false;
        pluginAction(action, job.game);
        break;
    }
}
