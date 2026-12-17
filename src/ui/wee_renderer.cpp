// Wee home layout (src/ui/wee_layout.hpp, src/app/wee.cpp): a light, softly lined page of rounded
// channels, the focused one a little larger in a blue ring with its name in a bubble; the curved bar
// below holds the two round buttons, the clock sits in its dip.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "wee_layout.hpp"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

namespace {
D2D1_COLOR_F rgb(uint32_t value, float alpha = 1) {
    return D2D1::ColorF(((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, (value & 255) / 255.0f, alpha);
}
}

void Renderer::drawWeeChannel(size_t index, D2D1_RECT_F rect, float alpha) {
    const float h = rect.bottom - rect.top, radius = h * 0.15f;
    // A soft shadow, the white body and its grey rim.
    brush(D2D1::ColorF(0.1f, 0.14f, 0.2f, 0.07f * alpha));
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rect.left + 1, rect.top + 4, rect.right + 1, rect.bottom + 5), radius, radius), solid_.Get());
    brush(rgb(0xFDFDFD, alpha));
    target_->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), solid_.Get());
    brush(rgb(0xC3C9CF, alpha));
    target_->DrawRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), solid_.Get(), 2);
    if (index >= cards_->size()) return; // An empty channel.
    const auto& card = (*cards_)[index];
    const auto& game = card.game;
    const float inset = std::max(4.0f, h * 0.03f), inner_radius = radius - inset * 0.7f;
    const auto inner = D2D1::RectF(rect.left + inset, rect.top + inset, rect.right - inset, rect.bottom - inset);
    const auto inner_shape = D2D1::RoundedRect(inner, inner_radius, inner_radius);
    if (!isGame(game)) {
        // The launcher's own tiles ("Wszystkie", Glance…): their icon on a blue channel, the name below it.
        brush(rgb(wee_layout::accent, alpha));
        target_->FillRoundedRectangle(inner_shape, solid_.Get());
        brush(D2D1::ColorF(1, 1, 1, 0.14f * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(inner.left, inner.top, inner.right, (inner.top + inner.bottom) * 0.5f), inner_radius, inner_radius), solid_.Get());
        const float side = h * 0.5f;
        D2D1_MATRIX_3X2_F transform{};
        target_->GetTransform(&transform);
        drawXmbTileIcon(card, index, (rect.left + rect.right - side) * 0.5f, rect.top + h * 0.12f, side, alpha);
        target_->SetTransform(transform);
        if (index != selected_) // The focused one's name is in its bubble.
            textLine(game.name, inner.left + 12, inner.bottom - h * 0.16f, inner.right - inner.left - 24, button_font_.Get(), D2D1::ColorF(1, 1, 1, alpha),
                     DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    const bool gray_art = !game.installed && game.kind != GameKind::catalog;
    auto* wide = index < posters_.size() && posters_[index].bitmap ? &posters_[index] : nullptr;
    auto* cover = index < covers_.size() && covers_[index].bitmap ? &covers_[index] : nullptr;
    if (wide) fillImage(*wide, inner, inner_radius, alpha * reveal(*wide), gray_art);
    else if (cover) {
        // A square cover in a wide channel: its own colour around it.
        auto tone = cover->accent;
        tone.a = alpha;
        brush(tone);
        target_->FillRoundedRectangle(inner_shape, solid_.Get());
        fillImage(*cover, inner, inner_radius, alpha * reveal(*cover), gray_art, nullptr, true);
    } else {
        brush(rgb(0xE4E8EC, alpha));
        target_->FillRoundedRectangle(inner_shape, solid_.Get());
        textLine(game.name, inner.left + 16, (inner.top + inner.bottom) * 0.5f, inner.right - inner.left - 32, menu_font_.Get(), rgb(0x5A6470, alpha),
                 DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    // In play, paused or installing: a small blue tag in the corner (and the installation's progress).
    const auto session = sessionOf(game);
    std::wstring tag = session == SessionState::running ? std::wstring(tr(L"W grze")) :
                       session == SessionState::frozen ? std::wstring(tr(L"Wstrzymana")) :
                       game.installation.active() ? installationText(game.installation) : std::wstring();
    if (!tag.empty()) {
        const float tw = std::min(textAdvance(tag, label_font_.Get()) + 24, inner.right - inner.left - 16);
        const auto pill = D2D1::RectF(inner.left + 8, inner.top + 8, inner.left + 8 + tw, inner.top + 34);
        brush(rgb(wee_layout::accent, 0.95f * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(pill, 13, 13), solid_.Get());
        textLine(tag, pill.left + 12, (pill.top + pill.bottom) * 0.5f, tw - 24, label_font_.Get(), D2D1::ColorF(1, 1, 1, alpha));
    }
    if (game.installation.active()) if (const auto percent = game.installation.percent()) {
        const float y = inner.bottom - 12, left = inner.left + 14, right = inner.right - 14;
        brush(D2D1::ColorF(1, 1, 1, 0.75f * alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, y - 4, right, y + 4), 4, 4), solid_.Get());
        brush(rgb(wee_layout::accent, alpha));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, y - 4, left + (right - left) * *percent / 100.0f, y + 4), 4, 4), solid_.Get());
    }
}

