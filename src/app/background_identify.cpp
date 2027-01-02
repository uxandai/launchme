// Uzupełniaj opisy w tle (AppSettings::identify_in_background): PC games from the other stores and the Gacha
// catalog have no description of their own. After the start, a few of them at a time are identified the way
// games added by hand are (drm_free::lookUp): the Steam store by title (no key), RAWG with a key, a Gacha title
// by its known RAWG or Steam page. The details are saved under the game (metadata/<game>.rawg.json or
// .store.json, read at the next start by startRatings); a Gacha game also gets its artwork source (its Steam
// page or SteamGridDB's game). Other stores keep their own pictures. A Nintendo console's ROM is asked of the
// Nintendo eShop (by its title ID in the file name, else a sure title match), its details saved the same way;
// ScreenScraper's, ES-DE's and the player's own come first. A game nobody knew waits a week.
#include "launcher.hpp"
#include "rawg_identification.hpp"
#include "identify_marks.hpp"
#include "../artwork/cover_cache.hpp"
#include "../library/drm_free.hpp"
#include "../library/gacha.hpp"
#include "../library/metadata_sources.hpp"
#include "../library/rawg.hpp"
#include "../library/screenscraper.hpp"
#include "../platform/unix_time.hpp"

#include <chrono>
#include <thread>
#include <unordered_set>

namespace {
// The consoles whose games the Nintendo eShop describes (as Zidentyfikuj grę asks it first).
bool eshopGame(const Game& game) {
    return !game.rom.empty() && (game.platform == L"Switch" || game.platform == L"Switch 2" || game.platform == L"Wii U" ||
                                 game.platform == L"3DS" || game.platform == L"Nintendo 3DS");
}
// Another console's ROM: RAWG (with a key) by a sure match of its title on that console's list.
// RAWG's platform names for Launchme's consoles; empty: any platform (the title alone must be sure).
std::vector<std::wstring_view> rawgPlatforms(std::wstring_view platform) {
    if (platform == L"NES") return {L"NES"};
    if (platform == L"SNES") return {L"SNES"};
    if (platform == L"N64") return {L"Nintendo 64"};
    if (platform == L"Game Boy") return {L"Game Boy"};
    if (platform == L"Game Boy Color") return {L"Game Boy Color", L"Game Boy"};
    if (platform == L"Game Boy Advance") return {L"Game Boy Advance"};
    if (platform == L"GameCube") return {L"GameCube"};
    if (platform == L"Wii") return {L"Wii"};
    if (platform == L"Wii / GameCube") return {L"Wii", L"GameCube"};
    if (platform == L"DS") return {L"Nintendo DS"};
    if (platform == L"PS1") return {L"PlayStation"};
    if (platform == L"PS2") return {L"PlayStation 2"};
    if (platform == L"PS3") return {L"PlayStation 3"};
    if (platform == L"PS4") return {L"PlayStation 4"};
    if (platform == L"PS5") return {L"PlayStation 5"};
    if (platform == L"PSP") return {L"PSP"};
    if (platform == L"PS Vita") return {L"PS Vita"};
    if (platform == L"Master System") return {L"SEGA Master System"};
    if (platform == L"Mega Drive") return {L"Genesis", L"SEGA CD", L"SEGA 32X"};
    if (platform == L"Saturn") return {L"SEGA Saturn"};
    if (platform == L"Dreamcast") return {L"Dreamcast"};
    if (platform == L"Xbox") return {L"Xbox"};
    if (platform == L"Xbox 360") return {L"Xbox 360"};
    if (platform == L"Xbox One") return {L"Xbox One"};
    if (platform == L"Xbox Series") return {L"Xbox Series S/X"};
    if (platform == L"Amiga") return {L"Commodore / Amiga"};
    return {};
}
// "Xbox" is not "Xbox 360": a whole name between RAWG's commas.
bool onRawgPlatform(std::wstring_view list, const std::vector<std::wstring_view>& wanted) {
    if (wanted.empty()) return true;
    for (size_t start = 0; start <= list.size();) {
        auto end = list.find(L',', start);
        if (end == std::wstring_view::npos) end = list.size();
        auto name = list.substr(start, end - start);
        while (!name.empty() && name.front() == L' ') name.remove_prefix(1);
        while (!name.empty() && name.back() == L' ') name.remove_suffix(1);
        for (const auto platform : wanted) if (name == platform) return true;
        start = end + 1;
    }
    return false;
}
bool rawgRomGame(const Game& game) {
    return !game.rom.empty() && !eshopGame(game) && game.platform != L"PC" && game.platform != L"Arcade" && game.platform != L"Retro" &&
           game.platform != L"DOS" && !game.platform.empty();
}

// Lookups per pass (each one to three requests), a person's pace between requests.
constexpr size_t lookups_per_pass = 20;
constexpr auto spacing = std::chrono::milliseconds(760);
} // namespace

