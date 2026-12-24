// The heads of Settings' pages (settings_hero.hpp): large words, real numbers and ready icons, the same in Tryb TV and
// in the desktop window, only smaller there.
#include "renderer.hpp"
#include "desktop_view.hpp"
#include "renderer_internal.hpp"
#include "settings_hero.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using palette::gray;
using Microsoft::WRL::ComPtr;

namespace {
constexpr float phone_w = 200, phone_h = 420;
}

// How wide sceneText draws these words.
float Renderer::sceneTextWidth(const std::wstring& words, float size, IDWriteTextFormat* format) {
    return words.empty() ? 0.0f : textAdvance(words, format) * size * 1.22f / std::max(1.0f, typeMetrics(format).line);
}

// launchme on a phone, as wide as `width`, its top left corner at x, y before it is tilted.
void Renderer::drawPhonePicture(int game, float x, float y, float width, float tilt) {
    namespace glyph = desktop_ui::glyph;
    D2D1_MATRIX_3X2_F previous{};
    target_->GetTransform(&previous);
    const float zoom = width / phone_w;
    target_->SetTransform(D2D1::Matrix3x2F::Rotation(tilt, D2D1::Point2F(phone_w * 0.5f, phone_h * 0.5f)) * D2D1::Matrix3x2F::Scale(zoom, zoom) *
                          D2D1::Matrix3x2F::Translation(x, y) * previous);
    sceneBox(3, 8, phone_w, phone_h, 34, gray(0, 0.30f));
    sceneBox(0, 0, phone_w, phone_h, 34, D2D1::ColorF(0.03f, 0.032f, 0.04f));
    brush(sceneTone(0.62f, 0.75f));
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(1, 1, phone_w - 1, phone_h - 1), 33, 33), solid_.Get(), 2.5f);
    scenePicture(game, 8, 8, phone_w - 16, phone_h - 16, 27);
    sceneShade(D2D1::RectF(8, 150, phone_w - 8, phone_h - 40), sceneTone(0.02f, 0.0f), sceneTone(0.02f, 0.92f), false);
    sceneBox(8, phone_h - 70, phone_w - 16, 62, 27, sceneTone(0.02f, 0.92f));
    sceneBox(72, 16, 56, 13, 6.5f, D2D1::ColorF(0.02f, 0.02f, 0.03f));
    sceneName(game, 20, 214, 24, 1, false);
    scenePlay(20, 236, 72, 26, 0);
    for (int i = 0; i < 3; ++i) scenePicture((game + 1 + i) % 8, 20.0f + static_cast<float>(i) * 55, 284, 50, 68, 7);
    sceneGlass(20, 368, phone_w - 40, 32, 16, 0.75f);
    static constexpr wchar_t tabs[]{glyph::play, glyph::library, glyph::phone, glyph::people};
    for (int i = 0; i < 4; ++i) sceneGlyph(tabs[i], 44.0f + static_cast<float>(i) * 37.5f, 384, 14, i ? 0.55f : 1.0f);
    target_->SetTransform(previous);
}

