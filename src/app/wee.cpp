// Wee home layout (geometry in src/ui/wee_layout.hpp, drawing in src/ui/wee_renderer.cpp): Recent's
// games as channels, twelve to a page, "Wszystkie" last. The arrows move between the channels and,
// past a page's edge, onto the next page; LB/RB jump a page. Up from the top row opens the quick bar,
// Down from the bottom row reaches the bar's two round buttons (Ustawienia on the left, Powiadomienia
// on the right). Back: the buttons give the focus back, then the first page.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../ui/drawer_clock.hpp"
#include "../ui/wee_layout.hpp"

#include <algorithm>
#include <cmath>

bool Launcher::weeActive() const {
    return settings_.home_layout == AppSettings::HomeLayout::wee && screen_ == ScreenMode::shelves && !desktop_mode_;
}

// The cards are not drawn (wee_renderer.cpp draws the channels): their places are the channels'.
void Launcher::weeTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const {
    const auto view = renderer_.viewport();
    const auto r = wee_layout::channel(index, wee_page_, view.width, view.height);
    x = r.left;
    y = r.top;
    size = r.bottom - r.top;
    aspect = (r.right - r.left) / std::max(1.0f, size);
    delay = 0;
}

void Launcher::weeMove(int dx, int dy) {
    if (!weeActive() || (!dx && !dy)) return;
    dismissMenu();
    const auto focusButton = [&](int button) {
        wee_button_ = button;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    if (weeButtonsFocused()) {
        if (dy < 0) { focusButton(-1); return; }
        if (dx) {
            const int next = std::clamp(wee_button_ + (dx > 0 ? 1 : -1), 0, 1);
            if (next == wee_button_) navigationBoundary(); else focusButton(next);
            return;
        }
        navigationBoundary();
        return;
    }
    const size_t count = cards_.size();
    if (!count) {
        if (dy > 0) focusButton(0);
        else if (dy < 0) openQuick();
        else navigationBoundary();
        return;
    }
    using wee_layout::columns;
    using wee_layout::per_page;
    const size_t page = selected_ / per_page, slot = selected_ % per_page;
    const size_t column = slot % columns, row = slot / columns;
    const size_t page_end = std::min(count, (page + 1) * per_page);
    size_t next = selected_;
    if (dx > 0) {
        if (column + 1 < columns && selected_ + 1 < page_end) next = selected_ + 1;
        else if (page_end < count) next = std::min(count - 1, page_end + row * columns); // The next page, the same row.
        else { navigationBoundary(); return; }
    } else if (dx < 0) {
        if (column > 0) next = selected_ - 1;
        else if (page > 0) next = (page - 1) * per_page + row * columns + columns - 1;
        else { navigationBoundary(); return; }
    } else if (dy < 0) {
        if (row == 0) { openQuick(); return; }
        next = selected_ - columns;
    } else {
        if (row + 1 < wee_layout::rows && selected_ + columns < page_end) next = selected_ + columns;
        else if (row + 1 < wee_layout::rows && page * per_page + (row + 1) * columns < page_end) next = page_end - 1; // A shorter last row.
        else { focusButton(column < columns / 2 ? 0 : 1); return; }
    }
    if (next == selected_) { navigationBoundary(); return; }
    focusCard(next);
    audio_.navigate();
}

void Launcher::weePage(int amount) {
    if (!weeActive() || !amount) return;
    const size_t count = cards_.size();
    const int pages = static_cast<int>(wee_layout::pageCount(count));
    const int page = static_cast<int>(selected_ / wee_layout::per_page);
    const int next_page = std::clamp(page + amount, 0, pages - 1);
    if (!count || next_page == page) { navigationBoundary(); return; }
    dismissMenu();
    wee_button_ = -1;
    focusCard(std::min(count - 1, static_cast<size_t>(next_page) * wee_layout::per_page + selected_ % wee_layout::per_page));
    audio_.navigate();
}

bool Launcher::weeAccept() {
    if (!weeButtonsFocused() || pending_launch_ || friends_open_ || category_menu_open_ || quick_open_ || menu_open_) return false;
    audio_.context();
    if (wee_button_ == 0) openSettings();
    else toggleNotificationCenter();
    return true;
}

bool Launcher::weeBack() {
    if (!weeActive()) return false;
    if (weeButtonsFocused()) { wee_button_ = -1; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return true; }
    if (selected_ >= wee_layout::per_page && !cards_.empty()) { focusCard(0); audio_.navigate(); return true; } // Back to the first page.
    return false;
}

void Launcher::weeHover(float x, float y) {
    int tile = -1, arrow = -1, button = -1;
    if (weeActive() && !menu_open_ && !friends_open_ && !category_menu_open_ && !quick_open_ && !pending_launch_ && topModal() == Modal::none) {
        const auto view = renderer_.viewport();
        const size_t page = cards_.empty() ? 0 : selected_ / wee_layout::per_page;
        tile = wee_layout::hitChannel(x, y, cards_.size(), page, view.width, view.height);
        button = wee_layout::hitButton(x, y, view.width, view.height);
        const size_t pages = wee_layout::pageCount(cards_.size());
        if (page > 0 && wee_layout::arrow(0, view.width, view.height).contains(x, y)) arrow = 0;
        else if (page + 1 < pages && wee_layout::arrow(1, view.width, view.height).contains(x, y)) arrow = 1;
    }
    if (tile == wee_tile_hover_ && arrow == wee_arrow_hover_ && button == wee_button_hover_) return;
    wee_tile_hover_ = tile;
    wee_arrow_hover_ = arrow;
    wee_button_hover_ = button;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::weePointerTarget(float x, float y) const {
    if (!weeActive() || menu_open_) return false;
    const auto view = renderer_.viewport();
    const size_t page = cards_.empty() ? 0 : selected_ / wee_layout::per_page;
    const size_t pages = wee_layout::pageCount(cards_.size());
    return wee_layout::hitChannel(x, y, cards_.size(), page, view.width, view.height) >= 0 ||
           wee_layout::hitButton(x, y, view.width, view.height) >= 0 ||
           (page > 0 && wee_layout::arrow(0, view.width, view.height).contains(x, y)) ||
           (page + 1 < pages && wee_layout::arrow(1, view.width, view.height).contains(x, y));
}

bool Launcher::weeClick(float x, float y, bool double_click) {
    if (!weeActive() || menu_open_ || friends_open_ || category_menu_open_ || quick_open_ || pending_launch_) return false;
    const auto view = renderer_.viewport();
    if (const int button = wee_layout::hitButton(x, y, view.width, view.height); button >= 0) {
        if (!double_click) { wee_button_ = button; weeAccept(); }
        return true;
    }
    const size_t page = cards_.empty() ? 0 : selected_ / wee_layout::per_page;
    const size_t pages = wee_layout::pageCount(cards_.size());
    for (int side = 0; side < 2; ++side)
        if ((side ? page + 1 < pages : page > 0) && wee_layout::arrow(side, view.width, view.height).contains(x, y)) {
            if (!double_click) weePage(side ? 1 : -1);
            return true;
        }
    const int tile = wee_layout::hitChannel(x, y, cards_.size(), page, view.width, view.height);
    if (tile < 0) return false;
    wee_button_ = -1;
    if (static_cast<size_t>(tile) != selected_) {
        focusCard(static_cast<size_t>(tile));
        audio_.navigate();
        if (double_click || !isGame(cards_[selected_].game)) accept();
    } else accept();
    return true;
}

// The page slides to the focused channel's; the focused channel grows into its zoom.
void Launcher::weeMotion(float dt, bool& needs_paint) {
    if (!weeActive()) { wee_page_ = cards_.empty() ? 0.0f : static_cast<float>(selected_ / wee_layout::per_page); return; }
    const float target = cards_.empty() ? 0.0f : static_cast<float>(selected_ / wee_layout::per_page);
    if (std::abs(target - wee_page_) > 0.0015f) {
        wee_page_ += (target - wee_page_) * (1.0f - std::exp(-dt * 11.0f));
        needs_paint = true;
    } else wee_page_ = target;
    if (wee_focus_index_ != selected_) { wee_focus_index_ = selected_; wee_focus_ = 0; }
    if (wee_focus_ < 0.999f) {
        wee_focus_ += (1.0f - wee_focus_) * (1.0f - std::exp(-dt * 13.0f));
        needs_paint = true;
    } else wee_focus_ = 1;
}

void Launcher::fillWeeContext(ViewContext& context) {
    context.wee = true;
    context.main_row = false; // The focused channel's name is in its bubble.
    ViewContext::Wee w;
    w.page = wee_page_;
    w.pages = wee_layout::pageCount(cards_.size());
    w.button = weeButtonsFocused() ? wee_button_ : -1;
    w.button_hover = wee_button_hover_;
    w.tile_hover = wee_tile_hover_;
    w.arrow_hover = wee_arrow_hover_;
    w.focus = wee_focus_;
    const auto local = local_time_();
    w.clock = drawer_clock::time(local, i18n::localeName());
    w.date = drawer_clock::date(local, i18n::localeName());
    clock_minute_ = drawer_clock::minute(local);
    if (selected_ < cards_.size()) w.title = cards_[selected_].game.name;
    context.wee_view = std::move(w);
}
