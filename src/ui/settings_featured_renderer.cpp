// Settings' big tiles (Row::featured: Wygląd trybu TV, Asystent AI, Telefon) and the one look of a button that
// removes something (Row::removes, Row::badge_danger), in Tryb TV and in the desktop window.
#include "desktop_view.hpp"
#include "renderer.hpp"
#include "renderer_internal.hpp"

#include <algorithm>

using namespace render_detail;
using palette::gray;
using Microsoft::WRL::ComPtr;
using settings_ui::Featured;
using desktop_ui::Rect;

// What the tile is about, in its frame at the left.
void Renderer::drawFeaturedPicture(const settings_ui::Row& item, D2D1_RECT_F r, bool lively) {
    if (item.featured == Featured::studio) {
        drawLayoutScene(item.choice, r, lively ? elapsed_ : 0.0f, lively ? 1.0f : 0.78f);
        return;
    }
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(r, 12, 12), shape.GetAddressOf()))) return;
    const float h = r.bottom - r.top;
    target_->PushLayer(D2D1::LayerParameters(r, shape.Get()), nullptr);
    brush(gray(0, 0.30f));
    target_->FillRectangle(r, solid_.Get());
    if (item.featured == Featured::companion) {
        // Her bust as on her card; without her files only her colour and a bubble.
        const auto look = static_cast<companion::Look>(std::max(0, item.choice));
        const auto* view = context_->companion;
        const auto at = static_cast<size_t>(std::max(0, item.choice));
        drawCompanionCardGlow(r, look, 1);
        if (item.checked) {
            const avatar::Pose pose = view && at < view->previews.size() ? view->previews[at] : avatar::Pose{};
            drawCompanionFigure(look, pose, (r.left + r.right) * 0.5f, r.bottom + h * 0.04f, h * 0.86f, 1, view && at < view->preview_costumes.size() ? view->preview_costumes[at] : 0);
        } else desktopGlyph(0xE8F2, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, h * 0.34f, gray(1, 0.72f));
    } else if (item.featured == Featured::lan_transfer) {
        // Two devices in the local network with an encrypted transfer link between them.
        const float w = r.right - r.left, cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        const float dev_w = std::min(w * 0.28f, h * 0.58f), dev_h = dev_w * 0.68f, round = dev_w * 0.14f;
        const float gap = dev_w * 0.48f, stroke = std::max(2.0f, h * 0.024f);
        const auto drawDevice = [&](float x) {
            const auto screen = D2D1::RoundedRect(D2D1::RectF(x - dev_w * 0.5f, cy - dev_h * 0.5f - h * 0.04f,
                                                              x + dev_w * 0.5f, cy + dev_h * 0.5f - h * 0.04f), round, round);
            brush(uiAccent(0.16f));
            target_->FillRoundedRectangle(screen, solid_.Get());
            brush(gray(0.95f));
            target_->DrawRoundedRectangle(screen, solid_.Get(), stroke);
            const float stand_y = screen.rect.bottom + h * 0.08f, half = dev_w * 0.28f, thick = std::max(1.4f, h * 0.014f);
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x - half, stand_y - thick, x + half, stand_y + thick), thick, thick), solid_.Get());
        };
        const float left_x = cx - dev_w * 0.5f - gap * 0.5f, right_x = cx + dev_w * 0.5f + gap * 0.5f;
        drawDevice(left_x);
        drawDevice(right_x);
        const float line_l = left_x + dev_w * 0.5f + stroke * 2.0f, line_r = right_x - dev_w * 0.5f - stroke * 2.0f;
        const float line_y = cy - h * 0.04f;
        brush(uiAccent(0.65f));
        target_->DrawLine(D2D1::Point2F(line_l, line_y), D2D1::Point2F(line_r, line_y), solid_.Get(), stroke);
        const float phase = lively ? std::fmod(elapsed_ * 0.9f, 1.0f) : 0.5f;
        const float dot_x = line_l + (line_r - line_l) * phase;
        const float dot_r = std::max(3.2f, h * 0.042f);
        brush(uiAccent(1.0f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dot_x, line_y), dot_r, dot_r), solid_.Get());
    } else {
        // A pictogram: the phone's outline, its speaker and the bar at its foot.
        const float tall = h * 0.62f, wide = tall * 0.54f, cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f, round = wide * 0.2f;
        const auto phone = D2D1::RoundedRect(D2D1::RectF(cx - wide * 0.5f, cy - tall * 0.5f, cx + wide * 0.5f, cy + tall * 0.5f), round, round);
        brush(uiAccent(0.16f));
        target_->FillRoundedRectangle(phone, solid_.Get());
        brush(gray(0.95f));
        target_->DrawRoundedRectangle(phone, solid_.Get(), std::max(2.0f, h * 0.026f));
        const auto bar = [&](float y, float half) { const float thick = std::max(1.2f, h * 0.012f); target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - half, y - thick, cx + half, y + thick), thick, thick), solid_.Get()); };
        bar(cy - tall * 0.39f, wide * 0.10f);
        bar(cy + tall * 0.39f, wide * 0.17f);
    }
    target_->PopLayer();
}

