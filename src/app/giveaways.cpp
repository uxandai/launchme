// Epic's giveaways as the player's own: the paid games Epic hands out until a day (src/net/promos.hpp reads the list).
// With "Darmowe gry w bibliotece" (Settings → Library → Epic) each is an uninstalled Epic game of the library until it
// ends or is owned; Glance leads with them and the Stores mark the new ones either way. "Odbierz" opens the game's
// page, where the player takes it with their own account: Epic asks for a captcha there, so nothing is claimed by
// itself. Back in Launchme, a connected account's library is read again and the game proper takes the tile's place.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>

namespace {
constexpr uint64_t check_ms = 60 * 60 * 1000, retry_ms = 10 * 60 * 1000, claim_ms = 30 * 60 * 1000, resync_ms = 15 * 1000;
int64_t today() { return static_cast<int64_t>(unix_time::now()); }
}

bool Launcher::giveawaysWanted() const {
    return settings_.epic_free_games && settings_.enabled_pc_sources.contains(sourceSlug(GameSource::epic)) && profileAllows(profiles::Action::stores);
}

// What the player has, whatever store it is from and whether it shows: a giveaway of it is no news.
promos::Owned Launcher::ownedTitles() const {
    promos::Owned owned;
    const auto add = [&](const Game& game) {
        if (game.giveaway_ends || !isGame(game) || game.kind == GameKind::catalog || appEntry(game) || launcherTile(game)) return;
        owned.add(game.name, game.source == GameSource::epic ? game.epic_namespace.get() : std::string{});
    };
    for (const auto* list : {&installed_library_, &uninstalled_library_, &store_library_, &store_private_library_, &itch_library_, &drm_library_, &custom_library_, &epic_state_.games})
        for (const auto& game : *list) add(game);
    return owned;
}

// The library's tiles of them (buildShelves).
std::vector<Game> Launcher::giveawayGames() const {
    std::vector<Game> games;
    if (!giveawaysWanted() || giveaways_.offers.empty()) return games;
    const auto owned = ownedTitles();
    for (const auto& offer : giveaways_.offers) {
        if (offer.ends <= today() || owned.has(offer)) continue;
        Game game;
        game.kind = GameKind::store; game.source = GameSource::epic; game.installed = false;
        game.source_id = "gift-" + offer.id;
        game.name = offer.title;
        game.giveaway_ends = static_cast<uint64_t>(offer.ends);
        game.install_action = GameAction{offer.url, {}, {}, ActionKind::open_client};
        game.store_tall_art = text_encoding::utf8Lenient(offer.tall);
        game.store_wide_art = text_encoding::utf8Lenient(offer.image);
        games.push_back(std::move(game));
    }
    return games;
}

// Every tick: a look once an hour and when one ends or begins; the ones over leave the library at once.
void Launcher::pollGiveaways() {
    auto& gifts = giveaways_;
    if (!runtime_started_ || !giveawaysWanted()) {
        if (!gifts.offers.empty() && !settings_.epic_free_games) { gifts.offers.clear(); gifts.next = 0; }
        return;
    }
    const auto ms = GetTickCount64();
    if (gifts.loading || ms < gifts.next) return;
    const auto now = today();
    if (std::erase_if(gifts.offers, [&](const auto& offer) { return offer.ends <= now; })) giveawaysChanged();
    gifts.loading = true; gifts.next = ms + check_ms;
    const auto region = promos_region_ ? promos_region_() : promos::systemRegion(i18n::steamLanguage(), i18n::localeName());
    const bool turned = std::exchange(gifts.turned, false); // The day changed: the kept answer is yesterday's.
    if (!work_.start([alive = alive_, hwnd = hwnd_, region, turned, now, get = promos_get_, cache = userConfigDirectory() / L"store-hub" / L"promos"] {
        auto offers = promos::loadEpic(cache, region, turned, now, get);
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [offers = std::move(offers)](Launcher& app) mutable { app.giveawaysArrived(std::move(offers)); };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    }, workFailed([](Launcher& app) { app.giveaways_.loading = false; app.giveaways_.next = GetTickCount64() + retry_ms; }))) gifts.loading = false;
}

void Launcher::giveawaysArrived(std::optional<std::vector<promos::Offer>> offers) {
    auto& gifts = giveaways_;
    gifts.loading = false;
    const auto ms = GetTickCount64();
    if (!offers) { gifts.next = ms + retry_ms; return; } // No answer: what is known stays.
    const auto now = today();
    int64_t turn = INT64_MAX;
    for (const auto& offer : *offers) turn = std::min(turn, offer.starts > now ? offer.starts : offer.ends);
    if (const auto left = turn == INT64_MAX ? INT64_MAX : std::max<int64_t>(turn - now, 0) + 60; left < static_cast<int64_t>(check_ms / 1000)) {
        gifts.next = ms + static_cast<uint64_t>(left) * 1000;
        gifts.turned = true;
    }
    std::erase_if(*offers, [&](const auto& offer) { return offer.starts > now || offer.kind != promos::Kind::game || offer.id.empty(); });
    if (*offers == gifts.offers) return;
    gifts.offers = std::move(*offers);
    giveawaysChanged();
}

void Launcher::giveawaysChanged() {
    buildShelves();
    if (screen_ == ScreenMode::search) updateSearch();
    else if (screen_ == ScreenMode::library || screen_ == ScreenMode::shelves) rebuildCards(false);
    refreshPlaces(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Za darmo: Sea of Stars": the first one not owned yet, for the tiles that lead to Glance. Empty without one.
std::wstring Launcher::giveawayNote() const {
    const auto found = std::find_if(public_library_.begin(), public_library_.end(), [](const Game& game) { return game.giveaway_ends != 0; });
    return found == public_library_.end() ? std::wstring{} : tr(L"Za darmo: ") + found->name.get();
}

// "Odbierz": the game's page, in the player's own browser or, in TV mode, Launchme's.
void Launcher::claimGiveaway(const promos::Offer& offer) {
    if (!profileMay(profiles::Action::stores)) return;
    giveaways_.claim = offer;
    giveaways_.claim_until = GetTickCount64() + claim_ms;
    giveaways_.claim_left = false;
    openGlanceBrowser(offer.url);
}
void Launcher::claimGiveaway(const Game& game) {
    promos::Offer offer;
    offer.store = promos::Store::epic;
    offer.title = game.name; offer.url = game.install_action->target; offer.id = game.source_id.starts_with("gift-") ? game.source_id.substr(5) : game.source_id;
    claimGiveaway(offer);
}

// Back from the page: is the game in the account now?
void Launcher::giveawayFocus(bool active) {
    auto& gifts = giveaways_;
    if (gifts.claim.title.empty()) return;
    const auto ms = GetTickCount64();
    if (ms >= gifts.claim_until) { gifts.claim = {}; return; }
    if (!active) { gifts.claim_left = true; return; }
    if (!gifts.claim_left || epic_state_.account.empty() || ms < gifts.synced + resync_ms) return;
    gifts.claim_left = false; gifts.synced = ms;
    epicCommand(epic::Command::sync);
}

// The account's library was read (pollEpic).
void Launcher::giveawayOwned() {
    auto& gifts = giveaways_;
    if (gifts.claim.title.empty()) return;
    promos::Owned owned;
    for (const auto& game : epic_state_.games) owned.add(game.name, game.epic_namespace);
    if (!owned.has(gifts.claim)) return;
    showNotification(NotificationKind::download, tr(L"Gra jest już Twoja"), gifts.claim.title);
    gifts.claim = {};
}
