#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <array>
#include <optional>
#include <utility>
#include <vector>
#include "shared_value.hpp"
#include "key_codec.hpp"
#include "installation.hpp"
#include "../i18n/i18n.hpp"

// custom: games the user added in Settings → Library ("Moje gry"), src/library/custom_games.hpp.
// xbox: Xbox app / Microsoft Store PC games (Gaming Services packages); appended to keep values stable.
// drmfree: games found in the user's DRM-free folders, src/library/drm_free.hpp.
// multimc: Minecraft instances of MultiMC / Prism Launcher / PolyMC, src/library/multimc.hpp.
// amazon: Amazon Games through the optional Nile helper, src/store/amazon.hpp.
// itch: itch.io owned games via API v2, src/store/itch.hpp.
// app: programs that are no games (Aplikacje: Discord, Spotify, the store clients), src/library/apps.hpp.
enum class GameSource { steam, gog, battlenet, ea, ubisoft, epic, custom, xbox, drmfree, multimc, amazon, itch, gacha, app };
inline constexpr std::array<GameSource, 10> pc_sources{GameSource::gog, GameSource::battlenet, GameSource::ea, GameSource::ubisoft, GameSource::epic,
                                                      GameSource::xbox, GameSource::multimc, GameSource::amazon, GameSource::itch, GameSource::gacha};
// category/settings are XMB home tiles: a Steam collection (app_id = category index) and the Settings shortcut.
// glance/companion: the Glance and Towarzyszka tiles of the Metro and XMB homes (src/ui/home_widgets.hpp).
// add/screenshots/music: "Dodaj grę", "Zrzuty ekranu" and "Muzyka" as home tiles.
enum class GameKind { steam, all, platform, back, nonsteam, store, catalog, pc_platform, category, settings, glance, companion, add, screenshots, music, stores };
enum class GameVisibility { public_game, hidden, private_game };
enum class ActionKind { play, install, open_client };

struct CompatLaunch; // src/model/launch_options.hpp

struct GameAction {
    std::wstring target;
    std::wstring arguments;
    std::filesystem::path working_directory;
    ActionKind kind = ActionKind::play;
    // Launchme keeps the foreground: the started process gets no foreground permission, and
    // Launchme hands focus to the game's window itself (Steam → Ciche uruchamianie).
    bool keep_focus = false;
    // Variables the started process gets on top of Launchme's own (Amazon Games: its SDK and
    // entitlement, src/store/amazon.cpp); empty for nearly every action.
    std::vector<std::pair<std::wstring, std::wstring>> environment;
    // Linux: the game a Windows program (.exe, .msi, .bat, .lnk) belongs to and its Wine/Proton
    // options (launch_options_store::compatLaunch); null runs it with the defaults in the shared
    // "default" prefix. Ignored for every other target and on Windows.
    std::shared_ptr<const CompatLaunch> compat;
    // A helper's console starts hidden (EmuDeck's PowerShell launcher): only the program it opens shows.
    bool hidden = false;
    // Linux and macOS, a Windows target only: a native helper (its path, then its arguments) that is given
    // the whole Wine/Proton command after them and runs it (the Xbox helper, OpenBNet's on macOS).
    std::vector<std::wstring> wrapper;
    explicit operator bool() const { return !target.empty(); }
};

// macOS: what the installed game's program was built for (src/library/mac_build.hpp).
enum class MacBuild : uint8_t { unknown, apple_silicon, intel, windows, intel32 }; // intel32: no macOS since 10.15 starts it.

