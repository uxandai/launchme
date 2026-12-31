// PSfive → Szczegóły pod rzędem (Opcje układu, on by default): Down from "Graj" / "…" raises a
// sheet over the game's full-screen background, as the PS5's game hub: a row of activity cards
// (achievements, play time, the description, the facts), the Steam store's screenshots (of its
// own app or the Steam app of the same title) and similar games from the library (the game
// index's genres, tags, developers and series). Down / Up go a section at a time and the page
// scrolls to it; Up from the cards goes back to the buttons; the quick bar then opens from above
// the tabs (psfive.cpp). Enter on Opis shows the whole description.
#include "launcher.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/steamgriddb.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../store/steam_app_match.hpp"
#include "../store/steam_screenshots.hpp"
#include "../ui/psfive_details_layout.hpp"
#include "../ui/psfive_layout.hpp"
#include "../ui/ui_motion.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <optional>
#include <thread>

namespace {
constexpr size_t most_shots = 10, most_similar = 10;
std::vector<uint8_t> cachedOrDownloaded(const std::wstring& url, const std::filesystem::path& file) {
    auto bytes = file_io::readBytes(file, 12 * 1024 * 1024);
    if (!bytes.empty() && decodableArtwork(bytes)) return bytes;
    auto response = httpGet(url, L"Accept: image/jpeg, image/png\r\n", 12 * 1024 * 1024);
    if (response.status != 200 || !decodableArtwork(response.body)) return {};
    atomic_file::write(file, response.body);
    return std::move(response.body);
}

// The store's list for an app: kept on the disk once it was a real answer (0.9.20 to 1.0.2 kept refusals too:
// such a file is asked again). Appdetails first; its refusals go to the store's other service.
std::optional<std::vector<steam_screenshots::Shot>> storeShots(uint32_t app, const std::filesystem::path& file) {
    if (const auto kept = file_io::readText(file, 2 * 1024 * 1024); !kept.empty())
        if (auto shots = steam_screenshots::parse(kept, app, most_shots); shots && !shots->empty()) return shots;
    std::optional<std::vector<steam_screenshots::Shot>> answer;
    for (const auto& url : {steam_screenshots::detailsUrl(app), steam_screenshots::browseUrl(app)}) {
        const auto response = httpGet(url, L"Accept: application/json\r\n", 2 * 1024 * 1024);
        if (response.status != 200) continue;
        const std::string body(response.body.begin(), response.body.end());
        auto shots = steam_screenshots::parse(body, app, most_shots);
        if (!shots) continue;
        if (!shots->empty()) { atomic_file::write(file, body); return shots; }
        answer = std::move(shots); // None here: the other service may still know some.
    }
    return answer;
}

// The pictures of a list, four at a time (one slow server held up all of them), each asked a second time when it failed.
std::vector<std::vector<uint8_t>> storePictures(const std::vector<steam_screenshots::Shot>& shots, const std::filesystem::path& folder, uint32_t app,
                                                const std::atomic_bool& alive) {
    std::vector<std::vector<uint8_t>> pictures(shots.size());
    std::atomic_size_t next{0};
    std::vector<std::future<void>> lanes;
    for (size_t lane = 0; lane < std::min<size_t>(4, shots.size()); ++lane)
        lanes.push_back(std::async(std::launch::async, [&] {
            HttpBudget budget(30000);
            for (size_t i = next++; i < shots.size() && alive.load(); i = next++)
                for (int attempt = 0; attempt < 2 && pictures[i].empty() && alive.load(); ++attempt)
                    pictures[i] = cachedOrDownloaded(shots[i].thumbnail, folder / (std::to_wstring(app) + L"_" + std::to_wstring(i) + L".img"));
        }));
    for (auto& lane : lanes) lane.get();
    return pictures;
}
}

bool Launcher::psfiveDetailsShown() const { return psfive_details_ >= 0 && psfiveActive(); }

bool Launcher::psfiveHubWanted() const { return psfiveActive() && (psfiveActions() || psfiveDetailsShown()); }

float Launcher::psfiveDetailsLeft() const { return psfive_layout::tabs_left; }

