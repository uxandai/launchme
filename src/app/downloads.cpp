// Pobierania (the quick bar's tab after the plugins' pages): every game downloading, updating,
// waiting or paused, from the sources that report progress: Steam (its manifests and live
// counters), GOG and Epic (Launchme's own installer slot) and Battle.net. The list follows their
// progress while it is open. What installs now is the tall row at the top; each row has buttons for what
// can be done with it (stop, take out of the queue, play), and what was installed in this session stays
// at the end with Graj. src/ui/downloads_view.hpp, downloads_renderer.cpp.
#include "launcher.hpp"
#include "../i18n/size_text.hpp"
#include "../library/storage.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"
#include "../ui/install_card.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_set>

namespace {
Game pluginDownloadGame(const std::string& owner, const plugins::Download& d) {
    Game game; game.source = GameSource::custom; game.source_id = "plugin-download:" + owner + ':' + d.id;
    game.name = d.title; game.platform = d.platform; game.installed = false;
    return game;
}
// "1,2 / 3,4 GB" (a comma in Polish), or MB below a gigabyte.
std::wstring amountText(uint64_t done, uint64_t total) {
    const bool giga = total >= 1024ull * 1024 * 1024;
    const double unit = giga ? 1024.0 * 1024 * 1024 : 1024.0 * 1024;
    wchar_t text[64]{};
    swprintf_s(text, giga ? L"%.1f / %.1f GB" : L"%.0f / %.0f MB", done / unit, total / unit);
    return size_text::decimal(text);
}
downloads_ui::Row rowOf(const Game& game, const Installation& install, bool epic) {
    downloads_ui::Row row;
    row.store = sourceName(game.source);
    row.status = std::wstring(install.update ? std::wstring(tr(L"Aktualizacja")) + L" · " : L"") + installationLabel(install.phase);
    if (install.playable) row.status = std::wstring(tr(L"Gotowa do gry")) + L" · " + row.status;
    if (install.total && install.done <= install.total && (install.done || install.live)) {
        row.fraction = static_cast<float>(static_cast<double>(install.done) / install.total);
        // Epic's helper may give only hundredths of a percent, not bytes (DownloadLines); below a megabyte the sizes say nothing.
        if (!epic || install.total > 10000) {
            row.done_bytes = install.done;
            row.total_bytes = install.total;
            if (install.total >= 1024 * 1024) row.amount = amountText(install.done, install.total);
        }
    }
    row.moving = install.moving();
    row.step = install_card::step(install.phase);
    row.tone = install_card::tone(game.source);
    row.destination = game.install_directory.wstring();
    row.preallocated = game.source == GameSource::steam && !install.aurelia && install.done > 0;
    return row;
}
}

namespace {
constexpr uint64_t download_announce_quiet_ms = 60000; // Gone from Pobierania this long: a new download.
}

void Launcher::downloadQueued(const std::wstring& title) {
    const auto now = GetTickCount64();
    if (const auto found = download_announced_.find(title); found != download_announced_.end() && now - found->second < download_announce_quiet_ms) {
        found->second = now;
        return;
    }
    download_announced_[title] = now;
    if (gogInstallOpen() && gog_install_ui_.game.name == title) return; // Its card is on the screen and says so itself.
    showNotification(NotificationKind::launch, tr(L"Dodano do kolejki pobierania"), title);
}

void Launcher::downloadFinished(const std::wstring& title, const Game* game) {
    download_announced_.erase(title); // The next download of it is news again.
    downloads_state_.confirm.clear();
    // Reuse available artwork only. Ambiguous titles don't borrow another game's picture.
    const Game* matched = game;
    if (!matched) for (const auto& candidate : public_library_) {
        if (candidate.name != title || candidate.visibility != GameVisibility::public_game) continue;
        if (matched) { matched = nullptr; break; }
        matched = &candidate;
    }
    if (matched) { // Pobierania keeps it, with Graj.
        std::erase_if(download_history_, [&](const Game& known) { return gameKey(known) == gameKey(*matched); });
        download_history_.insert(download_history_.begin(), *matched);
        if (download_history_.size() > 8) download_history_.pop_back();
    }
    const bool announced = showNotification(NotificationKind::download, tr(L"Pobieranie zakończone"), title, 0,
        matched && matched->visibility == GameVisibility::public_game ?
            NoticeTarget{NoticeTarget::Action::details, gameKey(*matched)} : NoticeTarget{NoticeTarget::Action::downloads});
    if (matched && announced) {
        requestDownloadArt(*matched);
        const auto key = downloadArtTarget(*matched).key();
        auto& notice = notifications_.back(); notice.art_key = key;
        if (const auto* art = art_.find(key); art && art->cover) notice.cover = art->cover;
    }
}

void Launcher::receivePluginDownloads(const std::string& owner, const json::Value& response) {
    auto next = plugins::parseDownloads(response);
    const std::string prefix = "custom:plugin-download:" + owner + ':';
    std::erase_if(download_art_targets_, [&](const auto& entry) { return entry.first.starts_with(prefix); });
    for (const auto& task : next) {
        const auto game = pluginDownloadGame(owner, task);
        download_art::Target target;
        target.name = task.artwork_name.empty() ? task.title : task.artwork_name;
        target.platform = task.platform; target.title_id = task.title_id; target.pc = download_art::pcPlatform(task.platform);
        download_art_targets_[gameKey(game)] = std::move(target);
        requestDownloadArt(game); // Warm the thumbnail as soon as a task enters the queue.
    }
    const auto previous = plugin_downloads_.find(owner);
    if (previous != plugin_downloads_.end()) for (const auto& task : next) {
        const auto old = std::find_if(previous->second.begin(), previous->second.end(), [&](const auto& d) { return d.id == task.id; });
        if (task.phase == "done" && old != previous->second.end() && old->phase != "done") {
            if (task.register_game) registerPluginGame(*task.register_game, false);
            const auto game = pluginDownloadGame(owner, task);
            downloadFinished(task.title, &game);
        }
    }
    plugin_downloads_[owner] = std::move(next);
    refreshDownloads();
}

