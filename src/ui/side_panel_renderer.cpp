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
    for (int i = 0; i < static_cast<int>(panel.items.size()); ++i) {
        const auto& item = panel.items[static_cast<size_t>(i)];
        const auto r = rail.item(i);
        const bool current = i == panel.current;
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        auto ink = gray(0.72f, alpha);
        if (current) {
            const auto accent = uiAccent();
            const auto shape = corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), 15, 15);
            brush(panel.rail_focus ? uiAccent(alpha) : gray(1, 0.17f * alpha));
            target_->FillRoundedRectangle(shape, solid_.Get());
            ink = panel.rail_focus ? inkOn(accent, alpha) : gray(0.98f, alpha);
        }
        desktopGlyph(item.icon, cx, cy, 25, ink);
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
    brush(D2D1::ColorF(0.012f, 0.015f, 0.02f, 0.84f * alpha)); // The game under them steps back: the words read on any picture.
    target_->FillRectangle(D2D1::RectF(0, 0, room, viewport_.height), solid_.Get());
    target_->PushAxisAlignedClip(D2D1::RectF(0, 0, room, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    std::vector<int> order;
    for (int i = 0; i < static_cast<int>(apps.size()); ++i) if (i != front) order.push_back(i);
    order.push_back(front);
    for (const int i : order) {
        const auto& app = apps[static_cast<size_t>(i)];
        const auto r = layout.card(i, chosen);
        if (r.right < 0 || r.left > room) continue;
        const float near_by = std::clamp(1 - std::abs(static_cast<float>(i) - chosen), 0.0f, 1.0f), shown = alpha * (0.62f + 0.38f * near_by);
        const auto frame = D2D1::RectF(r.left, r.top + drift, r.right, r.bottom + drift);
        softShadow(frame, 20, 26, 14, 0.6f * shown);
        const auto shape = corners::rect(frame, 20, 20);
        brush(D2D1::ColorF(0.08f, 0.088f, 0.1f, shown)); target_->FillRoundedRectangle(shape, solid_.Get());
        if (auto* image = placeImage(frames_at + static_cast<size_t>(i), app.frame)) fillImage(*image, frame, corners::square ? 0.0f : 20.0f, shown * reveal(*image), app.frozen);
        // Its cover, name and state above it, as a phone writes them over its cards.
        const float cy = r.top - 38 + drift;
        const auto mark = D2D1::RectF(r.left + 4, cy - 23, r.left + 50, cy + 23);
        if (auto* image = placeImage(covers_at + static_cast<size_t>(i), app.cover)) fillImage(*image, mark, corners::square ? 0.0f : 11.0f, shown * reveal(*image));
        textGroup(app.name, app.status, mark.right + 14, cy, r.right - mark.right - 30, friend_name_font_.Get(), gray(0.98f, shown), friend_status_font_.Get(),
                  app.current ? uiAccent(shown) : gray(0.72f, shown), 1);
        if (app.frozen) { // Wstrzymana: a pause mark in the middle of its frame.
            const float cx = (r.left + r.right) * 0.5f, my = (frame.top + frame.bottom) * 0.5f;
            brush(D2D1::ColorF(0, 0, 0, 0.5f * shown)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, my), 38, 38), solid_.Get());
            brush(gray(0.98f, shown));
            for (const float dx : {-11.0f, 5.0f}) target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx + dx, my - 15, cx + dx + 7, my + 15), 2, 2), solid_.Get());
        }
        ComPtr<ID2D1RoundedRectangleGeometry> rim;
        if (i == front && context_->recent_app_action >= 0) {
            const float out = focusOutset(3.2f);
            if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(frame.left - out, frame.top - out, frame.right + out, frame.bottom + out), 20 + out, 20 + out), rim.GetAddressOf())))
                drawCoverOutline(rim.Get(), uiAccent(), alpha, false);
        } else if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, rim.GetAddressOf()))) glassRim(rim.Get(), 0.7f * shown);
    }
    const auto& app = apps[static_cast<size_t>(front)];
    for (int which = 0; which < 2; ++which) {
        const auto r = layout.button(which);
        const auto at = D2D1::RectF(r.left, r.top + drift, r.right, r.bottom + drift);
        brush(D2D1::ColorF(0.03f, 0.034f, 0.042f, alpha)); // Nothing of the home shows through the button.
        target_->FillRoundedRectangle(corners::rect(at, (r.bottom - r.top) * 0.5f, (r.bottom - r.top) * 0.5f), solid_.Get());
        const auto ink = drawButton(at, context_->recent_app_action == which ? 1.0f : 0.0f, alpha, false);
        const std::wstring words = which ? context_->recent_app_asked ? tr(L"Na pewno? Naciśnij jeszcze raz") : tr(L"Zamknij grę") : app.current ? tr(L"Wróć do gry") : tr(L"Przejdź do gry");
        const float w = std::min(r.right - r.left - 70, std::ceil(textAdvance(words, action_font_.Get())) + 2), start = (r.left + r.right - w - 30) * 0.5f, cy = (at.top + at.bottom) * 0.5f;
        desktopGlyph(which ? 0xE711 : 0xE768, start + 9, cy, 18, ink);
        labelLine(words, start + 30, cy, w, action_font_.Get(), ink);
    }
    target_->PopAxisAlignedClip();
}