struct Game {
    uint32_t app_id = 0; // Steam only; never put another store's numeric ID here.
    SharedWideText name;
    uint64_t last_played = 0;
    uint64_t last_updated = 0;
    bool installed = true;
    GameKind kind = GameKind::steam;
    uint64_t shortcut_id = 0;
    std::wstring platform;
    GameSource source = GameSource::steam;
    std::string source_id;
    GameVisibility visibility = GameVisibility::public_game;
    Shared<GameAction> play_action; // Shared: a game stands on several lists at once (shared_value.hpp).
    Shared<GameAction> install_action;
    bool catalog_available = false;
    SharedPath install_directory;
    SharedPath executable;
    // Emulated Steam shortcut: the ROM/ISO named in its exe/launch options. Identifies the
    // game in ES-DE's gamelist.xml the way ES-DE itself does (by file, not by title).
    SharedPath rom;
    SharedText account_id; // Online-only membership; local installations are independent.
    Installation installation;
    SharedPath manifest_path;
    // Installed Steam game: the account it belongs to (its manifest's LastOwner, SteamID64); 0 when
    // unknown or when the signed-in account can play it (src/library/steam_accounts.hpp).
    uint64_t steam_owner = 0;
    // Steam: a preload, the content downloaded ahead of the release (its manifest waits on "not released");
    // neither installed nor installing, playable from the release day.
    bool preloaded = false;
    // Steam: an update the client holds back (UpdateRequired with nothing transferring, e.g. "only
    // update when launched" or a scheduled update); Aktualizuj opens Steam's Downloads page.
    bool client_update_waiting = false;
    // Steam Family Sharing: borrowed from another member of the account's Steam Family (Aurelia's
    // list); it installs and starts through the Steam client, which authorises the licence.
    bool family_shared = false;
    // Steam game found installed on disk (local manifest, e.g. Hubcap) that is not in Aurelia's
    // owned/shared list: stays playable and always launches through the Steam client.
    bool steam_client_only = false;
    // EGS account metadata and installations managed by Launchme/Legendary.
    SharedText epic_namespace, epic_catalog, epic_partner;
    // The store's own art (https on its CDN): the tall box art, the wide one and the logo; empty when
    // the store has none (artworkForGame). Epic: its catalog's keyImages (src/store/epic_api.cpp);
    // Ubisoft: the client's configurations (library/ubisoft.hpp); GOG: its public product API
    // (store/gog_art.hpp); EA: the account import's offers (store/ea_account.cpp); Battle.net: the
    // client's catalog (library/battlenet_art.hpp).
    SharedText store_tall_art, store_wide_art, store_logo_art;
    bool epic_managed = false;
    SharedText epic_installer; // Local installation marker, independent of connected accounts.
    SharedText epic_player;    // Bound to one operation, including its pre/post-game saves.
    bool extras = false; // Installed by Launchme from Epic or GOG, and it may have optional parts (Dodatki).
    bool openbnet_managed = false; // Native Windows installer, including resumable games.
    // Xbox account games (store/xbox_account.hpp): the Store product ID (BigId) and whether its PC
    // package is a GDK MSIXVC one the helper can install itself (Instalacja przez Launchme).
    SharedText xbox_product;
    bool xbox_own_install = false;
    // Xbox: the title's Xbox Live id (achievements, play history; 0 unknown), and whether the account
    // plays it only through its Game Pass subscription (not bought: the "Game Pass" badge and filter).
    uint32_t xbox_title_id = 0;
    bool xbox_game_pass = false;
    SharedText catalog_plugin; // Catalog owner; retained when resolving to a local Steam game.
    SharedText version_group; // Display-only aggregate; raw library entries retain their store identity.
    bool version_chosen = false; // The player's copy (Zmień wersję): the tile shows its platform.
    // Play time the store or launcher counted itself (MultiMC/Prism instances, a store account),
    // in minutes; 0 when unknown. Launchme's own count for the game is kept apart (library_state).
    uint32_t store_playtime_minutes = 0;
    // Unix seconds when acquired in the store library; 0 when the source cannot tell.
    // Not an installation/update timestamp. Display-only version groups keep the newest addition.
    uint64_t added_at = 0;
    // Installed size in bytes when the store manifest reports it directly (Steam ACF SizeOnDisk,
    // Epic installed.json install_size); 0 when unknown (storage.cpp resolves & caches on demand).
    uint64_t size_bytes = 0;
    // Per-game "Pokazuj jako" override (LibraryState::display_platform, e.g. "Switch", "N64",
    // "PS2", "PC") for DRM-free, custom PC games and Steam non-Steam shortcuts. Leaves platform,
    // kind, source and gameKey() untouched so launching, art cache and origin badge stay intact.
    SharedWideText display_platform;
    // Epic hands it out until then (Unix seconds) and the player does not have it yet: "Odbierz" (src/app/giveaways.cpp).
    uint64_t giveaway_ends = 0;
    bool past = false; // Profil → Dawniej grane: a page of a game that left the library (src/library/past_games.hpp).
    MacBuild mac_build = MacBuild::unknown; // Display only (Launcher::macBuildFor): never saved.
};

