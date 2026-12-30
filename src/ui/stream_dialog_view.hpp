#pragma once
// Moonlight streaming confirmation + expandable streaming settings dialog
// (src/app/moonlight_stream.cpp, src/ui/stream_dialog_renderer.cpp).
// Pure state + geometry shared between drawing, keyboard/pad navigation and pointer hit-testing.
#include "../platform/moonlight.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace stream_dialog_ui {
using settings_ui::Rect;

enum class Item {
    stream_now = 0,
    toggle_settings = 1,
    cancel = 2,
    row_host = 3,
    row_app = 4,
    row_resolution = 5,
    row_fps = 6,
    row_bitrate = 7,
    row_codec = 8,
    row_audio = 9,
    row_display = 10,
    row_hdr = 11,
    row_audio_on_host = 12,
    row_virtual_display = 13,
    row_remember_game = 14,
    row_wol = 15,
};

struct RowInfo {
    Item item;
    std::wstring label;
    std::wstring value;
    bool toggle = false;
    bool checked = false;
    bool action = false;
};

struct State {
    bool open = false;
    bool expanded = false;
    bool remember_for_game = true;
    bool has_wol = false;
    bool client_found = false;
    bool game_on_host = false;
    bool sync_available = false;
    std::string game_key;
    std::wstring game_name;
    std::wstring host_address;
    std::wstring app_name;
    std::wstring client_note;
    std::wstring status_note;
    moonlight::StreamSettings settings;
    int focus = 0; // Index into items()
    int hover = -1;
    float scroll = 0;
};

struct Layout {
    float width = 1600, height = 900;
    bool expanded = false;
    int row_count = 0;
    float scroll = 0;

    static constexpr float pad = 28;
    static constexpr float btn_h = 46;
    static constexpr float row_h = 44;
    static constexpr float row_gap = 6;
    static constexpr float header_h = 112;
    static constexpr float footer_h = 74;

    float panelWidth() const { return std::min(expanded ? 740.0f : 640.0f, width - 64.0f); }

    float rowsContentHeight() const {
        if (!expanded || row_count <= 0) return 0;
        return static_cast<float>(row_count) * row_h + static_cast<float>(std::max(0, row_count - 1)) * row_gap;
    }

    float maxPanelHeight() const { return std::min(height - 72.0f, expanded ? 680.0f : 270.0f); }

    float panelHeight() const {
        const float raw = header_h + (expanded ? rowsContentHeight() + 20.0f : 12.0f) + footer_h;
        return std::min(raw, maxPanelHeight());
    }

    Rect panel() const {
        const float w = panelWidth(), h = panelHeight();
        const float x = (width - w) * 0.5f, y = (height - h) * 0.5f;
        return {x, y, x + w, y + h};
    }

    Rect listArea() const {
        const auto p = panel();
        return {p.left + pad, p.top + header_h, p.right - pad, p.bottom - footer_h - 8.0f};
    }

    float maxScroll() const {
        if (!expanded) return 0;
        const auto area = listArea();
        return std::max(0.0f, rowsContentHeight() - (area.bottom - area.top));
    }

    Rect rowRect(int row_index) const {
        const auto area = listArea();
        const float y = area.top + static_cast<float>(row_index) * (row_h + row_gap) - scroll;
        return {area.left, y, area.right, y + row_h};
    }

    // Bottom buttons: [Streamuj teraz] [Ustawienia ▾/▴] [Anuluj]
    Rect button(int index) const {
        const auto p = panel();
        const float y = p.bottom - pad - btn_h;
        const float inner = p.right - p.left - 2 * pad;
        const float gap = 10.0f;
        const float w_cancel = 108.0f;
        const float w_settings = std::min(268.0f, inner * 0.46f);
        const float w_stream = std::max(150.0f, inner - w_settings - w_cancel - 2 * gap);
        if (index == 0) return {p.left + pad, y, p.left + pad + w_stream, y + btn_h};
        if (index == 1) return {p.left + pad + w_stream + gap, y, p.left + pad + w_stream + gap + w_settings, y + btn_h};
        return {p.right - pad - w_cancel, y, p.right - pad, y + btn_h};
    }

    // Focusable order:
    // 0 = Streamuj teraz, 1 = Ustawienia streamingu, 2 = Anuluj, 3..3+row_count-1 = settings rows (when expanded)
    int hit(float x, float y) const {
        for (int i = 0; i < 3; ++i)
            if (button(i).contains(x, y)) return i;
        if (expanded && listArea().contains(x, y)) {
            for (int i = 0; i < row_count; ++i)
                if (rowRect(i).contains(x, y)) return 3 + i;
        }
        return -1;
    }

    float revealRow(int row_index, float cur_scroll) const {
        if (!expanded || row_index < 0 || row_index >= row_count) return 0;
        const auto area = listArea();
        const float top = static_cast<float>(row_index) * (row_h + row_gap);
        const float bot = top + row_h;
        const float view = area.bottom - area.top;
        if (top < cur_scroll) cur_scroll = top;
        else if (bot > cur_scroll + view) cur_scroll = bot - view;
        return std::clamp(cur_scroll, 0.0f, maxScroll());
    }
};

} // namespace stream_dialog_ui
