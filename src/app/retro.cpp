// Retro home layout (geometry and colours in src/ui/retro_layout.hpp, drawing in src/ui/retro_renderer.cpp):
// the category's games as a list in a pixel font, the focused one's poster and facts beside it.
// Up/Down walk the list (Up past the first game opens the quick bar), Left/Right and LB/RB change the
// category, Back returns to Recent. Enter, the game menu and the launch are the shelves' own.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../ui/drawer_clock.hpp"
#include "../ui/retro_layout.hpp"

#include <algorithm>
#include <cwchar>

std::wstring desktopPlayedWhen(uint64_t seconds); // desktop.cpp

namespace {
// The old screens' capitals (Press Start 2P has them for Polish and the other Latin languages too).
std::wstring capitals(std::wstring text) {
    if (!text.empty()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}
}

bool Launcher::retroActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::retro && screen_ == ScreenMode::shelves && !desktop_mode_;
}

// The cards are not drawn: their places are the rows' left ends (the launch zooms from there).
void Launcher::retroTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const auto view = renderer_.viewport();
    const auto r = retro_layout::row(index, retro_first_, view.width, view.height);
    x = r.left;
    y = r.top;
    size = r.bottom - r.top;
    aspect = 1;
    delay = 0;
}

void Launcher::retroEnsureVisible() {
    if (cards_.empty()) { retro_first_ = 0; return; }
    const auto view = renderer_.viewport();
    retro_first_ = retro_layout::firstRow(selected_, retro_first_, cards_.size(), view.width, view.height);
}

void Launcher::retroVertical(int amount) {
    if (!retroActive() || !amount) return;
    dismissMenu();
    if (cards_.empty()) { if (amount < 0) openQuick(); else navigationBoundary(); return; }
    const int next = std::clamp(static_cast<int>(selected_) + amount, 0, static_cast<int>(cards_.size()) - 1);
    if (next == static_cast<int>(selected_)) {
        if (amount < 0) openQuick(); // Above the first game: the quick bar, as on the shelves.
        else navigationBoundary();
        return;
    }
    focusCard(static_cast<size_t>(next));
    retroEnsureVisible();
    audio_.navigate();
}

