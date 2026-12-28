// The pictures of layouts and looks (Ustawienia, Dostosuj wygląd, the first steps, the desktop window): a few large flat
// shapes, readable in the smallest tile. The chosen one stands in the player's own colours (the glass tint on the ground,
// the accent on the focused game), the others in greys. The scenes are 480 x 270 and follow the real layouts
// (carousel.hpp, xmb_layout.hpp, flix_layout.hpp, metro_layout.hpp, hub.hpp).
#include "renderer.hpp"
#include "brand_icons.hpp"
#include "desktop_view.hpp"
#include "renderer_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>

using namespace render_detail;
using palette::gray;
using Microsoft::WRL::ComPtr;

namespace {
D2D1_COLOR_F mixed(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return D2D1::ColorF(std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t), std::lerp(a.b, b.b, t));
}
bool colourful(D2D1_COLOR_F c) {
    const float high = std::max({c.r, c.g, c.b}), low = std::min({c.r, c.g, c.b});
    return high > 0.02f && (high - low) / high > 0.12f;
}
// The hue at a strength of its own: a very dark or a pale choice still reads as that colour.
D2D1_COLOR_F vivid(D2D1_COLOR_F c) {
    const float high = std::max({c.r, c.g, c.b}), wanted = std::clamp(high, 0.66f, 0.92f) / high;
    return D2D1::ColorF(c.r * wanted, c.g * wanted, c.b * wanted);
}
float eased(float time, float start, float end) {
    const float t = std::clamp((time - start) / (end - start), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
// Where a row's item stands while the focus glides: the focused slot is wider than the others.
float along(float offset, float slot, float after, float pitch, float left) {
    if (offset >= 1) return slot + after + (offset - 1) * pitch;
    return offset >= 0 ? slot + offset * after : slot + offset * left;
}
float closeness(float offset) { return std::max(0.0f, 1.0f - std::abs(offset)); }
} // namespace

// `colour` 1: the player's colours, 0: greys. `light`: on a light page.
void Renderer::sceneColours(float colour, bool light) {
    const auto accent = uiAccent();
    const auto tint = D2D1_COLOR_F(D2D1::ColorF(glass_colour_));
    const bool own_accent = colourful(accent), own_tint = glass_colour_ && colourful(tint);
    const auto white = D2D1_COLOR_F(D2D1::ColorF(1, 1, 1)), silver = D2D1_COLOR_F(D2D1::ColorF(0.80f, 0.82f, 0.86f)), stone = D2D1_COLOR_F(D2D1::ColorF(0.46f, 0.47f, 0.50f));
    const auto lit = own_accent ? vivid(accent) : own_tint ? vivid(tint) : light ? stone : silver;
    const auto page = own_tint ? vivid(tint) : own_accent ? vivid(accent) : stone;
    const auto tone = [&](D2D1_COLOR_F own, D2D1_COLOR_F grey) { return mixed(grey, own, std::clamp(colour, 0.0f, 1.0f)); };
    const auto lit_now = tone(lit, D2D1::ColorF(0.44f, 0.45f, 0.48f)), page_now = tone(page, stone);
    scene_light_ = light;
    scene_ = {.ground = light ? mixed(white, page_now, 0.11f) : mixed(D2D1::ColorF(0.045f, 0.048f, 0.056f), page_now, 0.09f),
              .glow = page_now, .lit = lit_now, .high = mixed(lit_now, white, 0.36f),
              .edge = light ? mixed(page_now, white, 0.30f) : mixed(D2D1::ColorF(0.05f, 0.05f, 0.06f), page_now, 0.58f),
              .edge_far = light ? mixed(page_now, white, 0.52f) : mixed(D2D1::ColorF(0.05f, 0.05f, 0.06f), page_now, 0.38f)};
}

// White on a dark page, dark on a light one.
D2D1_COLOR_F Renderer::sceneInk(float alpha) const { return scene_light_ ? gray(0.10f, alpha * 0.86f) : gray(1, alpha); }

// From the page's own dark through its colour to the bright one.
D2D1_COLOR_F Renderer::sceneTone(float light, float alpha) const {
    const float t = std::clamp(light, 0.0f, 1.0f);
    auto ink = t < 0.5f ? mixed(scene_.ground, scene_.edge, t * 2) : mixed(scene_.edge, scene_.high, (t - 0.5f) * 2);
    ink.a = alpha;
    return ink;
}

void Renderer::sceneBox(float x, float y, float w, float h, float radius, D2D1_COLOR_F ink) {
    if (ink.a < 0.004f || w <= 0 || h <= 0) return;
    brush(ink);
    if (radius <= 0) target_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), solid_.Get());
    else target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + w, y + h), radius, radius), solid_.Get());
}

