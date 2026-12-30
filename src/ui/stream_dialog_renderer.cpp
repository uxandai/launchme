// Moonlight streaming confirmation & expandable settings dialog renderer.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "stream_dialog_view.hpp"
#include "desktop_view.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;

void Renderer::drawStreamDialog() {
    if (!context_->stream_dialog || !context_->stream_dialog->open) return;
    const auto& st = *context_->stream_dialog;
    const auto& rows = context_->stream_dialog_rows;
    const int row_count = st.expanded ? static_cast<int>(rows.size()) : 0;
    const stream_dialog_ui::Layout layout{viewport_.width, viewport_.height, st.expanded, row_count, st.scroll};
    const auto p = layout.panel();
    const float w = viewport_.width, h = viewport_.height;

    // Dim backdrop.
    brush(color(0, 0, 0, 0.72f));
    target_->FillRectangle(D2D1::RectF(0, 0, w, h), solid_.Get());

    // Frosted card surface.
    const auto pbox = box(p);
    tvModalShadow(pbox, 20, 1.0f);
    brush(D2D1::ColorF(0.085f, 0.095f, 0.12f, 0.96f));
    target_->FillRoundedRectangle(corners::rect(pbox, 20, 20), solid_.Get());
    brush(D2D1::ColorF(1, 1, 1, 0.14f));
    target_->DrawRoundedRectangle(corners::rect(pbox, 20, 20), solid_.Get(), 1.2f);

    // Header: Moonlight brand badge + Title + Summary line.
    const float left = p.left + stream_dialog_ui::Layout::pad;
    const float inner = p.right - p.left - 2 * stream_dialog_ui::Layout::pad;
    drawAppMark("moonlight", D2D1::RectF(left, p.top + 24, left + 28, p.top + 52), 7.0f);
    textLine(tr(L"Streamuj przez Moonlight"), left + 38, p.top + 38, inner - 38, category_font_.Get(), color(1, 1, 1));
    textLine(st.game_name, left, p.top + 68, inner, menu_font_.Get(), color(0.92f, 0.94f, 0.98f));

    std::wstring sub;
    if (!st.host_address.empty()) sub = st.host_address + L"  ·  ";
    else sub = std::wstring(tr(L"Brak hosta")) + L"  ·  ";
    sub += moonlight::summaryLabel(st.settings);
    if (!st.status_note.empty()) sub = st.status_note;
    const auto sub_color = st.host_address.empty() || !st.client_found
        ? D2D1::ColorF(1.0f, 0.72f, 0.42f, 0.95f)
        : color(0.68f, 0.73f, 0.80f);
    textLine(sub, left, p.top + 94, inner, settings_body_font_.Get(), sub_color);

    // Expandable settings rows.
    if (st.expanded && row_count > 0) {
        const auto area = layout.listArea();
        target_->PushAxisAlignedClip(box(area), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int i = 0; i < row_count; ++i) {
            const auto r = layout.rowRect(i);
            if (r.bottom < area.top - 4 || r.top > area.bottom + 4) continue;
            const auto& row = rows[static_cast<size_t>(i)];
            const bool focused = st.focus == 3 + i;
            const bool hovered = st.hover == 3 + i;
            const auto rbox = box(r);
            brush(focused ? uiAccent(0.24f) : hovered ? color(1, 1, 1, 0.09f) : color(1, 1, 1, 0.045f));
            target_->FillRoundedRectangle(corners::rect(rbox, 10, 10), solid_.Get());
            if (focused) {
                brush(uiAccent(0.92f));
                target_->DrawRoundedRectangle(corners::rect(rbox, 10, 10), solid_.Get(), 1.6f);
            }
            const float cy = (r.top + r.bottom) * 0.5f;
            const float rw = r.right - r.left;
            textLine(row.label, r.left + 14, cy, rw * 0.55f, settings_body_font_.Get(), color(0.95f, 0.96f, 0.99f));
            if (row.toggle) {
                // Pill switch on the right.
                const float sw = 42.0f, sh = 22.0f;
                const auto track = D2D1::RectF(r.right - 14 - sw, cy - sh * 0.5f, r.right - 14, cy + sh * 0.5f);
                brush(row.checked ? uiAccent(0.95f) : color(1, 1, 1, 0.18f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(track, sh * 0.5f, sh * 0.5f), solid_.Get());
                const float kx = row.checked ? track.right - sh * 0.5f : track.left + sh * 0.5f;
                brush(row.checked ? inkOn(uiAccent()) : color(1, 1, 1));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), 8.0f, 8.0f), solid_.Get());
            } else {
                const auto val_color = row.action ? uiAccent() : color(0.80f, 0.85f, 0.92f);
                textLine(row.value, r.left + rw * 0.52f, cy, rw * 0.48f - 14, settings_body_font_.Get(), val_color, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }
        target_->PopAxisAlignedClip();
    }

    // Bottom buttons: Streamuj teraz | Ustawienia streamingu ▾/▴ | Anuluj
    const std::wstring labels[3] = {
        tr(L"Streamuj teraz"),
        st.expanded ? (std::wstring(tr(L"Ustawienia streamingu")) + L" ▴")
                    : (std::wstring(tr(L"Ustawienia streamingu")) + L" ▾"),
        tr(L"Anuluj")
    };
    const auto accent = uiAccent();
    for (int i = 0; i < 3; ++i) {
        const auto br = layout.button(i);
        const auto bbox = box(br);
        const bool focused = st.focus == i;
        const bool hovered = st.hover == i;
        const bool primary = i == 0;
        const D2D1_COLOR_F fill = focused
            ? (primary ? accent : color(0.95f, 0.96f, 0.98f))
            : primary
                ? uiAccent(hovered ? 0.92f : 0.80f)
                : color(1, 1, 1, hovered ? 0.16f : 0.09f);
        brush(fill);
        target_->FillRoundedRectangle(corners::rect(bbox, 12, 12), solid_.Get());
        if (focused) {
            brush(color(1, 1, 1, 0.88f));
            target_->DrawRoundedRectangle(corners::rect(bbox, 12, 12), solid_.Get(), 1.8f);
        }
        const auto ink = (primary || focused) ? inkOn(fill) : color(0.95f, 0.96f, 0.98f);
        textLine(labels[i], br.left + 8, (br.top + br.bottom) * 0.5f, br.right - br.left - 16, menu_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}