void Renderer::drawWee() {
    if (!context_->wee_view) return;
    const auto& v = *context_->wee_view;
    const float width = viewport_.width, height = viewport_.height;
    const auto accent = rgb(wee_layout::accent);

    // The page: near-white with faint lines.
    brush(rgb(0xF1F2F4));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    beginScreenForeground();
    brush(D2D1::ColorF(0.55f, 0.6f, 0.66f, 0.07f));
    for (float y = 3; y < height; y += 6) target_->FillRectangle(D2D1::RectF(0, y, width, y + 1.5f), solid_.Get());

    const size_t count = cards_->size();
    const bool empty = scanning_ || !count;
    // The channels of the page shown and, while sliding, of its neighbour.
    const float focus_alpha = 1.0f - smoothFade(context_->quick_progress);
    const auto first_page = static_cast<size_t>(std::max(0.0f, std::floor(v.page)));
    for (size_t page = first_page; page <= first_page + 1 && page < v.pages; ++page)
        for (size_t slot = 0; slot < wee_layout::per_page; ++slot) {
            const size_t index = page * wee_layout::per_page + slot;
            const auto r = wee_layout::tile(slot, static_cast<float>(page) - v.page, width, height);
            if (r.right < -20 || r.left > width + 20) continue;
            if (!empty && index == selected_ && v.button < 0) continue; // Drawn last, above its neighbours.
            drawWeeChannel(empty ? SIZE_MAX : index, D2D1::RectF(r.left, r.top, r.right, r.bottom), 1);
            if (static_cast<int>(index) == v.tile_hover && index != selected_) {
                brush(rgb(wee_layout::accent, 0.55f));
                const float radius = (r.bottom - r.top) * 0.15f;
                target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left, r.top, r.right, r.bottom), radius, radius), solid_.Get(), 3);
            }
        }
    if (!empty && selected_ < count) {
        const auto r = wee_layout::channel(selected_, v.page, width, height);
        const bool ringed = v.button < 0;
        const float grow = ringed ? (0.02f + 0.045f * smoothFade(v.focus)) * focus_alpha : 0.0f;
        const float w = r.right - r.left, h = r.bottom - r.top;
        const auto big = D2D1::RectF(r.left - w * grow * 0.5f, r.top - h * grow * 0.5f, r.right + w * grow * 0.5f, r.bottom + h * grow * 0.5f);
        drawWeeChannel(selected_, big, 1);
        if (ringed) {
            const float radius = (big.bottom - big.top) * 0.15f;
            for (int halo = 3; halo >= 1; --halo) {
                brush(rgb(wee_layout::accent, 0.10f * focus_alpha));
                const float out = halo * 3.0f;
                target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(big.left - out, big.top - out, big.right + out, big.bottom + out), radius + out, radius + out),
                                              solid_.Get(), 4);
            }
            brush(rgb(wee_layout::accent, focus_alpha));
            target_->DrawRoundedRectangle(D2D1::RoundedRect(big, radius, radius), solid_.Get(), 5);
            // Its name in a bubble on the channel's lower edge.
            if (!v.title.empty() && focus_alpha > 0.01f) {
                const float tw = std::min(textAdvance(v.title, menu_font_.Get()) + 44, width * 0.4f);
                const float cx = (big.left + big.right) * 0.5f, cy = big.bottom + 8;
                const auto bubble = D2D1::RectF(cx - tw * 0.5f, cy - 24, cx + tw * 0.5f, cy + 24);
                brush(D2D1::ColorF(0.1f, 0.14f, 0.2f, 0.12f * focus_alpha));
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bubble.left, bubble.top + 3, bubble.right, bubble.bottom + 3), 24, 24), solid_.Get());
                brush(D2D1::ColorF(1, 1, 1, focus_alpha));
                target_->FillRoundedRectangle(D2D1::RoundedRect(bubble, 24, 24), solid_.Get());
                brush(rgb(wee_layout::accent, focus_alpha));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(bubble, 24, 24), solid_.Get(), 2.5f);
                textLine(v.title, bubble.left + 22, cy, tw - 44, menu_font_.Get(), rgb(0x4A535C, focus_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
    }

    // Page arrows: a blue triangle in a white rim at each side with more pages that way.
    const size_t page_now = empty ? 0 : selected_ / wee_layout::per_page;
    for (int side = 0; side < 2; ++side) {
        if (side ? page_now + 1 >= v.pages : page_now == 0) continue;
        const auto a = wee_layout::arrow(side, width, height);
        const float cx = (a.left + a.right) * 0.5f, cy = (a.top + a.bottom) * 0.5f;
        const float size = v.arrow_hover == side ? 30.0f : 25.0f, dir = side ? 1.0f : -1.0f;
        ComPtr<ID2D1PathGeometry> triangle;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(triangle.GetAddressOf())) && SUCCEEDED(triangle->Open(sink.GetAddressOf()))) {
            sink->BeginFigure(D2D1::Point2F(cx + dir * size, cy), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(cx - dir * size * 0.6f, cy - size));
            sink->AddLine(D2D1::Point2F(cx - dir * size * 0.6f, cy + size));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            brush(D2D1::ColorF(1, 1, 1));
            target_->DrawGeometry(triangle.Get(), solid_.Get(), 9);
            brush(accent);
            target_->FillGeometry(triangle.Get(), solid_.Get());
        }
    }

    // The bar: high by the buttons, dipping between them; a blue line along its top.
    const float rise = wee_layout::barRise(height), floor = wee_layout::barFloor(height);
    ComPtr<ID2D1PathGeometry> bar, edge;
    ComPtr<ID2D1GeometrySink> sink;
    const auto outline = [&](ID2D1GeometrySink* s, bool closed) {
        s->BeginFigure(D2D1::Point2F(-4, rise), closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddLine(D2D1::Point2F(width * 0.17f, rise));
        s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(width * 0.215f, rise), D2D1::Point2F(width * 0.205f, floor), D2D1::Point2F(width * 0.25f, floor)));
        s->AddLine(D2D1::Point2F(width * 0.75f, floor));
        s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(width * 0.795f, floor), D2D1::Point2F(width * 0.785f, rise), D2D1::Point2F(width * 0.83f, rise)));
        s->AddLine(D2D1::Point2F(width + 4, rise));
        if (closed) { s->AddLine(D2D1::Point2F(width + 4, height + 4)); s->AddLine(D2D1::Point2F(-4, height + 4)); }
        s->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    };
    if (SUCCEEDED(factory_->CreatePathGeometry(bar.GetAddressOf())) && SUCCEEDED(bar->Open(sink.GetAddressOf()))) {
        outline(sink.Get(), true);
        sink->Close();
        sink.Reset();
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> shade;
        const D2D1_GRADIENT_STOP colours[]{{0, rgb(0xE9ECEF)}, {1, rgb(0xC9CFD5)}};
        if (SUCCEEDED(target_->CreateGradientStopCollection(colours, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, rise), D2D1::Point2F(0, height)),
                                                         stops.Get(), shade.GetAddressOf())))
            target_->FillGeometry(bar.Get(), shade.Get());
        else { brush(rgb(0xDCE0E4)); target_->FillGeometry(bar.Get(), solid_.Get()); }
    }
    if (SUCCEEDED(factory_->CreatePathGeometry(edge.GetAddressOf())) && SUCCEEDED(edge->Open(sink.GetAddressOf()))) {
        outline(sink.Get(), false);
        sink->Close();
        brush(D2D1::ColorF(1, 1, 1, 0.9f));
        target_->DrawGeometry(edge.Get(), solid_.Get(), 7);
        brush(accent);
        target_->DrawGeometry(edge.Get(), solid_.Get(), 3);
    }

    // The clock in the dip, the date on the bar under it.
    textLine(v.clock, 0, (rise + floor) * 0.5f - 4, width, hero_font_.Get(), rgb(0x9AA1A8), DWRITE_TEXT_ALIGNMENT_CENTER);
    textLine(v.date, 0, floor + (height - floor) * 0.32f, width, category_font_.Get(), rgb(0x7C848C), DWRITE_TEXT_ALIGNMENT_CENTER);

    // The round buttons: "Wee" (Ustawienia) on the left, an envelope (Powiadomienia) on the right.
    for (int side = 0; side < 2; ++side) {
        const auto b = wee_layout::button(side, width, height);
        const float cx = (b.left + b.right) * 0.5f, cy = (b.top + b.bottom) * 0.5f, r = (b.right - b.left) * 0.5f;
        const bool focused = v.button == side, hover = v.button_hover == side;
        brush(D2D1::ColorF(0.1f, 0.14f, 0.2f, 0.10f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 4), r, r), solid_.Get());
        brush(rgb(0xFBFBFC));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
        brush(rgb(0xC1C8CE));
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get(), 2);
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r - 7, r - 7), solid_.Get(), 1);
        const auto ink = focused || hover ? accent : rgb(0x8C949C);
        if (side == 0) textLine(L"Wee", cx - r, cy, 2 * r, category_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        else {
            const float ew = r * 0.78f, eh = r * 0.52f;
            const auto envelope = D2D1::RectF(cx - ew * 0.5f, cy - eh * 0.5f, cx + ew * 0.5f, cy + eh * 0.5f);
            brush(ink);
            target_->DrawRoundedRectangle(D2D1::RoundedRect(envelope, 3, 3), solid_.Get(), 3);
            line(envelope.left + 2, envelope.top + 2, cx, cy + eh * 0.08f, ink, 3);
            line(envelope.right - 2, envelope.top + 2, cx, cy + eh * 0.08f, ink, 3);
        }
        if (focused || hover) {
            brush(rgb(wee_layout::accent, focused ? 1.0f : 0.5f));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r + 4, r + 4), solid_.Get(), focused ? 5.0f : 3.0f);
        }
    }

    if (empty) {
        // The empty home's message and buttons are drawn for a dark page: a shade under them.
        brush(D2D1::ColorF(0.02f, 0.03f, 0.05f, 0.72f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
        drawEmptyState();
    }
}
