// itch.io: the account's games (its API key, Ustawienia → Biblioteka), and their installation in Launchme's
// own dialog (gog_install_ui_, as GOG's and Epic's): the build for this system first, else the Windows one
// through Wine or Proton.
#include "launcher.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../store/amazon.hpp"
#include "../store/itch_install.hpp"

#include <algorithm>
#include <cstdlib>
#include <shlobj.h>

namespace {
Game makeItchGame(const itch::OwnedGame& owned) {
    Game g;
    g.kind = GameKind::store;
    g.source = GameSource::itch;
    g.source_id = std::to_string(owned.game_id);
    g.name = owned.title;
    g.installed = false;
    g.store_tall_art = text_encoding::utf8Lenient(owned.cover_url);
    g.account_id = "itch.io"; // Owned: Launchme's own install dialog (openItchInstall).
    if (!owned.url.empty()) g.install_action = GameAction{owned.url, {}, {}, ActionKind::open_client};
    return g;
}
} // namespace

void Launcher::loadCachedItchLibrary() {
    const auto file = userConfigDirectory() / L"cache" / L"itch_library.json";
    const auto text = file_io::readText(file, 8u << 20);
    const auto root = text.empty() ? std::nullopt : json::parse(text);
    if (!root || root->type != json::Value::Type::array) { setItchLibrary({}); return; } // What is installed is still there.
    std::vector<Game> games;
    for (const auto& item : root->elements) {
        if (item.type != json::Value::Type::object) continue;
        itch::OwnedGame owned;
        if (const auto* id = item.get("id"); id && id->type == json::Value::Type::number) owned.game_id = static_cast<uint64_t>(id->numeric);
        if (const auto* t = item.get("title"); t && t->type == json::Value::Type::string) owned.title = text_encoding::wideLenient(t->text);
        if (const auto* u = item.get("url"); u && u->type == json::Value::Type::string) owned.url = text_encoding::wideLenient(u->text);
        if (const auto* c = item.get("cover"); c && c->type == json::Value::Type::string) owned.cover_url = text_encoding::wideLenient(c->text);
        // Text: an id above 2^53 does not survive as a number.
        if (const auto* k = item.get("key"); k && k->type == json::Value::Type::string) owned.download_key_id = std::strtoull(k->text.c_str(), nullptr, 10);
        if (!owned.game_id || owned.title.empty()) continue;
        if (owned.download_key_id) itch_keys_[std::to_string(owned.game_id)] = owned.download_key_id;
        games.push_back(makeItchGame(owned));
    }
    setItchLibrary(std::move(games));
}

void Launcher::syncItchLibrary() {
    if (itch_syncing_) return;
    const std::string key = text_encoding::utf8Lenient(userSecret(L"ITCH_API_KEY", L"itch_api_key.txt"));
    if (key.empty()) {
        itch_status_ = tr(L"Wpisz klucz API itch.io przed synchronizacją.");
        showNotification(NotificationKind::error, L"itch.io", itch_status_);
        if (settingsOpen()) buildSettingsRows();
        return;
    }
    itch_syncing_ = true;
    itch_status_ = tr(L"Synchronizacja z itch.io…");
    if (settingsOpen()) buildSettingsRows();
    const auto cache_file = userConfigDirectory() / L"cache" / L"itch_library.json";
    auto post = uiPost();
    work_.start([post, alive = alive_, key, cache_file] {
        if (!alive->load()) return;
        itch::ApiError err;
        const auto owned = itch::fetchOwnedGames(key, err);
        if (!alive->load()) return;
        if (!err.ok()) {
            const std::wstring msg = err.unauthorized ? std::wstring(tr(L"Klucz API itch.io został odrzucony (401)."))
                                   : err.rate_limited ? std::wstring(tr(L"Limit zapytań itch.io — spróbuj za chwilę."))
                                   : text_encoding::wideLenient(err.message.empty() ? "itch.io error" : err.message);
            post([msg](Launcher& self) {
                self.itch_syncing_ = false;
                self.itch_status_ = msg;
                self.showNotification(NotificationKind::error, L"itch.io", msg);
                if (self.settingsOpen()) self.buildSettingsRows();
            });
            return;
        }
        auto arr = json::array();
        std::vector<Game> games;
        std::map<std::string, uint64_t> keys; // What a paid game's files are asked for with.
        games.reserve(owned.size());
        for (const auto& g : owned) {
            games.push_back(makeItchGame(g));
            auto obj = json::object();
            obj.properties.emplace("id", json::number(static_cast<double>(g.game_id)));
            obj.properties.emplace("title", json::string(text_encoding::utf8Lenient(g.title)));
            obj.properties.emplace("url", json::string(text_encoding::utf8Lenient(g.url)));
            if (g.download_key_id) { obj.properties.emplace("key", json::string(std::to_string(g.download_key_id))); keys[std::to_string(g.game_id)] = g.download_key_id; }
            obj.properties.emplace("cover", json::string(text_encoding::utf8Lenient(g.cover_url)));
            arr.elements.push_back(std::move(obj));
        }
        std::error_code ec;
        std::filesystem::create_directories(cache_file.parent_path(), ec);
        atomic_file::writeDurable(cache_file, json::serialize(arr));
        post([games = std::move(games), keys = std::move(keys)](Launcher& self) mutable {
            self.itch_syncing_ = false;
            self.itch_keys_ = std::move(keys);
            self.setItchLibrary(std::move(games));
            self.itch_status_ = tr(L"Biblioteka: ") + std::to_wstring(self.itch_library_.size());
            if (self.settings_.enabled_pc_sources.insert(sourceSlug(GameSource::itch)).second) self.settingsChanged(true);
            self.buildShelves();
            self.showNotification(NotificationKind::download, L"itch.io", self.itch_status_);
            if (self.settingsOpen()) self.buildSettingsRows();
        });
    });
}