void Launcher::pollPluginDownloads() {
    if (plugins_busy_ || GetTickCount64() < plugin_download_poll_at_) return;
    plugin_download_poll_at_ = GetTickCount64() + 1000;
    for (const auto& provider : plugins_.contributions("downloads")) {
        if (const auto p = plugin_download_pending_.find(provider.plugin); p != plugin_download_pending_.end() && p->second == plugin_epoch_) continue;
        plugins::Job job; job.kind = plugins::Job::Kind::downloads; job.plugin = provider.plugin;
        job.value = plugins::wire::object(); job.value.properties["command"] = plugins::wire::string(provider.item.command);
        plugin_download_pending_[provider.plugin] = plugin_epoch_;
        submitPlugin(std::move(job));
    }
}

std::vector<Game> Launcher::collectDownloads(std::vector<downloads_ui::Row>& rows) const {
    std::vector<std::pair<Game, downloads_ui::Row>> found;
    const auto add = [&](const Game& game, const Installation& install, bool epic = false) {
        if (!install.active() || install.phase == InstallPhase::unknown) return; // Unknown: the client did not say.
        if (std::any_of(found.begin(), found.end(), [&](const auto& item) { return gameKey(item.first) == gameKey(game); })) return;
        Game shown = game; shown.installation = install;
        found.push_back({std::move(shown), rowOf(game, install, epic)});
    };
    if (aurelia_active_) for (const auto& [id, transfer] : aurelia_downloads_) {
        Game game; game.app_id = id; game.name = transfer.name.empty() ? std::to_wstring(id) : transfer.name; game.installed = false;
        for (const auto& known : installed_library_) if (known.app_id == id && aurelia::validGame(known)) { game = known; break; }
        if ((!private_shelf_ && excluded_ids_.contains(id)) || locallyHidden(game)) continue;
        auto progress = transfer.progress; progress.aurelia = true; // Its label: Pobieranie w Aurelii.
        add(game, progress);
        if (!found.empty()) {
            auto& row = found.back().second; row.store = L"Aurelia";
            if (transfer.speed) row.speed_bps = static_cast<double>(transfer.speed);
            if (transfer.eta) row.eta_seconds = *transfer.eta;
        }
    }
    for (const auto& game : installed_library_) // Asked every frame: whether a game is hidden only of the few with something going on.
        if (game.installation.active() && game.source == GameSource::steam && !locallyHidden(game)) add(game, game.installation);
    if (private_shelf_) for (const auto& game : private_category_.games) if (game.source == GameSource::steam) add(game, game.installation);
    // GOG and Epic share Launchme's one installer slot.
    if (!gog_install_ui_.game.name.empty() && (gog_install_ui_.snapshot.busy())) {
        auto install = gog_install_ui_.snapshot.progress();
        if (gog_install_ui_.snapshot.state == gog::InstallState::loading) install.phase = InstallPhase::allocating; // Asking for the files.
        add(gog_install_ui_.game, install, gog_install_ui_.game.source == GameSource::epic);
        for (auto& item : found) if (gameKey(item.first) == gameKey(gog_install_ui_.game)) {
            item.second.destination = (gog_install_ui::helperInstall(gog_install_ui_.game.source) ||
                gog_install_ui_.snapshot.state == gog::InstallState::installing ?
                gog_install_ui_.request.install_directory : gog_install_ui_.request.download_root).wstring();
        }
    }
    // Kolejka instalacji: the games waiting for that slot, in their order (a row takes one out).
    for (size_t i = 0; i < install_queue_.size(); ++i) {
        const auto& game = install_queue_[i];
        if (std::any_of(found.begin(), found.end(), [&](const auto& item) { return gameKey(item.first) == gameKey(game); })) continue;
        downloads_ui::Row row;
        row.store = sourceName(game.source);
        row.status = std::wstring(queued_updates_.contains(gameKey(game)) ? tr(L"W kolejce aktualizacji") : tr(L"W kolejce instalacji")) + L" · " + std::to_wstring(i + 1);
        row.tone = install_card::tone(game.source);
        found.emplace_back(game, std::move(row));
    }
    for (const auto& game : store_library_) if (game.source == GameSource::battlenet) add(game, game.installation);
    // Recompy: the port being installed, then those waiting (a row opens its screen).
    const auto recomp = [&](const launcher_state::Recomps::Job& job, bool moving) {
        Game game; game.source = GameSource::custom; game.kind = GameKind::store; game.installed = false;
        game.source_id = "recomp:" + job.request.app.id; game.name = job.request.app.title();
        downloads_ui::Row row; row.store = switchGame(job.request.app.id) ? L"nxnative" : tr(L"Recompy"); row.moving = moving;
        row.destination = recomp::gameFolder(job.request.root, job.request.app).wstring();
        row.tone = recomps_ui::consoleTone(job.request.app.origin);
        row.status = !moving ? tr(L"W kolejce") : job.progress.phase == recomp::Phase::download ? tr(L"Pobieranie") : job.progress.text.empty() ? std::wstring(tr(L"Instalowanie…")) : job.progress.text;
        if (moving && !switchGame(job.request.app.id)) row.step = job.progress.phase == recomp::Phase::download ? 1 : job.progress.phase == recomp::Phase::verify ? 2 : 3;
        if (moving && job.progress.total) {
            row.fraction = std::clamp(static_cast<float>(static_cast<double>(job.progress.done) / static_cast<double>(job.progress.total)), 0.0f, 1.0f);
            if (job.progress.phase == recomp::Phase::download) { row.done_bytes = job.progress.done; row.total_bytes = job.progress.total; row.amount = amountText(row.done_bytes, row.total_bytes); }
        }
        found.emplace_back(std::move(game), std::move(row));
    };
    if (recomps_.job) recomp(*recomps_.job, true);
    for (const auto& job : recomps_.queue) recomp(job, false);
    // Games coming from the RomM server.
    const auto rom = [&](const launcher_state::Romm::Job& job, bool moving) {
        Game game; game.source = GameSource::custom; game.kind = GameKind::store; game.installed = false;
        game.source_id = "romm:" + std::to_string(job.rom.id); game.name = job.rom.name; game.platform = job.platform;
        downloads_ui::Row row; row.store = L"RomM"; row.moving = moving;
        row.destination = job.folder.wstring();
        row.tone = romm_ui::tone(job.platform);
        row.status = !moving ? tr(L"W kolejce") : job.progress.unpacking ? tr(L"Rozpakowywanie") : tr(L"Pobieranie");
        if (moving && job.progress.total) {
            row.fraction = std::clamp(static_cast<float>(static_cast<double>(job.progress.done) / static_cast<double>(job.progress.total)), 0.0f, 1.0f);
            row.done_bytes = job.progress.done; row.total_bytes = job.progress.total; row.amount = amountText(row.done_bytes, row.total_bytes);
        }
        found.emplace_back(std::move(game), std::move(row));
    };
    if (romm_.job) rom(*romm_.job, true);
    for (const auto& job : romm_.queue) rom(job, false);
    for (const auto& [id, downloads] : plugin_downloads_) {
        const auto* owner = plugins_.find(id);
        if (!owner || !owner->enabled || !owner->error.empty()) continue;
        for (const auto& download : downloads) {
            auto game = pluginDownloadGame(id, download);
            downloads_ui::Row row; row.store = owner->manifest.name.localized(); row.status = download.status;
            row.destination = download.destination; row.fraction = download.fraction; row.moving = download.moving();
            row.plugin = id; row.command = download.command;
            found.emplace_back(std::move(game), std::move(row));
        }
    }
    // Enrich moving rows with tracked transfer speed and ETA when not reported directly.
    for (auto& [game, row] : found) {
        if (!row.moving) continue;
        if (row.speed_bps <= 0.0) row.speed_bps = download_telemetry_.speedFor(gameKey(game));
        if (!row.eta_seconds && row.speed_bps > 1024.0 && row.total_bytes > row.done_bytes && row.total_bytes >= 1024 * 1024) {
            row.eta_seconds = static_cast<uint64_t>(std::ceil(static_cast<double>(row.total_bytes - row.done_bytes) / row.speed_bps));
        }
    }
    // Transferring first, then waiting and paused ones, each in their sources' order.
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.second.moving && !b.second.moving; });
    std::vector<Game> games;
    rows.clear();
    for (auto& [game, row] : found) { games.push_back(std::move(game)); rows.push_back(std::move(row)); }
    return games;
}