inline const char* sourceSlug(GameSource source) {
    switch (source) {
    case GameSource::gog: return "gog";
    case GameSource::battlenet: return "battlenet";
    case GameSource::ea: return "ea";
    case GameSource::ubisoft: return "ubisoft";
    case GameSource::epic: return "epic";
    case GameSource::xbox: return "xbox";
    case GameSource::custom: return "custom";
    case GameSource::drmfree: return "drmfree";
    case GameSource::multimc: return "multimc";
    case GameSource::amazon: return "amazon";
    case GameSource::gacha: return "gacha";
    case GameSource::itch: return "itch";
    case GameSource::app: return "app";
    default: return "steam";
    }
}

inline const wchar_t* sourceName(GameSource source) {
    switch (source) {
    case GameSource::gog: return L"GOG";
    case GameSource::battlenet: return L"Battle.net";
    case GameSource::ea: return L"EA Play";
    case GameSource::ubisoft: return L"Ubisoft Connect";
    case GameSource::epic: return L"Epic Games";
    case GameSource::xbox: return L"Xbox";
    case GameSource::custom: return tr(L"Gry dodane ręcznie");
    case GameSource::drmfree: return L"DRM-free";
    case GameSource::multimc: return L"MultiMC / Prism";
    case GameSource::amazon: return L"Amazon Games";
    case GameSource::gacha: return L"Gacha";
    case GameSource::itch: return L"itch.io";
    case GameSource::app: return tr(L"Aplikacje");
    default: return L"Steam";
    }
}

// The title artwork and metadata are looked up by: a Minecraft instance's own name ("1.20 Fabric")
// names no game, so its pictures are Minecraft's.
inline std::wstring artworkTitle(const Game& game) {
    return game.source == GameSource::multimc ? std::wstring(L"Minecraft: Java Edition") : game.name.get();
}

// Games launched straight from a file on disk (user-added or found in DRM-free folders):
// not installed means the file is missing, never "install".
inline bool localFileGame(GameSource source) { return source == GameSource::custom || source == GameSource::drmfree || source == GameSource::app; }
// A program beside the games (Aplikacje): it opens; no details page, play time, achievements or place among recent games.
inline bool appEntry(const Game& game) { return game.source == GameSource::app; }
// A tile of the home screen's Launchery row (src/app/store_hub.cpp): an installed store client or front end,
// not a game of the library. It opens its program; it has no editor, no removal and no play history.
inline bool launcherTile(const Game& game) { return game.source == GameSource::custom && game.source_id.starts_with("launcher:"); }
// Tiles that show a mark fitted inside a coloured square instead of a cover: consoles, PC platforms, launchers.
inline bool logoTile(const Game& game) { return game.kind == GameKind::platform || game.kind == GameKind::pc_platform || launcherTile(game); }
// The PC platform a game is listed under: games added by hand are DRM-free games too (one tile, library,
// tab and desktop section; the scanned ones and those added by hand keep their own lists and editors).
inline GameSource platformSource(GameSource source) { return source == GameSource::custom ? GameSource::drmfree : source; }
// A game added by hand without its file yet (one to play next, or one played elsewhere): its action
// asks for the file ("Wskaż plik") instead of reporting it missing.
inline bool fileNotChosen(const Game& game) { return game.source == GameSource::custom && !game.source_id.empty() && game.play_action->target.empty(); }
// Left the library and nothing here can bring it back; Steam still installs its own.
inline bool goneGame(const Game& game) { return game.past && !(game.source == GameSource::steam && game.kind == GameKind::steam); }
inline const wchar_t* missingFileLabel(const Game& game) { return fileNotChosen(game) ? tr(L"Wskaż plik") : tr(L"Brak pliku"); }
// On the tile: nothing for a game without its file yet (its button and the hints say „Wskaż plik”).
inline const wchar_t* missingFileBadge(const Game& game) { return fileNotChosen(game) ? L"" : tr(L"Brak pliku"); }