// The account's games with what is installed here; a game installed before the key was removed stays playable.
void Launcher::setItchLibrary(std::vector<Game> games) {
    itch_library_ = std::move(games);
    refreshItchInstalls();
}

void Launcher::refreshItchInstalls() {
    std::erase_if(itch_library_, [](const Game& game) { return game.account_id.empty(); });
    for (auto& game : itch_library_) { game.installed = false; game.play_action = {}; game.executable.clear(); game.install_directory.clear(); }
    for (const auto& item : itch::installedGames(userConfigDirectory())) {
        const auto id = std::to_string(item.game);
        auto found = std::find_if(itch_library_.begin(), itch_library_.end(), [&](const Game& game) { return game.source_id == id; });
        if (found == itch_library_.end()) {
            Game game;
            game.kind = GameKind::store; game.source = GameSource::itch; game.source_id = id; game.name = item.title;
            found = itch_library_.insert(itch_library_.end(), std::move(game));
        }
        found->installed = true;
        found->install_directory = item.folder; found->executable = item.program;
        found->play_action = {item.program.wstring(), item.arguments, item.directory, ActionKind::play};
        if (!store_updates_at_) store_updates_at_ = GetTickCount64() + 30000; // Asks for newer files, after the start's own work.
    }
}

bool Launcher::itchBusy() const { return itch_install_job_ != nullptr; }

void Launcher::openItchInstall(const Game& game) {
    const bool same = gog_install_ui_.game.source == GameSource::itch && gog_install_ui_.game.source_id == game.source_id;
    if (storeInstallBusy() && !same) { queueInstall(game); return; } // Its turn comes (install_queue.cpp).
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    const auto state = gog_install_ui_.snapshot.state;
    if (!same || state == gog::InstallState::none || state == gog::InstallState::error || state == gog::InstallState::completed) {
        gog_install_ui_ = {}; gog_install_ui_.game = game;
        PWSTR path = nullptr; std::filesystem::path root = userConfigDirectory();
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path))) { root = path; CoTaskMemFree(path); }
        auto& request = gog_install_ui_.request; request.product = game.source_id;
        request.install_directory = root / L"Games" / (L"itch-" + amazon::folderName(game.name, game.source_id));
        gog_install_ui_.snapshot.product = game.source_id; gog_install_ui_.snapshot.state = gog::InstallState::loading;
        gog_install_ui_.row = 3;
        // Its files: what there is for this system.
        itchWork([key = itchKey(game)](const itch::InstallOperations& operations, const gog::InstallRequest& wanted, gog::InstallSnapshot& answer, const auto&, const auto&) {
            itch::ApiError error;
            const auto uploads = operations.uploads(std::strtoull(wanted.product.c_str(), nullptr, 10), key, error);
            answer.choices = itch::installChoices(uploads);
            answer.error = !error.ok() ? (error.unauthorized || error.scope_denied ? gog::InstallError::account : gog::InstallError::network)
                         : answer.choices.empty() ? gog::InstallError::unavailable : gog::InstallError::none;
            answer.state = answer.error == gog::InstallError::none ? gog::InstallState::ready : gog::InstallState::error;
        });
    }
    gog_install_ui_.open = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

uint64_t Launcher::itchKey(const Game& game) const {
    const auto found = itch_keys_.find(game.source_id);
    return found == itch_keys_.end() ? 0 : found->second;
}