bool Launcher::sampleDownloadTelemetry(uint64_t now_ms, bool force) {
    if (!force && download_telemetry_at_ && now_ms < download_telemetry_at_ + 400u) return false;
    download_telemetry_at_ = now_ms;
    std::vector<downloads_ui::Row> rows;
    const auto games = collectDownloads(rows);
    std::vector<downloads_ui::TransferSampleInput> inputs;
    inputs.reserve(games.size());
    for (size_t i = 0; i < games.size() && i < rows.size(); ++i) {
        downloads_ui::TransferSampleInput input;
        input.key = gameKey(games[i]);
        input.done_bytes = rows[i].done_bytes;
        input.total_bytes = rows[i].total_bytes;
        // Only treat Aurelia's explicit rate as direct speed; other rows derive from done_bytes deltas.
        if (rows[i].store == L"Aurelia" && rows[i].speed_bps > 0.0) input.explicit_speed_bps = rows[i].speed_bps;
        input.moving = rows[i].moving;
        inputs.push_back(std::move(input));
    }
    const bool changed = download_telemetry_.update(now_ms, inputs);
    downloads_state_.telemetry = download_telemetry_.state();
    return changed;
}

void Launcher::refreshDownloadStorage(uint64_t now_ms, bool force) {
    if (download_storage_override_) {
        downloads_state_.storage = download_storage_;
        downloads_state_.storage_drives = download_storage_drives_;
        return;
    }
    if (!force && download_storage_at_ && now_ms < download_storage_at_ + 2000u) {
        downloads_state_.storage = download_storage_;
        downloads_state_.storage_drives = download_storage_drives_;
        return;
    }
    download_storage_at_ = now_ms;
    downloads_state_.storage = download_storage_; // As last read, until the answer below.
    downloads_state_.storage_drives = download_storage_drives_;
    std::vector<std::wstring> active_roots;
    std::set<std::wstring> all_roots;
    const auto addActive = [&](const std::filesystem::path& p) {
        if (p.empty()) return;
        const auto r = storage::driveRoot(p);
        if (r.empty()) return;
        all_roots.insert(r);
        if (std::find(active_roots.begin(), active_roots.end(), r) == active_roots.end()) active_roots.push_back(r);
    };
    const auto addDrive = [&](const std::filesystem::path& p) {
        if (p.empty()) return;
        const auto r = storage::driveRoot(p);
        if (!r.empty()) all_roots.insert(r);
    };
    for (const auto& row : downloads_state_.rows) {
        if (row.moving && !row.destination.empty()) addActive(row.destination);
    }
    for (const auto& row : downloads_state_.rows) {
        if (!row.destination.empty()) addActive(row.destination);
    }
    for (const auto* list : {&installed_library_, &store_library_, &custom_library_, &drm_library_, &rom_library_}) {
        for (const auto& game : *list) {
            if (!game.installed) continue;
            if (!game.install_directory.empty()) addDrive(game.install_directory);
            else if (!game.executable.empty()) addDrive(game.executable);
            else if (!game.rom.empty()) addDrive(game.rom);
        }
    }
    if (all_roots.empty()) addDrive(userConfigDirectory());

    // Order: active download drive(s) first, then all remaining library drives alphabetically.
    std::vector<std::wstring> ordered = active_roots;
    for (const auto& r : all_roots) {
        if (std::find(ordered.begin(), ordered.end(), r) == ordered.end()) ordered.push_back(r);
    }

    // On a worker: a network drive that is asleep or gone answers after seconds.
    if (download_storage_busy_) return;
    download_storage_busy_ = true;
    runOnWorker([ordered]() mutable {
#ifdef _WIN32
        const DWORD mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(mask & (1u << i))) continue;
            std::wstring root;
            root.push_back(static_cast<wchar_t>(L'A' + i));
            root += L":\\";
            if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
            if (std::find(ordered.begin(), ordered.end(), root) == ordered.end()) ordered.push_back(std::move(root));
        }
#endif
        std::vector<downloads_ui::StorageSummary> drives;
        for (const auto& root : ordered) {
            std::error_code ec;
            const auto sp = std::filesystem::space(std::filesystem::path(root), ec);
            if (ec || !sp.capacity) continue;
            downloads_ui::StorageSummary summary;
            summary.root = root;
            summary.label = storage::driveLabel(root);
            summary.capacity = sp.capacity;
            summary.free = sp.available;
            drives.push_back(std::move(summary));
        }
        return drives;
    }, [fallback = ordered.empty() ? std::wstring{} : ordered.front()](Launcher& app, std::optional<std::vector<downloads_ui::StorageSummary>> drives) {
        app.download_storage_busy_ = false;
        if (!drives || app.download_storage_override_) return;
        for (auto& summary : *drives) for (const auto& row : app.downloads_state_.rows) {
            if (row.total_bytes <= row.done_bytes || row.total_bytes < 1024 * 1024 || row.preallocated) continue;
            if ((row.destination.empty() ? fallback : storage::driveRoot(row.destination)) == summary.root) summary.queued += row.total_bytes - row.done_bytes;
        }
        const std::wstring previous_root = app.downloads_state_.activeStorage().root;
        app.download_storage_drives_ = std::move(*drives);
        app.download_storage_ = app.download_storage_drives_.empty() ? downloads_ui::StorageSummary{} : app.download_storage_drives_.front();
        app.downloads_state_.storage_drives = app.download_storage_drives_;
        int keep = 0;
        if (!previous_root.empty()) {
            for (size_t i = 0; i < app.downloads_state_.storage_drives.size(); ++i)
                if (app.downloads_state_.storage_drives[i].root == previous_root) { keep = static_cast<int>(i); break; }
        }
        app.downloads_state_.storage_index = keep;
        if (!app.downloads_state_.multipleDrives()) app.downloads_state_.storage_focus = false;
        app.downloads_state_.storage = app.downloads_state_.activeStorage();
        if (app.downloadsOpen()) InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

namespace {
bool sameButtons(const downloads_ui::Row& a, const downloads_ui::Row& b) {
    return std::equal(a.buttons.begin(), a.buttons.end(), b.buttons.begin(), b.buttons.end(), [](const auto& x, const auto& y) { return x.act == y.act && x.label == y.label; });
}
}

// The screen's rows: the transfers, then what this session installed; each with its buttons.
std::vector<Game> Launcher::downloadRows(std::vector<downloads_ui::Row>& rows) const {
    if (downloads_state_.updates) {
        std::vector<Game> updates;
        appendUpdates(updates, rows);
        return updates;
    }
    auto games = collectDownloads(rows);
    std::unordered_set<std::string> present;
    for (const auto& game : games) present.insert(gameKey(game));
    for (const auto& game : download_history_) {
        if (present.contains(gameKey(game)) || locallyHidden(game)) continue;
        downloads_ui::Row row;
        row.done = true; row.step = 4; row.store = sourceName(game.source); row.tone = install_card::tone(game.source);
        row.status = tr(L"Zainstalowana i gotowa do gry.");
        row.destination = game.install_directory.wstring();
        rows.push_back(std::move(row)); games.push_back(game);
    }
    for (size_t i = 0; i < rows.size(); ++i) downloadButtons(games[i], rows[i]);
    appendUpdates(games, rows);
    return games;
}

// What can be done with a row now, the likeliest first. Stopping asks once more on the same button.
void Launcher::downloadButtons(const Game& game, downloads_ui::Row& row) const {
    using downloads_ui::Act;
    const auto key = gameKey(game);
    const bool asked = downloads_state_.confirm == key;
    const auto add = [&](Act act, const wchar_t* label, bool primary = false, bool danger = false) { row.buttons.push_back({act, tr(label), primary, danger}); };
    if (row.done) {
        const auto* copy = installedCopy(game);
        if (copy && actionEnabled(*copy)) add(Act::play, trKey(L"Graj"), true);
        if (isGame(copy ? *copy : game)) add(Act::details, trKey(L"Karta gry"));
        return;
    }
    if (game.source_id.starts_with("recomp:")) {
        add(Act::open, row.moving ? trKey(L"Pokaż") : trKey(L"Szczegóły"), row.moving);
        if (row.moving) add(Act::stop, asked ? trKey(L"Na pewno przerwać?") : trKey(L"Przerwij"), false, asked);
        else add(Act::unqueue, trKey(L"Usuń z kolejki"));
        return;
    }
    if (game.source_id.starts_with("romm:")) {
        if (row.moving) add(Act::stop, asked ? trKey(L"Na pewno przerwać?") : trKey(L"Przerwij"), false, asked);
        else add(Act::unqueue, trKey(L"Usuń z kolejki"));
        return;
    }
    if (const int position = installQueuePosition(game)) {
        if (position > 1) add(Act::first, trKey(L"Na początek"), true);
        add(Act::unqueue, trKey(L"Usuń z kolejki"));
        return;
    }
    if (row.plugin.empty() && gameKey(gog_install_ui_.game) == key && gog_install_ui_.snapshot.busy()) { // Launchme's own installer.
        if (game.source == GameSource::battlenet && game.installation.playable) add(Act::play, trKey(L"Graj"), true);
        add(Act::open, trKey(L"Pokaż"), row.buttons.empty());
        if (gog_install_ui_.snapshot.state != gog::InstallState::installing) {
            const bool pause = game.source == GameSource::battlenet; // OpenBNet goes on from where it was.
            add(Act::stop, pause ? trKey(L"Wstrzymaj") : asked ? trKey(L"Na pewno przerwać?") : trKey(L"Przerwij"), false, asked && !pause);
        }
        return;
    }
    add(Act::open, game.source == GameSource::steam ? aurelia_active_ ? trKey(L"Otwórz Aurelię") : trKey(L"Otwórz Steam") : trKey(L"Otwórz"), true);
}

int Launcher::downloadsMoving() const {
    std::vector<downloads_ui::Row> rows;
    const auto games = collectDownloads(rows);
    return static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const auto& row) { return row.moving; }));
}

