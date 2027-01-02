#include "launcher.hpp"
#ifdef _WIN32
#include "ubisoft.hpp"
#endif
#include "../ui/grid_layout.hpp"
#include "../store/epic_legendary.hpp"
#include "../store/amazon.hpp"
#include "../store/xbox_account.hpp"
#include "../library/ubisoft_catalog.hpp"
#ifndef _WIN32
#include "../library/ubisoft_prefix.hpp"
#endif
#include "../library/openbnet.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#ifndef _WIN32
#include "../library/heroic.hpp"
#include "../library/lutris.hpp"
#include "../library/xdg_paths.hpp"
#include "../library/launch_options_store.hpp"
#include "../platform/wine_runner.hpp"
#endif
#include <algorithm>
#include <map>

namespace {
bool sameAction(const GameAction& a, const GameAction& b) {
    return a.target == b.target && a.arguments == b.arguments && a.wrapper == b.wrapper && a.working_directory == b.working_directory && a.kind == b.kind;
}
bool sameStructure(const Game& a, const Game& b) {
    return gameKey(a) == gameKey(b) && a.name == b.name && a.installed == b.installed && a.openbnet_managed == b.openbnet_managed &&
        a.installation.active() == b.installation.active() && a.visibility == b.visibility &&
        a.client_update_waiting == b.client_update_waiting && a.last_played == b.last_played && a.last_updated == b.last_updated && a.added_at == b.added_at && a.account_id == b.account_id && a.epic_installer == b.epic_installer &&
        a.install_directory == b.install_directory && a.executable == b.executable &&
        sameAction(a.play_action, b.play_action) && sameAction(a.install_action, b.install_action);
}
PcLibraryMessage readPcLibrary(const PcLibraryRequest& request, const std::function<bool()>& cancel) {
    PcLibraryMessage message;
    const auto root = userConfigDirectory();
    message.ea_import = web_import::load(root, GameSource::ea);
    message.battlenet_import = web_import::load(root, GameSource::battlenet);
    std::vector<Game> imported;
    for (const auto* snapshot : {&message.ea_import, &message.battlenet_import})
        if (*snapshot) imported.insert(imported.end(), (*snapshot)->games.begin(), (*snapshot)->games.end());
#if defined(_WIN32) || defined(__APPLE__)
    if (request.openbnet_enabled && message.battlenet_import && !openbnet::locations().program.empty())
        openbnet::addAccountVariants(imported, message.battlenet_import->account);
#endif
    const auto scan = [&] { return scanPcLibraries(root / L"libraries", request.gog_owned, request.gog_account,
        request.previous_battlenet, request.epic_owned, request.epic_account, epic::installedGames(root), imported, request.multimc,
        amazon::readProfile(root).games, xbox_account::readProfile(root).games,
        {request.gacha_folder, request.gacha_hoyo, request.gacha_kuro, request.gacha_pins, {}, true},
        request.openbnet_enabled, request.openbnet_folder); };
    if (cancel()) return message;
    message.library = scan();
    // Owned Ubisoft products are listed by title only; new titles come from the public catalogue.
    if (!cancel() && !message.library.ubisoft_unnamed.empty() && ubisoft::refreshNames(root / L"ubisoft", message.library.ubisoft_unnamed))
        message.library = scan();
#ifdef _WIN32
    ubisoft_direct::merge(message.library.visible, root, request.ubisoft_direct);
#endif
    return message;
}
}

std::vector<Game> Launcher::pcSourceGames(GameSource source) const {
    std::vector<Game> games;
    for (const auto& game : public_library_) if (effectivePcSource(game) == source) games.push_back(game);
    if (!versions_.by_game.empty()) games = versions_.collapse(games, library_state_.preferred_versions, library_state_.first_seen);
    if (source == GameSource::gacha && settings_.enabled_pc_sources.contains("gacha"))
        for (const auto& game : gacha_catalog_)
            if (gachaCatalogShown(game)) games.push_back(game);
    return games;
}