// The words on a tile of a game that is not here.
inline const wchar_t* uninstalledBadge(const Game& game) {
    return game.giveaway_ends ? tr(L"Za darmo") : localFileGame(game.source) ? missingFileBadge(game) : tr(L"Do instalacji");
}

// Stand-in names of Steam titles whose name is not known yet. They are stored in
// Game::name in the active language, so checks accept either language.
inline constexpr const wchar_t* loading_game_name = trKey(L"Ładowanie nazwy…");
inline constexpr const wchar_t* missing_game_name = trKey(L"Nazwa niedostępna");
inline bool placeholderGameName(std::wstring_view name) {
    return i18n::matches(name, loading_game_name) || i18n::matches(name, missing_game_name);
}

inline bool isGame(const Game& game) {
    return game.kind == GameKind::steam || game.kind == GameKind::nonsteam || game.kind == GameKind::store || game.kind == GameKind::catalog;
}

inline bool steamArtwork(const Game& game) {
    return game.source == GameSource::steam && (game.kind == GameKind::steam || game.kind == GameKind::catalog);
}

// Full, collision-free identity for UI messages, in-memory artwork and retries.
inline bool uiTile(const Game& game) {
    return game.kind == GameKind::all || game.kind == GameKind::back || game.kind == GameKind::category || game.kind == GameKind::settings ||
           game.kind == GameKind::glance || game.kind == GameKind::companion || game.kind == GameKind::add ||
           game.kind == GameKind::screenshots || game.kind == GameKind::music || game.kind == GameKind::stores;
}
// The tiles that open a screen of the launcher (not a game, store or console): Wszystkie, Glance,
// Towarzyszka, Dodaj grę, Zrzuty ekranu, Muzyka and Sklepy; they may lead or close the first row (AppSettings::home_tiles).
inline bool specialTile(const Game& game) {
    return game.kind == GameKind::all || game.kind == GameKind::glance || game.kind == GameKind::companion ||
           game.kind == GameKind::add || game.kind == GameKind::screenshots || game.kind == GameKind::music || game.kind == GameKind::stores;
}

inline std::string gameKey(const Game& game) {
    if (uiTile(game)) return {};
    if (game.kind == GameKind::platform) return "platform:" + std::to_string(game.app_id);
    if (game.kind == GameKind::pc_platform) return std::string("pc-platform:") + sourceSlug(game.source);
    if (game.kind == GameKind::nonsteam)
        return "shortcut:" + std::to_string(game.shortcut_id ? game.shortcut_id : game.app_id);
    if (game.source == GameSource::steam)
        return game.app_id ? "steam:" + std::to_string(game.app_id) : std::string{};
    auto id = game.source_id;
    if (game.source == GameSource::battlenet)
        for (char& ch : id) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    return id.empty() ? std::string{} : std::string(sourceSlug(game.source)) + ':' + id;
}

// Encode rather than sanitize/hash: paths cannot escape the cache or alias another ID.
inline std::string gameCacheKey(const Game& game) {
    return key_codec::encode(gameKey(game));
}

