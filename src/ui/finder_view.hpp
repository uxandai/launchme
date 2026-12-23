#pragma once
// Szukaj (1.2.0): one search over everything, with what can be done with each thing found. A field, the groups as
// chips, the list, and beside it the focused thing with its actions. Pure state and geometry: the launcher, the
// renderer and the tests share it.
#include "settings_view.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace finder {
using settings_ui::Rect;
using Picture = std::shared_ptr<const std::vector<uint8_t>>;
struct Action { std::wstring title; wchar_t icon = 0; bool on = false; };
struct Row {
    std::wstring title, text; // text: right under the title.
    std::wstring kind;        // What it is, when not a game: Kolekcja, Ustawienie, Znajomy…
    wchar_t icon = 0;         // Without a picture.
    Picture picture;          // A cover (2:3).
    bool round = false;       // A face.
};
struct Group { std::wstring title; int count = 0; };
struct Preview { std::wstring title, facts, text; Picture picture, logo; std::vector<Action> actions; };
struct State {
    std::wstring query, placeholder;
    std::vector<Group> groups;
    int group = 0;
    std::vector<Row> rows;
    int focus = 0;         // The row; -1: the field.
    int action = -1;       // >= 0: the focus is on the preview's actions.
    float scroll = 0;
    Preview preview;
    std::vector<std::wstring> recent; // Shown while nothing is typed.
};
struct Layout {
    float width = 1600, height = 900;
    static constexpr float margin = 57, row_height = 84, row_gap = 8, foot = 84;
    bool wide() const { return width >= 1180; } // Room for the preview.
    float previewWidth() const { return std::clamp(width * 0.36f, 420.0f, 640.0f); }
    Rect back() const { return {margin, 40, margin + 44, 84}; }
    Rect field() const { return {margin + 62, 34, width - margin, 90}; }
    float listTop() const { return 168; }
    float listBottom() const { return height - foot; }
    float listRight() const { return wide() ? width - margin - previewWidth() - 32 : width - margin; }
    Rect row(int index, float scroll) const {
        const float y = listTop() + static_cast<float>(index) * (row_height + row_gap) - scroll;
        return {margin, y, listRight(), y + row_height};
    }
    Rect preview() const { return {width - margin - previewWidth(), listTop(), width - margin, listBottom()}; }
    Rect picture() const { const auto p = preview(); return {p.left, p.top, p.right, p.top + (p.right - p.left) * 9.0f / 16.0f}; }
    // The actions under the picture: two in a row, as many rows as they need, from the foot up.
    Rect action(int index, int count) const {
        const auto p = preview();
        constexpr float h = 54, gap = 10, pad = 20;
        const float w = (p.right - p.left - 2 * pad - gap) * 0.5f;
        const int rows = (count + 1) / 2;
        const float x = p.left + pad + static_cast<float>(index % 2) * (w + gap), y = p.bottom - pad - static_cast<float>(rows - index / 2) * (h + gap) + gap;
        return {x, y, x + w, y + h};
    }
    int hitRow(float x, float y, int count, float scroll) const {
        if (y < listTop() || y > listBottom()) return -1;
        for (int i = 0; i < count; ++i) if (row(i, scroll).contains(x, y)) return i;
        return -1;
    }
    int hitAction(float x, float y, int count) const {
        for (int i = 0; wide() && i < count; ++i) if (action(i, count).contains(x, y)) return i;
        return -1;
    }
};
}