// A game: a quiet shape, in the accent as the focus (`lit`) comes to it. `clip`: another shape than the rounded box.
void Renderer::sceneSlab(float x, float y, float w, float h, float radius, float lit, float alpha, ID2D1Geometry* clip) {
    if (alpha < 0.004f || w <= 0 || h <= 0) return;
    const auto rest = sceneInk(0.17f * alpha * (1 - lit));
    if (rest.a >= 0.004f) {
        if (clip) { brush(rest); target_->FillGeometry(clip, solid_.Get()); }
        else sceneBox(x, y, w, h, radius, rest);
    }
    if (lit < 0.004f) return;
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> paint;
    const D2D1_GRADIENT_STOP ends[] = {{0, scene_.high}, {1, scene_.lit}};
    if (FAILED(createStops(ends, 2, stops.GetAddressOf())) ||
        FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(x, y), D2D1::Point2F(x, y + h)), stops.Get(), paint.GetAddressOf()))) return;
    paint->SetOpacity(lit * alpha);
    if (clip) target_->FillGeometry(clip, paint.Get());
    else if (radius <= 0) target_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), paint.Get());
    else target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + w, y + h), radius, radius), paint.Get());
}

// The page; `glow`: a game's picture fills the real one, here its light from the corner.
void Renderer::sceneGround(bool glow, float radius) {
    sceneBox(0, 0, 480, 270, radius, scene_.ground);
    if (!glow) return;
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1RadialGradientBrush> paint;
    auto from = scene_.glow, to = scene_.glow;
    from.a = scene_light_ ? 0.30f : 0.38f; to.a = 0;
    const D2D1_GRADIENT_STOP ends[] = {{0, from}, {1, to}};
    if (FAILED(createStops(ends, 2, stops.GetAddressOf())) ||
        FAILED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(374, 14), {}, 456, 256), stops.Get(), paint.GetAddressOf()))) return;
    if (radius <= 0) target_->FillRectangle(D2D1::RectF(0, 0, 480, 270), paint.Get());
    else target_->FillRoundedRectangle(corners::rect(D2D1::RectF(0, 0, 480, 270), radius, radius), paint.Get());
}

// Words at a size of the scene's own: the format is the interface's, scaled. `y`: their middle.
void Renderer::sceneText(const std::wstring& words, float x, float y, float size, IDWriteTextFormat* format, D2D1_COLOR_F ink, bool centred, float width) {
    if (ink.a < 0.01f || size <= 0) return;
    const float scale = size * 1.22f / std::max(1.0f, typeMetrics(format).line);
    D2D1_MATRIX_3X2_F upright{};
    target_->GetTransform(&upright);
    const float span = centred ? std::max(460.0f, width) : width, room = span / scale;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(centred ? x - span * 0.5f : x, y) * upright);
    textLine(words, 0, 0, room, format, ink, centred ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
    target_->SetTransform(upright);
}

void Renderer::sceneBar(float x, float y, float w, float alpha, float h) { sceneBox(x, y, w, h, std::min(h * 0.5f, 6.0f), sceneInk(alpha)); }
void Renderer::sceneDot(float x, float y, float radius, float lit, float alpha) {
    sceneBox(x - radius, y - radius, radius * 2, radius * 2, radius, sceneInk(alpha * (1 - lit)));
    if (lit > 0.004f) sceneSlab(x - radius, y - radius, radius * 2, radius * 2, radius, 1, lit);
}
void Renderer::scenePanel(float x, float y, float w, float h, float radius) { sceneBox(x, y, w, h, radius, sceneInk(0.085f)); }

