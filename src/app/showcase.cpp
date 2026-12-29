// Gablota (src/ui/showcase_layout.hpp): the home of one game at a time. Its rows are the default home's; Up and Down walk the
// games of a category, LB/RB (and the main tabs' triggers) the categories, Left and Right the two buttons, Y turns the box.
// Laid across: Left and Right walk the games, Up and Down the buttons.
#include "launcher.hpp"
#include "../library/console_models.hpp"
#include "../library/game_index.hpp"
#include "../library/steam_stats.hpp"
#include "../platform/unicode_text.hpp"
#include "../ui/showcase_layout.hpp"

#include <algorithm>

namespace {
std::wstring dateWords(int date) { return game_index::dateLabel({date / 10000, date / 100 % 100, date % 100}, i18n::english()); }
}

bool Launcher::showcaseActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::showcase && screen_ == ScreenMode::shelves && !desktop_mode_;
}

void Launcher::showcaseTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const auto view = renderer_.viewport();
    const showcase_layout::Layout layout{view.width, view.height, settings_.showcase_across};
    if (layout.across) {
        size = 90 * layout.unit(); aspect = layout.pitch() * 0.9f / std::max(1.0f, size); delay = 0;
        x = layout.stop(static_cast<float>(index) - static_cast<float>(selected_)) - layout.pitch() * 0.45f;
        y = layout.line() - size;
        return;
    }
    x = layout.titleLeft();
    y = layout.slot(static_cast<float>(index) - static_cast<float>(selected_));
    size = 100 * layout.unit();
    aspect = layout.titleWidth() / std::max(1.0f, size);
    delay = 0;
}

// "…" keeps the focus for its own game only.
int Launcher::showcaseAction() const {
    return showcaseActive() && selected_ < cards_.size() && isGame(cards_[selected_].game) && showcase_more_ == gameKey(cards_[selected_].game) ? 1 : 0;
}

void Launcher::showcaseVertical(int amount) {
    if (cards_.empty()) return;
    if (settings_.showcase_across) { if (amount < 0 && showcaseAction() == 0) openQuick(); else showcaseButtons(amount); return; }
    if (amount < 0 && selected_ == 0) { openQuick(); return; }
    navigate(amount, false);
}

// The next category, where LB and RB belong to the main tabs.
void Launcher::showcaseCategory(int amount) {
    if (pending_launch_ || friends_open_ || quick_open_ || categories_.empty()) return;
    const int next = std::clamp(static_cast<int>(category_) + amount, 0, static_cast<int>(categories_.size()) - 1);
    if (next == static_cast<int>(category_)) { navigationBoundary(); return; }
    dismissMenu();
    audio_.navigate();
    showCategory(static_cast<size_t>(next));
}

void Launcher::showcaseHorizontal(int amount) {
    if (settings_.showcase_across) navigate(amount, false); else showcaseButtons(amount);
}