// Its own description and pictures come from elsewhere: Steam's store, a ROM's scrapers, the user's editor.
bool Launcher::identifiedInBackground(const Game& game) {
    if (!isGame(game) || game.visibility != GameVisibility::public_game || game.name.empty() || placeholderGameName(game.name)) return false;
    if (!game.rom.empty()) return eshopGame(game) || rawgRomGame(game);
    if (steamArtwork(game) || game.kind == GameKind::nonsteam || !game.rom.empty()) return false;
    switch (game.source) {
    case GameSource::gacha: return !game.source_id.starts_with("pin"); // A pin is the user's shortcut, named by its file.
    case GameSource::epic: case GameSource::gog: case GameSource::amazon: case GameSource::xbox: case GameSource::itch:
    case GameSource::ea: case GameSource::ubisoft: case GameSource::battlenet: return true;
    default: return false;
    }
}

void Launcher::identifyStoreGames() {
    if (!runtime_started_ || !settings_.identify_in_background || background_identify_running_->load()) return;
    std::vector<Game> waiting;
    std::unordered_set<std::string> seen;
    const auto consider = [&](const Game& game) {
        const auto key = gameKey(game);
        if (key.empty() || !identifiedInBackground(game) || rawg_metadata_.contains(key) || emulation_metadata_.contains(key)) return;
        if (const auto* own = metadataOverride(game); own && !own->description.empty()) return; // The player's own.
        if (seen.insert(key).second) waiting.push_back(game);
    };
    for (const auto& game : public_library_) consider(game);
    for (const auto& [platform, list] : platform_games_) for (const auto& game : list) if (!game.rom.empty()) consider(game);
    if (settings_.enabled_pc_sources.contains("gacha")) for (const auto& game : gacha_catalog_) consider(game);
    if (waiting.empty()) return;
    // Installed first, then the most recently played: what the player looks at gets its description first.
    std::stable_sort(waiting.begin(), waiting.end(), [](const Game& a, const Game& b) {
        return a.installed != b.installed ? a.installed : a.last_played > b.last_played;
    });
    background_identify_running_->store(true);
    work_.start([waiting = std::move(waiting), alive = alive_, running = background_identify_running_, hwnd = hwnd_] {
        struct Done { std::shared_ptr<std::atomic_bool> flag; ~Done() { flag->store(false); } } done{running};
        const auto root = userConfigDirectory();
        const drm_free::IdentifyPaths paths{root / L"metadata", root / L"ratings", coverCacheDirectory()};
        drm_free::IdentifyBackend backend;
        backend.sgdb_key = userSecret(L"STEAMGRIDDB_API_KEY", L"steamgriddb_api_key.txt");
        auto rawg_key = userSecret(L"RAWG_API_KEY", L"rawg_api_key.txt");
        bool requested = false;
        const auto pace = [&] {
            if (requested)
                for (auto waited = std::chrono::milliseconds(0); waited < spacing && alive->load(); waited += std::chrono::milliseconds(20))
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
            requested = true;
            return alive->load();
        };
        const auto cancelled = [&] { return !alive->load(); };
        size_t lookups = 0;
        for (const auto& game : waiting) {
            if (!alive->load() || lookups >= lookups_per_pass) return;
            const auto now = unix_time::now();
            // Identified already (by an earlier pass or the user), or no match lately.
            if (rawg::load(game, paths.metadata) || drm_free::loadStoreDetails(game, paths.metadata) ||
                identify_marks::triedRecently(game, paths.metadata, now)) continue;
            if (rawgRomGame(game)) {
                // Another console's ROM: ScreenScraper's answer (ratings.cpp, when it is set up) comes first, then IGDB,
                // TheGamesDB and RAWG, each with its key, each a sure match of the title on that console.
                if (screenscraper::loadCached(game, paths.metadata).value_or(screenscraper::Cached{}).game) continue;
                metadata_sources::Query query;
                query.title = identification::searchTitle(game.name);
                query.platform = game.platform;
                metadata_sources::addKeys(query);
                const bool databases = metadata_sources::applicable(metadata_sources::Source::igdb, query) ||
                                       metadata_sources::applicable(metadata_sources::Source::thegamesdb, query);
                if (rawg_key.empty() && !databases) continue;
                ++lookups;
                const IdentifyingGuard busy(hwnd, alive, gameKey(game));
                bool identified = false, answered = false;
                for (const auto source : {metadata_sources::Source::igdb, metadata_sources::Source::thegamesdb}) {
                    if (identified || !metadata_sources::applicable(source, query)) continue;
                    if (!pace()) return;
                    const auto found = source == metadata_sources::Source::igdb ? metadata_sources::findIgdb(query)
                                                                                : metadata_sources::findTheGamesDb(query);
                    if (!alive->load()) return;
                    answered = answered || found.answered;
                    const auto sure = std::find_if(found.offers.begin(), found.offers.end(),
                                                   [](const auto& offer) { return offer.score >= 930 && !offer.details.description.empty(); });
                    if (sure == found.offers.end()) continue;
                    const drm_free::StoreDetails value{source == metadata_sources::Source::igdb ? drm_free::Identity::Source::igdb : drm_free::Identity::Source::thegamesdb,
                                                       sure->id, sure->title, sure->details};
                    if (!drm_free::saveStoreDetails(game, value, paths.metadata)) continue;
                    identified = true;
                    auto message = std::make_unique<RemoteMessage>();
                    message->run = [game, details = sure->details](Launcher& app) { app.storeGameIdentified(game, std::nullopt, details, false); };
                    if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
                }
                if (identified) continue;
                if (rawg_key.empty()) { if (answered) identify_marks::markMiss(game, paths.metadata, now); continue; }
                if (!pace()) return;
                const auto found = rawg::search(query.title, rawg_key);
                if (!alive->load()) return;
                if (!found.error.empty()) { if (found.games.empty()) return; } // The network or the key: the rest at the next start.
                const auto wanted = rawgPlatforms(game.platform);
                const rawg::Candidate* sure = nullptr;
                for (const auto& candidate : found.games)
                    if (rawg_identification::score(query.title, candidate) >= 930 && onRawgPlatform(candidate.platforms, wanted)) { sure = &candidate; break; }
                if (!sure) { identify_marks::markMiss(game, paths.metadata, now); continue; }
                if (!pace()) return;
                const auto details = rawg::fetch(sure->id, rawg_key);
                if (!details.data) { if (!details.error.empty()) return; identify_marks::markMiss(game, paths.metadata, now); continue; }
                if (!rawg::save(game, details, paths.metadata)) continue;
                auto message = std::make_unique<RemoteMessage>();
                message->run = [game, metadata = *details.data](Launcher& app) { app.storeGameIdentified(game, metadata, {}, false); };
                if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
                continue;
            }
            if (eshopGame(game)) {
                // The Nintendo eShop: its title ID's game, else only a sure match of the name (as Zidentyfikuj grę).
                metadata_sources::Query query;
                query.title = identification::searchTitle(game.name);
                query.switch_id = metadata_sources::titleId(game.rom.filename().wstring());
                if (query.switch_id.empty()) query.switch_id = metadata_sources::titleId(game.rom.parent_path().filename().wstring());
                if (query.switch_id.empty()) query.switch_id = metadata_sources::titleId(game.name);
                ++lookups;
                const IdentifyingGuard busy(hwnd, alive, gameKey(game));
                bool answered = false;
                auto found = metadata_sources::find(metadata_sources::Source::nintendo, query, [&](const std::wstring& url, const std::wstring& headers, size_t limit) {
                    if (!pace()) return HttpResponse{};
                    auto response = httpGet(url, headers, limit);
                    answered = answered || response.status == 200;
                    return response;
                });
                if (!alive->load() || !answered) return; // The network: the rest at the next start.
                const auto sure = std::find_if(found.offers.begin(), found.offers.end(),
                                               [](const auto& offer) { return offer.score >= 930 && !offer.details.description.empty(); });
                if (sure == found.offers.end()) { identify_marks::markMiss(game, paths.metadata, now); continue; }
                const drm_free::StoreDetails value{drm_free::Identity::Source::nintendo, sure->id, sure->title, sure->details};
                if (!drm_free::saveStoreDetails(game, value, paths.metadata)) continue;
                auto message = std::make_unique<RemoteMessage>();
                message->run = [game, details = sure->details](Launcher& app) { app.storeGameIdentified(game, std::nullopt, details, false); };
                if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
                continue;
            }
            drm_free::Lookup lookup;
            lookup.title = {game.name, drm_free::cleanTitle(game.name).year};
            const bool gacha_title = game.source == GameSource::gacha;
            if (gacha_title)
                if (const auto* known = gacha::find(game.source_id)) {
                    lookup.title.text = known->name;
                    lookup.rawg_id = known->rawg_id;
                    if (rawg_key.empty() || !known->rawg_id) lookup.steam_app_id = known->steam_app_id;
                }
            if (game.source == GameSource::gog && !game.source_id.empty() && game.source_id.find_first_not_of("0123456789") == std::string::npos &&
                game.source_id.size() <= 18)
                lookup.gog_id = std::stoull(game.source_id);
            ++lookups;
            const IdentifyingGuard busy(hwnd, alive, gameKey(game));
            auto identity = drm_free::lookUp(lookup, rawg_key, backend, pace);
            if (identity.rawg_refused) {
                rawg_key.clear(); // Refused or failing: the stores alone for the rest of this pass.
                if (!identity.failed && identity.source == drm_free::Identity::Source::none) identity = drm_free::lookUp(lookup, rawg_key, backend, pace);
            }
            if (identity.failed || !alive->load()) return; // The network: the rest at the next start.
            if (identity.source == drm_free::Identity::Source::none) {
                identify_marks::markMiss(game, paths.metadata, now);
                continue;
            }
            const bool artwork = drm_free::applyIdentity(game, identity, paths, backend, cancelled, gacha_title);
            std::optional<rawg::Metadata> metadata;
            if (identity.rawg.data) metadata = *identity.rawg.data;
            auto message = std::make_unique<RemoteMessage>();
            message->run = [game, metadata = std::move(metadata), details = identity.details, artwork](Launcher& app) {
                app.storeGameIdentified(game, metadata, details, artwork);
            };
            if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
        }
    });
}

void Launcher::postIdentifying(HWND hwnd, const std::shared_ptr<std::atomic_bool>& alive, const std::string& key, bool on) {
    if (key.empty() || !alive->load()) return;
    auto message = std::make_unique<RemoteMessage>();
    message->run = [key, on](Launcher& app) {
        if (on ? app.identifying_.insert(key).second : app.identifying_.erase(key) > 0) InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
}

void Launcher::storeGameIdentified(const Game& game, const std::optional<rawg::Metadata>& metadata, const GameDetails& details, bool artwork) {
    const auto key = gameKey(game);
    if (metadata) { rawg_metadata_[key] = *metadata; emulation_metadata_.erase(key); gameIndexTouch({key}); }
    else { emulation_metadata_[key] = details; rawg_metadata_.erase(key); }
    if (artwork) forgetCustomArtwork(game, false); // Its new source's pictures load next; the user's picks stay.
    if (screen_ == ScreenMode::details && !detail_games_.empty() && gameKey(detail_games_[0]) == key)
        if (const auto* local = localDetails(detail_games_[0])) { details_ = *local; completeDetails(details_, detail_games_[0]); }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