// A window over the page.
void Renderer::sceneGlass(float x, float y, float w, float h, float radius, float alpha) {
    auto fill = mixed(scene_.ground, scene_light_ ? D2D1::ColorF(1, 1, 1) : scene_.glow, scene_light_ ? 0.6f : 0.16f);
    fill.a = alpha;
    sceneBox(x, y, w, h, radius, fill);
    brush(sceneInk(0.16f * std::min(1.0f, alpha * 2)));
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x + 0.5f, y + 0.5f, x + w - 0.5f, y + h - 0.5f), radius, radius), solid_.Get(), 1);
}
void Renderer::scenePlay(float x, float y, float w, float h) {
    sceneBox(x, y, w, h, h * 0.5f, gray(1, 0.95f));
    desktopGlyph(desktop_ui::glyph::play, x + w * 0.5f, y + h * 0.5f, h * 0.55f, gray(0.07f));
}
void Renderer::sceneGlyph(wchar_t glyph, float x, float y, float size, float alpha) { desktopGlyph(glyph, x, y, size, gray(1, alpha)); }

// A shade over a part of the scene, from one side to the other.
void Renderer::sceneShade(D2D1_RECT_F r, D2D1_COLOR_F from, D2D1_COLOR_F to, bool across) {
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> shade;
    const D2D1_GRADIENT_STOP ends[] = {{0, from}, {1, to}};
    if (SUCCEEDED(createStops(ends, 2, stops.GetAddressOf())) &&
        SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), across ? D2D1::Point2F(r.right, r.top) : D2D1::Point2F(r.left, r.bottom)),
                                                     stops.Get(), shade.GetAddressOf()))) target_->FillRectangle(r, shade.Get());
}

// Draws `paint` in the scene's own 480 x 270, fitted into the box and cut to its rounded corners.
void Renderer::sceneIn(D2D1_RECT_F box, float radius, float colour, const std::function<void()>& paint) {
    const float zoom = std::min((box.right - box.left) / 480.0f, (box.bottom - box.top) / 270.0f);
    if (zoom <= 0.01f) return;
    const float w = 480 * zoom, h = 270 * zoom, left = (box.left + box.right - w) * 0.5f, top = (box.top + box.bottom - h) * 0.5f;
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(left, top, left + w, top + h), radius, radius), shape.GetAddressOf()))) return;
    const OwnColours own(*this); // sceneInk follows the page by itself.
    sceneColours(colour, light_);
    target_->PushLayer(D2D1::LayerParameters(D2D1::RectF(left, top, left + w, top + h), shape.Get()), nullptr);
    D2D1_MATRIX_3X2_F upright{};
    target_->GetTransform(&upright);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(left, top) * upright);
    paint();
    target_->SetTransform(upright);
    target_->PopLayer();
    brush(sceneInk(0.12f));
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(left + 0.5f, top + 0.5f, left + w - 0.5f, top + h - 0.5f), radius, radius), solid_.Get(), 1);
}

// Układ ekranu głównego. With the focus on it the first game hands over to the second and takes it back.
void Renderer::drawLayoutScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    const float loop = std::fmod(time, 5.0f), moved = eased(loop, 0.2f, 0.75f) - eased(loop, 1.4f, 1.95f);
    sceneIn(picture, std::min(14.0f, (picture.bottom - picture.top) * 0.07f), emphasis, [&] { sceneHome(option, moved); });
}