void Launcher::retroHover(float x, float y) {
    int row = -1, arrow = -1;
    if (retroActive() && !menu_open_ && !friends_open_ && !category_menu_open_ && !quick_open_ && !pending_launch_ && topModal() == Modal::none) {
        const auto view = renderer_.viewport();
        row = retro_layout::hitRow(x, y, cards_.size(), retro_first_, view.width, view.height);
        if (categories_.size() > 1) {
            if (retro_layout::categoryPrev(view.width, view.height).contains(x, y) && category_ > 0) arrow = 0;
            else if (retro_layout::categoryNext(view.width, view.height).contains(x, y) && category_ + 1 < categories_.size()) arrow = 1;
        }
    }
    if (row == retro_row_hover_ && arrow == retro_arrow_hover_) return;
    retro_row_hover_ = row;
    retro_arrow_hover_ = arrow;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::retroPointerTarget(float x, float y) const {
    if (!retroActive() || menu_open_) return false;
    const auto view = renderer_.viewport();
    if (retro_layout::hitRow(x, y, cards_.size(), retro_first_, view.width, view.height) >= 0) return true;
    return categories_.size() > 1 && ((category_ > 0 && retro_layout::categoryPrev(view.width, view.height).contains(x, y)) ||
                                      (category_ + 1 < categories_.size() && retro_layout::categoryNext(view.width, view.height).contains(x, y)));
}

bool Launcher::retroClick(float x, float y, bool double_click) {
    if (!retroActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ || pending_launch_) return false;
    const auto view = renderer_.viewport();
    if (categories_.size() > 1) {
        if (retro_layout::categoryPrev(view.width, view.height).contains(x, y)) { if (!double_click) homePage(-1); return true; }
        if (retro_layout::categoryNext(view.width, view.height).contains(x, y)) { if (!double_click) homePage(1); return true; }
    }
    const int row = retro_layout::hitRow(x, y, cards_.size(), retro_first_, view.width, view.height);
    if (row < 0) return false;
    if (static_cast<size_t>(row) != selected_) {
        focusCard(static_cast<size_t>(row));
        retroEnsureVisible();
        audio_.navigate();
        if (double_click) accept();
    } else if (double_click || !isGame(cards_[selected_].game)) accept();
    return true;
}

void Launcher::fillRetroContext(ViewContext& context) {
    context.retro = true;
    context.main_row = false; // The name and facts are on the screen itself, not on the hints' line.
    ViewContext::Retro r;
    r.theme = settings_.retro_theme;
    r.pixel_art = settings_.retro_pixel_art;
    r.blink = !retro_blink_;
    r.brand = L"LAUNCHME";
    r.category = capitals(category_ < categories_.size() ? categories_[category_].title : tr(L"Biblioteka"));
    r.has_prev = category_ > 0;
    r.has_next = category_ + 1 < categories_.size();
    r.arrow_hover = retro_arrow_hover_;
    r.row_hover = retro_row_hover_;
    const auto local = local_time_();
    r.clock = drawer_clock::time(local, i18n::localeName());
    clock_minute_ = drawer_clock::minute(local);
    wchar_t counter[48]{};
    swprintf(counter, std::size(counter), L"%02zu/%02zu", cards_.empty() ? size_t{0} : selected_ + 1, cards_.size());
    r.counter = counter;
    const size_t games = static_cast<size_t>(std::count_if(public_library_.begin(), public_library_.end(), [](const Game& g) { return isGame(g); }));
    r.library = capitals(gamesLabel(games));
    r.press_start = capitals(tr(L"Wciśnij start"));

    retroEnsureVisible();
    r.first = retro_first_;
    const auto view = renderer_.viewport();
    const size_t end = std::min(cards_.size(), retro_first_ + retro_layout::visibleRows(view.width, view.height));
    for (size_t i = retro_first_; i < end; ++i) {
        const auto& game = cards_[i].game;
        ViewContext::Retro::Row row;
        row.name = capitals(game.name);
        if (isGame(game)) {
            const auto session = sessionState(game);
            if (session == SessionState::running) row.tag = capitals(tr(L"W grze"));
            else if (session == SessionState::frozen) row.tag = capitals(tr(L"Wstrzymana"));
            else if (game.installation.active()) {
                if (const auto percent = game.installation.percent()) row.tag = std::to_wstring(*percent) + L"%";
                else row.tag = L"...";
            }
            row.dim = !game.installed && game.kind != GameKind::catalog;
        }
        r.rows.push_back(std::move(row));
    }

    if (selected_ < cards_.size()) {
        const auto& game = cards_[selected_].game;
        r.title = capitals(game.name);
        if (isGame(game)) {
            const auto key = gameKey(game);
            if (key != retro_details_key_) {
                retro_details_key_ = key;
                preview_.request(game, account_);
            }
            bool loading = false;
            const auto& info = desktopDetails(game, loading);
            r.platform = capitals(activePlatformName(game));
            const std::wstring year = gameReleaseYear(info.release_date);
            if (!year.empty()) r.platform += (r.platform.empty() ? L"" : L" ") + year;
            const auto fact = [&](const wchar_t* label, std::wstring value) {
                r.facts.push_back({capitals(tr(label)), value.empty() ? std::wstring(L"-") : capitals(std::move(value))});
            };
            std::optional<uint32_t> minutes = gamePlaytime(game, info.playtime_minutes);
            if (const auto seconds = pluginPlaytimeSeconds(game); !minutes && seconds && *seconds >= 60) minutes = static_cast<uint32_t>(*seconds / 60);
            fact(L"Czas gry", minutes && *minutes ? plugins::playtimeLabel(static_cast<uint64_t>(*minutes) * 60) : std::wstring());
            fact(L"Ostatnio", game.last_played ? desktopPlayedWhen(game.last_played) : std::wstring());
            const ratings::Rating* rating = nullptr;
            if (const auto found = rawg_metadata_.find(key); found != rawg_metadata_.end()) rating = &found->second.rating;
            else if (const auto cached = ratings_.find(key); cached != ratings_.end()) rating = &cached->second;
            fact(L"Ocena", rating && rating->available() ? ratings::compactLabel(*rating) : info.score);
            uint32_t unlocked = info.achievements_unlocked, total = info.achievements_total;
            if (!total) if (const auto* local_list = localAchievements(game); local_list && local_list->list.total) { unlocked = local_list->list.unlocked; total = local_list->list.total; }
            if (!total) if (const auto* known = pluginAchievements(game); known && known->list.total) { unlocked = known->list.unlocked; total = known->list.total; }
            fact(L"Osiągnięcia", total ? std::to_wstring(unlocked) + L"/" + std::to_wstring(total) : std::wstring());
            const auto session = sessionState(game);
            const std::wstring status = session == SessionState::running ? std::wstring(tr(L"W grze")) :
                                        session == SessionState::frozen ? std::wstring(tr(L"Wstrzymana")) :
                                        game.installation.active() ? installationText(game.installation) :
                                        !game.installed && game.kind != GameKind::catalog ? std::wstring(tr(L"Do instalacji")) : std::wstring(tr(L"Gotowa"));
            fact(L"Stan", status);
        } else retro_details_key_.clear();
    }
    context.retro_view = std::move(r);
}
