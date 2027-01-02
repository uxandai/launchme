// Library -> shelves: applying scanned libraries and collection names, building the
// categories, and turning the current screen's source list into cards.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "library_snapshot.hpp"
#include "../artwork/cover_cache.hpp"
#include "../library/owned_games.hpp"
#include "../library/emulation_platforms.hpp"
#include "../library/emulation_scan.hpp"
#include "../library/search.hpp"
#include "../ui/carousel.hpp"
#include "../ui/grid_layout.hpp"
#include "../ui/psfive_layout.hpp"
#include "../ui/snitch_layout.hpp"
#include "../ui/glassy_layout.hpp"

#include <algorithm>

void Launcher::onLibrary(std::unique_ptr<LibraryMessage> library) {
    // Steam Family Sharing through Aurelia: the borrowed games join the client's library.
    if (aurelia_active_ && !aurelia_library_source_ && !library->installation_update) mergeAureliaFamily(*library);
    if (aurelia_active_) for (auto* list : {&library->games, &library->private_games}) for (auto& game : *list)
        if (const auto found = aurelia_downloads_.find(game.app_id); found != aurelia_downloads_.end()) { game.installation = found->second.progress; game.installation.update = game.installed; }
    if (settings_.show_private) revealPrivateSteamGames(*library);
    if (library->installation_update) { updateSteamInstallations(*library); return; }
    // A rescan asked for by Settings (same account) replaces the games but keeps the screen.
    const bool refresh = library->refresh && !scanning_ && library->account == account_;
    const auto selected = cards_.empty() ? std::string{} : library_view::selectionKey(cards_[selected_].game);
    const auto category_id = categories_.empty() ? std::string{} : categories_[category_].id;
    if (!refresh) { rememberPlace(); library_transition_ = true; }
    scanning_ = false;
    if (!refresh) {
        std::lock_guard lock(jobs_->mutex);
        jobs_->generation.fetch_add(1);
        jobs_->jobs.clear();
        jobs_->secondary.clear();
        jobs_->prefetch.clear(); jobs_->disk_cached.clear();
        jobs_->requested.clear();
        jobs_->blocked_until.clear();
        jobs_->revisions.clear();
    }
    if (account_ != library->account) {
        glance_cancel_->store(true); glance_pending_ = false; glance_.feed = {}; glance_roster_.clear();
        renderer_.resetGlanceThumbnails(0);
        // The companion talked about the previous account's games: a new conversation, a new greeting.
        if (account_ && (!companion_.chat.log.empty() || companion_.busy)) { companionReset(); companion_.greeted = false; }
        steam_sync_snapshot_.reset(); steam_sync_error_.clear(); steam_sync_cloud_pending_ = false;
        if (bulk_control_) bulk_control_->cancel = true;
        bulk_ui_.open = false;
        plugin_library_ids_.clear();
        plugin_library_pending_names_.clear();
        plugin_library_poll_until_ = plugin_library_poll_at_ = 0;
        uninstalled_library_.clear();
        steam_owned_authoritative_ = false;
        ++plugin_library_generation_;
        library_dialog_ = {}; // Never edit the previous account's Steam overlays.
        preview_.clear(); // Play time and achievements belong to the signed-in account.
        ratings_alive_->store(false); ratings_alive_ = std::make_shared<std::atomic_bool>(true);
        ++ratings_generation_; ratings_started_ = false; ratings_.clear(); rawg_metadata_.clear(); emulation_metadata_.clear(); emulation_names_.clear(); manual_names_.clear();
        ++*identify_token_; identify_state_ = {};
        crop_token_->fetch_add(1); pointerUp();
        {
            std::lock_guard lock(artwork_jobs_->mutex);
            artwork_jobs_->generation.fetch_add(1);
            artwork_jobs_->jobs.clear();
        }
        renderer_.resetArtworkThumbnails(0);
        art_revisions_.clear();
        store_jobs_->generation.fetch_add(1);
        store_results_.clear();
        detail_games_.clear();
        store_loading_ = details_loading_ = false;
        account_ = library->account;
        save_resume_.resetReads(); // Discard progress and in-flight reads from the previous Steam user.
        completed_installs_.clear();
        std::erase_if(completed_install_order_, [](const auto& entry) { return entry.first.starts_with("steam:"); });
        std::erase_if(completed_install_at_, [](const auto& entry) { return entry.first.starts_with("steam:"); });
        art_.clear();
        renderer_.resetCovers(0, false);
        if (friends_open_) closeFriends();
        private_shelf_ = false; // Another account: its private games are not shown by default.
        category_ = 0;
        pending_launch_ = false;
        launch_progress_ = 0;
        if (game_sessions_.empty()) audio_.resumeMusic();
        screen_ = ScreenMode::shelves;
        quick_open_ = false;
        search_query_.clear(); search_after_ = 0;
    }
    if (refresh && !installed_library_.empty()) {
        // When Steam finishes an install and also touches localconfig.vdf, library_worker sends a full refresh
        // instead of an installation_update; record newly installed public Steam games here too.
        std::unordered_map<uint32_t, std::pair<bool, bool>> prev;
        for (const auto* list : {&installed_library_, &private_category_.games})
            for (const auto& g : *list)
                if (g.source == GameSource::steam && g.kind == GameKind::steam && g.visibility != GameVisibility::hidden)
                    prev.emplace(g.app_id, std::pair{g.installed, g.installation.update});
        for (const auto& g : library->games) {
            if (!g.installed || g.visibility != GameVisibility::public_game || !g.app_id) continue;
            const auto found = prev.find(g.app_id);
            if (found == prev.end() || (!found->second.first && !found->second.second))
                markCompletedInstall(g);
        }
    }
    installed_library_ = std::move(library->games);
    steam_owned_authoritative_ = library->steam_owned_authoritative;
    collections_source_ = steam_sync_snapshot_ && steam_sync_snapshot_->account == account_ ? steam_sync_snapshot_->collections : std::move(library->collections);
    excluded_ids_ = std::move(library->excluded);
    shortcut_library_.clear();
    private_category_.games = std::move(library->private_games);
    for (auto& shortcut : library->shortcuts) {
        if (shortcut.hidden || excluded_ids_.contains(shortcut.game.app_id)) {
            shortcut.game.visibility = GameVisibility::private_game;
            private_category_.games.push_back(std::move(shortcut.game));
        } else shortcut_library_.push_back(std::move(shortcut.game));
    }
    // Names from shortcuts.vdf, then the ROM-matched titles when chosen (Biblioteka).
    shortcut_original_names_.clear();
    for (const auto& shortcut : shortcut_library_) shortcut_original_names_[gameKey(shortcut)] = shortcut.name;
    renameShortcuts();
    private_category_.selected = 0;
    rebuildUninstalledSteamGames(library->cached_names);
    buildShelves();
    if (refresh) syncGlanceLibrary();
    requestSteamSync();
    refreshPluginLibraries();
    refreshPluginBadges();
    if (refresh) {
        // "Pokaż ukryte/prywatne gry" switched off: games hidden again leave the views open on them.
        const auto hidden = [&](const Game& game) {
            const auto key = gameKey(game);
            return !private_shelf_ && std::any_of(private_category_.games.begin(), private_category_.games.end(),
                [&](const Game& item) { return item.source == GameSource::steam && gameKey(item) == key; });
        };
        if (pending_launch_ && hidden(pending_game_)) { pending_launch_ = false; launch_progress_ = 0; }
        closeEditorsFor(hidden);
        if (screen_ == ScreenMode::details && !detail_games_.empty() && hidden(detail_games_[0])) { suspendDetails(); showCategory(0); return; }
        const auto category = std::find_if(categories_.begin(), categories_.end(), [&](const Category& entry) { return entry.id == category_id; });
        if (category != categories_.end()) category_ = static_cast<size_t>(category - categories_.begin());
        if (screen_ == ScreenMode::search) updateSearch();
        else if (screen_ == ScreenMode::shelves || screen_ == ScreenMode::library) rebuildCards();
        if (homeUntouched()) focusCard(0, false); // See refreshRecentGames.
        else if (const auto found = findCard(selected, true)) focusCard(*found, library_controls_.focus < 0);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    closeCategoryMenu();
    // The first load of the library (a few seconds after the start) must not pull the user off a screen opened meanwhile
    // (Settings or Controllers from Guide over a game): only the shelves are rebuilt then.
    const bool kept = (screen_ == ScreenMode::settings || screen_ == ScreenMode::devices) && (overlay_return_ || anyActiveSession());
    if (!kept) showCategory(0);
    else if (!categories_.empty()) category_ = 0;
    // The PC scan reads no Steam data: one already running (started by the GOG/Epic restore)
    // is kept rather than cancelled and repeated, which would delay the store games again.
    if (!pc_scanning_) refreshPcLibraries();
    library_transition_ = false;
    restorePlace();
    focusCouchCategory(); // Pad census may have arrived before the asynchronous library scan.
}

void Launcher::rebuildUninstalledSteamGames(const std::unordered_map<uint32_t, std::wstring>& cached_names) {
    const auto generation = metadata_token_->fetch_add(1) + 1;
    metadata_ready_ = true;
    auto names = cached_names;
    // Preserve resolved names on plugin refreshes and when a manifest disappears.
    for (const auto* list : {&uninstalled_library_, &public_library_}) for (const auto& game : *list)
        if (game.kind == GameKind::steam && game.source == GameSource::steam && !game.name.empty() && !placeholderGameName(game.name))
            names.try_emplace(game.app_id, game.name);
    uninstalled_library_.clear();
    if (!account_) return;
    std::vector<uint32_t> missing;
    std::unordered_set<uint32_t> included;
    for (const auto& game : installed_library_) included.insert(game.app_id);
    for (const auto& shortcut : shortcut_library_) included.insert(shortcut.app_id);
    std::vector<uint32_t> member_ids;
    // Collection AppIDs are only a fallback before SteamOwnedGames supplies an authoritative
    // subscription list; otherwise removed/unsubscribed games left in collections would reappear.
    if (!steam_owned_authoritative_ || settings_.steam_collection_fallback) {
        member_ids = localSteamMembers(library_state_.collections, account_);
        for (const auto& collection : collections_source_) member_ids.insert(member_ids.end(), collection.app_ids.begin(), collection.app_ids.end());
    }
    for (const auto& [plugin, ids] : plugin_library_ids_) member_ids.insert(member_ids.end(), ids.begin(), ids.end());
    for (uint32_t id : member_ids) {
        // Supplements add identities only; manifests and visibility always win.
        if (!id || id == 480 || steamShortcutId(id) || excluded_ids_.contains(id) || !included.insert(id).second) continue;
        Game game; game.app_id = id; game.installed = false;
        const auto found = names.find(id);
        game.name = found == names.end() ? tr(loading_game_name) : found->second;
        if (steamTool(game)) continue; // Ubisoft Connect, FramePacer, runtimes: not games.
        if (placeholderGameName(game.name)) missing.push_back(id);
        uninstalled_library_.push_back(std::move(game));
    }
    if (missing.empty()) return;
    metadata_ready_ = false;
    const auto alive = alive_;
    const auto token = metadata_token_;
    const auto account = account_;
    const auto hwnd = hwnd_;
    work_.start([alive, token, account, generation, hwnd, ids = std::move(missing)] {
        const auto cache = coverCacheDirectory().parent_path() / L"metadata";
        const auto publish = [hwnd, alive, token, account, generation](
            const std::unordered_map<uint32_t, std::wstring>& names, bool finished) {
            if (!alive->load() || token->load() != generation) return;
            auto message = std::make_unique<MetadataMessage>();
            message->account = account; message->generation = generation;
            message->finished = finished; message->names = names;
            if (PostMessageW(hwnd, metadata_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
        };
        auto names = collectionGameNames(account, ids, cache, alive.get(),
            [&](const auto& ready) { publish(ready, false); });
        publish(names, true);
    });
}

void Launcher::buildShelves() {
    // Steam's scanner reports store-hidden/private games as private_game. Our hidden copies are
    // derived afresh from the unmodified source lists; never carry them over into the next build.
    std::erase_if(private_category_.games, [this](const Game& game) {
        return game.source != GameSource::steam || !settings_.steam_enabled || (game.kind == GameKind::steam && game.visibility == GameVisibility::hidden) ||
               excludedGame(game);
    });
    for (const auto& game : store_private_library_)
        if (!excludedGame(game) && settings_.enabled_pc_sources.contains(sourceSlug(game.source))) private_category_.games.push_back(game);
    public_library_.clear();
    // Hidden here (Szczegóły → "…" → "Ukryj"): with the store's own hidden/private games, Ctrl+H only.
    const auto user_hidden = [&](const Game& game) {
        if (excludedGame(game)) return true; // Wykluczone: nowhere, not even with Ctrl+H.
        if (!locallyHidden(game)) return false;
        auto copy = game; copy.visibility = privateInSteam(game) ? GameVisibility::private_game : GameVisibility::hidden;
        private_category_.games.push_back(std::move(copy));
        return true;
    };
    // Steam switched off (Ustawienia → Biblioteka): none of its games, shortcuts or collections.
    const bool steam = settings_.steam_enabled;
    if (steam) for (const auto& game : installed_library_) // A preload is on disk too (Steam waits for the release).
        if (!user_hidden(game) && (game.installed || game.installation.active() || game.preloaded || settings_.show_uninstalled)) public_library_.push_back(game);
    for (const auto& game : store_library_)
        if (!excludedGame(game) && settings_.enabled_pc_sources.contains(sourceSlug(game.source)) && !user_hidden(game) &&
            (game.installed || game.installation.active() || settings_.show_uninstalled)) public_library_.push_back(game);
    for (auto& game : giveawayGames()) if (!excludedGame(game) && !user_hidden(game)) public_library_.push_back(std::move(game));
    if (settings_.enabled_pc_sources.contains(sourceSlug(GameSource::itch)))
        for (const auto& game : itch_library_)
            if (!excludedGame(game) && !user_hidden(game) && (game.installed || settings_.show_uninstalled)) public_library_.push_back(game);
    // DRM-free games on an unplugged drive count as not installed.
    const bool drm_enabled = settings_.enabled_pc_sources.contains(sourceSlug(GameSource::drmfree));
    if (drm_enabled) for (const auto& game : drm_library_)
        if (!user_hidden(game) && (game.installed || settings_.show_uninstalled)) public_library_.push_back(game);
    // User-added games stay listed while their file is missing ("Brak pliku"): the user put them there.
    // An emulated one (a ROM with its platform) stands on its console's shelf, not under Moje gry.
    for (const auto& game : custom_library_)
        if (!user_hidden(game)) public_library_.push_back(game);
    for (auto& game : appLibrary()) if (!user_hidden(game)) public_library_.push_back(std::move(game));
    if (steam) for (const auto& game : uninstalled_library_)
        if (!user_hidden(game) && settings_.show_uninstalled) public_library_.push_back(game);
    // Emulated games: with launchme's own parsers (Ustawienia → Biblioteka → Gry emulowane) the ROM
    // folder replaces Steam ROM Manager's shortcuts of emulated platforms; a ROM a user-added entry
    // (or a kept shortcut) already lists stays once.
    const bool roms = romLibraryActive();
    std::unordered_set<std::wstring> listed_roms;
    for (const auto& game : custom_library_) if (!game.rom.empty()) listed_roms.insert(emulation_scan::romKey(game.rom));
    std::vector<const Game*> emulated;
    if (steam) for (const auto& shortcut : shortcut_library_) {
        if (roms && shortcut.platform != L"PC") continue;
        if (user_hidden(shortcut)) continue;
        public_library_.push_back(shortcut);
        // A Steam shortcut to a PC program is no emulated game: in the library, not on Emulacja's consoles.
        if (shortcut.platform != L"PC") emulated.push_back(&shortcut);
        if (!shortcut.rom.empty()) listed_roms.insert(emulation_scan::romKey(shortcut.rom));
    }
    if (roms) for (const auto& game : rom_library_)
        if (!user_hidden(game) && listed_roms.insert(emulation_scan::romKey(game.rom)).second) { public_library_.push_back(game); emulated.push_back(&game); }
    for (const auto& game : custom_library_) if (game.kind == GameKind::nonsteam && !user_hidden(game)) emulated.push_back(&game);
    if (currentProfile().kind == profiles::Kind::child) { // Only the chosen collections; never a hidden or private game.
        private_category_.games.clear();
        refreshSmartMembers(); // By the whole library: a dynamic collection holds the same games as for the owner.
        profiles_.allowed.clear();
        const auto& chosen = currentProfile().rules.collections;
        for (auto& collection : managedCollections(account_, collections_source_, library_state_.collections)) {
            auto id = collectionKey(account_, collection);
            if (std::find(chosen.begin(), chosen.end(), id) != chosen.end()) profiles_.allowed.emplace_back(std::move(id), std::move(collection));
        }
        std::erase_if(emulated, [&](const Game* game) { return !profileSees(*game); });
        std::erase_if(public_library_, [&](const Game& game) { return !profileSees(game); });
    }
    if (private_shelf_ && private_category_.games.empty()) private_shelf_ = false;
    // Ctrl+H: hidden and private games join the shelves, grids and search for this session. They
    // keep their visibility, so play history, the bookmark and the screensaver still skip them.
    if (private_shelf_)
        for (const auto& game : private_category_.games)
            if (game.installed || game.installation.active() || settings_.show_uninstalled)
                public_library_.push_back(game);
    applyIdentifiedNames(public_library_); // Zidentyfikuj grę (and ROM titles), under the player's own titles.
    applyMetadataTitles(public_library_); // Edytuj metadane: the player's own titles (before grouping and sorting).
    if (!library_state_.display_platform.empty()) {
        for (auto& game : public_library_) {
            if (!displayPlatformEligible(game)) continue;
            if (const auto found = library_state_.display_platform.find(gameKey(game));
                found != library_state_.display_platform.end())
                game.display_platform = found->second;
        }
    }
    public_library_.shrink_to_fit(); // Grown game by game: up to half of its room would stay unused.
    const bool has_drm_pc_games = std::any_of(public_library_.begin(), public_library_.end(),
                                              [](const Game& g) { return effectivePcSource(g) == GameSource::drmfree; });
    recent_games::apply(public_library_, library_state_.last_played, account_, gog_state_.account, epic_state_.account, epic_state_.owners);
    profiles_.art_due = true;
    recordLibraryGames(); // Record fallbacks before sorting and grouping this snapshot.
    indexVersions();
    grouped_library_ = collapsedLibrary();
    if (screen_ == ScreenMode::details && !detail_games_.empty()) {
        const auto group = versions_.by_game.find(gameKey(detail_games_[0]));
        detail_games_[0].version_group = group == versions_.by_game.end() ? std::string{} : group->second;
        if (!cards_.empty()) cards_[0].game.version_group = detail_games_[0].version_group;
    }
    categories_.clear();
    category_titles_.clear();
    private_category_.title = tr(L"Ukryte");
    Category recent{tr(L"Ostatnio grane")};
    recent.id = "recent";
    // Sorted pointers: only the (at most 8; PSfive/snitch 12) picked games are copied, not the whole library.
    const bool psfive = settings_.home_layout == AppSettings::HomeLayout::psfive;
    const bool snitch = settings_.home_layout == AppSettings::HomeLayout::snitch;
    const bool glassy = settings_.home_layout == AppSettings::HomeLayout::glassy;
    const bool strips = settings_.home_layout == AppSettings::HomeLayout::strips || settings_.home_layout == AppSettings::HomeLayout::showcase || settings_.home_layout == AppSettings::HomeLayout::blades;
    const size_t recent_limit = strips ? 12 : snitch ? snitch_layout::row_games : psfive ? psfive_layout::row_games : glassy ? glassy_layout::recent_games : 8;
    std::vector<const Game*> played;
    played.reserve(public_library_.size());
    for (const auto& game : grouped_library_) played.push_back(&game);
    std::stable_sort(played.begin(), played.end(), [](const Game* a, const Game* b) { return a->last_played > b->last_played; });
    std::unordered_set<std::string> picked;
    const auto pick = [&](const Game& game) {
        if (recent.games.size() < recent_limit && picked.insert(gameKey(game)).second) recent.games.push_back(game);
    };
    // Order: games in play (running or starting, then suspended), new installations in progress,
    // installations finished this session, then the played games by date. An update of an
    // installed game is no new game: it keeps its place by play history, with its progress.
    if (!game_sessions_.empty())
        for (const bool frozen : {false, true})
            for (const auto* game : played)
                if (const auto* session = tileSession(*game); session && session->frozen() == frozen) pick(*game);
    for (const auto* game : played)
        if (game->installation.active() && !game->installation.update) pick(*game);
    std::vector<std::pair<uint64_t, const Game*>> finished;
    for (const auto* game : played)
        if (const uint64_t rank = completedInstallRank(*game); rank > 0) finished.emplace_back(rank, game);
    std::stable_sort(finished.begin(), finished.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& entry : finished) pick(*entry.second);
    if (settings_.recent_uninstalled) {
        // With the games not installed (and added without their file): those by the date they were added.
        std::vector<std::pair<uint64_t, const Game*>> timed;
        for (const auto* game : played)
            if (const auto when = recentTime(*game); when && isGame(*game) && !picked.contains(gameKey(*game))) timed.emplace_back(when, game);
        std::stable_sort(timed.begin(), timed.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& entry : timed) pick(*entry.second);
    } else
        for (const auto* game : played)
            // snitch retains uninstalled recent games too; public_library_ already respects show_uninstalled.
            if ((game->installed || game->installation.update || snitch) && game->last_played && !recentHidden(*game)) pick(*game);
    if ((psfive || snitch || glassy || settings_.home_layout == AppSettings::HomeLayout::blades) && recent.games.size() < recent_limit) {
        // The console rows stay full: installed games never played yet follow, newest additions first.
        std::vector<std::pair<uint64_t, const Game*>> added;
        for (const auto* game : played) {
            if (!game->installed || game->last_played || !isGame(*game) || picked.contains(gameKey(*game))) continue;
            added.emplace_back(library_view::addedTime(*game, library_state_.first_seen), game);
        }
        const auto count = std::min(added.size(), recent_limit - recent.games.size());
        std::partial_sort(added.begin(), added.begin() + static_cast<std::ptrdiff_t>(count), added.end(),
                          [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < count; ++i) pick(*added[i].second);
    }
    // Wszystkie gry last; with Kafle Wszystkie, Glance… also Glance and Towarzyszka, first or
    // last (homeSpecialTiles); Dodaj grę's "+" with them when it is on.
    if (!glassy && settings_.home_layout != AppSettings::HomeLayout::blades) { // Blades has them as its places' tiles.
        auto specials = homeSpecialTiles();
        // Games in play and suspended stay the very first tiles, before the special ones.
        const auto sessions = std::find_if(recent.games.begin(), recent.games.end(), [&](const Game& game) { return !tileSession(game); });
        if (settings_.home_tiles == AppSettings::HomeTiles::first) recent.games.insert(sessions, specials.begin(), specials.end());
        else recent.games.insert(recent.games.end(), specials.begin(), specials.end());
    }
    categories_.push_back(std::move(recent));
    if (!settings_.enabled_pc_sources.empty() || has_drm_pc_games) {
        Category pcs{tr(L"Platformy PC")};
        pcs.id = "pc-platforms";
        // DRM-free: the scanned games and those added by hand, one tile.
        for (const auto source : {GameSource::steam, GameSource::gog, GameSource::battlenet, GameSource::ea, GameSource::ubisoft, GameSource::epic, GameSource::amazon, GameSource::itch,
                                  GameSource::xbox, GameSource::multimc, GameSource::gacha, GameSource::drmfree}) {
            if (source == GameSource::drmfree ? !has_drm_pc_games :
                (source == GameSource::steam ? !steam : !settings_.enabled_pc_sources.contains(sourceSlug(source)))) continue;
            // Steam without an account here and none of its games: its tile would open an empty library.
            if (source == GameSource::steam && !account_ &&
                std::none_of(public_library_.begin(), public_library_.end(), [](const Game& game) { return game.source == GameSource::steam && isGame(game); }))
                continue;
            Game platform;
            platform.kind = GameKind::pc_platform;
            platform.source = source;
            platform.name = platform.platform = sourceName(source);
            pcs.games.push_back(std::move(platform));
        }
        categories_.push_back(std::move(pcs));
    }
    platform_games_.clear();
    pc_source_counts_.clear();
    std::set<std::pair<GameSource, std::string>> counted_groups;
    for (const auto& game : public_library_) {
        if (const auto source = effectivePcSource(game)) {
            const auto group = versions_.by_game.find(gameKey(game));
            if (group == versions_.by_game.end() || counted_groups.emplace(*source, group->second).second)
                ++pc_source_counts_[*source];
        }
        if (const auto console = effectiveConsolePlatform(game); !console.empty())
            platform_games_[console].push_back(game);
    }
    if (settings_.enabled_pc_sources.contains("gacha"))
        for (const auto& game : gacha_catalog_) if (gachaCatalogShown(game)) ++pc_source_counts_[GameSource::gacha];
    // Collapse after partitioning: keep the local copy even if the preferred one is on another console.
    if (!versions_.by_game.empty()) for (auto& [name, games] : platform_games_)
        games = versions_.collapse(games, library_state_.preferred_versions, library_state_.first_seen);
    if (settings_.show_emulation && !platform_games_.empty()) {
        Category emulation{tr(L"Emulacja")};
        emulation.id = "emulation";
        for (const auto& entry : emulation_platforms) {
            const std::wstring name(entry.name);
            if (!platform_games_.contains(name)) continue;
            Game platform;
            platform.name = platform.platform = name;
            platform.app_id = emulation_tile_base + static_cast<uint32_t>(emulationPlatformIndex(entry));
            platform.kind = GameKind::platform;
            emulation.games.push_back(std::move(platform));
        }
        categories_.push_back(std::move(emulation));
    }
    // Aplikacje: the programs beside the games, by name.
    if (appsShown()) {
        Category row{tr(L"Aplikacje")};
        row.id = "apps";
        for (const auto& game : public_library_) if (appEntry(game)) row.games.push_back(game);
        std::stable_sort(row.games.begin(), row.games.end(), [](const Game& a, const Game& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
        if (!row.games.empty()) categories_.push_back(std::move(row));
    }
    // Launchery: the installed store clients and front ends (src/app/store_hub.cpp), off by default.
    if (settings_.show_launchers && storeHubTabs()) {
        if (!store_hub_.machine_known) storeHubDetect(); // Its answer builds the rows again.
        if (auto tiles = launcherTiles(); !tiles.empty()) categories_.push_back(Category{tr(L"Launchery"), std::move(tiles), 0, "launchers"});
    }
    // Wydawcy and Developerzy: a row of logos each (src/app/studio_libraries.cpp).
    refreshStudios();
    for (const auto role : {studios::Role::publisher, studios::Role::developer}) {
        const auto& list = studio_groups_[static_cast<size_t>(role)];
        if (list.empty()) continue;
        Category row{role == studios::Role::publisher ? (settings_.show_companies ? tr(L"Firmy") : tr(L"Wydawcy")) : tr(L"Developerzy")};
        row.id = role == studios::Role::publisher ? "publishers" : "developers";
        for (const auto& entry : list) row.games.push_back(studioTile(role, entry));
        categories_.push_back(std::move(row));
    }
    settings_collections_ = managedCollections(account_, collections_source_, library_state_.collections);
    // Only the visible shelf is personal. profiles_.allowed above keeps the owner's Steam membership.
    if (currentProfile().kind == profiles::Kind::child)
        for (auto& c : settings_collections_) if (favoriteCollection(c)) { c.personal_stars = true; c.app_ids.clear(); }
    loadPluginBadges();
    for (auto& list : pluginCollections()) settings_collections_.push_back(std::move(list));
    std::unordered_map<std::string, size_t> positions;
    for (size_t i = 0; i < settings_.collection_order.size(); ++i)
        positions.emplace(settings_.collection_order[i], i);
    std::stable_sort(settings_collections_.begin(), settings_collections_.end(), [&](const auto& a, const auto& b) {
        const auto left = positions.find(collectionKey(account_, a));
        const auto right = positions.find(collectionKey(account_, b));
        return (left == positions.end() ? SIZE_MAX : left->second) <
               (right == positions.end() ? SIZE_MAX : right->second);
    });
    // Collections hidden on the home screen were out of Wszystkie gry's tabs too until the rows had a
    // switch for each: once, they stay out of both.
    if (!settings_.home_rows_migrated && (!settings_collections_.empty() || settings_.hidden_collections.empty())) {
        for (const auto& collection : settings_collections_)
            if (settings_.hidden_collections.contains(collectionKey(account_, collection))) settings_.hidden_library_tabs.insert(collection.id);
        settings_.home_rows_migrated = true; // Saved with the next change (the migration is idempotent until then).
    }
    refreshSmartMembers(); // Kolekcje dynamiczne: what their rules match in this library.
    std::vector<SteamCollection> shown; // One call indexes the library once for every shelf.
    for (const auto& collection : settings_collections_) {
        if (srmCollectionsHidden() && srmCollection(collection)) continue; // Emulacja (or the ROM folder) lists them by platform.
        shown.push_back(collection);
    }
    for (auto& shelf : managedShelves(account_, shown, library_state_.collections, public_library_, private_shelf_, &smart_members_))
        categories_.push_back(Category{std::move(shelf.name), std::move(shelf.games), 0, std::move(shelf.id)});
    steam_rows_available_ = collections_source_.empty() && steam;
    if (collections_source_.empty() && steam) {
        std::vector<const Game*> newest;
        newest.reserve(installed_library_.size());
        for (const auto& game : installed_library_) if (game.installed && !locallyHidden(game)) newest.push_back(&game);
        const auto count = std::min<size_t>(newest.size(), 8);
        std::partial_sort(newest.begin(), newest.begin() + static_cast<std::ptrdiff_t>(count), newest.end(),
                          [](const Game* a, const Game* b) { return a->last_updated > b->last_updated; });
        std::vector<Game> updated;
        for (size_t i = 0; i < count; ++i) updated.push_back(*newest[i]);
        if (!updated.empty() && settings_.show_updated_row) categories_.push_back(Category{tr(L"Ostatnio zaktualizowane"), std::move(updated), 0, "updated"});
    }
    if (settings_.show_discovery_row)
        if (auto games = playNextGames(); !games.empty()) categories_.push_back(Category{tr(L"Zagraj w to"), std::move(games), 0, "discovery"});
    // Nowe w Game Pass: the account's Game Pass games in the catalog's own "recently added" order
    // (helper `library`), installed or not: the row is where they are found.
    if (!xbox_state_.account.empty() && !xbox_state_.gamepass_recent.empty()) {
        Category fresh{tr(L"Nowe w Game Pass")};
        fresh.id = "gamepass-new";
        for (const auto& product : xbox_state_.gamepass_recent) {
            const auto found = std::find_if(public_library_.begin(), public_library_.end(), [&](const Game& game) {
                return game.source == GameSource::xbox && game.xbox_product == product && isGame(game) && !locallyHidden(game);
            });
            if (found != public_library_.end()) fresh.games.push_back(*found);
            if (fresh.games.size() >= 12) break;
        }
        if (!fresh.games.empty()) categories_.push_back(std::move(fresh));
    }
    // Ctrl+H: the hidden and private games as the last category, in every home layout.
    if (private_shelf_) {
        auto games = private_category_.games;
        if (!settings_.show_uninstalled)
            std::erase_if(games, [](const Game& game) { return !game.installed && !game.installation.active(); });
        categories_.push_back(Category{private_category_.title, std::move(games), 0, "private"});
    }
    for (auto& category : categories_) category.games = versions_.collapse(category.games, library_state_.preferred_versions, library_state_.first_seen);
    if (!settings_.home_row_order.empty()) {
        // The player's order (Biblioteka → Ekran główny i kolekcje); Ostatnio grane first, Ctrl+H's row last.
        std::vector<std::string> natural;
        for (const auto& category : categories_) if (category.id != "recent" && category.id != "private") natural.push_back(category.id);
        std::unordered_set<std::string> collection_ids;
        for (const auto& collection : settings_collections_) collection_ids.insert(collection.id);
        const auto order = orderedHomeRows(natural, settings_.home_row_order, [&](const std::string& id) { return collection_ids.contains(id); });
        std::unordered_map<std::string, size_t> rank;
        for (size_t i = 0; i < order.size(); ++i) rank.emplace(order[i], i + 1);
        std::stable_sort(categories_.begin(), categories_.end(), [&](const Category& a, const Category& b) {
            const auto of = [&](const Category& c) { return c.id == "recent" ? size_t{0} : c.id == "private" ? SIZE_MAX : rank.contains(c.id) ? rank.at(c.id) : SIZE_MAX - 1; };
            return of(a) < of(b);
        });
    }
    // Biblioteka → Ekran główny i kolekcje: rows kept off the home screen stay libraries (tabs of Wszystkie gry, their tiles').
    // Ostatnio grane (the first row: the home layouts' own) and Ctrl+H's hidden games always stay.
    preparePlatformTiles();
    library_categories_.clear();
    category_order_.clear();
    for (const auto& category : categories_) category_order_.push_back(category.id);
    {
        // Where each row shows is read in one place (homeRowOnHome, home_rows.cpp); Ctrl+H's row always stays.
        std::vector<Category> home;
        home.reserve(categories_.size());
        for (size_t i = 0; i < categories_.size(); ++i) {
            const auto& id = categories_[i].id;
            const bool off = i && id != "private" && !homeRowOnHome(id);
            (off ? library_categories_ : home).push_back(std::move(categories_[i]));
        }
        categories_ = std::move(home);
    }
    if (settings_.home_layout == AppSettings::HomeLayout::blades) foldCollections();
    if (glassy) {
        // Glassy treats each visible PC platform and Emulation system with games as a first-class
        // LB/RB collection (with its logo in the centered collection header).
        std::vector<Category> expanded;
        expanded.reserve(categories_.size() + 8);
        for (auto& cat : categories_) {
            if (cat.id == "pc-platforms") {
                for (const auto& plat : cat.games) {
                    if (plat.kind != GameKind::pc_platform) continue;
                    std::vector<Game> games;
                    for (const auto& g : grouped_library_)
                        if (isGame(g) && effectivePcSource(g) == plat.source) games.push_back(g);
                    if (games.empty()) continue;
                    std::stable_sort(games.begin(), games.end(), [](const Game& a, const Game& b) {
                        if (a.installed != b.installed) return a.installed > b.installed;
                        return a.name < b.name;
                    });
                    expanded.push_back(Category{plat.name, std::move(games), 0, "glassy-pc-" + std::string(sourceSlug(plat.source))});
                }
            } else if (cat.id == "emulation") {
                for (const auto& plat : cat.games) {
                    if (plat.kind != GameKind::platform) continue;
                    const auto it = platform_games_.find(plat.platform);
                    if (it == platform_games_.end() || it->second.empty()) continue;
                    auto games = versions_.collapse(it->second, library_state_.preferred_versions, library_state_.first_seen);
                    std::stable_sort(games.begin(), games.end(), [](const Game& a, const Game& b) { return a.name < b.name; });
                    expanded.push_back(Category{plat.name, std::move(games), 0, "glassy-emu-" + text_encoding::utf8Lenient(plat.platform)});
                }
            } else {
                expanded.push_back(std::move(cat));
            }
        }
        if (!expanded.empty()) categories_ = std::move(expanded);
    }
    showcaseOrderRows();
    if (homeInsideOpen() && !homeInsideApply()) home_inside_ = {}; // The rows were made afresh: the open one again.
    if (pc_source_) pc_library_ = pcSourceGames(*pc_source_);
    else pc_library_.clear();
    category_library_.clear();
    if (!library_category_.empty())
        if (const auto* category = findCategory(library_category_)) {
            category_library_title_ = category->title;
            for (const auto& game : category->games) if (isGame(game) || studioCategory(category->id)) category_library_.push_back(game); // A board: the logos.
        }
    category_ = std::min(category_, categories_.size() - 1);
    for (size_t i = 0; i < categories_.size(); ++i)
        category_titles_.push_back(i ? categories_[i].title : firstRowTitle());
    storageSyncLibrary();
    buildSettingsRows();
    syncGameIndex();
    updateRunningCandidates();
    if (desktop_mode_) buildDesktopSidebar(); // Its sections and counts follow the same library.
    if (libraryDialogOpen()) rebuildCollectionDialog();
    if (runtime_started_) prefetchLibraryArt();
    if (runtime_started_) prefetchGameMusic();
}

// Every owned game, installed or not, with the same exclusions and privacy rules as buildShelves():
// Ctrl+K can still find an uninstalled game while "Tylko zainstalowane" hides it from the shelves.
std::vector<Game> Launcher::allOwnedLibrary() const {
    if (settings_.show_uninstalled) return grouped_library_;
    std::vector<Game> all;
    const auto skip = [&](const Game& game) { return excludedGame(game) || locallyHidden(game); };
    const bool steam = settings_.steam_enabled;
    if (steam) for (const auto& game : installed_library_) if (!skip(game)) all.push_back(game);
    for (const auto& game : store_library_)
        if (settings_.enabled_pc_sources.contains(sourceSlug(game.source)) && !skip(game)) all.push_back(game);
    for (auto& game : giveawayGames()) if (!skip(game)) all.push_back(std::move(game));
    if (settings_.enabled_pc_sources.contains(sourceSlug(GameSource::itch)))
        for (const auto& game : itch_library_) if (!skip(game)) all.push_back(game);
    if (settings_.enabled_pc_sources.contains(sourceSlug(GameSource::drmfree)))
        for (const auto& game : drm_library_) if (!skip(game)) all.push_back(game);
    for (const auto& game : custom_library_) if (!skip(game)) all.push_back(game);
    if (steam) for (const auto& game : uninstalled_library_) if (!skip(game)) all.push_back(game);
    const bool roms = romLibraryActive();
    std::unordered_set<std::wstring> listed_roms;
    for (const auto& game : custom_library_) if (!game.rom.empty()) listed_roms.insert(emulation_scan::romKey(game.rom));
    if (steam) for (const auto& shortcut : shortcut_library_) {
        if ((roms && shortcut.platform != L"PC") || skip(shortcut)) continue;
        all.push_back(shortcut);
        if (!shortcut.rom.empty()) listed_roms.insert(emulation_scan::romKey(shortcut.rom));
    }
    if (roms) for (const auto& game : rom_library_)
        if (!skip(game) && listed_roms.insert(emulation_scan::romKey(game.rom)).second) all.push_back(game);
    if (currentProfile().kind == profiles::Kind::child)
        std::erase_if(all, [&](const Game& game) { return !profileSees(game); });
    if (private_shelf_)
        for (const auto& game : private_category_.games) all.push_back(game);
    applyIdentifiedNames(all);
    applyMetadataTitles(all);
    if (!library_state_.display_platform.empty())
        for (auto& game : all)
            if (displayPlatformEligible(game))
                if (const auto found = library_state_.display_platform.find(gameKey(game)); found != library_state_.display_platform.end())
                    game.display_platform = found->second;
    recent_games::apply(all, library_state_.last_played, account_, gog_state_.account, epic_state_.account, epic_state_.owners);
    std::erase_if(all, [](const Game& game) { return !isGame(game); });
    return versions_.by_game.empty() ? all : versions_.collapse(all, library_state_.preferred_versions, library_state_.first_seen);
}

void Launcher::onMetadata(std::unique_ptr<MetadataMessage> message) {
    if (message->generation != metadata_token_->load() || message->account != account_) return;
    metadata_ready_ = message->finished;
    std::unordered_set<std::string> renamed;
    const auto update = [&](Game& game) {
        if (const auto* own = metadataOverride(game); own && !own->title.empty()) { game.name = own->title; return; } // Edytuj metadane.
        if (game.installed || game.source != GameSource::steam || game.kind != GameKind::steam) return;
        const auto found = message->names.find(game.app_id);
        if (found != message->names.end()) {
            if (game.name != found->second) renamed.insert(gameKey(game));
            game.name = found->second;
        }
        else if (message->finished && placeholderGameName(game.name)) game.name = tr(missing_game_name);
    };
    for (auto& game : public_library_) update(game);
    for (auto& game : uninstalled_library_) update(game);
    for (auto& game : private_category_.games) update(game);
    for (auto* list : {&categories_, &library_categories_}) for (auto& category : *list) for (auto& game : category.games) update(game);
    for (auto& card : cards_) update(card.game);
    for (auto& game : grouped_library_) update(game);
    // A resolved name may reveal a tool (Ubisoft Connect, FramePacer): it leaves the library.
    const auto tool = [](const Game& game) { return game.source == GameSource::steam && game.kind == GameKind::steam && !game.installed && steamTool(game); };
    const bool tools = (std::erase_if(uninstalled_library_, tool) + std::erase_if(public_library_, tool)) > 0;
    if (tools && !message->finished) refreshRecentGames();
    for (const auto& game : public_library_) if (renamed.contains(gameKey(game))) {
        for (const auto kind : {CoverMessage::Kind::cover, CoverMessage::Kind::logo, CoverMessage::Kind::hero}) invalidateArtwork(game, kind);
        if (const auto* art = art_.peek(gameKey(game)); art && art->cover) requestArt(game, CoverMessage::Kind::cover);
    }
    // Resolved titles can identify cross-store copies, and every order sorts by names: one rebuild,
    // which keeps the cards, the scroll and the focus (applyLibraryOptions would scroll to the top).
    if (message->finished) refreshRecentGames();
    if (runtime_started_) prefetchLibraryArt();
    if (runtime_started_) prefetchGameMusic();
    if (screen_ == ScreenMode::search) { updateSearch(); return; }
    requestVisibleArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::rebuildCards(bool preserve_background) {
    grid_near_ = {0, SIZE_MAX}; // Another list: every card is placed once.
    if (desktopActive()) { rebuildDesktop(preserve_background); return; }
    if (snitchActive()) category_ = 0; // Restored places and couch collections cannot introduce a category row.
    if (xmbActive()) { rebuildXmb(false, preserve_background); return; }
    if (flixActive()) { rebuildFlix(preserve_background); return; }
    if (metroActive()) { rebuildMetro(preserve_background); return; }
    // The same home shelf, library, console page or search rebuilt while on screen (the startup Steam rescan,
    // the PC scan, store syncs, resolved names, the game index learning studios, the restored
    // bookmark): unchanged cards keep their decoded art, position and fade, and the focus stays on its
    // game, instead of the whole view entering again. Other screens rebuild from scratch.
    const auto shelf_id = screen_ == ScreenMode::shelves && category_ < categories_.size() ? categories_[category_].id :
        (screen_ == ScreenMode::library || screen_ == ScreenMode::platform_games) ? "screen:" + std::to_string(static_cast<int>(screen_)) + ':' + libraryScope() :
        screen_ == ScreenMode::search ? "screen:search:" + text_encoding::utf8(search_shown_query_) :
        std::string{};
    // A view's look decides which artwork its slots hold: another view or tile shape starts afresh.
    auto presentation = screen_ == ScreenMode::library ? libraryOptions() : library_view::Options{};
    presentation.order = {}; presentation.installed_only = false;
    const bool same_list = !shelf_id.empty() && shelf_id == shelf_cards_category_ && presentation == shelf_cards_presentation_ &&
        shelf_slots_ == renderer_.slotGeneration() && shelf_card_keys_.size() == cards_.size();
    std::unordered_map<std::string, size_t> previous;
    std::vector<GameCard> old_cards;
    std::string old_focus;
    if (same_list) {
        for (size_t i = 0; i < cards_.size(); ++i) previous.emplace(shelf_card_keys_[i], i);
        if (selected_ < cards_.size()) old_focus = shelf_card_keys_[selected_];
        old_cards = std::move(cards_);
    }
    cards_.clear();
    static const std::vector<Game> empty;
    const auto& source = screen_ == ScreenMode::library ? librarySource() :
                         screen_ == ScreenMode::plugin_page ? plugin_page_games_ :
                         screen_ == ScreenMode::downloads ? downloads_games_ :
                         screen_ == ScreenMode::search ? search_results_ :
                         screen_ == ScreenMode::store ? store_results_ :
                         screen_ == ScreenMode::details ? detail_games_ :
                         screen_ == ScreenMode::crop ? crop_games_ :
                         screen_ == ScreenMode::platform_games ? nested_games_ :
                         (screen_ == ScreenMode::settings || screen_ == ScreenMode::artwork) ? empty :
                         categories_[category_].games;
    std::vector<Game> arranged;
    if (libraryControls()) {
        library_controls_.options = libraryOptions();
        // Release dates come from the game index (src/app/game_index.cpp).
        std::unordered_map<std::string, int> released;
        if (library_controls_.options.order == library_view::Order::release && game_index_)
            released = game_index_->read([](const game_index::Index& index) { return index.releases(); });
        const auto values = orderValues(source, library_controls_.options.order); // Ostatnio zainstalowane, Najdłużej grane.
        // A board of logos keeps its own order (most games first, or the player's).
        arranged = studioBoard() ? source : library_view::arrange(source, library_controls_.options, library_state_.first_seen, private_shelf_, &released, &values);
        if (!studioBoard()) {
            applyLibraryFilters(arranged, library_controls_.options.filters); // Filtry (the order's menu).
            applySmartRules(arranged, library_rules_);                         // Zaawansowany filtr.
        }
        // The library's search field keeps the games whose title contains the typed text, in order,
        // and the games of a typed genre or tag ("rpg", "przygodowe", "roguelike") or studio ("capcom").
        if (screen_ == ScreenMode::library && library_controls_.search) {
            const auto& typed = library_controls_.query;
            const auto first = typed.find_first_not_of(L' ');
            const auto trimmed = first == std::wstring::npos ? std::wstring{} : typed.substr(first, typed.find_last_not_of(L' ') - first + 1);
            keepFound(arranged, trimmed);
        }
    }
    const auto& visible = libraryControls() ? arranged : source;
    if (gridScreen(screen_)) {
        const auto view = renderer_.viewport();
        grid_scroll_ = std::clamp(grid_scroll_, 0.0f, library_layout::maxScroll(libraryView(), visible.size(), view.width, view.height, libraryPresentation()));
    }
    library_controls_.action = -1;
    if (library_view::metadata(libraryPresentation())) preview_.settle();
    cards_.reserve(visible.size() + 1);
    std::vector<std::string> keys;
    std::vector<size_t> from;
    const auto add = [&](Game game) {
        auto key = shelf_id.empty() ? std::string{} : library_view::selectionKey(game) + '\n' + gameKey(game);
        const auto old = same_list ? previous.find(key) : previous.end();
        if (old != previous.end()) {
            cards_.push_back(old_cards[old->second]); // Its animation state, with the fresh game data.
            cards_.back().game = std::move(game);
            from.push_back(old->second);
            previous.erase(old);
        } else { cards_.push_back(GameCard{std::move(game)}); from.push_back(SIZE_MAX); }
        if (!shelf_id.empty()) keys.push_back(std::move(key));
    };
    if (shelfAllTile()) {
        Game all;
        all.kind = GameKind::category; // app_id = category index, as the Flix "Wszystkie" tiles.
        all.name = tr(L"Wszystkie");
        all.app_id = static_cast<uint32_t>(category_);
        all.source_id = categories_[category_].id;
        add(std::move(all));
    }
    // `arranged` is already this view's own copy: its games move into the cards.
    const bool psfive_all = psfiveAllTile();
    if (libraryControls()) for (auto& game : arranged) add(std::move(game));
    else {
        size_t shown = 0;
        for (const auto& game : source) {
            if (psfive_all && shown++ >= psfive_layout::row_games) break; // The rest: in "Wszystkie".
            add(game);
        }
    }
    if (psfive_all) {
        // PSfive ends a game category's row as Recent ends with "Wszystkie gry": its whole library.
        Game all;
        all.kind = GameKind::category; // app_id = category index, as the Flix "Wszystkie" tiles.
        all.name = tr(L"Wszystkie");
        all.app_id = static_cast<uint32_t>(category_);
        all.source_id = categories_[category_].id;
        add(std::move(all));
    }
    selected_ = std::min(screen_ == ScreenMode::platform_games ? size_t{1} :
                         screen_ != ScreenMode::shelves ? size_t{0} :
                         categories_[category_].selected,
                          cards_.empty() ? size_t{0} : cards_.size() - 1);
    // The same list rebuilt keeps the focus on its game. On a home shelf too: buildShelves makes the rows
    // afresh (their remembered place back at the first tile), and a download's start or end rebuilds them
    // while the player stays on a game; jumping away and back made its logo and summary fade in again.
    if (same_list && !old_focus.empty())
        if (const auto kept = std::find(keys.begin(), keys.end(), old_focus); kept != keys.end()) {
            selected_ = static_cast<size_t>(kept - keys.begin());
            if (screen_ == ScreenMode::shelves) categories_[category_].selected = selected_;
        }
    stampMacBuilds();
    // A game or a few gone (hidden, no longer a favourite): they fade, then the others close up.
    if (same_list && !previous.empty() && previous.size() <= 4 && fadesWanted()) {
        for (const auto& [key, index] : previous) renderer_.leaveCard(old_cards[index], index);
        cards_wait_ = 0.06f;
    }
    if (same_list) renderer_.remapCovers(from, preserve_background);
    else renderer_.resetCovers(cards_.size(), preserve_background);
    shelf_cards_category_ = shelf_id;
    shelf_cards_presentation_ = presentation;
    shelf_card_keys_ = std::move(keys);
    shelf_slots_ = renderer_.slotGeneration();
    for (size_t i = 0; i < cards_.size(); ++i) {
        if (screen_ != ScreenMode::shelves && i > 28) break;
        if (from[i] != SIZE_MAX) { // Kept card: its slots came along; only the focus may need its art.
            if (i != selected_) continue;
            if (const auto* found = art_.find(gameKey(cards_[i].game))) {
                if (found->logo && !libraryListPlus()) renderer_.setLogo(i, found->logo);
                if (found->hero) renderer_.setHero(i, found->hero, found->hero_tone, true, found->hero_focus);
            }
            continue;
        }
        const auto* found = art_.find(gameKey(cards_[i].game));
        if (!found) continue;
        const auto& asset = *found;
        if (asset.cover) {
            cards_[i].cover_opacity = 1;
            if (logoTile(cards_[i].game)) renderer_.setPlatformCover(i, asset.cover);
            else renderer_.setCover(i, asset.cover, asset.focus);
        }
        if (i == selected_ && asset.logo && !libraryListPlus()) renderer_.setLogo(i, asset.logo);
        if (i == selected_ && asset.hero)
            renderer_.setHero(i, asset.hero, asset.hero_tone, false, asset.hero_focus);
    }
    if (!cards_.empty() && cards_[0].game.kind == GameKind::category) {
        bindShelfAllTile(0);
        if (selected_ == 0) flixFocusArt(); // Its category's background behind the shelf.
    }
    if (psfiveActive()) { // Category tiles (a row's "Wszystkie"): 2x2 previews; focused, a random game's background.
        for (size_t i = 0; i < cards_.size(); ++i) if (cards_[i].game.kind == GameKind::category) xmbBindThumbnails(i);
        if (selected_ < cards_.size() && cards_[selected_].game.kind == GameKind::category) flixFocusArt();
    }
    if (!same_list) arrived_ = 0;
    // The same focus keeps its settled background and title (and on PSfive its focused button).
    if (!same_list || selected_ >= shelf_card_keys_.size() || old_focus != shelf_card_keys_[selected_]) {
        detail_ = 0; psfive_action_ = psfive_top_ = psfive_details_ = -1;
        if (glassyActive()) { glassy_top_ = glassy_action_ = -1; glassy_desc_scroll_ = 0; }
    }
    if (glassyActive()) glassyEnsureVisible(!same_list);
    if (bladesActive()) refreshPlaces(true);
    requestVisibleArt();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::mistTop() const {
    return settings_.mist_top && !desktop_mode_ && settings_.home_layout == AppSettings::HomeLayout::shelves &&
           screen_ == ScreenMode::shelves;
}

float Launcher::shelfScale() const {
    return settings_.mist_top ? 1.0f : std::clamp(settings_.shelves_size, AppSettings::TileSize::least, AppSettings::TileSize::most) / 100.0f;
}

bool Launcher::shelfPosters() const {
    if (desktop_mode_ || (!settings_.shelves_posters && !settings_.mist_top) || settings_.home_layout != AppSettings::HomeLayout::shelves ||
        screen_ != ScreenMode::shelves || category_ >= categories_.size()) return false;
    const auto& games = categories_[category_].games;
    return std::any_of(games.begin(), games.end(), [](const Game& game) { return isGame(game); });
}

bool Launcher::shelfSteamRow() const {
    return !settings_.mist_top && settings_.shelves_steam && category_ == 0 && !cards_.empty() && shelfPosters();
}

bool Launcher::shelfWideCard(size_t index) const {
    if (mistTop()) return settings_.mist_expand && index == selected_ && index < cards_.size() && isGame(cards_[index].game);
    return index == 0 && shelfSteamRow() && isGame(cards_[0].game);
}

// Wygląd Steam: one height for the whole row, the focused tile included; see carousel::steam_row.
void Launcher::steamTarget(size_t index, const Viewport& view, float inset, float& x, float& y, float& size, float& aspect) const {
    const bool wide = shelfWideCard(0);
    size = carousel::steam_row::height * shelfScale();
    aspect = carousel::steam_row::aspect(index, wide);
    x = inset + carousel::steam_row::left(index, selected_, wide, view.width - inset, shelfScale());
    y = carousel::bottom(view.height, settings_.shelves_lift, size) - size - (quick_open_ ? 100.0f : 0.0f);
}

// The tiles that open the launcher's own screens, for the first row: Wszystkie gry (with a
// library); with Kafle Wszystkie, Glance… (AppSettings::home_tiles) also Glance and
// Towarzyszka while they are on, their floating shortcuts giving way (homeWidgets); and Dodaj
// grę's "+" while add_game_tile is on. buildShelves puts them first or last.
std::vector<Game> Launcher::homeSpecialTiles() const {
    std::vector<Game> tiles;
    const bool snitch = settings_.home_layout == AppSettings::HomeLayout::snitch;
    const auto tile = [&](GameKind kind, std::wstring name) { Game game; game.kind = kind; game.name = std::move(name); tiles.push_back(std::move(game)); };
    if (!public_library_.empty()) tile(GameKind::all, snitch ? tr(L"Wszystkie") : tr(L"Wszystkie gry"));
    if (settings_.home_tiles != AppSettings::HomeTiles::layout && !desktop_mode_) {
        if (!settings_.handheld_mode && settings_.glance && settings_.glance_tile) tile(GameKind::glance, L"Glance");
        if (settings_.companion) tile(GameKind::companion, companion::name(companionLook()));
    } else if (!settings_.handheld_mode && settings_.glance && settings_.glance_tile && !desktop_mode_) {
        tile(GameKind::glance, L"Glance");
    }
    if (settings_.stores_tile && !desktop_mode_ && storesTile()) tile(GameKind::stores, tr(L"Sklepy"));
    if (settings_.add_game_tile && !desktop_mode_) tile(GameKind::add, tr(L"Dodaj grę"));
    if (settings_.screenshots_tile && !desktop_mode_ && !public_library_.empty()) tile(GameKind::screenshots, tr(L"Zrzuty ekranu"));
    if (settings_.music_tile && !desktop_mode_ && !public_library_.empty()) tile(GameKind::music, tr(L"Muzyka"));
    return tiles;
}

bool Launcher::shelfAllTile() const {
    if (desktop_mode_ || !settings_.shelves_category_all || settings_.home_layout != AppSettings::HomeLayout::shelves ||
        screen_ != ScreenMode::shelves || category_ >= categories_.size()) return false;
    // Not Recent (it ends with "Wszystkie gry"), stores or consoles, as on Flix.
    const auto& category = categories_[category_];
    if (studioCategory(category.id)) return !category.games.empty(); // Wydawcy, Developerzy: the board of all their logos.
    return category.id != "recent" && category.id != "pc-platforms" && category.id != "emulation" &&
           std::any_of(category.games.begin(), category.games.end(), [](const Game& game) { return isGame(game); });
}

void Launcher::bindShelfAllTile(size_t index, bool replace) {
    if (index >= cards_.size() || cards_[index].game.kind != GameKind::category) return;
    if (!shelfPosters()) { xmbBindThumbnails(index); return; }
    if (!replace && renderer_.hasPoster(index)) return;
    const auto* backdrop = flixBackdrop(cards_[index].game.app_id);
    if (!backdrop) return;
    if (const auto* found = art_.find(gameKey(*backdrop)); found && found->hero) renderer_.setPoster(index, found->hero);
    else requestArt(*backdrop, CoverMessage::Kind::hero);
}

void Launcher::showCategory(size_t index) {
    if (index >= categories_.size()) return;
    if (homeInsideOpen() && index != category_ && screen_ == ScreenMode::shelves) homeInsideRestore(); // Another row: that one is itself again.
    rememberPlace();
    const bool screen_was_home = screen_ == ScreenMode::shelves;
    if (screen_ == ScreenMode::shelves || index != category_) blade_page_ = places::Page::home; // Back from another screen: the page it was opened from.
    screen_ = ScreenMode::shelves;
    category_rail_focus_ = false;
    if (blade_page_ == places::Page::home) place_focus_ = -1;
    if (index != category_ && screen_was_home) slideRow(index > category_ ? 1 : -1);
    if (index != category_) entrance_lead_ = false; // The start-up pause belongs to the first home only.
    category_ = index;
    rebuildCards();
}