void Renderer::sceneHome(int option, float moved) {
    const auto near_focus = [&](int k) { return closeness(static_cast<float>(k) - moved); };
    switch (option) {
    default: // Mist: the focused game large at the left, the others in its row.
        sceneGround(true);
        sceneBar(28, 92, std::lerp(150.0f, 112.0f, moved), 0.94f, 20);
        for (int k = 0; k < 9; ++k) {
            const float offset = static_cast<float>(k) - moved, focus = closeness(offset), size = std::lerp(64.0f, 102.0f, focus), x = along(offset, 28, 116, 72, 116);
            if (x < 480) sceneSlab(x, 242 - size, size, size, std::lerp(9.0f, 12.0f, focus), focus, std::clamp(1 + offset, 0.0f, 1.0f));
        }
        break;
    case 1: // XMB: categories across, the open one's games down.
        sceneGround(true);
        for (int k = 0; k < 6; ++k) sceneDot(60 + static_cast<float>(k) * 76, 66, k == 2 ? 24.0f : 15.0f, k == 2 ? 1.0f : 0.0f, 0.2f);
        for (int k = 0; k < 4; ++k) {
            const float offset = static_cast<float>(k) - moved, focus = closeness(offset), size = std::lerp(42.0f, 56.0f, focus), y = 136 + along(offset, 0, 61, 52, 42);
            const float alpha = offset < 0 ? std::max(0.0f, 1 + offset * 1.6f) : 1 - 0.12f * offset;
            sceneSlab(212 - size * 0.5f, y - size * 0.5f, size, size, std::lerp(7.0f, 9.0f, focus), focus, alpha);
            const float high = std::lerp(10.0f, 14.0f, focus);
            sceneBar(256, y - high * 0.5f, std::lerp(84.0f - static_cast<float>(k % 2) * 16, 120.0f, focus), alpha * std::lerp(0.48f, 0.94f, focus), high);
        }
        break;
    case 2: // Flix: the game's picture above, rows of wide covers under it.
        sceneGround(true);
        sceneBar(28, 72, std::lerp(170.0f, 126.0f, moved), 0.94f, 24);
        sceneBar(28, 108, 110, 0.47f, 9);
        for (int k = 0; k < 4; ++k) {
            const float x = 28 + static_cast<float>(k) * 138;
            sceneSlab(x, 140, 128, 76, 9, near_focus(k));
            sceneSlab(x, 228, 128, 76, 9, 0, 0.65f);
        }
        break;
    case 3: // Metro: pages of tiles of several sizes.
        sceneGround(false);
        sceneBar(28, 24, 52, 0.94f, 16); sceneBar(94, 24, 60, 0.33f, 16); sceneBar(168, 24, 60, 0.33f, 16);
        sceneSlab(28, 58, 188, 188, 4, near_focus(0));
        sceneSlab(224, 58, 90, 90, 4, near_focus(1));
        sceneSlab(224, 156, 90, 90, 4);
        sceneBox(322, 58, 90, 90, 4, sceneInk(0.26f)); scenePanel(322, 156, 90, 90, 4);
        sceneSlab(420, 58, 90, 188, 4);
        break;
    case 4: // PSfive: the game's picture on the whole screen, small tiles at the top.
        sceneGround(true);
        for (int k = 0; k < 7; ++k) {
            const float offset = static_cast<float>(k) - moved, focus = closeness(offset), size = std::lerp(48.0f, 72.0f, focus);
            sceneSlab(along(offset, 28, 84, 56, 84), 26, size, size, std::lerp(8.0f, 11.0f, focus), focus, std::clamp(1 + offset * 1.4f, 0.0f, 1.0f));
        }
        sceneBar(28, 164, std::lerp(168.0f, 124.0f, moved), 0.94f, 22);
        sceneBox(28, 204, 96, 30, 15, sceneInk(1)); sceneDot(148, 219, 15, 0, 0.2f);
        break;
    case 5: // Snitch: even covers, round shortcuts under them.
        sceneGround(false);
        sceneDot(42, 34, 12, 0, 0.2f); sceneBar(408, 28, 44, 0.56f, 12);
        for (int k = 0; k < 5; ++k) sceneSlab(28 + static_cast<float>(k) * 112, 76, 104, 104, 7, near_focus(k));
        for (int k = 0; k < 5; ++k) sceneDot(160 + static_cast<float>(k) * 40, 222, 14, 0, 0.2f);
        break;
    case 6: { // Blades: pages lying over each other, their edges at the side.
        sceneGround(true);
        float x = 28;
        for (int k = 0; k < 6 && x < 440; ++k) {
            const float focus = near_focus(k), w = std::lerp(70.0f, 170.0f, focus);
            sceneSlab(x, 34, w, 104, 9, focus);
            x += w + 10;
        }
        for (int k = 0; k < 3; ++k) scenePanel(28 + static_cast<float>(k) * 122, 152, 112, 84, 9);
        // Each edge bulges in the middle, as the pages' own.
        ComPtr<ID2D1Geometry> edge;
        if (FAILED(brand_icons::build(factory_.Get(), {"", "M10 0H90V270H10V206Q10 186 3 170V100Q3 84 10 64Z"}, edge.GetAddressOf()))) break;
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        for (int k = 0; k < 2; ++k) {
            target_->SetTransform(D2D1::Matrix3x2F::Translation(k ? 438.0f : 400.0f, 0) * upright);
            brush(k ? scene_.edge_far : scene_.edge); target_->FillGeometry(edge.Get(), solid_.Get());
            brush(gray(1, 0.10f)); target_->DrawGeometry(edge.Get(), solid_.Get(), 1);
        }
        target_->SetTransform(upright);
        break;
    }
    case 7: // Glassy: a list, the poster and the words on glass.
        sceneGround(true);
        scenePanel(24, 24, 126, 222, 13);
        for (int k = 0; k < 4; ++k) {
            static constexpr float widths[4] = {50, 38, 46, 34};
            const float y = 38 + static_cast<float>(k) * 50, focus = near_focus(k);
            sceneSlab(36, y, 38, 38, 7, focus);
            sceneBar(84, y + 14, widths[k], std::lerp(0.47f, 0.94f, focus), 10);
        }
        sceneSlab(164, 24, 148, 222, 13, 1);
        scenePanel(326, 24, 130, 104, 13); sceneBar(344, 66, std::lerp(94.0f, 74.0f, moved), 0.94f, 20);
        scenePanel(326, 142, 130, 104, 13); sceneBox(344, 198, 94, 28, 14, sceneInk(1));
        break;
    case 8: { // Strips: slanted strips of the whole height, the focused one wide.
        sceneGround(false);
        constexpr float tilt = 20;
        float x = -40;
        for (int k = 0; k < 7 && x < 500; ++k) {
            const float focus = closeness(static_cast<float>(k) - 1 - moved), w = std::lerp(74.0f, 196.0f, focus);
            ComPtr<ID2D1PathGeometry> strip;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory_->CreatePathGeometry(strip.GetAddressOf())) || FAILED(strip->Open(sink.GetAddressOf()))) break;
            sink->BeginFigure(D2D1::Point2F(x + tilt, 0), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(x + w + tilt, 0)); sink->AddLine(D2D1::Point2F(x + w - tilt, 270)); sink->AddLine(D2D1::Point2F(x - tilt, 270));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) break;
            sceneSlab(x, 0, w, 270, 0, focus, 1, strip.Get());
            x += w + 10;
        }
        sceneBox(std::lerp(84.0f, 168.0f, moved), 214, std::lerp(120.0f, 92.0f, moved), 18, 6, gray(1, 0.94f));
        break;
    }
    case 9: { // Gablota: a box and its disc, the name beside them, the others paler over and under it.
        sceneSlab(146, 118, 104, 104, 52, 0);
        sceneSlab(48, 44, 128, 178, 5, 1);
        for (int k = -2; k <= 3; ++k) {
            static constexpr float widths[6] = {112, 150, 176, 132, 158, 120};
            const float d = static_cast<float>(k) - moved, away = std::min(std::abs(d), 2.6f), open = std::clamp(1 - away, 0.0f, 1.0f);
            if (away > 2.5f) continue;
            const float h = std::lerp(16.0f, 34.0f, open), y = 128 + d * std::lerp(36.0f, 48.0f, open) - h * 0.5f;
            sceneBar(280, y, widths[k + 2], std::lerp(0.30f / (1 + away), 0.94f, open), h);
        }
        break;
    }
    }
}

