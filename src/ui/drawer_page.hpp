#pragma once
// A page inside the right drawer, over its widgets: Zasilanie (the battery, the power mode, the TDP) and Sieć (Wi-Fi
// and Bluetooth). Opened from their tiles, on the home and over a game; Back returns to the widgets. A page is a
// column of rows, each either only shown or with one thing to change by A, or by Left and Right. Pure geometry and
// state: the launcher (src/app/drawer_page.cpp), the renderer (drawer_page_renderer.cpp) and the tests share it.
#include "friends_layout.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace drawer_page {
using friends_layout::Rect;
enum class Page { none, power, network, game, screenshots, audio, controllers, music, achievements };
// battery: the charge, large; choice: several beside each other, one chosen; slider: a number; toggle; action: opens
// something; note: a sentence under the rows.
// game: a game's cover, name and how long it has been played; readouts: numbers side by side; pictures: two
// screenshots; pick: one of several things below each other, a check at the chosen one; tools: buttons side by side,
// each acting at once; progress: value of maximum as a bar; achievement: its name, what it takes and how many have it.
enum class Kind { battery, choice, slider, toggle, action, note, game, readouts, pictures, pick, player, tools, progress, achievement };
enum class Id { battery, mode, limit, watts, remember, system, wifi, bluetooth, pair, note, game, resume, close, readouts, fps, fps_limit, volume, mute, output, input, controller, shots, more, suspend, capture, clip, player, music_volume, soundtrack, track, tools, achievements, achievement, manual, fullscreen_fix, fullscreen_restore, scaling };
struct Row {
    Id id = Id::note;
    Kind kind = Kind::note;
    std::wstring title, text;          // text: under the title, smaller.
    std::wstring key;                  // Which of several rows of one id this is: an output, a pad.
    std::vector<std::wstring> options; // choice; tools: their words; game: one more line.
    std::vector<wchar_t> icons;        // tools.
    std::vector<Id> actions;           // tools: what each does.
    int chosen = -1;
    int value = 0, minimum = 0, maximum = 0; // slider; battery: percent in value.
    bool on = false, enabled = true;
    int lines = 1;  // toggle, note: how many the text takes.
    std::wstring unit = L" W"; // slider: after its numbers.
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> images; // game: the cover; pictures: both.
    wchar_t icon = 0;
    bool danger = false;
    int level = -1; // Sieć: the signal's strength in percent, drawn as arcs; -1: a plain picture of the row's thing.
};
inline bool focusable(const Row& row) { return row.enabled && row.kind != Kind::battery && row.kind != Kind::note && row.kind != Kind::game && row.kind != Kind::readouts; }

inline constexpr float margin = 24, top = 104, gap = 10, padding = 18, foot = 96; // foot: the hints' bar stands there.
inline float height(const Row& row) {
    switch (row.kind) {
    case Kind::player: return 208;
    case Kind::battery: return 132;
    case Kind::choice: return 112;
    case Kind::slider: return 96;
    case Kind::toggle: return row.text.empty() ? 64.0f : 58.0f + 20.0f * static_cast<float>(row.lines);
    case Kind::action: return row.text.empty() ? 60.0f : 78.0f;
    case Kind::game: return 104;
    case Kind::readouts: return 76;
    case Kind::tools: return 88;
    case Kind::progress: return 92;
    case Kind::achievement: return row.text.empty() ? 58.0f : 88.0f;
    case Kind::pictures: return 118;
    case Kind::pick: return row.text.empty() ? 58.0f : 70.0f;
    case Kind::note: return std::max(66.0f, 12.0f + 21.0f * static_cast<float>(row.lines));
    default: return 66;
    }
}

struct State {
    Page page = Page::none;
    std::vector<Row> rows;
    int focus = -1; // -1: Back.
    float scroll = 0;
    explicit operator bool() const { return page != Page::none; }
    const Row* focused() const { return focus >= 0 && focus < static_cast<int>(rows.size()) ? &rows[static_cast<size_t>(focus)] : nullptr; }
    // The first row that can be changed, else Back.
    void reset() {
        const auto first = std::find_if(rows.begin(), rows.end(), focusable);
        focus = first == rows.end() ? -1 : static_cast<int>(first - rows.begin());
    }
    // New rows of the same page: the focus stays on its row, or goes to the one above that is still there.
    void rebuild(std::vector<Row> next) {
        const auto* row = focused();
        const auto id = row ? row->id : Id::note;
        const auto key = row ? row->key : std::wstring{};
        const bool back = focus < 0;
        rows = std::move(next);
        if (back) return;
        const auto same = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.id == id && r.key == key && focusable(r); });
        if (same != rows.end()) { focus = static_cast<int>(same - rows.begin()); return; }
        focus = std::min(focus - 1, static_cast<int>(rows.size()) - 1);
        while (focus >= 0 && !focusable(rows[static_cast<size_t>(focus)])) --focus;
        if (focus < 0) reset();
    }
    // Up or down; false at the ends.
    bool move(int by) {
        for (int next = focus + by; next >= -1 && next < static_cast<int>(rows.size()); next += by) {
            if (next >= 0 && !focusable(rows[static_cast<size_t>(next)])) continue;
            focus = next;
            return true;
        }
        return false;
    }
};