void Renderer::drawSettingsHero(const settings_ui::Hero& hero, D2D1_RECT_F r, bool tv) {
    namespace glyph = desktop_ui::glyph;
    const float k = tv ? 1.0f : 0.72f, pad = 30 * k, left = r.left + pad, right = r.right - pad;
    auto* const words = settings_heading_font_.Get();
    auto* const plain = settings_body_font_.Get();
    const float small_size = tv ? 17.0f : 13.0f;
    const OwnColours own(*this, hero.phones || own_colours_); // The phones stand on a picture's colours.
    const auto put = [&](const std::wstring& value, float x, float y, float size, IDWriteTextFormat* format, D2D1_COLOR_F ink, float room) {
        if (room > 8) sceneText(value, x, y, size, format, ink, false, room);
        return x + std::min(std::max(0.0f, room), sceneTextWidth(value, size, format));
    };
    float text_right = right;
    if (hero.phones) {
        sceneColours();
        ComPtr<ID2D1RoundedRectangleGeometry> shape;
        const float radius = tv ? 16.0f : 12.0f, height = r.bottom - r.top;
        if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(r, radius, radius), shape.GetAddressOf()))) return;
        target_->PushLayer(D2D1::LayerParameters(r, shape.Get()), nullptr);
        sceneBox(r.left, r.top, r.right - r.left, height, 0, sceneTone(0.05f));
        sceneShade(r, sceneTone(0.34f), sceneTone(0.08f), true);
        const float width = hero.qr ? height * 0.50f : height * 0.62f;
        drawPhonePicture(0, right - width * 1.72f, r.top + height * 0.10f, width, 8);
        drawPhonePicture(5, right - width * 1.08f, r.top + height * 0.24f, width, -6);
        target_->PopLayer();
        text_right = right - width * 1.95f;
    } else {
        draw(ui::Card{.r = {r.left, r.top, r.right, r.bottom}, .radius = tv ? 16.0f : 12.0f});
        if (hero.pad != devices::Picture::none) {
            const float w = (r.bottom - r.top) * 1.36f;
            drawControllerPicture(hero.pad, D2D1::RectF(right - w, r.top + 34 * k, right, r.bottom - 22 * k));
            text_right = right - w - 24 * k;
        } else if (!hero.facts.empty()) text_right = r.left + (r.right - r.left) * 0.52f;
    }

    if (hero.qr) { // The code, what to do with it, and the PIN for a phone that does not read codes.
        const float side = r.bottom - r.top - 2 * pad, x = left + side + 30 * k;
        drawQrCode({left, r.top + pad, left + side, r.top + pad + side}, *hero.qr, hero.qr_size);
        float y = r.top + pad + 14 * k;
        put(hero.caption, x, y, 27 * k, words, gray(1), text_right - x);
        y += 46 * k;
        int number = 1;
        for (const auto& step : hero.steps) {
            sceneBox(x, y - 13 * k, 26 * k, 26 * k, 13 * k, gray(1, 0.16f));
            sceneText(std::to_wstring(number++), x + 13 * k, y, 14 * k, category_active_font_.Get(), gray(1), true);
            put(step, x + 40 * k, y, small_size, plain, gray(0.92f), text_right - x - 40 * k);
            y += 36 * k;
        }
        put(hero.big, x, y + 24 * k, 46 * k, category_active_font_.Get(), gray(1), text_right - x);
        put(hero.strong, x, y + 62 * k, small_size * 0.92f, plain, gray(0.72f), text_right - x);
        for (size_t i = 0; i < std::min<size_t>(2, hero.dim.size()); ++i) // The addresses, one under another.
            put(hero.dim[i], x, y + (86 + 24 * static_cast<float>(i)) * k, small_size * 0.92f, plain, gray(0.72f), text_right - x);
        return;
    }

    const float head = r.top + 32 * k, foot = r.bottom - 32 * k, middle = (head + foot) * 0.5f + (hero.level >= 0 ? -4 : 2) * k;
    if (hero.icon) desktopGlyph(hero.icon, left + 11 * k, head, 22 * k, gray(0.92f));
    const float caption_end = put(hero.caption, left + (hero.icon ? 34 : 0) * k, head, small_size, plain, gray(0.72f), text_right - left - 34 * k);
    if (hero.battery >= 0) {
        const auto charge = std::to_wstring(hero.battery) + L"%";
        const float x = caption_end + 22 * k;
        BatteryStatus battery;
        battery.percent = hero.battery; battery.charging = hero.charging;
        drawBatteryGlyph(x, head, 26 * k, battery, gray(0.92f));
        put(charge, x + 36 * k, head, small_size, words, gray(0.92f), text_right - x);
    }
    // The big words as large as they fit, then the rest beside them, on one baseline.
    float size = 74 * k;
    const float wide = sceneTextWidth(hero.big, size, category_active_font_.Get());
    if (wide > text_right - left) size = std::max(30 * k, size * (text_right - left) / wide);
    float x = put(hero.big, left, middle, size, category_active_font_.Get(), gray(0.98f), text_right - left);
    if (!hero.unit.empty()) x = put(hero.unit, x + 10 * k, middle - size * 0.17f, size * 0.46f, words, gray(0.5f), text_right - x);
    for (const auto& other : hero.dim) {
        const float after = x + 26 * k;
        if (after + sceneTextWidth(other, size * 0.52f, words) > text_right) break;
        x = put(other, after, middle + size * 0.17f, size * 0.52f, words, gray(0.36f), text_right - after);
    }
    if (hero.level >= 0) {
        sceneBox(left, foot - 3 * k, right - left, 7 * k, 3.5f * k, gray(1, 0.12f));
        sceneBox(left, foot - 3 * k, std::max(7 * k, (right - left) * std::min(1.0f, hero.level)), 7 * k, 3.5f * k, uiAccent());
    } else {
        const float after = hero.strong.empty() ? left : put(hero.strong, left, foot, small_size, words, gray(0.95f), text_right - left) + 14 * k;
        put(hero.line, after, foot, small_size, plain, gray(0.6f), text_right - after);
    }
    const float column = r.left + (r.right - r.left) * 0.58f;
    for (size_t i = 0; i < std::min<size_t>(3, hero.facts.size()); ++i) {
        const auto& fact = hero.facts[i];
        const float y = r.top + (38 + 40 * static_cast<float>(i)) * k;
        desktopGlyph(fact.icon, column + 10 * k, y, 19 * k, gray(0.66f));
        put(fact.name, column + 34 * k, y, small_size, plain, gray(0.72f), right - column - 110 * k);
        const float w = sceneTextWidth(fact.value, small_size * 1.2f, words);
        put(fact.value, right - w, y, small_size * 1.2f, words, gray(0.92f), w + 4);
    }
}