// Menu gry: beside the cover (0), a large window (1), a column from the right (2).
void Renderer::drawMenuScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    // At rest the menu stands open; with the focus it comes in again and its choice steps down.
    const bool moving = emphasis > 0.5f && time > 0;
    const float loop = std::fmod(time, 5.0f), in = moving ? eased(loop, 0, 0.45f) : 1.0f;
    const int lit = moving ? static_cast<int>(loop) % 4 : 0;
    sceneIn(picture, 14, emphasis, [&] {
        sceneHome(0, 0);
        static constexpr float widths[5] = {58, 78, 66, 84, 52};
        const auto rows = [&](int count, float x, float y, float w, float h, float step) {
            for (int k = 0; k < count; ++k) {
                const float top = y + static_cast<float>(k) * step;
                const bool here = k == lit;
                if (here) sceneBox(x, top, w, h, h * 0.32f, sceneInk(0.95f * in));
                auto ink = here ? scene_.ground : sceneInk(0.55f);
                ink.a *= in;
                sceneBox(x + h * 0.42f, top + h * 0.5f - 5, 10, 10, 5, ink);
                sceneBox(x + h * 0.42f + 20, top + h * 0.5f - 3.5f, std::min(widths[k], w - h - 22), 7, 3.5f, ink);
            }
        };
        if (option == 0) {
            const float y = 78 + (1 - in) * 8;
            sceneGlass(140, y, 146, 164, 13, 0.97f * in);
            rows(4, 149, y + 9, 128, 32, 38);
        } else if (option == 1) {
            sceneBox(0, 0, 480, 270, 0, sceneTone(0, 0.70f * in));
            const float y = 22 + (1 - in) * 10;
            sceneGlass(136, y, 208, 226, 16, 0.97f * in);
            sceneSlab(150, y + 14, 48, 48, 8, 1, in); sceneBar(210, y + 24, 92, 0.94f * in, 12); sceneBar(210, y + 44, 60, 0.47f * in, 8);
            rows(4, 148, y + 74, 184, 32, 36);
        } else {
            sceneBox(0, 0, 480, 270, 0, sceneTone(0, 0.45f * in));
            const float x = 480 - 184 * in;
            sceneGlass(x, 10, 174, 250, 16, 0.97f);
            sceneSlab(x + 12, 22, 150, 58, 10, 1);
            rows(4, x + 12, 92, 150, 34, 40);
        }
    });
}

