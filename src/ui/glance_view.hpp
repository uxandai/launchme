#pragma once
#include "settings_view.hpp"
#include "spring.hpp"
#include "../net/glance.hpp"

namespace glance_ui {
using settings_ui::Rect;
using glance::Section;
inline constexpr std::array<Section, glance::section_count> tabs{Section::owned, Section::news, Section::upcoming, Section::steam};
inline const wchar_t* title(int section) {
    switch (static_cast<Section>(section)) {
    case Section::steam: return tr(L"Nowości Steam");
    case Section::upcoming: return tr(L"Premiery");
    case Section::news: return tr(L"Wiadomości");
    default: return tr(L"Twoje gry");
    }
}
inline int tabIndex(int section) { return static_cast<int>(std::find(tabs.begin(), tabs.end(), static_cast<Section>(section)) - tabs.begin()); }
inline int sectionAt(int tab) { return static_cast<int>(tabs[static_cast<size_t>(std::clamp(tab, 0, glance::section_count - 1))]); }
inline float ease(float t) { t = std::clamp(t,0.0f,1.0f); return 1-std::pow(1-t,3.0f); }
// Words of a chip, of a moment and of a release date (glance_renderer.cpp).
std::wstring chipLabel(const glance::Chip& chip);
std::wstring ago(uint64_t published, uint64_t now);
std::wstring releaseText(const glance::ReleaseDate& date);
std::wstring caption(const glance::Item& item, Section section, uint64_t now);

// The cards in rows; with `large` the first one takes two columns and two rows of its own.
struct Grid {
    float left = 0, top = 0, width = 0, gap = 18, height = 0; // height: of one card.
    int columns = 1;
    bool large = false;
    float cardWidth() const { return (width - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns); }
    int beside() const { return large ? (columns - 2) * 2 : 0; } // Cards next to the large one.
    std::pair<int, int> cell(int i) const { // Column, row.
        if (!large) return {i % columns, i / columns};
        if (i == 0) return {0, 0};
        if (i <= beside()) return {2 + (i - 1) % (columns - 2), (i - 1) / (columns - 2)};
        const int rest = i - 1 - beside();
        return {rest % columns, 2 + rest / columns};
    }
    int at(int column, int row) const {
        if (!large) return row * columns + column;
        if (row < 2) return column < 2 ? 0 : 1 + row * (columns - 2) + column - 2;
        return 1 + beside() + (row - 2) * columns + column;
    }
    int rows(int count) const { return count <= 0 ? 0 : std::max(large ? 2 : 1, cell(count - 1).second + 1); }
    float content(int count) const { const int n = rows(count); return n ? static_cast<float>(n) * (height + gap) - gap : 0; }
    Rect rect(int i, float scroll = 0) const {
        const auto [column, row] = cell(i);
        const float x = left + static_cast<float>(column) * (cardWidth() + gap), y = top + static_cast<float>(row) * (height + gap) - scroll;
        const float span = large && i == 0 ? 2.0f : 1.0f;
        return {x, y, x + cardWidth() * span + gap * (span - 1), y + height * span + gap * (span - 1)};
    }
    // Where an arrow leads: -1 above the first row, `from` where there is nothing.
    int move(int from, int dx, int dy, int count) const {
        const auto [column, row] = cell(from);
        const int span = large && from == 0 ? 2 : 1;
        if (dy < 0) return row == 0 ? -1 : at(column, row - 1);
        if (dy > 0) return row + span >= rows(count) ? from : std::min(at(column, row + span), count - 1);
        const int to = dx < 0 ? column - 1 : column + span;
        if (!dx || to < 0 || to >= columns) return from;
        const int next = at(to, row);
        return next < count ? next : from;
    }
};

struct State {
    int section = static_cast<int>(Section::owned), focus = -1; // -1 tabs, -2 back, -3 refresh, -4 chips; >=0 a card.
    float scroll = 0;
    bool loading = false;
    glance::Feed feed;
    std::vector<float> chip_widths; // As the renderer measured them (measureGlance).
    float measured_width = 0;
    int hover = -100, direction = 1;
    float content_age = 1;
    Spring scroll_motion, tab_motion;
    Spring back_focus, refresh_focus, tab_focus;
    std::vector<Spring> emphasis;
    SpringBox focus_box;
    bool motion_valid = false, focus_valid = false;
    bool calendar() const { return section == static_cast<int>(Section::upcoming); }
    int count() const { return static_cast<int>(feed.items.size()); }
    int chip() const {
        for (size_t i = 0; i < feed.chips.size(); ++i) if (feed.chips[i].key == feed.chip) return static_cast<int>(i);
        return feed.chips.empty() ? -1 : 0;
    }
    float drawScroll() const { return motion_valid ? scroll_motion.value : scroll; }
    float weight(size_t i) const { return motion_valid && i < emphasis.size() ? emphasis[i].value : focus == static_cast<int>(i) ? 1.0f : 0.0f; }
    float appearance(size_t index) const { return ease((content_age - 0.025f*static_cast<float>(index % 4)) / 0.32f); }
    void revealContent() { content_age = 0; focus_valid = false; }
    bool step(float dt, float width, float height, bool animated);
};
// The chips in one row; when they are wider than it, the chosen one stays in sight.
inline Rect chipRect(const State& state, int i, float left, float right, float top, float height) {
    constexpr float gap = 8;
    float x = 0, total = -gap, chosen = 0;
    for (int n = 0; n < static_cast<int>(state.chip_widths.size()); ++n) {
        const float w = state.chip_widths[static_cast<size_t>(n)];
        if (n < i) x += w + gap;
        if (n < state.chip()) chosen += w + gap;
        else if (n == state.chip()) chosen += w * 0.5f;
        total += w + gap;
    }
    const float room = right - left, shift = std::clamp(chosen - room * 0.5f, 0.0f, std::max(0.0f, total - room));
    const float w = i >= 0 && i < static_cast<int>(state.chip_widths.size()) ? state.chip_widths[static_cast<size_t>(i)] : 0;
    return {left + x - shift, top, left + x - shift + w, top + height};
}
// Glance's shortcut on the default home: atop the right column, or right under the companion's
// tile while she is on (companion_ui::glance_top).
inline constexpr float shortcut_top = 42, shortcut_height = 150;
inline Rect shortcut(float width, float hover = 0, float top = shortcut_top) {
    return {width - 356 - hover*3, top - hover*4, width - 56 + hover*3, top + shortcut_height};
}
// Tryb TV's page. The desktop window lays the same grid in its sheet (Renderer::drawDesktopGlance).
struct Layout {
    float width, height;
    static constexpr float left = 56;
    float bottom() const { return height - 62; }
    Rect back() const { return {left, 38, left + 54, 92}; }
    Rect refresh() const { return {width - left - 54, 38, width - left, 92}; }
    Rect tabPosition(float i) const {
        const float w = (width - 2 * left - (glance::section_count-1)*10) / glance::section_count;
        return {left + i * (w + 10), 116, left + i * (w + 10) + w, 162};
    }
    Rect tab(int section) const { return tabPosition(static_cast<float>(tabIndex(section))); }
    Rect chip(int i, const State& state) const { return chipRect(state, i, left, width - left, 178, 38); }
    Grid grid(const State& state) const {
        Grid grid{.left = left, .top = state.feed.chips.empty() ? 184.0f : 236.0f, .width = width - 2 * left, .columns = width >= 1500 ? 4 : width >= 1100 ? 3 : 2};
        grid.height = std::round(grid.cardWidth() * 0.47f) + 102;
        grid.large = !state.calendar() && grid.columns > 2 && state.count() > (grid.columns - 2) * 2;
        return grid;
    }
    Rect card(int i, float scroll, const State& state) const { return grid(state).rect(i, scroll); }
    Rect visualCard(int i, const State& state) const {
        auto r = card(i,state.drawScroll(),state);
        const float entering = 1-state.appearance(static_cast<size_t>(i));
        const float dx = entering*static_cast<float>(state.direction)*18, dy = entering*12;
        r.left += dx; r.right += dx; r.top += dy; r.bottom += dy;
        return r;
    }
    float reveal(int i, float scroll, const State& state) const {
        if (i < 0) return 0;
        const auto cards = grid(state);
        const auto r = cards.rect(i, scroll);
        if (r.bottom > bottom()) scroll += r.bottom - bottom();
        if (r.top < cards.top) scroll -= cards.top - r.top;
        return std::clamp(scroll, 0.0f, std::max(0.0f, cards.top + cards.content(state.count()) - bottom()));
    }
    // A card, or -2 back, -3 refresh, -10-section a tab, -20-i a chip, -100 nothing.
    int hit(float x, float y, const State& state) const {
        if (back().contains(x,y)) return -2;
        if (refresh().contains(x,y)) return -3;
        for (int i = 0; i < glance::section_count; ++i) if (tab(i).contains(x,y)) return -10-i;
        if (x >= left && x <= width - left)
            for (int i = 0; i < static_cast<int>(state.chip_widths.size()); ++i) if (chip(i, state).contains(x,y)) return -20-i;
        if (y >= grid(state).top && y <= bottom())
            for (int i = 0; i < state.count(); ++i)
                if (state.appearance(static_cast<size_t>(i)) > 0.1f && visualCard(i,state).contains(x,y)) return i;
        return -100;
    }
};

inline bool State::step(float dt, float width, float height, bool animated) {
    const Layout layout{width,height};
    bool moving = loading;
    if (animated && content_age < 1) { content_age = std::min(1.0f,content_age+dt); moving = true; }
    if (!animated) content_age = 1;
    const auto advance = [&](Spring& value,float target) {
        if (!motion_valid || !animated) value.snap(target);
        else value.step(target,dt,spring::glide.omega,spring::glide.zeta);
        if (!value.settled(target,0.002f)) moving = true; else value.snap(target);
    };
    advance(scroll_motion,scroll); advance(tab_motion,static_cast<float>(tabIndex(section)));
    advance(back_focus,focus == -2 ? 1.0f : 0.0f);
    advance(refresh_focus,focus == -3 ? 1.0f : 0.0f);
    advance(tab_focus,focus == -1 ? 1.0f : 0.0f);
    emphasis.resize(feed.items.size());
    for (size_t i = 0; i < emphasis.size(); ++i)
        advance(emphasis[i],focus == static_cast<int>(i) ? 1.0f : hover == static_cast<int>(i) ? 0.45f : 0.0f);
    if (focus >= 0 && focus < count()) {
        // Follow the row in content coordinates. Scrolling is applied exactly once when drawing.
        const auto r = layout.card(focus,0,*this);
        if (!focus_valid || !animated) focus_box.snap(r.left,r.top,r.right,r.bottom);
        else focus_box.step(r.left,r.top,r.right,r.bottom,dt,spring::glide);
        if (!focus_box.settled(r.left,r.top,r.right,r.bottom)) moving = true;
        focus_valid = true;
    } else focus_valid = false;
    motion_valid = true;
    return moving;
}
}
