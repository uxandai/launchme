// The heads of Settings' pages (settings_hero.hpp): large words, real numbers and ready icons, the same in Tryb TV and
// in the desktop window, only smaller there.
#include "renderer.hpp"
#include "desktop_view.hpp"
#include "renderer_internal.hpp"
#include "settings_hero.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>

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
void Renderer::drawPhonePicture(float x, float y, float width, float tilt) {
    namespace glyph = desktop_ui::glyph;
    D2D1_MATRIX_3X2_F previous{};
    target_->GetTransform(&previous);
    const float zoom = width / phone_w;
    target_->SetTransform(D2D1::Matrix3x2F::Rotation(tilt, D2D1::Point2F(phone_w * 0.5f, phone_h * 0.5f)) * D2D1::Matrix3x2F::Scale(zoom, zoom) *
                          D2D1::Matrix3x2F::Translation(x, y) * previous);
    const auto fill = [&](const D2D1_ROUNDED_RECT& shape, D2D1_POINT_2F from, D2D1_POINT_2F to, const D2D1_GRADIENT_STOP* stops, UINT32 count) {
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> paint;
        if (SUCCEEDED(createStops(stops, count, collection.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), collection.Get(), paint.GetAddressOf()))) target_->FillRoundedRectangle(shape, paint.Get());
    };
    const auto shape = [](float inset, float radius) { return corners::rect(D2D1::RectF(inset, inset, phone_w - inset, phone_h - inset), radius, radius); };
    for (int i = 0; i < 6; ++i) { // Its shadow, softer the further it reaches.
        const float out = 3.0f + 5.0f * static_cast<float>(i);
        sceneBox(4 - out, 14 - out, phone_w + 2 * out, phone_h + 2 * out, 38 + out, gray(0, 0.085f));
    }
    // The metal: its buttons, then the frame with the light running over it, and the black rim of the glass.
    for (const auto& [x, y, h] : {std::array{-2.6f, 92.0f, 20.0f}, {-2.6f, 128.0f, 40.0f}, {-2.6f, 176.0f, 40.0f}, {phone_w - 1.4f, 138.0f, 62.0f}}) sceneBox(x, y, 4, h, 1.6f, D2D1::ColorF(0.34f, 0.35f, 0.38f));
    const D2D1_GRADIENT_STOP metal[] = {{0, D2D1::ColorF(0.86f, 0.87f, 0.90f)}, {0.18f, D2D1::ColorF(0.44f, 0.45f, 0.49f)}, {0.46f, D2D1::ColorF(0.70f, 0.71f, 0.75f)},
                                        {0.72f, D2D1::ColorF(0.30f, 0.31f, 0.34f)}, {1, D2D1::ColorF(0.62f, 0.63f, 0.67f)}};
    fill(shape(0, 36), D2D1::Point2F(0, 0), D2D1::Point2F(phone_w, phone_h), metal, 5);
    brush(D2D1::ColorF(0.008f, 0.009f, 0.012f));
    target_->FillRoundedRectangle(shape(3, 33), solid_.Get());

    constexpr float edge = 8.5f, l = edge, t = edge, r = phone_w - edge, b = phone_h - edge;
    ComPtr<ID2D1RoundedRectangleGeometry> glass;
    if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape(edge, 27.5f), glass.GetAddressOf()))) {
        target_->PushLayer(D2D1::LayerParameters(D2D1::RectF(l, t, r, b), glass.Get()), nullptr);
        // The game in focus fills the upper part: an evening over hills, going into the dark of the page.
        sceneBox(l, t, r - l, b - t, 0, sceneTone(0.05f));
        sceneShade(D2D1::RectF(l, t, r, 236), sceneTone(0.98f), sceneTone(0.34f));
        for (int i = 6; i >= 1; --i) sceneBox(134 - 21 - static_cast<float>(i) * 7, 104 - 21 - static_cast<float>(i) * 7, 42 + static_cast<float>(i) * 14, 42 + static_cast<float>(i) * 14, 21 + static_cast<float>(i) * 7, gray(1, 0.045f));
        sceneBox(134 - 21, 104 - 21, 42, 42, 21, gray(1, 0.92f));
        const auto hills = [&](std::initializer_list<D2D1_POINT_2F> tops, D2D1_COLOR_F ink) {
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory_->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) return;
            sink->BeginFigure(D2D1::Point2F(l, 240), D2D1_FIGURE_BEGIN_FILLED);
            for (const auto& top : tops) sink->AddLine(top);
            sink->AddLine(D2D1::Point2F(r, 240));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) return;
            brush(ink);
            target_->FillGeometry(path.Get(), solid_.Get());
        };
        hills({{l, 150}, {38, 122}, {62, 146}, {92, 112}, {126, 152}, {158, 126}, {r, 156}}, sceneTone(0.56f));
        hills({{l, 172}, {30, 160}, {66, 178}, {104, 148}, {140, 180}, {172, 162}, {r, 176}}, sceneTone(0.36f));
        hills({{l, 196}, {48, 182}, {88, 200}, {132, 180}, {r, 204}}, sceneTone(0.20f));
        auto clear = sceneTone(0.05f); clear.a = 0;
        sceneShade(D2D1::RectF(l, 146, r, 236), clear, sceneTone(0.05f));

        // The hour, the island, the battery.
        sceneText(L"9:41", 40, 27, 11.5f, category_active_font_.Get(), gray(1, 0.95f), true);
        sceneBox(72, 18, 56, 17, 8.5f, D2D1::ColorF(0.004f, 0.004f, 0.006f));
        sceneBox(114, 22.5f, 8, 8, 4, D2D1::ColorF(0.07f, 0.08f, 0.13f));
        for (int i = 0; i < 3; ++i) sceneBox(143 + static_cast<float>(i) * 4, 28.5f - static_cast<float>(i) * 2.2f, 2.6f, 3 + static_cast<float>(i) * 2.2f, 0.8f, gray(1, 0.95f));
        brush(gray(1, 0.6f));
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(159, 22.5f, 175, 31.5f), 2.6f, 2.6f), solid_.Get(), 1);
        sceneBox(160.8f, 24.3f, 10, 5.4f, 1.2f, gray(1, 0.95f));

        // Its name, what is done with it, and the next ones.
        sceneBar(22, 206, 112, 0.95f, 13);
        sceneBar(22, 225, 70, 0.42f, 7);
        scenePlay(22, 243, 92, 29);
        sceneGlass(121, 243, 29, 29, 14.5f, 0.8f);
        sceneGlyph(glyph::phone, 135.5f, 257.5f, 13, 0.95f);
        for (int i = 0; i < 4; ++i) {
            const float x = 22.0f + static_cast<float>(i) * 47.5f, from = 0.86f - 0.17f * static_cast<float>(i);
            const D2D1_GRADIENT_STOP cover[] = {{0, sceneTone(from)}, {1, sceneTone(from * 0.38f)}};
            fill(corners::rect(D2D1::RectF(x, 288, x + 42, 346), 7, 7), D2D1::Point2F(x, 288), D2D1::Point2F(x + 42, 346), cover, 2);
            sceneBox(x + 6, 331, 22, 4, 2, gray(1, 0.55f));
            sceneBox(x + 6, 338, 14, 3, 1.5f, gray(1, 0.30f));
        }
        sceneGlass(20, 358, phone_w - 40, 34, 17, 0.90f);
        static constexpr wchar_t tabs[]{glyph::play, glyph::library, glyph::phone, glyph::people};
        sceneBox(27, 362, 36, 26, 13, gray(1, 0.14f));
        for (int i = 0; i < 4; ++i) sceneGlyph(tabs[i], 45.0f + static_cast<float>(i) * 36.6f, 375, 14, i ? 0.6f : 1.0f);
        sceneBox(72, 400, 56, 3.6f, 1.8f, gray(1, 0.85f));

        // The light of the room across the glass.
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
            sink->BeginFigure(D2D1::Point2F(104, t), D2D1_FIGURE_BEGIN_FILLED);
            for (const auto& point : {D2D1::Point2F(r, t), D2D1::Point2F(r, 196), D2D1::Point2F(34, b), D2D1::Point2F(l, b), D2D1::Point2F(l, 262)}) sink->AddLine(point);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) { brush(gray(1, 0.045f)); target_->FillGeometry(path.Get(), solid_.Get()); }
        }
        target_->PopLayer();
    }
    brush(gray(1, 0.35f)); // The edge that catches the light.
    target_->DrawRoundedRectangle(shape(0.6f, 35.4f), solid_.Get(), 0.8f);
    target_->SetTransform(previous);
}

void Renderer::drawSettingsHero(const settings_ui::Hero& hero, D2D1_RECT_F r, bool tv) {
    if (hero.hud) { drawHudPreview(r, tv); return; }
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
        drawPhonePicture(right - width * 1.72f, r.top + height * 0.10f, width, 8);
        drawPhonePicture(right - width * 1.08f, r.top + height * 0.24f, width, -6);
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
