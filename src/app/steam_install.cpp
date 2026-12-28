// Steam games in Launchme's own hands (src/library/steam_accounts.hpp), each behind its switch in
// Ustawienia → Biblioteka → Uruchamianie:
// - Instalacja Steam w launcherze: Install opens Launchme's dialog (gog_install_ui_ with `steam`)
//   with the library folders and their free space; Steam gets the game for the chosen one and downloads
//   it there. The dialog then follows Steam's own progress (followSteamInstall), as GOG's and Epic's
//   follow theirs. "Okno instalacji Steam" keeps Steam's own.
// - Przełączanie kont Steam: Play on a game another remembered account installed (its manifest's
//   LastOwner) closes Steam and makes it sign in to that account; the game starts once it has.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include "../ui/install_card.hpp"

#include <algorithm>

namespace {
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
// Only restore Steam's main window when the native install request brought it forward.
// The Steam wizard, license agreements and every other prompt keep their own focus.
struct SteamInstallFocus {
    HWND owner = nullptr;
    HWND main = nullptr;
    bool minimized = false;
    ULONGLONG until = 0;
    DWORD input = 0;

    static bool client(HWND window) {
        if (!window || GetWindow(window, GW_OWNER)) return false;
        wchar_t title[128]{}, type[64]{};
        GetWindowTextW(window, title, 128);
        GetClassNameW(window, type, 64);
        if (std::wstring_view(title) != L"Steam" || std::wstring_view(type) != L"SDL_app") return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return false;
        wchar_t path[32768]{};
        DWORD size = 32768;
        const bool ok = QueryFullProcessImageNameW(process, 0, path, &size) != FALSE;
        CloseHandle(process);
        if (!ok) return false;
        const auto root = findSteamRoot();
        if (root.empty()) return false;
        const auto helper = root / L"bin" / L"cef" / L"cef.win64" / L"steamwebhelper.exe";
        return !_wcsicmp(path, helper.c_str()) || !_wcsicmp(path, (root / L"steam.exe").c_str());
    }

    void begin(HWND hwnd) {
        *this = {};
        LASTINPUTINFO last{sizeof(last)};
        if (GetForegroundWindow() != hwnd || !GetLastInputInfo(&last)) return;
        main = FindWindowW(L"SDL_app", L"Steam");
        minimized = main && IsIconic(main);
        if (main && IsWindowVisible(main) && !minimized) return;
        owner = hwnd;
        input = last.dwTime;
        until = GetTickCount64() + 12000;
    }

    void tick(bool active) {
        if (!owner) return;
        LASTINPUTINFO last{sizeof(last)};
        if (!active || GetTickCount64() > until || !GetLastInputInfo(&last) || last.dwTime != input) {
            owner = nullptr;
            return;
        }
        const HWND current = GetForegroundWindow();
        if (!current || current == owner) return;
        if (client(current) && IsWindowEnabled(current) && GetLastActivePopup(current) == current) {
            ShowWindowAsync(current, minimized ? SW_SHOWMINNOACTIVE : SW_HIDE);
            SetForegroundWindow(owner);
        }
        owner = nullptr;
    }
};
thread_local SteamInstallFocus install_focus;
#endif

bool steamGame(const Game& game) { return game.source == GameSource::steam && game.kind == GameKind::steam && game.app_id; }
}

// ---- Instalacja Steam w launcherze --------------------------------------------------------------

// A game to install, or one Steam is installing now: the same card then shows how far it is.
bool Launcher::steamInstallDialogWanted(const Game& game) const {
    return settings_.steam_install_dialog && steamGame(game) && !game.installed && !game.preloaded &&
           !game.installation.update && !game.installation.aurelia && game.installation.phase != InstallPhase::unknown;
}

