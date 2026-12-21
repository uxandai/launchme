// OpenBNet uses the same install sheet and single download slot as the other PC stores.
#include "launcher.hpp"
#include "../library/openbnet.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/text_encoding.hpp"
#include <shlobj.h>
#include <sstream>

namespace {
std::filesystem::path records() { return userConfigDirectory() / "installed/openbnet"; }
std::wstring locale() {
    using enum i18n::Language;
    switch (i18n::language()) {
    case pl: return L"plPL";
    case de: return L"deDE";
    case es: return L"esES";
    case fr: return L"frFR";
    case pt_br: return L"ptBR";
    default: return L"enUS";
    }
}
}

void Launcher::openBnetInstall(const Game& game) {
    if (!settings_.openbnet_enabled || !game.openbnet_managed || (game.installed && sessionState(game) != SessionState::none)) return;
    const auto code = openbnet::product(game);
    if (code.empty()) return;
    auto& ui = gog_install_ui_;
    const bool same = ui.game.source == game.source && ui.game.source_id == game.source_id;
    if (storeInstallBusy() && !same) { queueInstall(game); return; }
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    if (!same || ui.snapshot.state == gog::InstallState::completed || (!ui.snapshot.busy() && ui.update != game.installed)) {
        ui = {};
        ui.game = game;
        ui.update = game.installed;
        ui.snapshot.product = ui.request.product = game.source_id;
        ui.snapshot.state = gog::InstallState::ready;
        auto& root = ui.request.install_directory;
        root = openbnet::savedFolder(records(), code);
        if (ui.update && (root.empty() || root != game.install_directory)) { ui = {}; return; }
        ui.resuming = !root.empty() && file_io::isFile(root / ".launchme-incomplete");
        if (root.empty()) {
            auto parent = settings_.openbnet_folder;
            if (parent.empty() || !parent.is_absolute() || file_io::isFile(parent / ".build.info")) {
                PWSTR path = nullptr;
                parent = userConfigDirectory();
                if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path))) {
                    parent = path;
                    CoTaskMemFree(path);
                }
                parent /= L"Games";
            }
            root = parent / (L"OpenBNet-" + text_encoding::wide(code));
        }
        ui.row = 3;
    }
    ui.open = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::bnetInstallAccept() {
    using enum gog::InstallState;
    auto& ui = gog_install_ui_;
    if (ui.snapshot.busy()) {
        if (openbnet_pause_ && ui.snapshot.state != installing) openbnet_pause_->store(true);
        return;
    }
    if (ui.snapshot.state == completed) { gogInstallKey(VK_ESCAPE, false); return; }
    if (!settings_.openbnet_enabled || !ui.game.openbnet_managed || openbnet_pause_) return;
    if (sessionState(ui.game) != SessionState::none) {
        showNotification(NotificationKind::launch, ui.game.name, tr(L"Zamknij grę przed wznowieniem instalacji."));
        return;
    }
    const auto code = openbnet::product(ui.game);
    const auto folder = ui.request.install_directory;
    const auto exe = openbnet::locations().program;
    if (code.empty() || !folder.is_absolute() || exe.empty()) {
        showNotification(NotificationKind::error, L"OpenBNet", tr(L"Brakuje launchme-openbnet.exe obok programu Launchme."));
        return;
    }
    auto pause = openbnet_pause_ = std::make_shared<std::atomic_bool>(false);
    ui.snapshot = {};
    ui.snapshot.product = ui.game.source_id;
    ui.snapshot.state = loading;
    downloadQueued(ui.game.name);
    applyGogInstallProgress();
    const auto send = [post = uiPost(), pause](gog::InstallSnapshot next) {
        post([pause, next](Launcher& app) {
            if (pause == app.openbnet_pause_) app.bnetInstallProgress(next);
        });
    };
    const auto failed = [send, snapshot = ui.snapshot](std::exception_ptr) mutable {
        snapshot.state = gog::InstallState::error;
        snapshot.error = gog::InstallError::installer;
        send(snapshot);
    };
    work_.start([send, pause, alive = alive_, code, folder, exe, language = locale(), status = ui.snapshot]() mutable {
        bool started = false, recorded = false, pause_sent = false;
        ULONGLONG deadline = 0;
        const auto stop = [&] {
            if (alive->load() && !pause->load()) return false;
            if (!deadline) deadline = GetTickCount64() + (alive->load() ? 30000 : 1500);
            if (started && !pause_sent) pause_sent = atomic_file::write(folder / ".launchme-pause", code);
            return GetTickCount64() >= deadline;
        };
        const auto line = [&](std::string_view text) {
            if (text == "started") {
                started = true;
                recorded = openbnet::remember(records(), code, folder);
                if (!recorded) pause->store(true);
                return;
            }
            std::istringstream input{std::string(text)};
            std::string kind;
            uint64_t done = 0, total = 0;
            if (!(input >> kind >> done >> total) || done > total) return;
            if (kind != "download" && kind != "ready" && kind != "waiting" && kind != "finish") return;
            status.state = kind == "finish" ? gog::InstallState::installing : gog::InstallState::downloading;
            status.playable = kind == "ready" || kind == "waiting";
            status.waiting_for_game = kind == "waiting";
            status.done = done;
            status.total = total;
            send(status);
        };
        const auto result = helper_process::run(exe, exe.parent_path(),
            {L"--install", text_encoding::wide(code), L"--root", folder.wstring(), L"--locale", language}, {}, stop, line);
        status.waiting_for_game = status.playable = false;
        if (result.ok && recorded && !file_io::isFile(folder / ".launchme-incomplete") && openbnet::ready(folder, code)) {
            status.state = gog::InstallState::completed;
        } else if (recorded && (result.exit_code == 2 || pause->load())) {
            status.state = gog::InstallState::cancelled;
        } else {
            status.state = gog::InstallState::error;
            status.error = !recorded || result.exit_code == 3 ? gog::InstallError::storage :
                result.exit_code == 4 ? gog::InstallError::installer : gog::InstallError::network;
        }
        send(status);
    }, failed);
}

void Launcher::bnetInstallProgress(const gog::InstallSnapshot& snapshot) {
    auto& ui = gog_install_ui_;
    if (ui.game.source != GameSource::battlenet || ui.game.source_id != snapshot.product) return;
    const bool now_playable = snapshot.playable && !ui.snapshot.playable;
    ui.snapshot = snapshot;
    if (now_playable) {
        ui.game.play_action = openbnet::play(openbnet::locations().program, ui.request.install_directory, openbnet::product(ui.game));
        showNotification(NotificationKind::download, tr(L"Gotowa do gry"), ui.game.name);
    }
    if (snapshot.busy()) {
        applyGogInstallProgress();
        if (now_playable) refreshPcLibraries();
    }
    else {
        openbnet_pause_.reset();
        ui.resuming = file_io::isFile(ui.request.install_directory / ".launchme-incomplete");
        ui.game.install_directory = ui.request.install_directory;
        if (snapshot.state == gog::InstallState::completed) {
            completed_pc_installs_.insert(gameKey(ui.game));
            storeUpdateInstalled(ui.game);
            downloadFinished(ui.game.name, &ui.game);
        } else if (snapshot.state == gog::InstallState::error) {
            showNotification(NotificationKind::error, ui.game.name, gog::installStatusText(snapshot));
        }
        ++*pc_token_;
        refreshPcLibraries();
        if (settingsOpen()) buildSettingsRows();
    }
    refreshDownloads();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