std::vector<psfive_details::Card> Launcher::psfiveCards() {
    using psfive_details::Card;
    std::vector<Card> cards;
    if (selected_ >= cards_.size() || !isGame(cards_[selected_].game)) return cards;
    const auto& game = cards_[selected_].game;
    bool loading = false;
    const auto& info = desktopDetails(game, loading);
    cards.push_back(Card::description);
    cards.push_back(Card::facts);
    if ((info.playtime_minutes && *info.playtime_minutes) || game.store_playtime_minutes || game.last_played ||
        !plugins_.contributions("details", &game).empty()) cards.push_back(Card::playtime);
    if (psfiveAchievements().second) cards.push_back(Card::achievements);
    return cards;
}

// Unlocked and total: Steam's or the game index's, else a DRM-free game's local list or an
// achievements plugin's (requested with the hub, as on Szczegóły).
int Launcher::achievementPercent(const Game& game) const {
    const auto percent = [](uint32_t done, uint32_t total) {
        return total ? static_cast<int>(100ULL * std::min(done, total) / total) : -1;
    };
    if (const auto* details = preview_.find(game); details && details->achievements_total)
        return percent(details->achievements_unlocked, details->achievements_total);
    if (const auto* local = localAchievements(game); local && local->list.total)
        return percent(local->list.unlocked, local->list.total);
    if (const auto* plugin = pluginAchievements(game); plugin && plugin->list.total)
        return percent(plugin->list.unlocked, plugin->list.total);
    if (!game_index_) return -1;
    const auto key = gameKey(game);
    return game_index_->read([&](const game_index::Index& index) {
        const auto* record = index.get(key);
        return record ? percent(record->achievements_unlocked, record->achievements_total) : -1;
    });
}

std::pair<uint32_t, uint32_t> Launcher::psfiveAchievements() {
    if (selected_ >= cards_.size() || !isGame(cards_[selected_].game)) return {0, 0};
    const auto& game = cards_[selected_].game;
    bool loading = false;
    const auto& info = desktopDetails(game, loading);
    if (info.achievements_total) return {info.achievements_unlocked, info.achievements_total};
    if (const auto* local = localAchievements(game); local && local->list.total) return {local->list.unlocked, local->list.total};
    if (const auto* known = pluginAchievements(game); known && known->list.total) return {known->list.unlocked, known->list.total};
    return {0, 0};
}

float Launcher::psfiveRaise() const {
    const float height = renderer_.viewport().height;
    const float hub = psfive_layout::hubEase(psfive_hub_);
    const float peeked = height - psfive_details::peek * hub;
    const float rise = std::clamp(psfive_details_progress_, 0.0f, 1.0f); // Driven directly by critically damped Spring.
    return psfive_layout::hub_lift * hub + (peeked - psfive_details::sheetTop(height, hub, rise)) + psfive_details_scroll_;
}