bool Launcher::openSteamInstall(const Game& game) {
    auto& ui = gog_install_ui_;
    // The dialog is GOG's and Epic's too: never over their running install.
    if (ui.snapshot.busy() && !ui.steam) return false;
    const bool same = ui.steam && !ui.aurelia && ui.game.app_id == game.app_id && steamInstallWorking() && !ui.steam_late;
    if (!same) {
        // Another game is being handed to Steam: its answer still comes back to its own dialog.
        if (ui.steam && ui.steam_busy) return false;
        auto folders = steam_libraries_();
        if (folders.empty() && !game.installation.active()) return false;
        ui = {};
        ui.game = game;
        ui.steam = true;
        // The library with the most free space first; Install is focused.
        const auto roomiest = std::max_element(folders.begin(), folders.end(), [](const auto& a, const auto& b) { return a.free < b.free; });
        ui.library = folders.empty() ? 0 : static_cast<int>(roomiest - folders.begin());
        ui.libraries = std::move(folders);
        ui.row = install_card::action;
        if (game.installation.active()) {
            ui.steam_sent = true;
            ui.steam_since = GetTickCount64();
            ui.steam_progress = game.installation;
            ui.request.install_directory = game.install_directory;
            ui.row = install_card::close;
        }
        askSteamInstallSize();
    }
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    ui.open = true;
    followSteamInstall();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::askSteamInstallSize() {
    const auto id = gog_install_ui_.game.app_id;
    runOnWorker([id, record = steam_app_record_] { return record(id); },
                [id](Launcher& app, std::optional<std::optional<steam_appinfo::App>> found) {
                    auto& ui = app.gog_install_ui_;
                    if (!found || !*found || !ui.steam || ui.game.app_id != id) return;
                    const auto size = steam_appinfo::installSize(**found, hostGameSystem());
                    ui.steam_download = size.download; ui.steam_disk = size.disk;
                    InvalidateRect(app.hwnd_, nullptr, FALSE);
                });
}

void Launcher::steamInstallAccept() {
    auto& ui = gog_install_ui_;
    if (!ui.open || !ui.steam) return;
    if (ui.steam_done || ui.row == install_card::close) { gogInstallKey(VK_ESCAPE, false); return; }
    if (ui.aurelia) { aureliaInstallAccept(); return; }
    if (ui.steam_busy) return;
    if (ui.steam_sent) { // Steam's own downloads: paused, stopped and put in order there.
        gogInstallKey(VK_ESCAPE, false);
        if (execute_(hwnd_, GameAction{L"steam://nav/downloads", {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć klienta"), L"Steam");
        return;
    }
    if (ui.row == 0) { gogInstallKey(VK_RIGHT, false); return; } // The next library.
    if (ui.row == 1) { // Steam's own install window, as without this dialog.
        const auto id = std::to_wstring(ui.game.app_id);
        ui.open = false;
        if (execute_(hwnd_, GameAction{L"steam://install/" + id, {}, {}, ActionKind::install}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie udało się rozpocząć instalacji"), ui.game.name);
        return;
    }
    if (ui.library < 0 || ui.library >= static_cast<int>(ui.libraries.size())) return;
    if (blockingGame(true)) {
        askCloseBlockingGames(BlockedAction::steam_install);
        return;
    }
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
    install_focus.begin(hwnd_);
#endif
    ui.steam_busy = true;
    ui.row = install_card::close;
    const auto generation = ++steam_install_generation_;
    const auto game = ui.game;
    const auto library = ui.libraries[static_cast<size_t>(ui.library)].path;
    const auto owner = account_;
    // A throw or a failed start ends as a failure too: steam_busy never stays set.
    runOnWorker([game, library, owner, installer = steam_installer_] { return installer(game, library, owner); },
                [generation](Launcher& app, std::optional<bool> ok) { app.steamInstallFinished(generation, ok.value_or(false)); });
    audio_.context();
}

void Launcher::steamInstallFinished(uint32_t generation, bool ok) {
    if (generation != steam_install_generation_) return;
    auto& ui = gog_install_ui_;
    if (!ui.steam) return;
    ui.steam_busy = false;
    if (!ok) {
        // The dialog stays: another library, or Steam's own window.
        ui.row = install_card::action;
        showNotification(NotificationKind::error, tr(L"Nie udało się przygotować instalacji Steam"), ui.game.name);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    // Steam's manifest now says it downloads: the library scan follows its progress, and the dialog with it.
    ui.steam_sent = true;
    ui.steam_since = GetTickCount64();
    downloadQueued(ui.game.name);
    followSteamInstall();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::followSteamInstall() {
    constexpr uint64_t late_ms = 60000;
    auto& ui = gog_install_ui_;
#if defined(_WIN32) && !defined(LAUNCHME_UI_TEST)
    install_focus.tick(ui.open && ui.steam && !ui.aurelia && (ui.steam_busy || ui.steam_sent) && !ui.steam_done);
#endif
    if (!ui.steam || !ui.steam_sent || ui.steam_done) return;
    const Game* now = nullptr;
    for (const auto* list : {&installed_library_, &private_category_.games})
        for (const auto& game : *list) if (!now && steamGame(game) && game.app_id == ui.game.app_id) now = &game;
    if (ui.aurelia && followAureliaInstall(now)) return;
    if (now && now->installed) {
        ui.steam_done = true;
        ui.request.install_directory = now->install_directory;
        ui.row = install_card::play;
        if (ui.open) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (now && now->installation.active()) {
        ui.steam_progress = now->installation;
        ui.steam_late = false;
        if (!now->install_directory.empty()) ui.request.install_directory = now->install_directory;
        return;
    }
    if (!now && ui.steam_progress.active()) {
        // Its manifest is gone: the installation was cancelled in Steam. The choice comes back.
        ui.steam_sent = false;
        ui.steam_progress = {};
        ui.request.install_directory.clear();
        ui.row = install_card::action;
        if (ui.open && ui.libraries.empty()) ui.open = false;
        if (ui.open) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    ui.steam_late = GetTickCount64() - ui.steam_since > late_ms;
}

// ---- Przełączanie kont Steam --------------------------------------------------------------------

// Szczegóły → "…" → Konto Steam: the default (the account that installed it, when switching is on),
// then every account Steam remembers. The list is read at most every few seconds (the menu repaints).
const std::vector<steam_accounts::Account>& Launcher::rememberedSteamAccounts() const {
    const auto now = GetTickCount64();
    if (!steam_accounts_cache_at_ || now - steam_accounts_cache_at_ > 5000) {
        steam_accounts_cache_.clear();
        for (auto& account : steam_accounts_()) if (account.remember && !account.account_name.empty() && account.steam_id) steam_accounts_cache_.push_back(std::move(account));
        steam_accounts_cache_at_ = now;
    }
    return steam_accounts_cache_;
}
std::vector<uint64_t> Launcher::steamAccountChoices(const Game& game) const {
    if (!steamGame(game) || !game.installed) return {};
    const auto& accounts = rememberedSteamAccounts();
    if (accounts.size() < 2) return {};
    std::vector<uint64_t> choices{0};
    for (const auto& account : accounts) choices.push_back(account.steam_id);
    return choices;
}
std::wstring Launcher::steamAccountLabel(const Game& game) const {
    const auto found = settings_.steam_launch_accounts.find(std::to_string(game.app_id));
    if (found == settings_.steam_launch_accounts.end()) return tr(L"domyślne");
    for (const auto& account : rememberedSteamAccounts())
        if (account.steam_id == found->second) return account.persona.empty() ? text_encoding::wideLenient(account.account_name) : account.persona;
    return tr(L"domyślne");
}
void Launcher::cycleSteamAccount(const Game& game) {
    if (!profileMay(profiles::Action::game_properties)) return;
    const auto choices = steamAccountChoices(game);
    if (choices.size() < 2) return;
    const auto id = std::to_string(game.app_id);
    const auto found = settings_.steam_launch_accounts.find(id);
    const uint64_t current = found == settings_.steam_launch_accounts.end() ? 0 : found->second;
    auto at = std::find(choices.begin(), choices.end(), current);
    const uint64_t next = at == choices.end() || at + 1 == choices.end() ? choices.front() : *(at + 1);
    if (next) settings_.steam_launch_accounts[id] = next; else settings_.steam_launch_accounts.erase(id);
    settings_dirty_ = true; saveSettings();
    audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
}

std::optional<steam_accounts::Account> Launcher::steamSwitchTarget(const Game& game, bool& unremembered) const {
    unremembered = false;
    if (!steamGame(game) || !game.installed || !account_) return {};
    // A chosen account (Szczegóły → "…" → Konto Steam) always; otherwise the installing one, when switching is on.
    // The game's own choice first, then the player's account (Ustawienia → Profile), then the installing one.
    const auto chosen = settings_.steam_launch_accounts.find(std::to_string(game.app_id));
    const uint64_t wanted = chosen != settings_.steam_launch_accounts.end() ? chosen->second : currentProfile().steam_account ? currentProfile().steam_account : settings_.steam_account_switch ? game.steam_owner : 0;
    if (!wanted || wanted == account_) return {};
    for (auto& account : steam_accounts_()) {
        if (account.steam_id != wanted) continue;
        if (account.remember && !account.account_name.empty()) return account;
        unremembered = true; // Steam would ask for its password: Launchme leaves it to Steam.
        return {};
    }
    return {}; // Not an account of this PC (a borrowed game): Steam decides.
}

bool Launcher::beginSteamAccountSwitch(const Game& game) {
    bool unremembered = false;
    const auto target = steamSwitchTarget(game, unremembered);
    if (unremembered) showNotification(NotificationKind::error, tr(L"Konto Steam nie jest zapamiętane"),
                                       tr(L"Zaloguj się na nie raz w Steam z opcją „Zapamiętaj mnie”."));
    if (!target) return true;
    if (blockingGame(true)) {
        askCloseBlockingGames(BlockedAction::steam_switch, game);
        return false;
    }
    steam_switch_pending_ = true;
    const auto generation = ++steam_switch_generation_;
    const auto account = *target;
    showNotification(NotificationKind::launch, tr(L"Przełączanie kont Steam"), account.persona.empty() ? text_encoding::wideLenient(account.account_name) : account.persona);
    // A throw or a failed start ends as a failed switch: steam_switch_pending_ (which holds every
    // launch back) never stays set.
    runOnWorker([account, switcher = steam_switcher_] { return switcher(account); },
                [generation, persona = account.persona](Launcher& app, std::optional<bool> ok) { app.steamSwitchFinished(generation, ok.value_or(false), persona); });
    return true;
}

void Launcher::steamSwitchFinished(uint32_t generation, bool ok, const std::wstring& persona) {
    if (generation != steam_switch_generation_ || !steam_switch_pending_) return;
    steam_switch_pending_ = false;
    if (ok) { InvalidateRect(hwnd_, nullptr, FALSE); return; } // tick() starts the game: Steam signs in to the account on the way.
    pending_launch_ = false; launch_progress_ = 0;
    stopLaunchAnimation();
    if (!anyActiveSession()) audio_.resumeMusic();
    showNotification(NotificationKind::error, tr(L"Nie udało się przełączyć konta Steam"), persona);
    InvalidateRect(hwnd_, nullptr, FALSE);
}