void Launcher::showcaseButtons(int amount) {
    if (cards_.empty() || !isGame(cards_[selected_].game)) { navigationBoundary(); return; }
    const int now = showcaseAction(), next = std::clamp(now + amount, 0, 1);
    if (next == now) { navigationBoundary(); return; }
    showcase_more_ = next ? gameKey(cards_[selected_].game) : std::string{};
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A or Enter on "…": the game's menu beside it.
bool Launcher::showcaseAccept() {
    if (showcaseAction() != 1 || menu_open_) return false;
    openContextMenu();
    library_menu_from_action_ = menu_open_;
    return true;
}

bool Launcher::showcaseClick(float x, float y, bool double_click) {
    if (!showcaseActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ || pending_launch_ || cards_.empty()) return false;
    if (const int action = renderer_.showcaseActionAt(x, y); action >= 0) {
        if (double_click) return true;
        if (action == 1) { showcase_more_ = gameKey(cards_[selected_].game); showcaseAccept(); }
        else { showcase_more_.clear(); launch(); }
        return true;
    }
    if (bigBoxOver(x, y)) { if (!double_click) bigBoxPress(x, y); return true; }
    return false;
}

void Launcher::showcaseContext(ViewContext& context) const {
    if (!showcaseActive() || cards_.empty() || selected_ >= cards_.size()) return;
    context.showcase = true;
    context.showcase_ground = settings_.showcase_ground;
    context.showcase_thin = settings_.showcase_letters == AppSettings::ShowcaseLetters::thin;
    context.showcase_colour = settings_.showcase_colour;
    context.showcase_across = settings_.showcase_across;
    context.showcase_glide = showcase_glide_.valid ? showcase_glide_.value.value : static_cast<float>(selected_);
    context.showcase_focus = showcaseAction();
    const auto& game = cards_[selected_].game;
    context.showcase_hold = settings_.showcase_across && settings_.input_hints && pad_input_ && pad_connected_ && isGame(game);
    context.showcase_action = isGame(game) ? actionLabel(game) : tr(L"Otwórz");
    auto& facts = context.showcase_facts;
    const auto add = [&](const std::wstring& value) { if (!value.empty()) facts += (facts.empty() ? L"" : L"  ·  ") + value; };
    if (isGame(game)) {
        const auto* info = preview_.find(game);
        if (!info) info = localDetails(game);
        const auto platform = activePlatformName(game);
        add(platform.empty() ? L"PC" : platform);
        if (info) add(gameReleaseYear(info->release_date));
        if (const auto minutes = gamePlaytime(game, info ? info->playtime_minutes : std::nullopt); minutes && *minutes) add(formatPlaytime(*minutes));
        if (game.installation.active()) add(installationText(game.installation));
        else add(playNextReason(game));
    } else if (const auto* console = console_models::of(game)) {
        add(std::wstring(console->maker));
        if (console->released) add(settings_.showcase_across ? std::to_wstring(console->released / 10000) : dateWords(console->released));
        if (const auto* games = consoleGames(game.platform)) add(tr(L"Gry: ") + std::to_wstring(games->size()));
    }
    context.showcase_timeline = settings_.showcase_timeline;
    if (settings_.showcase_across || settings_.showcase_timeline) {
        const auto label = [&](int date) { return settings_.showcase_across ? dateWords(date) : std::to_wstring(date / 10000); };
        const auto at = static_cast<size_t>(std::max(0.0f, context.showcase_glide));
        for (size_t i = at > 5 ? at - 5 : 0; i < std::min(cards_.size(), at + 7); ++i)
            if (const int date = showcaseDate(cards_[i].game)) context.showcase_dates.emplace_back(i, label(date));
        if (const auto [name, date] = showcaseOrigin(); date) {
            context.showcase_origin = name; context.showcase_origin_date = dateWords(date);
            context.showcase_origin_last = settings_.showcase_order == AppSettings::ShowcaseOrder::newest;
        }
    }
    if (const auto console = showcaseConsole(); !console.empty()) {
        const auto found = console_pack_.models.find(std::string(console));
        if (found != console_pack_.models.end()) context.showcase_console = found->second;
        else context.showcase_console_due = true;
    }
    if (context.showcase_thin) {
        context.showcase_action = unicode_text::lower(context.showcase_action);
        facts = unicode_text::lower(facts);
        for (auto& [index, date] : context.showcase_dates) date = unicode_text::lower(date);
        context.showcase_origin = unicode_text::lower(context.showcase_origin);
        context.showcase_origin_date = unicode_text::lower(context.showcase_origin_date);
        for (auto& tab : context.home_tabs) tab.title = unicode_text::lower(tab.title);
    }
}

std::pair<std::wstring, int> Launcher::showcaseOrigin() const {
    if (cards_.empty() || !isGame(cards_.front().game)) return {};
    const auto& platform = cards_.front().game.platform;
    const auto console = std::find_if(std::begin(console_models::all), std::end(console_models::all), [&](const auto& one) { return one.platform == platform; });
    if (console == std::end(console_models::all) || !console->released) return {};
    for (const auto& card : cards_) if (isGame(card.game) && card.game.platform != platform) return {};
    return {std::wstring(console->platform), console->released};
}

int Launcher::showcaseDate(const Game& game) const {
    if (const auto* console = console_models::of(game)) return console->released;
    if (!isGame(game)) return 0;
    if (const auto* own = metadataOverride(game); own && !own->release_date.empty())
        if (const auto date = game_index::parseDate(own->release_date); date.known()) return date.sortKey();
    const auto found = showcase_dates_.find(gameKey(game));
    return found == showcase_dates_.end() ? 0 : found->second;
}

bool Launcher::showcaseByDate() const {
    return settings_.home_layout == AppSettings::HomeLayout::showcase && settings_.showcase_order != AppSettings::ShowcaseOrder::usual;
}

std::wstring Launcher::firstRowTitle() const {
    return showcaseByDate() && !categories_.empty() && categories_.front().id == "recent" ? categories_.front().title : std::wstring(tr(L"Ostatnie"));
}

// Undated ones after the others, either way round.
void Launcher::showcaseSort(std::vector<Game>& games) const {
    using Order = AppSettings::ShowcaseOrder;
    if (!showcaseByDate()) return;
    std::vector<size_t> places;
    std::vector<std::pair<int, size_t>> dated;
    for (size_t i = 0; i < games.size(); ++i)
        if (isGame(games[i]) || console_models::of(games[i])) { dated.emplace_back(showcaseDate(games[i]), i); places.push_back(i); }
    std::stable_sort(dated.begin(), dated.end(), [newest = settings_.showcase_order == Order::newest](const auto& a, const auto& b) {
        if (!a.first || !b.first) return a.first && !b.first;
        return newest ? a.first > b.first : a.first < b.first;
    });
    auto sorted = games;
    for (size_t i = 0; i < places.size(); ++i) sorted[places[i]] = games[dated[i].second];
    games = std::move(sorted);
}

void Launcher::showcaseOrderRows(bool learn) {
    if (settings_.home_layout != AppSettings::HomeLayout::showcase) return;
    if (learn && game_index_) showcase_dates_ = game_index_->read([](const game_index::Index& index) { return index.releases(); });
    for (auto& category : categories_) {
        showcaseSort(category.games);
        if (category.id == "recent" && showcaseByDate()) category.title = tr(L"Według daty premiery"); // No longer the last played first.
    }
}