// No outline: the selected tile only has a lighter ground, and a thin grey line holds its picture. Returns its button.
D2D1_RECT_F Renderer::drawFeaturedTile(const settings_ui::Row& item, D2D1_RECT_F r, bool selected, bool lively, float hover, bool tv) {
    const float radius = tv ? 16.0f : 12.0f, pad = tv ? 16.0f : 14.0f, y = (r.top + r.bottom) * 0.5f;
    const float lit = std::max(selected ? 1.0f : 0.0f, hover * 0.6f);
    const D2D1_GRADIENT_STOP stops[] = {{0.0f, uiAccent(0.12f + 0.14f * lit)}, {0.6f, uiAccent(0.05f + 0.07f * lit)}, {1.0f, gray(1, 0.015f + 0.05f * lit)}};
    ComPtr<ID2D1LinearGradientBrush> ground;
    if (auto* collection = gradientStops(stops, 3); collection &&
        SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.bottom)), collection, ground.GetAddressOf())))
        target_->FillRoundedRectangle(corners::rect(r, radius, radius), ground.Get());

    const float height = r.bottom - r.top - 2 * pad, width = std::min((r.right - r.left) * 0.34f, height * 16.0f / 9.0f);
    const auto picture = D2D1::RectF(r.left + pad, r.top + pad, r.left + pad + width, r.bottom - pad);
    drawFeaturedPicture(item, picture, lively);
    brush(gray(1, 0.16f));
    target_->DrawRoundedRectangle(corners::rect(picture, 12, 12), solid_.Get(), 1);

    const auto label = item.value.empty() ? std::wstring(tr(L"Otwórz")) : item.value;
    auto* const font = tv ? action_font_.Get() : desktop_button_font_.Get();
    const float button_width = tv ? std::clamp(textAdvance(label, font) + 64.0f, 156.0f, 250.0f) : std::clamp(textAdvance(label, font) + 38.0f, 124.0f, 210.0f);
    const float half = tv ? 24.0f : 18.0f, right = r.right - pad - (tv ? 8.0f : 4.0f);
    const auto action = D2D1::RectF(right - button_width, y - half, right, y + half);
    if (tv) {
        const auto ink = drawPrimary(action, selected ? 1.0f : 0.0f, 1.0f, hover > 0);
        textLine(label, action.left + 14, y, button_width - 28, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else desktopButton({action.left, action.top, action.right, action.bottom}, 2, std::max(hover, selected ? 0.5f : 0.0f), false, true, 0, label);

    // What is chosen in a pill, then the name and what it is, together in the middle.
    const float left = picture.right + (tv ? 26.0f : 18.0f), room = std::max(80.0f, action.left - (tv ? 24.0f : 18.0f) - left);
    auto* const title = tv ? settings_heading_font_.Get() : desktop_title_font_.Get();
    auto* const body = tv ? settings_body_font_.Get() : desktop_font_.Get();
    const float pill = item.badge.empty() ? 0.0f : tv ? 40.0f : 30.0f, name = typeMetrics(title).line;
    const auto body_ink = tv ? gray(selected ? 0.78f : 0.64f) : palette::muted();
    const float words = item.description.empty() ? 0.0f : paragraph(item.description, 0, 0, room, body, {}, 2, false) + (tv ? 6.0f : 3.0f);
    float top = y - (pill + name + words) * 0.5f;
    if (pill > 0) { draw(ui::Chip{.text = item.badge, .left = left, .y = top + (tv ? 13.0f : 10.0f), .tone = ui::Tone::accent, .max_width = room}); top += pill; }
    textLine(item.title, left, top + name * 0.5f, room, title, tv ? gray(0.98f) : palette::text());
    if (words > 0) paragraph(item.description, left, top + name + (tv ? 6.0f : 3.0f), room, body, body_ink, 2);
    return action;
}

// A red bin; `words` ("Potwierdź"): the red button that stands in its place once it was pressed.
void Renderer::drawDangerButton(D2D1_RECT_F b, const std::wstring& words, bool focused, float hover, bool enabled, bool tv) {
    const float radius = tv ? 11.0f : 8.0f, cy = (b.top + b.bottom) * 0.5f, dim = enabled ? 1.0f : 0.4f;
    const float active = focused ? 1.0f : hover;
    const Rect r{b.left, b.top, b.right, b.bottom};
    if (words.empty()) {
        desktopFill(r, radius, palette::dangerFill((focused ? 0.30f : 0.11f + 0.14f * hover) * dim));
        desktopStroke(r, radius, palette::dangerStrong((focused ? 0.98f : 0.28f + 0.52f * hover) * dim), focused ? (tv ? 2.2f : 1.4f) : 1.1f);
        desktopGlyph(desktop_ui::glyph::remove, (b.left + b.right) * 0.5f, cy, tv ? 18.0f : 14.0f, palette::danger((0.88f + 0.12f * active) * dim));
    } else {
        if (focused && tv) desktopStroke(r, radius, gray(1), 2.2f);
        const OwnColours own(*this);
        desktopFill(r, radius, palette::dangerFill((0.9f + 0.1f * active) * dim));
        auto* const font = tv ? toast_sub_font_.Get() : desktop_small_font_.Get();
        const float icon = tv ? 16.0f : 12.0f, gap = tv ? 24.0f : 18.0f;
        const float word = std::min(textAdvance(words, font) + 2, b.right - b.left - gap - 16), start = (b.left + b.right - word - gap) * 0.5f;
        desktopGlyph(desktop_ui::glyph::remove, start + icon * 0.5f, cy, icon, gray(1));
        labelLine(words, start + gap, cy, word, font, gray(1), DWRITE_TEXT_ALIGNMENT_LEADING);
    }
    if (focused && !tv) desktopFocusRing(r, radius);
}
