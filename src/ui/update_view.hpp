#pragma once
// Co nowego (src/app/updates.cpp, src/ui/update_renderer.cpp): after an update's restart, the new
// version's changes once, over whatever screen opened (Tryb TV or the desktop window's compact
// canvas), and before it, with Aktualizuj and Później. Text scrolls; OK, Enter, Esc, A or B close it. The same window shows other long help
// (Launcher::openInfoSheet: its own title, subtitle and button, e.g. custom sound sets): its button,
// Enter or A run the action, Esc or B only close it.
#include "../model/release_notes.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace update_ui {
struct WhatsNew {
    bool open = false;
    std::wstring version, text;
    std::wstring title, subtitle, button; // An info sheet's own; empty: Co nowego's.
    release_notes::Notes notes;    // A release's changes in sections; empty: `text` as it is.
    std::wstring second;           // Another button beside the first, which only closes: "Później".
    int focus = 0;                 // 0 the first button, 1 the second.
    float scroll = 0, content = 0, shown = 0; // The text's height and its window's, as drawn last (Renderer).
    float range() const { return std::max(0.0f, content - shown); }
};
struct WhatsNewLayout {
    float width, height;
    settings_ui::Rect panel() const {
        const float w = std::min(820.0f, width - 120), h = std::min(640.0f, height - 120);
        const float left = std::round((width - w) * 0.5f), top = std::round((height - h) * 0.5f);
        return {left, top, left + w, top + h};
    }
    settings_ui::Rect text() const { const auto p = panel(); return {p.left + 44, p.top + 136, p.right - 44, p.bottom - 104}; }
    settings_ui::Rect ok() const { const auto p = panel(); return {p.right - 44 - 180, p.bottom - 80, p.right - 44, p.bottom - 28}; }
    settings_ui::Rect second() const { const auto r = ok(); return {r.left - 12 - 180, r.top, r.left - 12, r.bottom}; }
};
}