void Launcher::itchInstallAccept() {
    auto& ui = gog_install_ui_;
    if (ui.snapshot.state == gog::InstallState::installing) return;
    if (itch_install_job_) { itch_install_job_->store(false); return; }
    if (ui.snapshot.state == gog::InstallState::completed) { gogInstallKey(VK_ESCAPE, false); return; }
    if (ui.snapshot.choices.empty()) { const auto game = ui.game; ui.snapshot.state = gog::InstallState::none; openItchInstall(game); return; } // Asks again.
    ui.request.variant = ui.snapshot.choices[static_cast<size_t>(ui.variant)].id;
    ui.request.system = gog_install_ui::system(ui);
    downloadQueued(ui.game.name);
    ui.snapshot.state = gog::InstallState::downloading; ui.snapshot.error = gog::InstallError::none;
    ui.snapshot.done = 0; ui.snapshot.total = ui.snapshot.choices[static_cast<size_t>(ui.variant)].bytes;
    itchWork([key = itchKey(ui.game), title = ui.game.name, config = userConfigDirectory()](const itch::InstallOperations& operations, const gog::InstallRequest& request,
                                                                                             gog::InstallSnapshot& answer, const gog::InstallCancel& cancel, const gog::InstallProgress& progress) {
        answer.error = itch::install(config, title, key, request, operations, cancel, progress);
        answer.state = cancel() ? gog::InstallState::cancelled : answer.error == gog::InstallError::none ? gog::InstallState::completed : gog::InstallState::error;
    });
}

// One request or installation at a time. `job` turned false: cancelled; another job: its answers are dropped.
void Launcher::itchWork(std::function<void(const itch::InstallOperations&, const gog::InstallRequest&, gog::InstallSnapshot&, const gog::InstallCancel&, const gog::InstallProgress&)> work) {
    if (itch_install_job_) itch_install_job_->store(false);
    const auto job = itch_install_job_ = std::make_shared<std::atomic_bool>(true);
    const auto operations = itch_operations_ ? itch_operations_() : itch::nativeInstallOperations(text_encoding::utf8Lenient(userSecret(L"ITCH_API_KEY", L"itch_api_key.txt")));
    const auto deliver = [post = uiPost(), job](gog::InstallSnapshot answer, bool last) {
        post([job, answer = std::move(answer), last](Launcher& self) { self.itchInstallAnswer(job, answer, last); });
    };
    gog::InstallSnapshot answer = gog_install_ui_.snapshot;
    const bool started = work_.start([work = std::move(work), operations, request = gog_install_ui_.request, answer, deliver, job, alive = alive_]() mutable {
        const gog::InstallCancel cancel = [&] { return !job->load() || !alive->load(); };
        uint64_t shown = 0;
        auto phase = gog::InstallState::none;
        work(operations, request, answer, cancel, [&](gog::InstallState state, uint64_t done, uint64_t total) {
            const auto now = GetTickCount64();
            if (state == phase && done != total && now - shown < 200) return;
            phase = state; shown = now;
            answer.state = state; answer.done = done; answer.total = total;
            if (state != gog::InstallState::completed) deliver(answer, false);
        });
        deliver(std::move(answer), true);
    }, [answer, deliver](std::exception_ptr) mutable {
        answer.state = gog::InstallState::error; answer.error = gog::InstallError::storage;
        deliver(std::move(answer), true);
    });
    if (!started) { itch_install_job_.reset(); gog_install_ui_.snapshot.state = gog::InstallState::error; gog_install_ui_.snapshot.error = gog::InstallError::storage; }
}

void Launcher::itchInstallAnswer(const std::shared_ptr<std::atomic_bool>& job, const gog::InstallSnapshot& answer, bool last) {
    if (job != itch_install_job_) return;
    if (last) itch_install_job_.reset();
    auto& ui = gog_install_ui_;
    if (ui.game.source != GameSource::itch || ui.game.source_id != answer.product) return;
    const bool was_active = ui.snapshot.progress().active();
    ui.snapshot = answer;
    ui.variant = std::clamp(ui.variant, 0, std::max(0, static_cast<int>(answer.choices.size()) - 1));
    applyGogInstallProgress();
    if (ui.update && answer.state == gog::InstallState::ready) // The file it was installed from, when the page still has it.
        for (const auto& item : itch::installedGames(userConfigDirectory()))
            for (size_t i = 0; i < answer.choices.size(); ++i)
                if (std::to_string(item.game) == answer.product && answer.choices[i].id == std::to_string(item.upload)) ui.variant = static_cast<int>(i);
    if (last && answer.state == gog::InstallState::completed) {
        storeUpdateInstalled(ui.game);
        completed_pc_installs_.insert(gameKey(ui.game));
        refreshItchInstalls();
        downloadFinished(ui.game.name, &ui.game);
    }
    if (last || was_active != ui.snapshot.progress().active()) buildShelves();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
