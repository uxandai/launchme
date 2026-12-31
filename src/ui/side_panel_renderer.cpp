// The side panel (side_panel.hpp): the rail of sections at the drawer's outer edge, and over a game the running
// games as large cards in the room left of it.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "side_panel.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace { constexpr size_t frames_at = 200, covers_at = 220; } // Slots of placeImage.

void Renderer::drawPanelRail(float x, float alpha) {
    const auto& panel = *context_->side_panel;
    const side_panel::Rail rail{panel.items, x, viewport_.height};
    { const OwnColours own(*this, !flipped()); brush(flipped() ? gray(0, 0.05f * alpha) : gray(1, 0.045f * alpha)); target_->FillRectangle(D2D1::RectF(x, 0, x + side_panel::rail_width, viewport_.height), solid_.Get()); }
    if (ComPtr<ID2D1RectangleGeometry> pane; glass_colour_ && SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(x, 0, x + side_panel::rail_width, viewport_.height), pane.GetAddressOf()))) glassColour(pane.Get(), alpha);
    if (panel.current >= 0 && panel.current < static_cast<int>(panel.items.size())) {
        auto r = rail.item(panel.current);
        if (panel.glide) r = {x + panel.glide->left, panel.glide->top, x + panel.glide->right, panel.glide->bottom};
        brush(panel.rail_focus ? uiAccent(alpha) : gray(1, 0.17f * alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), 15, 15), solid_.Get());
    }
    for (int i = 0; i < static_cast<int>(panel.items.size()); ++i) {
        const auto& item = panel.items[static_cast<size_t>(i)];
        const auto r = rail.item(i);
        const bool current = i == panel.current;
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        auto ink = gray(0.72f, alpha);
        if (current) ink = panel.rail_focus ? inkOn(uiAccent(), alpha) : gray(0.98f, alpha);
        if (item.section == side_panel::Section::home) drawLaunchmeLogo(cx, cy, 24.0f, ink, true, true);
        else if (!item.mark || !desktopBrand(item.mark, cx, cy, 27, ink)) desktopGlyph(item.icon, cx, cy, 25, ink);
        if (item.badge > 0) {
            brush(uiAccent(alpha)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.right - 8, r.top + 8), 8.5f, 8.5f), solid_.Get());
            textLine(std::to_wstring(std::min(item.badge, 9)), r.right - 17, r.top + 8, 18, friend_section_font_.Get(), inkOn(uiAccent(), alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
}

// A shortcut over the widgets: the icon with its word under it.
void Renderer::drawPlaceShortcut(const places::Tile& tile, D2D1_RECT_F r, float focus) {
    const auto shape = corners::rect(r, 16, 16);
    brush(focus > 0.5f ? gray(1, 0.17f) : flipped() ? cardFill() : gray(1, 0.065f)); target_->FillRoundedRectangle(shape, solid_.Get());
    brush(gray(1, 0.12f)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
    const float h = r.bottom - r.top;
    desktopGlyph(tile.icon, (r.left + r.right) * 0.5f, r.top + h * 0.37f, 27, gray(focus > 0.5f ? 0.99f : 0.9f));
    labelLine(tile.title, r.left + 6, r.bottom - 22, r.right - r.left - 12, menu_font_.Get(), gray(focus > 0.5f ? 0.97f : 0.72f), DWRITE_TEXT_ALIGNMENT_CENTER);
    if (tile.badge > 0) {
        brush(uiAccent()); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.right - 14, r.top + 14), 8.5f, 8.5f), solid_.Get());
        textLine(std::to_wstring(std::min(tile.badge, 9)), r.right - 23, r.top + 14, 18, friend_section_font_.Get(), inkOn(uiAccent()), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void Renderer::drawRecentApps(float room, float alpha) {
    const auto& apps = context_->recent_apps;
    if (apps.empty() || room < 420 || alpha <= 0.004f) return;
    const side_panel::Recent layout{room, viewport_.height, static_cast<int>(apps.size())};
    const float chosen = std::clamp(context_->recent_app, 0.0f, static_cast<float>(apps.size() - 1));
    const int front = static_cast<int>(std::lround(chosen));
    const float drift = (1.0f - alpha) * 18.0f;
    const OwnColours own(*this); // Over a picture: the same in the light interface.
    brush(D2D1::ColorF(0.012f, 0.015f, 0.02f, 0.93f * alpha)); // The game under them steps back: the words read on any picture, and nothing of a bright one shows through.
    target_->FillRectangle(D2D1::RectF(0, 0, room, viewport_.height), solid_.Get());
    target_->PushAxisAlignedClip(D2D1::RectF(0, 0, room, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (int i = 0; i < static_cast<int>(apps.size()); ++i) {
        const auto& app = apps[static_cast<size_t>(i)];
        auto r = layout.card(i, chosen);
        r.top += drift; r.bottom += drift;
        if (r.bottom < 0 || r.top > viewport_.height) continue;
        const bool focused = i == front && context_->recent_app_focus, asked = i == front && context_->recent_app_asked;
        const float near_by = std::clamp(1 - std::abs(static_cast<float>(i) - chosen), 0.0f, 1.0f), shown = alpha * (0.68f + 0.32f * near_by);
        const auto frame = D2D1::RectF(r.left, r.top, r.right, r.bottom);
        const auto shape = corners::rect(frame, 20, 20);
        const float lit = 0.05f + 0.05f * near_by; // Solid: a row further on has only its picture and words dimmer.
        const auto state = app.frozen ? palette::gold() : app.current ? palette::good() : D2D1::ColorF(0.62f, 0.66f, 0.72f);
        const auto tinted = [&](float base, float ink) { return base + (ink - base) * (app.current ? 0.10f : app.frozen ? 0.04f : 0.0f); };
        brush(D2D1::ColorF(tinted(lit, state.r), tinted(lit * 1.1f, state.g), tinted(lit * 1.28f, state.b), alpha)); target_->FillRoundedRectangle(shape, solid_.Get());
        if (const float held = focused ? context_->recent_app_hold : 0; held > 0.02f) { // Held: the row fills up, then asks.
            target_->PushAxisAlignedClip(D2D1::RectF(frame.left, frame.top, frame.left + (frame.right - frame.left) * std::min(1.0f, held), frame.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            brush(palette::dangerStrong(0.26f * alpha)); target_->FillRoundedRectangle(shape, solid_.Get());
            target_->PopAxisAlignedClip();
        }
        const auto p = side_panel::Recent::picture(r);
        const auto picture = D2D1::RectF(p.left, p.top, p.right, p.bottom);
        brush(gray(1, 0.06f * alpha)); target_->FillRoundedRectangle(corners::rect(picture, 12, 12), solid_.Get());
        if (auto* image = placeImage(frames_at + static_cast<size_t>(i), app.frame)) fillImage(*image, picture, corners::square ? 0.0f : 12.0f, shown * reveal(*image), app.frozen);
        if (app.frozen) { // Wstrzymana: a pause mark in the middle of its frame.
            const float cx = (picture.left + picture.right) * 0.5f, my = (picture.top + picture.bottom) * 0.5f;
            brush(D2D1::ColorF(0, 0, 0, 0.5f * shown)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, my), 26, 26), solid_.Get());
            brush(gray(0.98f, shown));
            for (const float dx : {-8.0f, 3.0f}) target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx + dx, my - 11, cx + dx + 5, my + 11), 2, 2), solid_.Get());
        }
        const float cy = (frame.top + frame.bottom) * 0.5f;
        const float from = picture.right + 26, room_for = r.right - from - 28;
        if (asked) textGroup(tr(L"Zamknąć grę?"), tr(L"Niezapisane postępy przepadną."), from, cy, room_for, friend_name_font_.Get(), palette::danger(shown), friend_status_font_.Get(), gray(0.8f, shown), 1);
        else {
            textLine(app.name, from, cy - 18, room_for, friend_name_font_.Get(), gray(0.98f, shown));
            // Frosted glass pill (like tabs), with only the status icon coloured: green when active, gold when suspended, gray when inactive.
            const float pill_h = 28.0f, pill_y = cy + 20.0f;
            const float text_w = std::min(std::max(0.0f, room_for - 38.0f), textAdvance(app.status, friend_status_font_.Get()));
            const float pill_w = std::min(room_for, text_w + 38.0f);
            const auto pill_rect = D2D1::RectF(from, pill_y - pill_h * 0.5f, from + pill_w, pill_y + pill_h * 0.5f);
            const auto pill_shape = corners::rect(pill_rect, pill_h * 0.5f, pill_h * 0.5f);
            brush(gray(1, (focused ? 0.11f : 0.075f) * shown));
            target_->FillRoundedRectangle(pill_shape, solid_.Get());
            brush(gray(1, (focused ? 0.22f : 0.15f) * shown));
            target_->DrawRoundedRectangle(pill_shape, solid_.Get(), 1.0f);
            const D2D1_COLOR_F icon_col = app.current ? palette::good(shown)
                                        : app.frozen  ? palette::gold(shown)
                                                      : gray(0.62f, shown);
            const wchar_t glyph = app.frozen ? wchar_t{0xE769} : app.current ? wchar_t{0xE768} : wchar_t{0xE915};
            desktopGlyph(glyph, from + 15.0f, pill_y, 11.5f, icon_col);
            textLine(app.status, from + 27.0f, pill_y, std::max(0.0f, pill_w - 36.0f), friend_status_font_.Get(), gray(0.92f, shown));
            if (room_for > pill_w + 90.0f)
                textLine(app.memory, from + pill_w + 14.0f, pill_y, room_for - pill_w - 14.0f, friend_status_font_.Get(), gray(0.72f, shown));
        }
        if (ComPtr<ID2D1RoundedRectangleGeometry> rim; !focused && SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, rim.GetAddressOf()))) glassRim(rim.Get(), 0.6f * alpha);
    }
    if (context_->recent_app_focus) { // The focus goes between the rows on its spring, past the end and back too.
        const auto first = layout.card(0, chosen);
        const float out = focusOutset(3.2f), y = first.top + drift + context_->recent_app * (side_panel::Recent::row_height + side_panel::Recent::gap);
        ComPtr<ID2D1RoundedRectangleGeometry> rim;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(first.left - out, y - out, first.right + out, y + side_panel::Recent::row_height + out), 20 + out, 20 + out), rim.GetAddressOf())))
            drawCoverOutline(rim.Get(), context_->recent_app_asked ? palette::dangerStrong(1) : uiAccent(), alpha, false);
    }
    target_->PopAxisAlignedClip();
}