struct Layout {
    const State& state;
    float left = 0, screen = 900; // The drawer's left edge; the screen's height.
    static Rect back(float drawer_left) { return friends_layout::listBack(drawer_left); }
    float bottom() const {
        float y = top;
        for (const auto& row : state.rows) y += height(row) + gap;
        return y - (state.rows.empty() ? 0 : gap);
    }
    float maxScroll() const { return std::max(0.0f, bottom() - screen + foot); }
    Rect row(int index) const {
        float y = top - std::clamp(state.scroll, 0.0f, maxScroll());
        for (int i = 0; i < index && i < static_cast<int>(state.rows.size()); ++i) y += height(state.rows[static_cast<size_t>(i)]) + gap;
        const float h = index >= 0 && index < static_cast<int>(state.rows.size()) ? height(state.rows[static_cast<size_t>(index)]) : 0;
        return {left + margin, y, left + friends_layout::drawer_width - margin, y + h};
    }
    static Rect playerButton(Rect card, int index, int count = 4) {
        constexpr float size = 40.0f, gap = 14.0f;
        const float total = static_cast<float>(count) * size + static_cast<float>(count - 1) * gap;
        const float x = (card.left + card.right - total) * 0.5f + static_cast<float>(index) * (size + gap);
        const float bottom = card.bottom - 14.0f;
        return {x, bottom - size, x + size, bottom};
    }
    static Rect playerSeekBar(Rect card) {
        return {card.left + padding, card.bottom - 76.0f, card.right - padding, card.bottom - 62.0f};
    }
    Rect option(int index, int at) const { // choice: its pills along the row's foot.
        const auto r = row(index);
        const auto count = static_cast<float>(std::max<size_t>(1, state.rows[static_cast<size_t>(index)].options.size()));
        const float inner = r.right - r.left - 2 * padding + 8, width = inner / count, x = r.left + padding - 4 + width * static_cast<float>(at);
        return {x, r.bottom - 54, x + width, r.bottom - 14};
    }
    static Rect tool(Rect row, int at, int count) { // tools: one of its buttons.
        constexpr float between = 10;
        const float w = (row.right - row.left - between * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count)), x = row.left + static_cast<float>(at) * (w + between);
        return {x, row.top, x + w, row.bottom};
    }
    Rect track(int index) const {
        const auto r = row(index);
        return {r.left + padding, r.bottom - 42, r.right - padding, r.bottom - 14};
    }
    // The value under a pointer on the slider's track.
    int valueAt(int index, float x) const {
        const auto t = track(index);
        const auto& r = state.rows[static_cast<size_t>(index)];
        const float share = std::clamp((x - t.left) / std::max(1.0f, t.right - t.left), 0.0f, 1.0f);
        return r.minimum + static_cast<int>(std::lround(share * static_cast<float>(r.maximum - r.minimum)));
    }
    int hit(float x, float y) const { // -1: Back; -2: nothing.
        if (back(left).contains(x, y)) return -1;
        if (y < top - 8) return -2;
        float at = top - std::clamp(state.scroll, 0.0f, maxScroll());
        for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
            const auto& item = state.rows[static_cast<size_t>(i)];
            if (y < at) break;
            if (y <= at + height(item)) return focusable(item) && row(i).contains(x, y) ? i : -2;
            at += height(item) + gap;
        }
        return -2;
    }
    // The scroll that shows the focused row whole; the first ones with what stands above them.
    float ensureVisible() const {
        if (state.focus <= 0) return 0;
        float scroll = std::clamp(state.scroll, 0.0f, maxScroll());
        const auto r = row(state.focus);
        if (r.top < top) scroll -= top - r.top;
        else if (r.bottom > screen - foot) scroll += r.bottom - (screen - foot);
        return std::clamp(scroll, 0.0f, maxScroll());
    }
};
}
