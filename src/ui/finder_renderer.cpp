// Szukaj (finder_view.hpp): the field, the groups, what was found and what can be done with it.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "finder_view.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace { constexpr size_t rows_at = 260, preview_at = 300; } // Slots of placeImage.

void Renderer::drawFinder() {
    const auto& state = *context_->finder;
    const finder::Layout layout{viewport_.width, viewport_.height};
    target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
    drawBackground();
    drawFrostedBackdrop(1);
    // The field over the whole width: what is typed there is the page's title.
    const auto back = box(layout.back());
    drawBackArrow(back, drawButton(back, 0, 1, false), 6.0f);
    const auto field = layout.field();
    draw(ui::Field{.r = field, .focused = state.focus < 0});
    const float cy = (field.top + field.bottom) * 0.5f;
    desktopGlyph(desktop_ui::glyph::search, field.left + 32, cy, 24, gray(0.8f));
    const float words = field.left + 62;
    if (state.query.empty()) textLine(state.placeholder, words, cy, field.right - words - 24, sidebar_font_.Get(), gray(0.42f));
    else {
        textLine(state.query, words, cy, field.right - words - 24, sidebar_font_.Get(), gray(0.97f));
        if (std::fmod(elapsed_, 1.1f) < 0.62f) { const float caret = words + textAdvance(state.query, sidebar_font_.Get()) + 3; line(caret, cy - 15, caret, cy + 15, uiAccent(), 2); }
    }
    // The groups with their counts; LB and RB step through them.
    float x = finder::Layout::margin;
    const float chips = 128;
    x += drawShoulderHint(true, x, chips, 1, false) + 12;
    for (size_t i = 0; i < state.groups.size(); ++i) {
        const auto& group = state.groups[i];
        const auto label = group.count ? group.title + L"  " + std::to_wstring(group.count) : group.title;
        const float w = std::ceil(textAdvance(label, friend_status_font_.Get())) + 34;
        draw(ui::Pick{.r = {x, chips - 18, x + w, chips + 18}, .text = label, .selected = static_cast<int>(i) == state.group, .available = group.count > 0 || i == 0, .font = friend_status_font_.Get()});
        x += w + 8;
    }
    drawShoulderHint(true, x + 4, chips, 1);

    target_->PushAxisAlignedClip(D2D1::RectF(finder::Layout::margin - 6, layout.listTop() - 6, layout.listRight() + 6, layout.listBottom()), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
        const auto& row = state.rows[static_cast<size_t>(i)];
        const auto r = layout.row(i, state.scroll);
        if (r.bottom < layout.listTop() - 10 || r.top > layout.listBottom()) continue;
        const bool focused = i == state.focus && state.action < 0, held = i == state.focus && state.action >= 0;
        draw(ui::Card{.r = r, .radius = 18, .lit = focused ? 1.0f : held ? 0.45f : 0.0f});
        const float mid = (r.top + r.bottom) * 0.5f, side = r.bottom - r.top - 16;
        float left = r.left + 14;
        const float art_w = row.picture && !row.round ? side * 2.0f / 3.0f : side;
        const auto art = D2D1::RectF(left, r.top + 8, left + art_w, r.bottom - 8);
        if (auto* image = placeImage(rows_at + static_cast<size_t>(i), row.picture)) fillImage(*image, art, corners::square ? 0.0f : row.round ? side * 0.5f : 8.0f, reveal(*image));
        else { draw(ui::IconTile{.r = {art.left + 4, art.top + 4, art.right - 4, art.bottom - 4}, .icon = row.icon, .radius = 14}); }
        left += side + 18; // The words start in one column whatever the picture's shape.
        float right = r.right - 20;
        if (!row.kind.empty()) {
            const float w = std::ceil(textAdvance(row.kind, toast_sub_font_.Get())) + 24;
            draw(ui::Chip{.text = row.kind, .left = right - w, .y = mid, .font = toast_sub_font_.Get()});
            right -= w + 14;
        }
        textGroup(row.title, row.text, left, mid, right - left, menu_font_.Get(), gray(0.97f), friend_status_font_.Get(), gray(0.62f), 1);
    }
    target_->PopAxisAlignedClip();
    if (!layout.wide()) return;

    // The focused thing: its picture, a line of facts, a few words and what can be done with it.
    const auto& preview = state.preview;
    const auto pane = layout.preview();
    draw(ui::Card{.r = pane, .radius = 20});
    const auto picture = box(layout.picture());
    if (auto* image = placeImage(preview_at, preview.picture)) {
        const auto shape = corners::rect(box(pane), 20, 20);
        ComPtr<ID2D1RoundedRectangleGeometry> clip;
        target_->PushAxisAlignedClip(picture, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, clip.GetAddressOf()))) fillImage(*image, D2D1::RectF(picture.left, picture.top, picture.right, picture.bottom + 24), corners::square ? 0.0f : 20.0f, reveal(*image));
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> foot;
        const D2D1_GRADIENT_STOP list[] = {{0, D2D1::ColorF(0.02f, 0.024f, 0.03f, 0)}, {1, D2D1::ColorF(0.02f, 0.024f, 0.03f, 0.86f)}};
        if (clip && SUCCEEDED(createStops(list, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, picture.top + (picture.bottom - picture.top) * 0.4f), D2D1::Point2F(0, picture.bottom)), stops.Get(), foot.GetAddressOf())))
            target_->FillGeometry(clip.Get(), foot.Get());
        target_->PopAxisAlignedClip();
        if (auto* logo = placeImage(preview_at + 1, preview.logo)) {
            const OwnColours own(*this);
            fillImage(*logo, D2D1::RectF(picture.left + 22, picture.bottom - 108, picture.left + 262, picture.bottom - 20), 0, reveal(*logo), false, nullptr, true);
        }
    }
    const float left = pane.left + 22, width = pane.right - pane.left - 44;
    float y = picture.bottom + 34;
    textGroup(preview.title, preview.facts, left, picture.bottom + 18, width, category_font_.Get(), gray(0.97f), friend_status_font_.Get(), gray(0.64f), 1, true);
    y = picture.bottom + 78;
    const int count = static_cast<int>(preview.actions.size());
    const float room = layout.action(0, count).top - 14 - y;
    if (room > 22) paragraph(preview.text, left, y, width, settings_body_font_.Get(), gray(0.74f), std::max(1, static_cast<int>(room / 22)));
    for (int i = 0; i < count; ++i) {
        const auto& action = preview.actions[static_cast<size_t>(i)];
        const auto r = box(layout.action(i, count));
        const auto ink = drawButton(r, state.action == i ? 1.0f : 0.0f, 1, false);
        const float mid = (r.top + r.bottom) * 0.5f, label = std::min(r.right - r.left - 64, std::ceil(textAdvance(action.title, settings_body_font_.Get())) + 2);
        const float start = (r.left + r.right - label - 30) * 0.5f;
        desktopGlyph(action.icon, start + 9, mid, 19, ink);
        labelLine(action.title, start + 30, mid, label, settings_body_font_.Get(), ink);
    }
}