void Launcher::updateAwake() {
    const bool playing = std::any_of(game_sessions_.begin(), game_sessions_.end(),
                                     [](const auto& entry) { return entry.second.running() && !entry.second.frozen(); }); // A pad's input is not the system's idle input.
    const auto wanted = playing ? Awake::screen : downloadsMoving() ? Awake::computer : Awake::none;
    if (wanted == awake_) return;
    awake_ = wanted;
    keepAwake(wanted);
#ifndef _WIN32
    SetThreadExecutionState(playing ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED : ES_CONTINUOUS); // The screen saver, through SDL.
#endif
}

void Launcher::openDownloads() {
    if (!profileMay(profiles::Action::install)) return; // Its list names other people's games.
    plugin_download_poll_at_ = 0; pollPluginDownloads();
    desktopLeaveLibrary(); rememberPlace();
    closeFriends(); closeQuick(); dismissMenu(); closeCategoryMenu();
    downloads_state_ = {};
    const auto now = GetTickCount64();
    sampleDownloadTelemetry(now, true);
    downloads_games_ = downloadRows(downloads_state_.rows);
    refreshDownloadStorage(now, true);
    downloads_state_.telemetry = download_telemetry_.state();
    downloads_state_.store = downloads_games_.empty() && storeTabCount() > 0 && profileAllows(profiles::Action::stores);
    downloads_state_.back = downloads_games_.empty() && !downloads_state_.store;
    downloads_glide_.valid = false;
    screen_ = ScreenMode::downloads;
    rebuildCards(true);
    selected_ = 0;
    requestDownloadsArt();
    audio_.quick();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Follows the sources while the screen is open: the same games update in place (focus and
// scroll stay); a game finished or added rebuilds the list around the focused one.
void Launcher::refreshDownloads() {
    if (!downloadsOpen()) return;
    const auto now = GetTickCount64();
    const bool telemetry_changed = sampleDownloadTelemetry(now, false);
    std::vector<downloads_ui::Row> rows;
    auto games = downloadRows(rows);
    // Keep recently finished rows briefly so they show 100% and fade/collapse out smoothly.
    std::unordered_set<std::string> present;
    present.reserve(games.size());
    for (const auto& g : games) present.insert(gameKey(g));
    for (size_t i = 0; i < downloads_games_.size() && i < downloads_state_.rows.size(); ++i) {
        const auto key = gameKey(downloads_games_[i]);
        if (present.contains(key)) continue;
        const auto& old = downloads_state_.rows[i];
        if (downloads_state_.updates || old.updateItem()) continue;
        const bool stopped = std::erase(downloads_state_.stopped, key) > 0; // Told once: the same game may be installed again.
        if (old.finishing) {
            if (old.exit_progress < 1.0f) {
                games.push_back(downloads_games_[i]);
                rows.push_back(old);
            }
        } else if (!stopped && ((old.fraction && *old.fraction >= 0.85f) || (old.moving && old.step >= 3))) { // Not one stopped or given up half way.
            auto done = old;
            done.finishing = true;
            done.exit_progress = -0.55f;
            done.moving = false;
            done.fraction = 1.0f;
            done.status = tr(L"Zakończono");
            done.speed_bps = 0.0;
            done.eta_seconds = std::nullopt;
            games.push_back(downloads_games_[i]);
            rows.push_back(std::move(done));
        }
    }
    const bool same = games.size() == downloads_games_.size() &&
        std::equal(games.begin(), games.end(), downloads_games_.begin(), [](const Game& a, const Game& b) { return gameKey(a) == gameKey(b); });
    if (same) {
        bool changed = telemetry_changed;
        for (size_t i = 0; i < games.size(); ++i) {
            const auto& row = rows[i]; const auto& old = downloads_state_.rows[i];
            if (row.status != old.status || row.amount != old.amount || row.fraction != old.fraction || row.moving != old.moving ||
                row.destination != old.destination || row.finishing != old.finishing ||
                std::abs(row.speed_bps - old.speed_bps) > 1024.0 ||
                row.eta_seconds != old.eta_seconds || row.step != old.step || row.done != old.done || !sameButtons(row, old) || games[i].name != downloads_games_[i].name) changed = true;
            if (i < cards_.size()) cards_[i].game.name = games[i].name;
            if (i < cards_.size()) cards_[i].game.installation = games[i].installation;
        }
        downloads_games_ = std::move(games);
        downloads_state_.rows = std::move(rows);
        refreshDownloadStorage(now, false);
        downloads_state_.telemetry = download_telemetry_.state();
        if (selected_ < downloads_state_.rows.size())
            downloads_state_.button = std::clamp(downloads_state_.button, 0, std::max(0, static_cast<int>(downloads_state_.rows[selected_].buttons.size()) - 1));
        if (changed) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const auto focused = !downloads_state_.back && selected_ < downloads_games_.size() ? gameKey(downloads_games_[selected_]) : std::string{};
    downloads_games_ = std::move(games);
    downloads_state_.rows = std::move(rows);
    refreshDownloadStorage(now, true);
    downloads_state_.telemetry = download_telemetry_.state();
    rebuildCards(false);
    selected_ = 0;
    for (size_t i = 0; i < downloads_games_.size(); ++i) if (gameKey(downloads_games_[i]) == focused) selected_ = i;
    downloads_state_.store = downloads_games_.empty() && storeTabCount() > 0 && profileAllows(profiles::Action::stores);
    if (downloads_games_.empty() && !downloads_state_.store) downloads_state_.back = true;
    downloads_state_.button = 0;
    const auto view = renderer_.viewport();
    const downloads_ui::Layout layout{view.width, view.height};
    downloads_state_.scroll = downloads_games_.empty() ? 0 :
        layout.reveal(static_cast<int>(selected_), static_cast<int>(downloads_games_.size()), downloads_state_.scroll);
    requestDownloadsArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Every frame while Pobierania is open: each bar glides to its reported share instead of jumping
// when the store's next sample arrives (a second or more apart). A new row starts where it is.
// Also advances transfer-rate telemetry in the background while any transfer runs so the chart is
// already populated as soon as the user opens Pobierania.
void Launcher::tickDownloadBars(float dt, bool& needs_paint) {
    const auto now = GetTickCount64();
    if (!downloadsOpen()) {
        download_bars_.clear();
        downloads_state_.bars.clear();
        if (now >= download_telemetry_at_ + 1000u && downloadsMoving() > 0) sampleDownloadTelemetry(now, true);
        return;
    }
    if (sampleDownloadTelemetry(now, false)) {
        refreshDownloads();
        needs_paint = true;
    }
    refreshDownloadStorage(now, false);
    downloads_state_.telemetry = download_telemetry_.state();
    auto& state = downloads_state_;
    state.bars.assign(state.rows.size(), -1.0f);
    std::unordered_map<std::string, float> next;
    const float rate = 1.0f - std::exp(-dt * 2.2f);
    const float finish_rate = 1.0f - std::exp(-dt * 10.0f);
    bool expired_finish = false;
    for (size_t i = 0; i < state.rows.size() && i < downloads_games_.size(); ++i) {
        if (state.rows[i].finishing) {
            state.rows[i].exit_progress += dt / 0.48f;
            needs_paint = true;
            if (state.rows[i].exit_progress >= 1.0f) expired_finish = true;
        }
        if (!state.rows[i].fraction) continue;
        const float target = std::clamp(*state.rows[i].fraction, 0.0f, 1.0f);
        const auto key = gameKey(downloads_games_[i]);
        const auto found = download_bars_.find(key);
        float shown = found == download_bars_.end() || target < found->second - 0.25f ? target : found->second; // A restart: at once.
        // At least a little speed, so the last bit does not crawl; never past the share.
        if (std::abs(target - shown) > 0.0005f) {
            const float r = state.rows[i].finishing ? finish_rate : rate;
            const float step = (target - shown) * r;
            shown += step > 0 ? std::max(step, std::min(target - shown, dt * 0.01f)) : step;
            needs_paint = true;
        } else shown = target;
        next[key] = shown;
        state.bars[i] = shown;
    }
    download_bars_ = std::move(next);
    if (expired_finish) {
        refreshDownloads();
        needs_paint = true;
    }
}

void Launcher::requestDownloadsArt() {
    for (size_t i = 0; i < downloads_games_.size() && i < cards_.size(); ++i) {
        if (i < downloads_state_.rows.size() && downloads_state_.rows[i].update_card) continue;
        requestDownloadArt(downloads_games_[i]);
        const auto key = downloadArtTarget(downloads_games_[i]).key();
        if (const auto* art = art_.find(key); art && art->cover) { renderer_.setCover(i, art->cover, art->focus); cards_[i].cover_opacity = 1; }
        // The tall row's disc turns over to its real print, where one can be found (else the cover's).
        if (i || !isGame(downloads_games_[i]) || downloads_games_[i].platform.empty()) continue;
        if (const auto* art = art_.find(gameKey(downloads_games_[i])); art && art->disc) renderer_.setDisc(i, art->disc);
        else requestArt(downloads_games_[i], CoverMessage::Kind::disc);
    }
}

download_art::Target Launcher::downloadArtTarget(const Game& game) const {
    if (const auto found = download_art_targets_.find(gameKey(game)); found != download_art_targets_.end()) return found->second;
    return download_art::forGame(game);
}

// The install dialog's: a cover when there is none yet and the disc's real print; both come in while the game downloads.
void Launcher::requestInstallArt() {
    const auto& game = gog_install_ui_.game;
    if (!isGame(game)) return;
    const auto* art = art_.find(gameKey(game));
    if (!art || !art->cover) requestDownloadArt(game);
    if (!art || !art->disc) requestArt(game, CoverMessage::Kind::disc);
}

void Launcher::requestDownloadArt(const Game& game) {
    auto target = downloadArtTarget(game);
    const auto key = target.key();
    if (const auto* art = art_.find(key); art && art->cover) return;
    if (game.source_id.starts_with("recomp:")) { // The catalogue's own cover (requestRecompArt), not one found by name.
        const auto app = recompApp(game.source_id.substr(7));
        if (app && !app->cover.empty() && !recomps_.picture_failed.contains(app->cover)) {
            if (const auto found = recomps_.pictures.find(app->cover); found != recomps_.pictures.end()) { art_.at(key).cover = found->second.bytes; art_.resize(key); }
            else requestRecompArt();
            return;
        }
    }
    if (const auto id = romm_ui::idOf(game.source_id)) { // The server's cover, through the same loader.
        const auto* rom = romm_.library ? romm_.library->rom(id) : nullptr;
        if (rom && !rom->cover.empty() && !recomps_.picture_failed.contains(rom->cover)) {
            if (const auto found = recomps_.pictures.find(rom->cover); found != recomps_.pictures.end()) { art_.at(key).cover = found->second.bytes; art_.resize(key); }
            else requestRecompArt();
            return;
        }
    }
    const Game* local = &game;
    if (game.source_id.starts_with("plugin-download:")) {
        local = nullptr;
        for (const auto& candidate : public_library_) {
            if (candidate.visibility != GameVisibility::public_game || download_art::cleanName(candidate.name) != download_art::cleanName(target.name)) continue;
            const auto identity = download_art::forGame(candidate);
            if (identity.pc != target.pc || (!target.pc && download_art::normalizePlatform(identity.platform) != download_art::normalizePlatform(target.platform))) continue;
            if (local) { local = nullptr; break; }
            local = &candidate;
        }
    }
    if (local) if (const auto* art = art_.find(gameKey(*local)); art && art->cover) {
        const auto bytes = art->cover;
        art_.at(key).cover = bytes; art_.resize(key);
        return;
    }
    if (key == download_art_active_ || download_art_queue_.contains(key)) return;
    if (const auto retry = download_art_retry_at_.find(key); retry != download_art_retry_at_.end() && GetTickCount64() < retry->second) return;
    if (download_art_queue_.size() >= 64) return;
    download_art_queue_.emplace(key, std::make_pair(std::move(target), local ? *local : Game{}));
}

void Launcher::pollDownloadArt() {
    if (!runtime_started_ && !download_art_fetch_) return;
    const auto now = GetTickCount64();
    if (now >= download_art_poll_at_) {
        download_art_poll_at_ = now + 1000;
        std::vector<downloads_ui::Row> rows;
        std::set<std::string> wanted;
        for (const auto& game : collectDownloads(rows)) {
            wanted.insert(downloadArtTarget(game).key()); requestDownloadArt(game);
            if (const auto found = download_announced_.find(game.name); found != download_announced_.end()) found->second = now;
        }
        std::erase_if(download_announced_, [&](const auto& entry) { return now - entry.second >= download_announce_quiet_ms; });
        for (const auto& notice : notifications_) if (!notice.art_key.empty()) wanted.insert(notice.art_key);
        if (screen_ == ScreenMode::plugin_page || (friends_open_ && plugin_drawer_active_)) {
            for (const auto& game : plugin_page_games_) if (isGame(game)) wanted.insert(downloadArtTarget(game).key());
        }
        std::erase_if(download_art_queue_, [&](const auto& entry) { return !wanted.contains(entry.first); });
        std::erase_if(download_art_retry_at_, [&](const auto& entry) { return !wanted.contains(entry.first); });
    }
    if (!download_art_active_.empty() || download_art_queue_.empty()) return;
    const auto next = download_art_queue_.begin();
    const auto key = next->first;
    const auto [target, local] = next->second;
    download_art_queue_.erase(next); download_art_active_ = key;
    const auto language = i18n::language() == i18n::Language::pl ? L"pl" : L"en";
    if (!work_.start([key, target, local, language, read = download_art_fetch_, alive = alive_, hwnd = hwnd_] {
        auto message = std::make_unique<DownloadArtMessage>(); message->key = key;
        try {
            if (read) message->bytes = read(target);
            else {
                HttpBudget budget(30000);
                const auto cache = coverCacheDirectory();
                if (!gameKey(local).empty()) message->bytes = cachedArtwork(local, ArtworkKind::cover, cache);
                if (message->bytes.empty()) message->bytes = download_art::fetch(target, cache, userConfigDirectory() / L"metadata",
                    userSecret(L"STEAMGRIDDB_API_KEY", L"steamgriddb_api_key.txt"), screenscraper::load(), language);
                if (message->bytes.empty() && target.poster) {
                    Game named; named.kind = GameKind::nonsteam; named.source = GameSource::custom; named.name = target.name;
                    named.source_id = "plugin-art:" + hashing::bytesHex(hashing::Algorithm::sha256, std::span(reinterpret_cast<const uint8_t*>(key.data()), key.size()));
                    message->bytes = artworkForGame(named, ArtworkKind::poster, cache, {});
                }
            }
        } catch (...) { message->bytes.clear(); }
        if (alive->load() && PostMessageW(hwnd, download_art_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    })) {
        download_art_active_.clear(); download_art_retry_at_[key] = now + 60000;
    }
}

void Launcher::onDownloadArt(std::unique_ptr<DownloadArtMessage> message) {
    if (message->key == download_art_active_) download_art_active_.clear();
    if (message->bytes.empty()) { download_art_retry_at_[message->key] = GetTickCount64() + 60000; return; }
    download_art_retry_at_.erase(message->key);
    const auto image = std::make_shared<const std::vector<uint8_t>>(std::move(message->bytes));
    art_.at(message->key).cover = image; art_.resize(message->key);
    for (auto& notice : notifications_) if (notice.art_key == message->key) notice.cover = image;
    if (downloadsOpen()) requestDownloadsArt(); // Bind by identity after reordering, never by a saved row number.
    if (screen_ == ScreenMode::plugin_page || (friends_open_ && plugin_drawer_active_)) requestPluginPageArt();
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
    trimArt();
}

bool Launcher::downloadsHasMultipleDrives() const {
    return downloads_state_.multipleDrives();
}

void Launcher::downloadsCycleStorage(int delta) {
    if (!downloadsOpen() || !delta) return;
    auto& state = downloads_state_;
    const int n = static_cast<int>(state.storage_drives.size());
    if (n < 2) { navigationBoundary(); return; }
    state.storage_index = ((state.storage_index + delta) % n + n) % n;
    state.storage = state.storage_drives[static_cast<size_t>(state.storage_index)];
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Up past the first row: Back; Down from Back or the drive switcher: the first row (or Otwórz sklepy).
void Launcher::downloadsMove(int amount) {
    if (!downloadsOpen() || !amount) return;
    auto& state = downloads_state_;
    const int count = static_cast<int>(downloads_games_.size());
    if (state.storage_focus) {
        if (amount > 0) {
            state.storage_focus = false;
            if (count || state.store) { state.back = false; selected_ = 0; }
            else state.back = true;
            audio_.navigate();
        } else { navigationBoundary(); return; }
    } else if (state.back) {
        if (amount > 0 && (count || state.store)) { state.back = false; selected_ = 0; audio_.navigate(); }
        else { navigationBoundary(); return; }
    } else if (!count && state.store) {
        if (amount < 0) { state.back = true; audio_.navigate(); }
        else { navigationBoundary(); return; }
    } else {
        const int next = static_cast<int>(selected_) + (amount > 0 ? 1 : -1);
        if (next < 0) state.back = true;
        else if (next >= count) { navigationBoundary(); return; }
        else selected_ = static_cast<size_t>(next);
        audio_.navigate();
    }
    state.button = 0; state.confirm.clear();
    if (!state.back && !state.storage_focus && count) {
        const auto view = renderer_.viewport();
        state.scroll = downloads_ui::Layout{view.width, view.height}.reveal(static_cast<int>(selected_), count, state.scroll);
    }
    refreshDownloads();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Along the top bar (Back ↔ drive switcher) or the row's buttons; left of the first one: Back.
void Launcher::downloadsSide(int amount) {
    if (!downloadsOpen() || !amount) return;
    auto& state = downloads_state_;
    if (state.storage_focus) {
        if (state.multipleDrives()) { downloadsCycleStorage(amount > 0 ? 1 : -1); return; }
        state.storage_focus = false; state.back = true;
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state.back) {
        if (amount > 0 && state.multipleDrives()) {
            state.back = false; state.storage_focus = true;
            audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (amount > 0) {
            downloadsMove(1);
        } else navigationBoundary();
        return;
    }
    if (downloads_games_.empty() && state.store) {
        if (amount < 0) { state.back = true; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else if (amount > 0 && state.multipleDrives()) { state.storage_focus = true; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        else navigationBoundary();
        return;
    }
    const int count = selected_ < state.rows.size() ? static_cast<int>(state.rows[selected_].buttons.size()) : 0;
    const int next = state.button + (amount > 0 ? 1 : -1);
    if (next >= count) { navigationBoundary(); return; }
    if (next < 0) state.back = true; else state.button = next;
    state.confirm.clear();
    audio_.navigate();
    refreshDownloads();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::downloadsAccept() {
    if (!downloadsOpen()) return;
    if (downloads_state_.storage_focus && downloads_state_.multipleDrives()) { downloadsCycleStorage(1); return; }
    if (!downloads_state_.back && downloads_state_.store) { openStores(); return; }
    if (downloads_state_.back || selected_ >= downloads_games_.size()) { back(); return; }
    const auto& buttons = downloads_state_.rows[selected_].buttons;
    if (buttons.empty()) return; // Finishing: nothing to do with it any more.
    downloadAct(selected_, buttons[static_cast<size_t>(std::clamp(downloads_state_.button, 0, static_cast<int>(buttons.size()) - 1))].act);
}

void Launcher::downloadAct(size_t index, downloads_ui::Act act) {
    using downloads_ui::Act;
    if (index >= downloads_games_.size() || index >= downloads_state_.rows.size()) return;
    const auto game = downloads_games_[index]; // Copies: what follows may rebuild the list.
    const auto row = downloads_state_.rows[index];
    const auto key = gameKey(game);
    const bool asked = downloads_state_.confirm == key;
    downloads_state_.confirm.clear();
    switch (act) {
    case Act::open: openDownloadSource(game, row); return;
    case Act::updates: case Act::mark: case Act::apply: case Act::all: case Act::steam_open: case Act::steam_restart: case Act::leave_updates:
        updateAction(index, act); return;
    case Act::unqueue:
        audio_.context();
        downloads_state_.stopped.push_back(key);
        if (game.source_id.starts_with("recomp:")) recompCancel(game.source_id.substr(7));
        else if (const auto id = romm_ui::idOf(game.source_id)) rommCancel(id); else unqueueInstall(game);
        break;
    case Act::first: {
        const auto found = std::find_if(install_queue_.begin(), install_queue_.end(), [&](const Game& queued) { return gameKey(queued) == key; });
        if (found != install_queue_.end()) std::rotate(install_queue_.begin(), found, found + 1);
        audio_.context();
        break;
    }
    case Act::stop:
        audio_.context();
        if (!asked && game.source != GameSource::battlenet) { downloads_state_.confirm = key; break; } // The button asks; pressing it again stops.
        downloads_state_.stopped.push_back(key);
        if (game.source_id.starts_with("recomp:")) { recompCancel(game.source_id.substr(7)); break; }
        if (const auto id = romm_ui::idOf(game.source_id)) { rommCancel(id); break; }
        if (gameKey(gog_install_ui_.game) == key && gog_install_ui_.snapshot.busy()) { // As its dialog's own button.
            auto& ui = gog_install_ui_;
            const bool open = std::exchange(ui.open, true);
            ui.row = install_card::action;
            gogInstallAccept();
            ui.open = open;
        }
        break;
    case Act::play:
        if (const auto* copy = installedCopy(game)) { const auto ready = *copy; launchGame(ready); } else launchGame(game);
        return;
    case Act::details: {
        const auto* copy = installedCopy(game);
        const auto shown = copy ? *copy : game;
        openDetails(shown);
        return;
    }
    }
    refreshDownloads();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A transfer's own place: its plugin's command, Launchme's GOG/Epic installer (with Przerwij), else the
// store's client, where it can be paused or stopped.
void Launcher::openDownloadSource(const Game& game, const downloads_ui::Row& row) {
    if (!row.plugin.empty()) {
        for (auto action : plugins_.contributions("downloads")) if (action.plugin == row.plugin) {
            action.item.command = row.command; pluginAction(action); break;
        }
        return;
    }
    audio_.context();
    if (game.source_id.starts_with("recomp:")) { openRecomp(game.source_id.substr(7)); return; }
    if (romm_ui::idOf(game.source_id)) { openStores(); openStoreTab(store_hub::romm_tab); return; }
    if (unqueueInstall(game)) return; // A queued game leaves the queue.
    switch (game.source) {
    case GameSource::steam:
        if (aurelia_active_ && aurelia_downloads_.contains(game.app_id)) {
            if (game.installed || !openAureliaInstall(game)) openAurelia(&game);
            break;
        }
        if (steamInstallDialogWanted(game) && openSteamInstall(game)) break;
        if (execute_(hwnd_, GameAction{L"steam://nav/downloads", {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć klienta"), L"Steam");
        break;
    case GameSource::gog: openGogInstall(game); break;
    case GameSource::epic: openEpicInstall(game); break;
    case GameSource::amazon: openAmazonInstall(game); break;
#ifdef _WIN32
    case GameSource::ubisoft: ubiInstall(game); break;
#endif
    case GameSource::itch: openItchInstall(game); break;
    case GameSource::xbox:
        if (xboxOwnInstall(game) && xboxConnected()) openXboxInstall(game); else launchGame(game);
        break;
    case GameSource::battlenet:
        if (game.openbnet_managed) openBnetInstall(game); else launchGame(game);
        break;
    default: launchGame(game); break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::downloadsClick(float x, float y) {
    const auto view = renderer_.viewport();
    const downloads_ui::Layout layout{view.width, view.height};
    if (layout.back().contains(x, y)) { back(); return; }
    auto& state = downloads_state_;
    if (state.multipleDrives() && layout.storage(true).contains(x, y)) {
        downloadsCycleStorage(layout.storagePrev().contains(x, y) ? -1 : 1);
        return;
    }
    if (state.store && layout.store().contains(x, y)) { state.back = false; state.storage_focus = false; downloadsAccept(); return; }
    const int row = layout.hit(x, y, static_cast<int>(downloads_games_.size()), state.scroll);
    if (row < 0 || static_cast<size_t>(row) >= state.rows.size()) return;
    const int button = layout.hitButton(state.rows[static_cast<size_t>(row)], row, x, y, state.scroll);
    state.back = false; state.storage_focus = false; selected_ = static_cast<size_t>(row);
    if (button >= 0) { state.button = button; downloadsAccept(); return; }
    if (state.rows[selected_].update_choice || (state.rows[selected_].update_card && !state.updates)) {
        state.button = 0; downloadsAccept(); return;
    }
    // Beside its buttons: only the focus moves here.
    state.button = 0; state.confirm.clear();
    refreshDownloads();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::downloadsHover(float x, float y) const {
    const auto view = renderer_.viewport();
    const downloads_ui::Layout layout{view.width, view.height};
    return layout.back().contains(x, y) || (downloads_state_.multipleDrives() && layout.storage(true).contains(x, y)) ||
           (downloads_state_.store && layout.store().contains(x, y)) ||
           layout.hit(x, y, static_cast<int>(downloads_games_.size()), downloads_state_.scroll) >= 0;
}