// Pasek i widżety: the bottom bar and the drawer (0), or everything in the side panel (1).
void Renderer::drawPanelScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    if (option < 2) option = 1 - option; // As they are chosen: together first. Below 1 is together.
    const bool moving = emphasis > 0.5f && time > 0;
    const float loop = std::fmod(time, 5.0f), bar_in = moving ? eased(loop, 0, 0.5f) : 1.0f, panel_in = moving ? eased(loop, option ? 0.0f : 0.7f, option ? 0.5f : 1.2f) : 1.0f;
    sceneIn(picture, 14, emphasis, [&] {
        sceneHome(0, 0);
        sceneBox(0, 0, 480, 270, 0, sceneTone(0, 0.45f * panel_in));
        const float w = option ? 206.0f : 170.0f, x = 480 - (w + 10) * panel_in, inside = option ? w - 42 : w;
        const float content_x = option == 1 ? x + 42 : x, rail_x = option == 1 ? x : x + w - 41; // 2: its icons at the screen's edge.
        sceneGlass(x, 10, w, 250, 16, 0.97f);
        sceneBar(content_x + 14, 26, 62, 0.94f, 16);
        sceneSlab(content_x + 12, 56, inside - 24, 62, 10, 1);
        for (int k = 0; k < 4; ++k) {
            const float half = (inside - 32) * 0.5f;
            sceneBox(content_x + 12 + static_cast<float>(k % 2) * (half + 8), 126 + static_cast<float>(k / 2) * 63, half, 55, 9, sceneInk(0.13f));
        }
        if (option) { // Its rail: the lit section steps down.
            sceneBox(option == 1 ? x + 40 : rail_x, 22, 1, 226, 0, sceneInk(0.16f));
            const int lit = moving ? static_cast<int>(loop / 0.9f) % 5 : 0;
            for (int k = 0; k < 5; ++k) sceneDot(rail_x + 20, 40 + static_cast<float>(k) * 47, k == lit ? 13.0f : 9.0f, 0, k == lit ? 0.95f : 0.28f);
        } else { // The bottom bar: round buttons in a pill.
            const float y = 270 - 54 * bar_in;
            sceneGlass(46, y, 222, 44, 22, 0.97f);
            for (int k = 0; k < 5; ++k) sceneDot(76 + static_cast<float>(k) * 40.5f, y + 22, k == 2 ? 15.0f : 10.0f, 0, k == 2 ? 0.95f : 0.28f);
        }
    });
}