void Launcher::psfiveOpenDetails() {
    if (!psfiveButtons() || selected_ >= cards_.size() || appEntry(cards_[selected_].game)) { navigationBoundary(); return; }
    psfive_shot_view_ = psfive_text_view_ = false;
    psfive_card_modal_ = 0;
    psfive_modal_scroll_ = 0;
    psfive_focus_glide_ = false;
    psfiveLoadDetails(cards_[selected_].game);
    // The focus goes to the activity cards right under the buttons, on their first.
    psfive_details_ = 0;
    psfive_card_ = 0;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::psfiveCloseDetails(bool to_buttons) {
    if (psfive_details_ < 0) return;
    psfive_details_ = -1;
    psfive_shot_view_ = psfive_text_view_ = false;
    psfive_card_modal_ = 0;
    psfive_modal_scroll_ = 0;
    if (to_buttons && psfiveButtons()) psfive_action_ = std::max(0, psfive_action_);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::psfiveDetailsBack() {
    if (psfive_shot_view_ || psfive_text_view_ || psfive_card_modal_) {
        psfive_shot_view_ = psfive_text_view_ = false;
        psfive_card_modal_ = 0;
        psfive_modal_scroll_ = 0;
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    psfiveCloseDetails(true);
    audio_.navigate();
}

// The game's similar games now; its screenshots on a worker (cached in artwork\screenshots).
void Launcher::psfiveLoadDetails(const Game& game) {
    const auto key = gameKey(game);
    if (key == psfive_details_key_ && !psfive_shots_failed_) return;
    psfive_details_key_ = key;
    psfive_shots_failed_ = false;
    const auto generation = ++psfive_details_generation_;
    psfive_shot_ = psfive_similar_ = 0;
    psfive_shots_scroll_ = psfive_similar_scroll_ = 0;
    psfive_shot_full_urls_.clear();
    psfive_shots_loading_ = true;
    psfive_similar_games_.clear();
    psfive_similar_bound_.fill(false);
    if (game_index_ && !key.empty()) {
        const auto similar = game_index_->read([&](const game_index::Index& index) {
            std::vector<std::string> keys;
            for (const auto& [record, score] : index.similar(key, most_similar * 2)) if (record) keys.push_back(record->key);
            return keys;
        });
        for (const auto& wanted : similar) {
            if (psfive_similar_games_.size() >= most_similar) break;
            const auto found = std::find_if(grouped_library_.begin(), grouped_library_.end(), [&](const Game& item) { return gameKey(item) == wanted; });
            if (found != grouped_library_.end() && isGame(*found)) psfive_similar_games_.push_back(*found);
        }
    }
    renderer_.resetPsfiveDetails(0, psfive_similar_games_.size());
    preview_.request(game, account_);
    uint32_t linked = steamArtwork(game) ? game.app_id : 0;
    if (!linked) if (const auto found = rawg_metadata_.find(key); found != rawg_metadata_.end()) linked = found->second.steam_app_id;
    const bool by_title = trailerByTitle(game);
#ifdef LAUNCHME_UI_TEST
    psfive_shots_loading_ = false; // UI tests never ask the Steam store; they set the screenshots themselves.
    (void)linked; (void)by_title; (void)generation;
#else
    work_.start([alive = alive_, hwnd = hwnd_, generation, game, linked, by_title] {
        uint32_t app = linked;
        const auto root = userConfigDirectory();
        if (!app) if (const auto source = selectedArtworkSource(game, coverCacheDirectory()); source.steam) app = source.id;
        if (!app && by_title) app = steamAppForTitle(artworkTitle(game), root / L"metadata", gameCacheKey(game));
        std::vector<std::wstring> fulls;
        std::vector<std::vector<uint8_t>> pictures;
        bool failed = false;
        if (app) {
            const auto folder = root / L"artwork" / L"screenshots";
            std::optional<std::vector<steam_screenshots::Shot>> shots;
            {
                HttpBudget budget(30000);
                shots = storeShots(app, folder / (std::to_wstring(app) + L".json"));
                for (int wait = 0; !shots && wait < 40; ++wait) { // Busy or offline for a moment: once more after four seconds.
                    if (!alive->load()) return;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    if (wait == 39) shots = storeShots(app, folder / (std::to_wstring(app) + L".json"));
                }
            }
            if (shots) pictures = storePictures(*shots, folder, app, *alive);
            failed = !shots || std::any_of(pictures.begin(), pictures.end(), [](const auto& picture) { return picture.empty(); });
            for (size_t i = 0; i < pictures.size(); ++i) // The full picture's cache file, by the same number.
                fulls.push_back(std::to_wstring(app) + L"_" + std::to_wstring(i) + L"_full.img|" + (*shots)[i].full);
        }
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, failed, fulls = std::move(fulls), pictures = std::move(pictures)](Launcher& launcher) mutable {
            if (generation == launcher.psfive_details_generation_) launcher.psfive_shots_failed_ = failed; // Asked again when the game is opened again.
            launcher.psfiveShotsArrived(generation, std::move(fulls), std::move(pictures));
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
#endif
}

void Launcher::psfiveShotsArrived(uint32_t generation, std::vector<std::wstring> fulls, std::vector<std::vector<uint8_t>> pictures) {
    if (generation != psfive_details_generation_) return;
    psfive_shots_loading_ = false;
    // Only those that arrived: a broken link leaves no empty frame.
    psfive_shot_full_urls_.clear();
    std::vector<std::vector<uint8_t>> kept;
    for (size_t i = 0; i < pictures.size() && i < fulls.size(); ++i)
        if (!pictures[i].empty()) { kept.push_back(std::move(pictures[i])); psfive_shot_full_urls_.push_back(std::move(fulls[i])); }
    renderer_.resetPsfiveDetails(kept.size(), psfive_similar_games_.size());
    for (size_t i = 0; i < kept.size(); ++i) renderer_.setPsfiveShot(i, shareImage(std::move(kept[i])));
    psfive_shot_ = std::min(psfive_shot_, kept.empty() ? size_t{0} : kept.size() - 1);
    psfive_similar_bound_.fill(false); // Their slots were made again.
    // None after all while their strip had the focus: the similar games (else the cards) take it.
    if (psfive_details_ == 1 && kept.empty()) psfive_details_ = psfive_similar_games_.empty() ? 0 : 2;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Enter on a screenshot: shown full screen, its full-size picture fetched (and cached) meanwhile.
void Launcher::psfiveViewShot() {
    if (psfive_shot_ >= psfive_shot_full_urls_.size()) return;
    psfive_shot_view_ = true;
    renderer_.setPsfiveShotFull({});
    const auto entry = psfive_shot_full_urls_[psfive_shot_];
    const auto bar = entry.find(L'|');
    if (bar == std::wstring::npos) return;
    const auto file = userConfigDirectory() / L"artwork" / L"screenshots" / entry.substr(0, bar);
    const auto url = entry.substr(bar + 1);
    const auto generation = psfive_details_generation_;
    const auto shot = psfive_shot_;
    work_.start([alive = alive_, hwnd = hwnd_, generation, shot, file, url] {
        auto bytes = cachedOrDownloaded(url, file);
        if (!alive->load() || bytes.empty()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, shot, bytes = std::move(bytes)](Launcher& launcher) mutable {
            if (generation != launcher.psfive_details_generation_ || shot != launcher.psfive_shot_ || !launcher.psfive_shot_view_) return;
            launcher.renderer_.setPsfiveShotFull(shareImage(std::move(bytes)));
            InvalidateRect(launcher.hwnd_, nullptr, FALSE);
        };
        if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::psfiveDetailsVertical(int amount) {
    if (psfive_shot_view_) { navigationBoundary(); return; }
    if (psfive_text_view_ || psfive_card_modal_) {
        const float next = std::clamp(psfive_modal_scroll_ + static_cast<float>(amount) * 72.0f, 0.0f, 2400.0f);
        if (std::abs(next - psfive_modal_scroll_) < 0.5f) { navigationBoundary(); return; }
        psfive_modal_scroll_ = next;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    // A section at a time: the cards, the screenshots (while there are or may be some), the similar games.
    const bool shots = !psfive_shot_full_urls_.empty(), similar = !psfive_similar_games_.empty();
    int next = psfive_details_;
    if (amount > 0) {
        if (next == 0 && shots) next = 1;
        else if (next <= 1 && similar) next = 2;
    } else {
        if (next == 2 && shots) next = 1;
        else if (next >= 1) next = 0;
        else { psfiveCloseDetails(true); audio_.navigate(); return; }
    }
    if (next == psfive_details_) { navigationBoundary(); return; }
    psfive_details_ = next;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::psfiveDetailsHorizontal(int amount) {
    if (!amount || psfive_text_view_ || psfive_card_modal_) { if (psfive_text_view_ || psfive_card_modal_) navigationBoundary(); return; }
    const auto step = [&](size_t& index, size_t count) {
        const int next = std::clamp(static_cast<int>(index) + (amount < 0 ? -1 : 1), 0, std::max(0, static_cast<int>(count) - 1));
        if (next == static_cast<int>(index)) return false;
        index = static_cast<size_t>(next);
        return true;
    };
    bool moved = false;
    if (psfive_details_ == 1 || psfive_shot_view_) {
        moved = step(psfive_shot_, psfive_shot_full_urls_.size());
        if (moved && psfive_shot_view_) psfiveViewShot();
    } else if (psfive_details_ == 2) moved = step(psfive_similar_, psfive_similar_games_.size());
    else if (psfive_details_ == 0) moved = step(psfive_card_, psfiveCards().size());
    if (!moved) { navigationBoundary(); return; }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::psfiveDetailsAccept() {
    if (psfive_shot_view_ || psfive_text_view_ || psfive_card_modal_) {
        psfive_shot_view_ = psfive_text_view_ = false;
        psfive_card_modal_ = 0;
        psfive_modal_scroll_ = 0;
        audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (psfive_details_ == 1) { psfiveViewShot(); return; }
    if (psfive_details_ == 2 && psfive_similar_ < psfive_similar_games_.size()) {
        const auto game = psfive_similar_games_[psfive_similar_];
        psfiveCloseDetails(false);
        openDetails(game);
        return;
    }
    if (selected_ >= cards_.size()) return;
    const auto cards = psfiveCards();
    const auto card = psfive_card_ < cards.size() ? cards[psfive_card_] : psfive_details::Card::facts;
    if (card == psfive_details::Card::achievements) {
        // Opens Osiągnięcia directly over PSfive (frosted backdrop); Back returns to this card.
        openAchievements();
        return;
    }
    // All other activity cards open a consistent frosted-glass modal right over PSfive (Back returns here).
    psfive_modal_scroll_ = 0;
    if (card == psfive_details::Card::description) {
        psfive_text_view_ = true;
        psfive_card_modal_ = 1;
    } else if (card == psfive_details::Card::playtime) {
        psfive_card_modal_ = 2;
    } else {
        psfive_card_modal_ = 3;
    }
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A click on an activity card, screenshot or similar game: consistent single-click activation
// across all three sections; clicking inside the open shot viewer steps left/right or closes it.
bool Launcher::psfiveDetailsClick(float x, float y) {
    if (!psfiveDetailsShown()) return false;
    const auto view = renderer_.viewport();
    if (psfive_shot_view_) {
        // Left/right navigation zones when multiple shots exist; close button or center/outside closes.
        const float close_dx = x - (view.width - 54.0f), close_dy = y - 54.0f;
        if (close_dx * close_dx + close_dy * close_dy <= 26.0f * 26.0f) {
            psfive_shot_view_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
        }
        if (psfive_shot_full_urls_.size() > 1 && std::abs(y - view.height * 0.5f) < 120.0f) {
            if (x < 108.0f && psfive_shot_ > 0) { psfiveDetailsHorizontal(-1); return true; }
            if (x > view.width - 108.0f && psfive_shot_ + 1 < psfive_shot_full_urls_.size()) { psfiveDetailsHorizontal(1); return true; }
        }
        psfive_shot_view_ = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    if (psfive_text_view_ || psfive_card_modal_) {
        psfive_text_view_ = false; psfive_card_modal_ = 0; psfive_modal_scroll_ = 0;
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
    }
    const float hub = psfive_layout::hubEase(psfive_hub_), left = psfiveDetailsLeft();
    const float top = psfive_details::sheetTop(view.height, hub, psfive_details_progress_) - psfive_details_scroll_;
    const auto cards = psfiveCards();
    for (size_t i = 0; i < cards.size(); ++i)
        if (const auto r = psfive_details::card(i, view.width, top, left); r.contains(x, y) && r.top >= psfive_details::open_top - 20) {
            psfive_details_ = 0; psfive_card_ = i;
            psfiveDetailsAccept();
            return true;
        }
    for (size_t i = 0; i < psfive_shot_full_urls_.size(); ++i)
        if (psfive_details::shot(i, psfive_shots_scroll_, top, left).contains(x, y) && x >= left - 1) {
            psfive_details_ = 1; psfive_shot_ = i;
            psfiveViewShot();
            return true;
        }
    for (size_t i = 0; i < psfive_similar_games_.size(); ++i)
        if (psfive_details::similar(i, psfive_similar_scroll_, top, left, psfive_similar_up_).contains(x, y) && x >= left - 1) {
            psfive_details_ = 2; psfive_similar_ = i;
            psfiveDetailsAccept();
            return true;
        }
    return y >= psfive_details::sheetTop(view.height, hub, psfive_details_progress_);
}

void Launcher::tickPsfiveDetails(float dt, bool& needs_paint) {
    const bool shown = psfiveDetailsShown();
    const float target = shown ? 1.0f : 0.0f;
    // The hub: two critically damped springs (psfive_layout::hub_omega, corner_omega).
    const float hub_target = psfiveHubWanted() ? 1.0f : 0.0f;
    const auto move = [&](Spring& motion, float& value, float omega) {
        if (!psfiveActive()) { motion.snap(0); value = 0; return; }
        if (motion.value == hub_target && motion.velocity == 0) return;
        motion.step(hub_target, dt, omega, 1.0f);
        if (motion.settled(hub_target, 0.001f)) motion.snap(hub_target);
        value = std::clamp(motion.value, 0.0f, 1.0f);
        needs_paint = true;
    };
    move(psfive_hub_motion_, psfive_hub_, psfive_layout::hub_omega);
    move(psfive_corner_motion_, psfive_corner_, psfive_layout::corner_omega);
    // No screenshots (none found, not still loading): the similar games close the gap, gliding up.
    const float up = psfive_shot_full_urls_.empty() && !psfive_shots_loading_ ? 1.0f : 0.0f;
    if (psfive_similar_up_ != up) {
        if (psfive_details_progress_ < 0.01f) psfive_similar_up_ = up; // Unseen: no glide.
        else {
            psfive_similar_up_ += (up - psfive_similar_up_) * ui_motion::share(dt, 12.0f);
            if (std::abs(psfive_similar_up_ - up) < 0.002f) psfive_similar_up_ = up;
        }
        needs_paint = true;
    }
    // The sheet peeking under the buttons: its game's description and facts load with the hub.
    if (psfive_hub_ > 0 && settings_.psfive_details && selected_ < cards_.size() && psfiveButtons()) {
        if (gameKey(cards_[selected_].game) != psfive_details_key_) psfiveLoadDetails(cards_[selected_].game);
        if (preview_.request(cards_[selected_].game, account_)) needs_paint = true;
        requestFocusedAchievements(cards_[selected_].game); // Local and plugin achievements (once per game).
        requestGameComparisons(cards_[selected_].game);     // The details plugin's times (HowLongToBeat).
    }
    // Sheet rise: critically damped spring (single smooth motion, no double-easing tail).
    if (!psfiveActive()) {
        psfive_details_motion_.snap(0);
        psfive_details_progress_ = 0;
    } else if (psfive_details_motion_.value != target || psfive_details_motion_.velocity != 0) {
        psfive_details_motion_.step(target, dt, 13.0f, 1.0f);
        if (psfive_details_motion_.settled(target, 0.001f)) psfive_details_motion_.snap(target);
        psfive_details_progress_ = std::clamp(psfive_details_motion_.value, 0.0f, 1.0f);
        needs_paint = true;
    }
    // The page scrolls a section at a time (a critically damped spring, as the hub).
    {
        const float wanted = shown ? psfive_details::sectionScroll(psfive_details_, psfive_similar_up_) : 0.0f;
        if (psfive_page_motion_.value != wanted || psfive_page_motion_.velocity != 0) {
            psfive_page_motion_.step(wanted, dt, 15.0f, 1.0f);
            if (psfive_page_motion_.settled(wanted, 0.3f)) psfive_page_motion_.snap(wanted);
            needs_paint = true;
        }
        // The frame rides with the page (its own glide only between items).
        if (psfive_focus_glide_) {
            const float moved = psfive_page_motion_.value - psfive_details_scroll_;
            psfive_focus_spring_.top.value -= moved;
            psfive_focus_spring_.bottom.value -= moved;
            psfive_focus_box_[1] -= moved; psfive_focus_box_[3] -= moved;
        }
        psfive_details_scroll_ = psfive_page_motion_.value;
    }
    if (!shown) { psfive_focus_glide_ = false; return; }
    // The focus frame glides with real spring physics (respecting settings_.focus_spring) and morphs its corner radius.
    const auto view = renderer_.viewport();
    const float left = psfiveDetailsLeft();
    const float rise = std::clamp(psfive_details_progress_, 0.0f, 1.0f);
    const float top = psfive_details::sheetTop(view.height, psfive_layout::hubEase(psfive_hub_), rise) - psfive_details_scroll_;
    // The strips slide to keep their focused item in view, and the frame slides with its strip.
    const float shot_step = psfive_details::shot_width + psfive_details::shot_gap;
    const float similar_step = psfive_details::similar_size + psfive_details::similar_gap;
    const auto slide = [&](float& scroll, float wanted) {
        const float before = scroll;
        if (std::abs(wanted - scroll) > 0.3f) { scroll += (wanted - scroll) * ui_motion::share(dt, 14.0f); needs_paint = true; }
        else scroll = wanted;
        return scroll - before;
    };
    const float shots_moved = slide(psfive_shots_scroll_, psfive_details::scrollFor(psfive_shot_, psfive_shot_full_urls_.size(), view.width, shot_step, left));
    const float similar_moved = slide(psfive_similar_scroll_, psfive_details::scrollFor(psfive_similar_, psfive_similar_games_.size(), view.width, similar_step, left));
    if (psfive_focus_glide_) {
        const float moved = psfive_details_ == 1 ? shots_moved : psfive_details_ == 2 ? similar_moved : 0.0f;
        psfive_focus_spring_.left.value -= moved;
        psfive_focus_spring_.right.value -= moved;
        psfive_focus_box_[0] -= moved; psfive_focus_box_[2] -= moved;
    }
    std::optional<settings_ui::Rect> focus;
    float wanted_radius = 20.0f;
    if (const auto cards = psfiveCards(); psfive_details_ == 0 && !cards.empty()) {
        psfive_card_ = std::min(psfive_card_, cards.size() - 1);
        focus = psfive_details::card(psfive_card_, view.width, top, left);
        wanted_radius = 20.0f;
    } else if (psfive_details_ == 1 && psfive_shot_ < psfive_shot_full_urls_.size()) {
        focus = psfive_details::shot(psfive_shot_, psfive_shots_scroll_, top, left);
        wanted_radius = 14.0f;
    } else if (psfive_details_ == 2 && psfive_similar_ < psfive_similar_games_.size()) {
        focus = psfive_details::similar(psfive_similar_, psfive_similar_scroll_, top, left, psfive_similar_up_);
        wanted_radius = settings_.tile_shape == AppSettings::TileShape::square ? 0.0f :
                        settings_.tile_shape == AppSettings::TileShape::rounded ? psfive_details::similar_size * 0.10f : 26.0f;
    }
    const auto tuning = settings_.focus_spring ? spring::bounce : spring::glide;
    if (!focus) psfive_focus_glide_ = false;
    else if (!psfive_focus_glide_) {
        psfive_focus_spring_.snap(focus->left, focus->top, focus->right, focus->bottom);
        psfive_focus_radius_.snap(wanted_radius);
        psfive_focus_box_ = {focus->left, focus->top, focus->right, focus->bottom};
        psfive_focus_glide_ = true;
        needs_paint = true;
    } else {
        psfive_focus_spring_.step(focus->left, focus->top, focus->right, focus->bottom, dt, tuning);
        psfive_focus_radius_.step(wanted_radius, dt, spring::glide.omega, spring::glide.zeta);
        if (!psfive_focus_spring_.settled(focus->left, focus->top, focus->right, focus->bottom) ||
            !psfive_focus_radius_.settled(wanted_radius, 0.1f)) needs_paint = true;
        else {
            psfive_focus_spring_.snap(focus->left, focus->top, focus->right, focus->bottom);
            psfive_focus_radius_.snap(wanted_radius);
        }
        psfive_focus_box_ = {psfive_focus_spring_.left.value, psfive_focus_spring_.top.value,
                             psfive_focus_spring_.right.value, psfive_focus_spring_.bottom.value};
    }
    if (selected_ < cards_.size()) {
        if (gameKey(cards_[selected_].game) != psfive_details_key_) psfiveLoadDetails(cards_[selected_].game);
        if (preview_.request(cards_[selected_].game, account_)) needs_paint = true;
    }
    bindSimilarCovers(needs_paint); // The similar games' covers (src/app/details_media.cpp).
}