inline const wchar_t* primaryActionLabel(const Game& game) {
    if (goneGame(game)) return tr(L"Brak w bibliotece");
    if (game.giveaway_ends) return tr(L"Odbierz");
    if (game.openbnet_managed && !game.installed) {
        if (game.installation.playable) return tr(L"Graj");
        if (game.installation.phase == InstallPhase::paused) return tr(L"Wznów");
        if (!game.installation.active()) return tr(L"Zainstaluj");
    }
    if (game.source == GameSource::battlenet && game.installation.phase == InstallPhase::unknown) return tr(L"Otwórz klienta");
    if (game.preloaded) return tr(L"Wstępnie pobrana");
    if (game.installation.active()) return game.source == GameSource::gog ? tr(L"Instalacja GOG") :
        game.source == GameSource::epic ? tr(L"Instalacja Epic") : game.source == GameSource::amazon ? tr(L"Instalacja Amazon") :
        game.source == GameSource::battlenet ? tr(L"Instalacja Battle.net") : game.installation.aurelia ? tr(L"Pobieranie w Aurelii") : tr(L"Pobieranie w Steam");
    if (game.installed) return tr(L"Uruchom");
    if (localFileGame(game.source)) return missingFileLabel(game);
    if (game.source == GameSource::gog && !game.account_id.empty()) return tr(L"Instaluj");
    if (game.source == GameSource::gog && game.install_action->target.starts_with(L"https://")) return tr(L"Otwórz GOG");
    return game.source != GameSource::steam && game.install_action->kind == ActionKind::open_client ?
           tr(L"Otwórz klienta") : tr(L"Instaluj");
}

// Whether a game supports the "Pokazuj jako" display-platform override in Properties -> Launch:
// DRM-free games, user-added PC games (not custom ROMs which already pick a console), and
// Steam non-Steam shortcuts (distinct from real Steam games which have kind == GameKind::steam).
inline bool displayPlatformEligible(const Game& game) {
    if (!isGame(game) || launcherTile(game)) return false;
    if (game.source == GameSource::drmfree) return true;
    if (game.source == GameSource::custom && game.kind == GameKind::store) return true;
    if (game.source == GameSource::steam && game.kind == GameKind::nonsteam) return true;
    return false;
}

inline bool hasDisplayPlatform(const Game& game) {
    return !game.display_platform.empty() && displayPlatformEligible(game);
}

// Original platform/source name before any "Pokazuj jako" override (shown in the empty outlined
// origin pill alongside an overridden platform badge).
inline std::wstring originalPlatformName(const Game& game) {
    if (uiTile(game) || launcherTile(game)) return {};
    if (game.source == GameSource::steam && game.kind == GameKind::nonsteam) return tr(L"Skrót Steam");
    if (game.kind == GameKind::platform || game.kind == GameKind::nonsteam) return game.platform;
    return sourceName(platformSource(game.source));
}

// Effective console platform name when a game should appear under Emulation / play a console
// startup intro (empty for PC and PC-store titles).
inline std::wstring effectiveConsolePlatform(const Game& game) {
    if (!isGame(game) || launcherTile(game)) return {};
    if (hasDisplayPlatform(game))
        return game.display_platform == L"PC" ? std::wstring{} : game.display_platform.get();
    if (game.kind == GameKind::nonsteam && !game.platform.empty() && game.platform != L"PC")
        return game.platform;
    return {};
}

// Effective PC platform section a game is listed under (nullopt for non-Steam shortcuts,
// emulated games, and games overridden to a console via "Pokazuj jako").
inline std::optional<GameSource> effectivePcSource(const Game& game) {
    if (!isGame(game) || launcherTile(game)) return std::nullopt;
    if (hasDisplayPlatform(game)) {
        if (game.display_platform == L"PC")
            return game.kind == GameKind::nonsteam ? std::nullopt : std::optional<GameSource>(platformSource(game.source));
        return std::nullopt;
    }
    if (game.kind == GameKind::nonsteam) return std::nullopt;
    return platformSource(game.source);
}

inline std::wstring activePlatformName(const Game& game) {
    if (!game.version_group.empty() && !game.version_chosen) return {}; // Several copies, none picked: no one store.
    if (uiTile(game) || launcherTile(game)) return {}; // A launcher is of no store.
    if (hasDisplayPlatform(game)) return game.display_platform;
    if (game.kind == GameKind::platform || game.kind == GameKind::nonsteam) return game.platform;
    return sourceName(platformSource(game.source));
}