// Launchme otwiera się jako: a TV on its stand with the shelves on it (0), or a window on a monitor (1).
void Renderer::drawFaceScene(int option, D2D1_RECT_F picture, float emphasis) {
    sceneIn(picture, 14, emphasis, [&] {
        sceneGround(true);
        const float l = option ? 112.0f : 76.0f, t = option ? 34.0f : 40.0f, w = 480 - 2 * l, h = option ? 158.0f : 172.0f;
        const float foot = t + h;
        if (option) { // A monitor: one leg on a plate.
            sceneBox(228, foot, 24, 26, 0, sceneInk(0.34f));
            sceneBox(188, foot + 24, 104, 9, 4.5f, sceneInk(0.5f));
        } else for (const float x : {140.0f, 322.0f}) sceneBox(x, foot + 2, 18, 20, 3, sceneInk(0.42f)); // A TV: two feet.
        sceneBox(l - 6, t - 6, w + 12, h + 12, 12, sceneInk(0.62f));
        sceneBox(l, t, w, h, 7, sceneTone(0, 0.92f));
        if (!option) {
            sceneBar(l + 20, t + 18, 92, 0.94f, 13);
            for (int k = 0; k < 4; ++k) sceneSlab(l + 20 + static_cast<float>(k) * 78, t + 50, 68, 90, 7, k == 0 ? 1.0f : 0.0f);
            for (int k = 0; k < 3; ++k) sceneDot(l + w * 0.5f - 18 + static_cast<float>(k) * 18, t + 157, 4, 0, k == 0 ? 0.9f : 0.35f);
            return;
        }
        sceneBox(l + 18, t + 16, w - 36, h - 32, 6, sceneInk(0.16f));
        sceneBox(l + 18, t + 16, 54, h - 32, 6, sceneInk(0.12f));
        for (int k = 0; k < 4; ++k) sceneBar(l + 27, t + 34 + static_cast<float>(k) * 18, k == 0 ? 36.0f : 28.0f, k == 0 ? 0.9f : 0.4f, 6);
        for (int k = 0; k < 3; ++k) sceneDot(l + w - 28 - static_cast<float>(k) * 11, t + 24, 2.6f, 0, 0.6f);
        for (int k = 0; k < 8; ++k) sceneSlab(l + 82 + static_cast<float>(k % 4) * 38, t + 36 + static_cast<float>(k / 4) * 50, 32, 44, 4, k == 0 ? 1.0f : 0.0f);
    });
}

// Szczegóły gry: the whole page (0), or a card over the home (1).
void Renderer::drawDetailsScene(int option, D2D1_RECT_F picture, float emphasis) {
    sceneIn(picture, 14, emphasis, [&] {
        const auto page = [&](float radius) {
            sceneGround(true, radius);
            sceneSlab(28, 28, 104, 138, 11, 1);
            sceneBar(150, 44, 190, 0.94f, 24);
            sceneBar(150, 82, 58, 0.56f, 9); sceneBar(218, 82, 40, 0.34f, 9); sceneBar(268, 82, 66, 0.34f, 9);
            sceneBox(150, 128, 104, 36, 18, sceneInk(1));
            for (int k = 0; k < 3; ++k) sceneDot(284 + static_cast<float>(k) * 44, 146, 18, 0, 0.2f);
            scenePanel(28, 184, 204, 62, 11);
            sceneBar(44, 200, 150, 0.47f, 8); sceneBar(44, 218, 108, 0.33f, 8);
            for (int k = 0; k < 2; ++k) { scenePanel(244 + static_cast<float>(k) * 108, 184, 100, 62, 11); sceneBar(260 + static_cast<float>(k) * 108, 207, 52, 0.80f, 16); }
        };
        if (!option) { page(0); return; }
        sceneHome(0, 0);
        sceneBox(0, 0, 480, 270, 0, sceneTone(0, 0.66f));
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(0.78f, 0.78f) * D2D1::Matrix3x2F::Translation(52.8f, 29.7f) * upright);
        page(18);
        brush(sceneInk(0.26f)); target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(0.5f, 0.5f, 479.5f, 269.5f), 18, 18), solid_.Get(), 1.4f);
        target_->SetTransform(upright);
    });
}