// A catalog title the Steam library already has (owned there) shows once, as the Steam game.
bool Launcher::gachaCatalogShown(const Game& game) const {
    if (excludedGame(game) || locallyHidden(game)) return false;
    const auto* title = gacha::find(game.source_id);
    if (!title || !title->steam_app_id) return true;
    return std::none_of(public_library_.begin(), public_library_.end(), [&](const Game& other) {
        return other.source == GameSource::steam && other.app_id == title->steam_app_id;
    });
}

void Launcher::openPcLibrary(GameSource source) {
    if (homeInsideEnter(GameKind::pc_platform, {}, source)) return;
    rememberPlace(); library_controls_ = {};
    source = platformSource(source); // Gry dodane ręcznie: DRM-free's library.
    pc_source_ = source; library_console_.clear();
    library_category_.clear(); category_library_.clear();
    pc_library_ = pcSourceGames(source);
    screen_ = ScreenMode::library;
    grid_scroll_ = 0;
    closeQuick();
    dismissMenu();
    rebuildCards(true);
    audio_.drawer();
}

void Launcher::refreshPcLibraries() {
    if (!runtime_started_) return;
    if (pc_scanning_) {
        // Coalesce requests, but invalidate the scan that predates them. Its
        // completion still releases the slot and starts one fresh snapshot.
        if (!pc_refresh_pending_) { pc_refresh_pending_ = true; ++*pc_token_; }
        return;
    }
    pc_scanning_ = true;
    pc_refresh_pending_ = false;
    const auto generation = pc_token_->fetch_add(1) + 1;
    pc_scan_generation_ = generation;
    const auto token = pc_token_;
    const auto alive = alive_;
    const auto window = hwnd_;
    PcLibraryRequest request{gog_state_.games, epic_state_.games, {}, gog_state_.account, epic_state_.account, {}};
    request.gacha_folder = settings_.gacha_folder;
    request.gacha_hoyo = settings_.gacha_hoyo;
    request.gacha_kuro = settings_.gacha_kuro;
    request.gacha_pins = settings_.gacha_pins;
    request.ubisoft_direct = settings_.ubisoft_method == AppSettings::UbisoftMethod::direct;
    request.openbnet_enabled = settings_.openbnet_enabled && settings_.enabled_pc_sources.contains("battlenet");
    request.openbnet_folder = settings_.openbnet_folder;
    if (!settings_.multimc_path.empty()) request.multimc.push_back(settings_.multimc_path);
    for (const auto* list : {&store_library_, &store_private_library_}) for (const auto& game : *list)
        if (game.source == GameSource::battlenet && !game.manifest_path.empty()) request.previous_battlenet.push_back(game);
    const auto failure = [generation, alive, window](std::exception_ptr) {
        if (!alive->load()) return;
        auto message = std::make_unique<PcLibraryMessage>();
        message->generation = generation; message->failed = true;
        if (PostMessageW(window, pc_library_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    if (!work_.start([token, generation, alive, window, request = std::move(request), reader = read_pc_library_ ? read_pc_library_ : readPcLibrary] {
        auto message = std::make_unique<PcLibraryMessage>(reader(request, [&] { return !alive->load() || token->load() != generation; }));
        message->generation = generation;
        // Even a cancelled/stale scan must acknowledge completion to the UI.
        if (alive->load() && PostMessageW(window, pc_library_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    }, failure)) {
        pc_scanning_ = false; pc_initial_ready_ = true;
        next_pc_poll_ = GetTickCount64() + 30000;
    }
}

// Only an install in progress (Battle.net's live progress) or a failed scan sets a deadline;
// installs, uninstalls and moves done in a store client arrive through startPcWatcher().
void Launcher::pollPcInstallations() {
    if (!runtime_started_ || pc_scanning_ || !pc_initial_ready_ || settings_.enabled_pc_sources.empty()) return;
    if (GetTickCount64() >= next_pc_poll_) refreshPcLibraries();
}

// The PC stores' installation data, followed instead of rescanned on a timer: the uninstall
// registry (all stores' installers), GOG/Ubisoft/EA/Gaming Services keys, the Epic and
// Battle.net manifests, Launchme's own GOG/Legendary installs and store catalogs. A burst of
// changes (an installer writing dozens of keys) settles first and becomes one rescan.
void Launcher::startPcWatcher() {
    work_.start([window = hwnd_, alive = alive_, wake = pc_watch_wake_, config = userConfigDirectory()] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const auto environment = [](const wchar_t* name) {
            wchar_t buffer[MAX_PATH * 2]{};
            const DWORD length = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(std::size(buffer)));
            return length && length < std::size(buffer) ? std::filesystem::path(buffer) : std::filesystem::path{};
        };
        ChangeWatch watch;
        watch.wake(wake->event);
        const auto build = [&] {
            watch.clear();
#ifndef _WIN32
            // Linux: the launchers' own files (Heroic and its legendary/gogdl/nile, Lutris' database,
            // Prism Launcher's instances) and Launchme's installs; Steam is watched by its library worker.
            (void)environment;
            for (const auto& folder : heroic::configFolders()) {
                watch.directory(folder / L"store_cache");
                watch.directory(folder / L"GamesConfig");
                watch.directory(folder / L"legendaryConfig" / L"legendary");
                watch.directory(folder / L"gog_store");
            }
            for (const auto& database : lutris::databases()) watch.directory(database.parent_path());
            // Ubisoft Connect in a prefix: its account's games and the folder it installs to.
            std::vector<std::filesystem::path> prefixes;
            for (const auto& prefix : launch_options_store::prefixes()) prefixes.push_back(prefix.path);
            if (const auto client = ubisoft::prefixClient(prefixes); !client.program.empty()) {
                for (const auto& cache : client.caches) watch.directory(cache / "ownership");
                watch.directory(client.program.parent_path() / "games");
            }
            for (const auto* data : {L"PrismLauncher", L"PolyMC", L"multimc"}) watch.directory(xdg_paths::dataHome() / data / L"instances");
            watch.directory(xdg_paths::configHome() / L"legendary");
            watch.directory(xdg_paths::configHome() / L"openbnet");
#else
            for (const REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
                watch.registry(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", view);
                watch.registry(HKEY_LOCAL_MACHINE, L"SOFTWARE\\GOG.com\\Games", view);
                watch.registry(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Ubisoft\\Launcher\\Installs", view);
                watch.registry(HKEY_LOCAL_MACHINE, L"SOFTWARE\\EA Games", view);
            }
            watch.registry(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
            watch.registry(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\GamingServices\\GameConfig", KEY_WOW64_64KEY);
            if (const auto data = environment(L"PROGRAMDATA"); !data.empty()) {
                watch.directory(data / L"Epic" / L"EpicGamesLauncher" / L"Data" / L"Manifests");
                watch.directory(data / L"Epic" / L"UnrealEngineLauncher");
                watch.directory(data / L"Battle.net" / L"Agent");
            }
            if (const auto local = environment(L"LOCALAPPDATA"); !local.empty())
                watch.directory(local / L"Ubisoft Game Launcher" / L"cache" / L"ownership");
            // Minecraft instances added, renamed or removed in Prism Launcher / PolyMC.
            if (const auto roaming = environment(L"APPDATA"); !roaming.empty()) {
                watch.directory(roaming / L"PrismLauncher" / L"instances");
                watch.directory(roaming / L"PolyMC" / L"instances");
            }
#endif
            watch.directory(config / L"libraries");
            watch.directory(config / L"installed" / L"gog");
            watch.directory(config / L"installed" / L"epic");
            watch.directory(config / L"epic" / L"legendary");
            watch.directory(amazon::nileDirectory(config)); // Nile's library and installs.
            watch.directory(xbox_account::profileDirectory(config)); // The Xbox helper's library and installs.
        };
        build();
        size_t watched = watch.size();
        while (alive->load()) {
            // A folder that does not exist yet (a store installed later) is looked for again
            // once an hour; everything else waits for a notification.
            const auto result = watch.wait(3600000);
            if (!alive->load()) return;
            if (result == ChangeWatch::Result::woken) continue;
            if (result == ChangeWatch::Result::timeout) {
                build();
                if (watch.size() == watched) continue;
                watched = watch.size();
            } else if (!watch.settle(1500, 15000) && !alive->load()) return;
            auto message = std::make_unique<StoreChangeMessage>();
            if (alive->load() && PostMessageW(window, store_change_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
            if (watch.size() != watched) { build(); watched = watch.size(); }
        }
    });
}

void Launcher::onStoreChange(std::unique_ptr<StoreChangeMessage> message) {
    refreshItchInstalls(); // Its installations are records of ours, not a store client's.
    buildShelves();
    if (!message->pc || !runtime_started_ || closing_) return;
    if (!message->uninstalled.empty()) {
        if (message->failed) showNotification(NotificationKind::error, tr(L"Nie udało się odinstalować gry"), message->uninstalled);
        else if (message->prefix_asked && !message->prefix_deleted)
            showNotification(NotificationKind::error, tr(L"Gra odinstalowana, ale nie udało się usunąć prefiksu"), message->uninstalled, 0, {NoticeTarget::Action::history});
        else showNotification(NotificationKind::launch, message->prefix_asked ? tr(L"Gra i jej prefiks usunięte") : tr(L"Gra odinstalowana"), message->uninstalled, 0, {NoticeTarget::Action::history});
    }
    refreshPcLibraries(); // Coalesced with a scan already running.
}

#ifdef _WIN32
bool Launcher::askUninstallPrefix(const Game&, const GameAction&) { return false; } // Prefixes are Linux's (compat_workers.cpp).
#endif

bool Launcher::canUninstall(const Game& game) const {
    if (!profileAllows(profiles::Action::uninstall) || gameInUse(game)) return false;
    if (!isGame(game) || !game.installed || game.installation.active() || game.kind == GameKind::catalog || game.kind == GameKind::nonsteam) return false;
    if (game.source == GameSource::steam) return game.kind == GameKind::steam && game.app_id;
    if (localFileGame(game.source) || game.source == GameSource::multimc || game.source == GameSource::gacha) return false; // Removing an entry from the list is not uninstalling.
    return game.epic_managed || game.source == GameSource::gog || game.source == GameSource::xbox || game.install_directory.is_absolute();
}

void Launcher::uninstallGame(const Game& game) {
    if (!profileMay(profiles::Action::uninstall)) return;
    if (!canUninstall(game)) return; // Never a running or suspended game.
    // A game Aurelia manages is removed by it; every other Steam game by the Steam client below.
    if (aureliaManaged(game)) { aureliaUninstall(game); return; }
    dismissMenu();
    const auto ask = [&](GameAction silent) {
        // Legendary and a silent GOG uninstaller delete without asking: the launcher asks first
        // (Steam's and the other stores' dialogs do it themselves).
        uninstall_game_ = game;
        uninstall_silent_ = std::move(silent);
        prompt_kind_ = PromptKind::uninstall;
        exit_prompt_ = 1; // "Otwórz folder gry" is the safe default; Odinstaluj is one step up.
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    if (game.openbnet_managed || game.epic_managed || game.source == GameSource::amazon || game.source == GameSource::itch) { ask({}); return; } // Nile deletes it too.
#ifndef _WIN32
    // Windows' uninstallers are not registered here: Launchme deletes the folder it installed the game to.
    if (game.source == GameSource::gog && gog::ownInstall(userConfigDirectory(), game.source_id, game.install_directory)) { ask({}); return; }
#endif
    if (game.source == GameSource::gog)
        if (auto silent = silentUninstallAction(uninstallAction(game, installed_programs_()))) { ask(std::move(silent)); return; }
    if (xbox_account::ownInstall(game)) { ask({}); return; } // Installed by the Xbox helper: Launchme deletes its folder.
    if (game.source == GameSource::xbox) { // Packaged games: Windows' own Apps list removes them.
        if (execute_(hwnd_, GameAction{L"ms-settings:appsfeatures", {}, {}, ActionKind::open_client}) > 32)
            showNotification(NotificationKind::launch, game.name, tr(L"Odinstaluj w Ustawieniach Windows → Aplikacje."));
        else showNotification(NotificationKind::error, tr(L"Nie znaleziono deinstalatora"), game.name);
        return;
    }
    const auto action = game.source == GameSource::steam ? uninstallAction(game, {}) : uninstallAction(game, installed_programs_());
    if (!action) {
        // No uninstaller registered in the system: the store's client does it.
        const auto client = connectPcClient(game.source, pc_clients_);
        if (client && execute_(hwnd_, client) > 32)
            showNotification(NotificationKind::launch, game.name, std::wstring(tr(L"Odinstaluj w kliencie ")) + sourceName(game.source));
        else showNotification(NotificationKind::error, tr(L"Nie znaleziono deinstalatora"), game.name);
        return;
    }
    const auto result = execute_(hwnd_, action);
    if (result <= 32 && result != launch_error::cancelled)
        showNotification(NotificationKind::error, tr(L"Nie udało się uruchomić deinstalatora"), game.name + L" · " + action.target);
    // Its end shows up by itself: the uninstall registry and manifests are watched (startPcWatcher),
    // and Steam's manifest folder too.
}

void Launcher::uninstallManagedGame(const Game& game, const GameAction& silent, const std::filesystem::path& prefix) {
    if (gameInUse(game)) return; // It may have started during confirmation.
    const bool xbox_own = xbox_account::ownInstall(game);
    const bool gog_own = hostGameSystem() != GameSystem::windows && !silent && game.source == GameSource::gog &&
        gog::ownInstall(userConfigDirectory(), game.source_id, game.install_directory);
    if (!game.openbnet_managed && !game.epic_managed && game.source != GameSource::amazon && game.source != GameSource::itch && !xbox_own && !gog_own && !silent) return;
#ifndef _WIN32
    // The prefix's processes and folder go after the game (its wineserver, then the files).
    std::shared_ptr<const CompatLaunch> launch = prefix.empty() ? nullptr : launch_options_store::compatLaunch(game);
#else
    const std::shared_ptr<const void> launch;
#endif
    auto dlc = silent ? gogDlcUninstallers(game, installed_programs_()) : std::vector<GameAction>{};
    work_.start([window = hwnd_, alive = alive_, game, silent, dlc = std::move(dlc), xbox_own, gog_own, run = silent_uninstall_, root = userConfigDirectory(), prefix, launch] {
        auto message = std::make_unique<StoreChangeMessage>();
        message->uninstalled = game.name;
        const auto cancel = [&] { return !alive->load(); };
        if (game.openbnet_managed) {
            const auto code = openbnet::product(game);
            const auto records = root / "installed/openbnet";
            const auto exe = openbnet::locations().program;
            message->failed = code.empty() || exe.empty() || !game.install_directory.is_absolute() ||
                openbnet::savedFolder(records, code) != game.install_directory ||
                !helper_process::run(exe, exe.parent_path(), {L"--remove", text_encoding::wide(code),
                    L"--root", game.install_directory.wstring()}, {}, cancel).ok;
            if (!message->failed) {
                std::error_code ec;
                std::filesystem::remove(records / (code + ".path"), ec);
            }
        }
        else if (game.epic_managed) message->failed = !epic::uninstallManaged(root, game, cancel);
        else if (game.source == GameSource::amazon) message->failed = !amazon::uninstall(root, game, cancel);
        else if (game.source == GameSource::itch) message->failed = !itch::uninstall(root, std::strtoull(game.source_id.c_str(), nullptr, 10), game.install_directory);
        else if (xbox_own) message->failed = !xbox_account::uninstall(root, game);
        else if (gog_own) message->failed = !gog::uninstallOwn(root, game.source_id, game.install_directory);
        else {
            const auto result = run(silent, window, cancel);
            if (result == UninstallResult::refused) message->uninstalled.clear(); // UAC declined: nothing to report.
            message->failed = result == UninstallResult::failed;
            // Its DLC, unless the game's own uninstaller took them along. One that stays is not the game's failure.
            if (result == UninstallResult::done) for (const auto& one : dlc) if (file_io::isFile(one.target)) run(one, window, cancel);
            if (result == UninstallResult::done && validStoreGameId(GameSource::gog, game.source_id)) {
                // A game Launchme's GOG installer put there: its marker would list a leftover folder.
                std::error_code ec;
                for (const auto* kind : {L".path", L".version", L".dlc", L".extras"})
                    std::filesystem::remove(root / L"installed" / L"gog" / (text_encoding::wide(game.source_id) + kind), ec);
            }
        }
        message->prefix_asked = !prefix.empty();
#ifndef _WIN32
        if (!prefix.empty() && !message->failed && !message->uninstalled.empty() && launch) {
            CompatLaunch own = *launch;
            own.prefix = prefix;
            wine_runner::killPrefix(own);
            message->prefix_deleted = wine_runner::deletePrefix(prefix) && launch_options_store::forgetPrefix(prefix);
        }
#else
        (void)launch;
#endif
        if (alive->load() && PostMessageW(window, store_change_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
    showNotification(NotificationKind::launch, game.name, tr(L"Odinstalowywanie…"));
}

void Launcher::onPcLibrary(std::unique_ptr<PcLibraryMessage> message) {
    if (pc_scanning_ && message->generation != pc_scan_generation_) return;
    if (message->generation != pc_token_->load()) {
        if (pc_scanning_ && message->generation == pc_scan_generation_) {
            pc_scanning_ = false;
            if (pc_refresh_pending_) refreshPcLibraries();
        }
        return;
    }
    pc_scanning_ = false;
    if (message->failed) {
        pc_initial_ready_ = true; next_pc_poll_ = GetTickCount64() + 30000; // One retry; changes also trigger one.
        if (refresh_asked_ && refresh_asked_->id == settings_ui::Id::pc_refresh) { refresh_asked_.reset(); if (settingsOpen()) buildSettingsRows(); }
        showNotification(NotificationKind::error, tr(L"Nie można odczytać biblioteki PC"), L"");
        return; // A failed scan never replaces the last complete library.
    }
    battlenet_available_ = message->library.battlenet_available;
    ubisoft_account_ = message->library.ubisoft_account;
    ubisoft_unreadable_ = message->library.ubisoft_unreadable;
    if (!ea_import_.busy) ea_import_.snapshot = std::move(message->ea_import);
    if (!battlenet_import_.busy) battlenet_import_.snapshot = std::move(message->battlenet_import);
    bool structure = !pc_initial_ready_;
    pc_initial_ready_ = true;
    const auto selected_key = cards_.empty() ? std::string{} : gameKey(cards_[selected_].game);
    const auto category_id = categories_.empty() ? std::string{} : categories_[category_].id;
    std::map<std::string, Game> previous;
    for (const auto* list : {&store_library_, &store_private_library_}) for (const auto& game : *list) previous.emplace(gameKey(game), game);
    std::vector<Game> catalog;
    std::erase_if(message->library.visible, [&](const Game& game) {
        if (game.source != GameSource::gacha || game.installed) return false;
        catalog.push_back(game);
        return true;
    });
    if (catalog.size() != gacha_catalog_.size() || !std::equal(catalog.begin(), catalog.end(), gacha_catalog_.begin(),
        [](const Game& a, const Game& b) { return a.source_id == b.source_id && a.install_action->target == b.install_action->target; })) {
        structure = true;
        // The tile may already have requested its logo before the first catalog scan finished.
        Game tile;
        tile.kind = GameKind::pc_platform;
        tile.source = GameSource::gacha;
        invalidateArtwork(tile, CoverMessage::Kind::hero);
    }
    gacha_catalog_ = std::move(catalog);
    store_library_ = std::move(message->library.visible);
    store_private_library_ = std::move(message->library.private_games);
    pc_clients_ = std::move(message->library.clients);
    applyGogInstallProgress();
    std::map<std::string, const Game*> current;
    bool active = false, changed = structure;
    std::vector<std::string> art_arrived; // Store art the account sync brought for a game shown without it.
    for (const auto* list : {&store_library_, &store_private_library_}) for (const auto& game : *list) {
        const auto key = gameKey(game);
        current.emplace(key, &game);
        active |= game.source == GameSource::battlenet && !game.openbnet_managed && game.installation.active();
        const auto old = previous.find(key);
        if (old == previous.end() || !sameStructure(old->second, game)) structure = changed = true;
        if (old != previous.end()) {
            if (game.source == GameSource::battlenet && !game.openbnet_managed && game.visibility == GameVisibility::public_game) {
                if (old->second.installation.active() && old->second.installation.phase != InstallPhase::unknown &&
                    !game.installation.active() && (!old->second.installation.update || game.last_updated > old->second.last_updated) &&
                    game.installed) downloadFinished(game.name, &game);
                else if (!old->second.installation.active() && game.installation.active() && game.installation.phase != InstallPhase::unknown)
                    downloadQueued(game.name);
            }
            changed |= old->second.installation != game.installation || old->second.store_playtime_minutes != game.store_playtime_minutes ||
                       old->second.last_played != game.last_played || old->second.xbox_game_pass != game.xbox_game_pass ||
                       old->second.xbox_title_id != game.xbox_title_id;
            if (old->second.store_tall_art != game.store_tall_art || old->second.store_wide_art != game.store_wide_art || old->second.store_logo_art != game.store_logo_art) {
                changed = true;
                if ((old->second.store_tall_art.empty() && !game.store_tall_art.empty()) || (old->second.store_wide_art.empty() && !game.store_wide_art.empty()) ||
                    (old->second.store_logo_art.empty() && !game.store_logo_art.empty())) art_arrived.push_back(key);
            }
            if (game.source == GameSource::battlenet && !game.openbnet_managed && old->second.installation.active() &&
                old->second.installation.phase != InstallPhase::unknown && game.installed && game.visibility == GameVisibility::public_game)
                markCompletedInstall(game);
        }
    }
    if (previous.size() != current.size()) structure = changed = true;
    // Once per profile: when no store was switched on yet, those whose games are installed here
    // are switched on at once (Ustawienia → Biblioteka → Platformy turns them off), instead of
    // hiding the games until the user finds the switch.
    if (!settings_.pc_sources_detected && !pc_sources_detected_) {
        pc_sources_detected_ = true;
        settings_.pc_sources_detected = true;
        settings_dirty_ = true; settings_save_failed_ = false; settings_edited_ = std::chrono::steady_clock::now();
        if (settings_.enabled_pc_sources.empty())
            for (const auto* list : {&store_library_, &store_private_library_}) for (const auto& game : *list)
                if (game.installed && isGame(game) && settings_.enabled_pc_sources.insert(sourceSlug(game.source)).second)
                    structure = changed = true;
    }
    // Live Battle.net progress is read while an install runs; otherwise no timer at all.
    next_pc_poll_ = active ? GetTickCount64() + 800 : UINT64_MAX;
    for (const auto& error : message->library.errors)
        if (std::find(pc_scan_errors_.begin(), pc_scan_errors_.end(), error) == pc_scan_errors_.end())
            showNotification(NotificationKind::error, tr(L"Biblioteka PC"), error);
    pc_scan_errors_ = std::move(message->library.errors);
    checkStoreUpdates(); // Epic and GOG builds of the installed games (store_updates.cpp; rate-limited).
    if (settingsOpen() && settings_state_.category == static_cast<int>(settings_ui::Category::library)) buildSettingsRows();
    if (!changed) { restorePlace(); return; }
    const auto visible = [&](const Game& game) {
        if (game.source == GameSource::steam || localFileGame(game.source)) return true; // Not part of this scan.
        const auto found = current.find(gameKey(game));
        return found != current.end() && (private_shelf_ || (found->second->visibility == GameVisibility::public_game &&
            !library_state_.hidden.contains(gameKey(game))));
    };
    if (pending_launch_ && !visible(pending_game_)) { pending_launch_ = false; launch_progress_ = 0; }
    closeEditorsFor([&](const Game& game) { return !visible(game); });
    if (screen_ == ScreenMode::details && !detail_games_.empty() && !visible(detail_games_[0])) { suspendDetails(); showCategory(0); }
    const auto update = [&](Game& game) {
        if (game.source == GameSource::steam || !isGame(game)) return;
        if (const auto found = current.find(gameKey(game)); found != current.end()) {
            const auto& next = *found->second;
            if (structure) {
                const auto played = game.account_id == next.account_id ? std::max(game.last_played, next.last_played) : next.last_played;
                const auto group = game.version_group;
                game = next; game.last_played = played; game.version_group = group;
                // Hidden in Launchme: the store reports it public, the copy stays hidden.
                if (game.visibility == GameVisibility::public_game && library_state_.hidden.contains(gameKey(game))) game.visibility = GameVisibility::hidden;
                return;
            }
            // Preserve derived local play history. Progress-only updates mutate
            // facts in place, leaving bitmaps, crop, focus and scroll untouched.
            game.installed = next.installed; game.installation = next.installation;
            game.play_action = next.play_action; game.install_action = next.install_action;
            game.install_directory = next.install_directory; game.executable = next.executable;
            game.store_playtime_minutes = next.store_playtime_minutes;
            game.last_played = std::max(game.last_played, next.last_played); // A store's play history (Xbox activity).
            game.xbox_title_id = next.xbox_title_id; game.xbox_game_pass = next.xbox_game_pass;
            game.store_tall_art = next.store_tall_art; game.store_wide_art = next.store_wide_art; game.store_logo_art = next.store_logo_art;
        }
    };
    // Its earlier art request found nothing (and was recorded so): ask again with the store's art.
    const auto retryArt = [&] {
        for (const auto& key : art_arrived) if (const auto found = current.find(key); found != current.end() && visible(*found->second)) retryGameArtwork(*found->second, false);
    };
    for (auto* list : {&public_library_, &grouped_library_, &pc_library_, &search_results_, &search_library_, &detail_games_, &store_results_, &private_category_.games, &nested_games_, &xmb_top_, &xmb_recent_games_})
        for (auto& game : *list) update(game);
    for (auto* list : {&categories_, &library_categories_}) for (auto& category : *list) for (auto& game : category.games) update(game);
    for (auto& card : cards_) update(card.game);
    if (pending_launch_) update(pending_game_);
    if (!structure) { retryArt(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    buildShelves();
    const auto category = std::find_if(categories_.begin(), categories_.end(), [&](const Category& entry) { return entry.id == category_id; });
    if (category != categories_.end()) category_ = static_cast<size_t>(category - categories_.begin());
    if (screen_ == ScreenMode::library) {
        const auto view = renderer_.viewport();
        grid_scroll_ = std::min(grid_scroll_, library_layout::maxScroll(libraryView(), librarySource().size(), view.width, view.height, libraryPresentation()));
    }
    if (screen_ == ScreenMode::shelves || screen_ == ScreenMode::library || screen_ == ScreenMode::search) {
        if (screen_ == ScreenMode::search) updateSearch();
        else rebuildCards();
        if (homeUntouched()) focusCard(0, false); // The emulators' games arrive after Steam's: Recent re-sorts under the focus.
        else if (const auto found = findCard(selected_key, false)) focusCard(*found, library_controls_.focus < 0);
    }
    retryArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
    restorePlace();
}
