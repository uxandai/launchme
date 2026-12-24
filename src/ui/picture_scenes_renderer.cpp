// The pictures of layouts and looks (Ustawienia, Dostosuj wygląd, the first steps, the desktop window): invented games
// drawn from paths, every one in the player's own colours: the glass tint, else the accent over graphite. The scenes are
// 480 x 270 and follow the real layouts (carousel.hpp, xmb_layout.hpp, flix_layout.hpp, metro_layout.hpp, hub.hpp).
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
struct Shape { const char* path; float light; float stroke = 0; };
struct Art { const wchar_t* name; std::array<float, 3> sky; std::vector<Shape> shapes; }; // The sky's lightness from the top down.
constexpr int art_count = 8;
enum { emberfall, neon_run, mosswood, sunscar, tidebound, orbit, ashgate, sugar_hills };
const std::array<Art, art_count>& arts() {
    static const std::array<Art, art_count> all{{
    {L"Emberfall", {0.752f, 0.469f, 0.154f}, {
        {"M104 140A46 46 0 1 0 196 140A46 46 0 1 0 104 140Z", 0.898f},
        {"M0 210 60 130 110 185 165 105 230 190 300 135V300H0Z", 0.252f},
        {"M0 245 80 190 150 235 220 180 300 230V300H0Z", 0.127f},
        {"M146 235l4-46 4 46 10 65h-28z", 0.049f},
    }},
    {L"Neon Run", {0.639f, 0.351f, 0.05f}, {
        {"M88 130A62 62 0 1 0 212 130A62 62 0 1 0 88 130Z", 0.552f},
        {"M80 140H220V146H80ZM80 156H220V164H80ZM80 174H220V184H80Z", 0.05f},
        {"M0 120H44V300H0ZM50 160H86V300H50ZM214 150H248V300H214ZM254 100H300V300H254Z", 0.088f},
        {"M150 200 20 300H280Z", 0.03f},
        {"M150 200 90 300M150 200 210 300M60 270H240M100 238H200", 0.639f, 3.0f},
    }},
    {L"Mosswood", {0.856f, 0.47f, 0.141f}, {
        {"M156 95A34 34 0 1 0 224 95A34 34 0 1 0 156 95Z", 0.974f},
        {"M0 220Q80 160 150 205T300 180V300H0Z", 0.282f},
        {"M50 300 74 110 98 300ZM110 300 128 160 146 300ZM204 300 232 90 260 300Z", 0.101f},
        {"M154 262A6 6 0 1 0 166 262A6 6 0 1 0 154 262ZM172 250A4 4 0 1 0 180 250A4 4 0 1 0 172 250Z", 0.899f},
    }},
    {L"Sunscar", {0.878f, 0.621f, 0.271f}, {
        {"M180 90A40 40 0 1 0 260 90A40 40 0 1 0 180 90Z", 0.96f},
        {"M0 200Q90 130 170 190T300 170V300H0Z", 0.443f},
        {"M0 250Q120 180 300 245V300H0Z", 0.229f},
        {"M96 208l22-70 22 70z", 0.14f},
    }},
    {L"Tidebound", {0.909f, 0.483f, 0.118f}, {
        {"M170 60 206 200H134Z", 0.977f},
        {"M166 70V205H88Z", 0.897f},
        {"M84 212H226L200 244H112Z", 0.114f},
        {"M0 238Q40 214 80 238T160 238 240 238 320 238V300H0Z", 0.303f},
        {"M0 262Q40 242 80 262T160 262 240 262 320 262V300H0Z", 0.167f},
    }},
    {L"Orbit 9", {0.563f, 0.234f, 0.032f}, {
        {"M38 60A2 2 0 1 0 42 60A2 2 0 1 0 38 60ZM88.4 30A1.6 1.6 0 1 0 91.6 30A1.6 1.6 0 1 0 88.4 30ZM247.8 50A2.2 2.2 0 1 0 252.2 50A2.2 2.2 0 1 0 247.8 50ZM268.4 150A1.6 1.6 0 1 0 271.6 150A1.6 1.6 0 1 0 268.4 150ZM28 180A2 2 0 1 0 32 180A2 2 0 1 0 28 180Z", 1.0f},
        {"M80 150A70 70 0 1 0 220 150A70 70 0 1 0 80 150Z", 0.712f},
        {"M80 150a70 70 0 0 0 140 0 90 40 0 0 1-140 0", 0.45f},
        {"M32 152A118 24 0 1 0 268 152A118 24 0 1 0 32 152Z", 0.893f, 8.0f},
        {"M84 128A70 70 0 0 1 216 128Q150 152 84 128", 0.712f},
    }},
    {L"Ashgate", {0.501f, 0.188f, 0.034f}, {
        {"M0 300 96 130H204L300 300Z", 0.052f},
        {"M116 130H184L170 158H130Z", 0.819f},
        {"M150 158 138 220 160 250 146 300H176L172 250 160 214 168 158Z", 0.608f},
        {"M124 86A26 26 0 1 0 176 86A26 26 0 1 0 124 86Z", 0.105f},
        {"M164 70A20 20 0 1 0 204 70A20 20 0 1 0 164 70Z", 0.137f},
        {"M100 66A18 18 0 1 0 136 66A18 18 0 1 0 100 66Z", 0.084f},
    }},
    {L"Sugar Hills", {0.904f, 0.714f, 0.71f}, {
        {"M46 90A24 24 0 1 0 94 90A24 24 0 1 0 46 90ZM66 84A30 30 0 1 0 126 84A30 30 0 1 0 66 84ZM104 94A20 20 0 1 0 144 94A20 20 0 1 0 104 94Z", 1.0f},
        {"M0 230Q80 140 170 220T300 190V300H0Z", 0.651f},
        {"M0 270Q140 200 300 260V300H0Z", 0.479f},
        {"M206 140H216V220H206Z", 1.0f},
        {"M181 132A30 30 0 1 0 241 132A30 30 0 1 0 181 132Z", 0.581f},
        {"M195 132A16 16 0 1 0 227 132A16 16 0 1 0 195 132Z", 0.883f},
    }},
    }};
    return all;
}
constexpr float art_box = 300, art_pixels = 480, soft_pixels = 30;

D2D1_COLOR_F mixed(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return D2D1::ColorF(std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t), std::lerp(a.b, b.b, t));
}
float brightness(D2D1_COLOR_F c) { return c.r * 0.3f + c.g * 0.59f + c.b * 0.11f; }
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

// Three tones carry the whole picture: dark, middle and light of one hue.
void Renderer::sceneColours() {
    const auto graphite = D2D1::ColorF(0x5B6373);
    const auto accent = uiAccent();
    const float high = std::max({accent.r, accent.g, accent.b}), low = std::min({accent.r, accent.g, accent.b});
    D2D1_COLOR_F hue = glass_colour_ ? D2D1_COLOR_F(D2D1::ColorF(glass_colour_)) : mixed(graphite, accent, high > 0.01f ? 0.75f * (high - low) / high : 0.0f);
    const float light = std::max(0.02f, brightness(hue)), wanted = 0.36f;
    hue = D2D1::ColorF(std::min(1.0f, hue.r * wanted / light), std::min(1.0f, hue.g * wanted / light), std::min(1.0f, hue.b * wanted / light));
    hue = mixed(hue, D2D1::ColorF(wanted, wanted, wanted), 0.12f);
    const std::array<D2D1_COLOR_F, 3> tones{D2D1::ColorF(hue.r * 0.14f + 0.012f, hue.g * 0.14f + 0.012f, hue.b * 0.14f + 0.016f), hue, mixed(hue, D2D1::ColorF(1, 1, 1), 0.70f)};
    for (size_t i = 0; i < 3; ++i) if (std::abs(tones[i].r - scene_tones_[i].r) + std::abs(tones[i].g - scene_tones_[i].g) + std::abs(tones[i].b - scene_tones_[i].b) > 0.004f) {
        scene_tones_ = tones;
        for (auto& art : scene_art_) art = {}; // Painted again.
        return;
    }
}

D2D1_COLOR_F Renderer::sceneTone(float light, float alpha) const {
    const float t = std::min(1.0f, light * 0.92f);
    auto ink = t < 0.5f ? mixed(scene_tones_[0], scene_tones_[1], t * 2) : mixed(scene_tones_[1], scene_tones_[2], (t - 0.5f) * 1.25f);
    ink.a = alpha;
    return ink;
}

// A game's picture, painted once and kept; `soft`: a tiny one, blurred by being stretched.
ID2D1BitmapBrush* Renderer::sceneArt(int game, bool soft) {
    auto& kept = scene_art_[static_cast<size_t>(game) + (soft ? art_count : 0)];
    if (kept.brush) return kept.brush.Get();
    const float pixels = soft ? soft_pixels : art_pixels, zoom = pixels / art_box;
    ComPtr<ID2D1BitmapRenderTarget> canvas;
    if (FAILED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(pixels, pixels), canvas.GetAddressOf()))) return nullptr;
    const auto& art = arts()[static_cast<size_t>(game)];
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> sky;
    const D2D1_GRADIENT_STOP shades[] = {{0, sceneTone(art.sky[0])}, {0.55f, sceneTone(art.sky[1])}, {1, sceneTone(art.sky[2])}};
    if (FAILED(canvas->CreateSolidColorBrush(sceneTone(0), ink.GetAddressOf())) || FAILED(canvas->CreateGradientStopCollection(shades, 3, stops.GetAddressOf())) ||
        FAILED(canvas->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, art_box)), stops.Get(), sky.GetAddressOf()))) return nullptr;
    canvas->BeginDraw();
    canvas->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom));
    canvas->FillRectangle(D2D1::RectF(0, 0, art_box, art_box), sky.Get());
    for (const auto& shape : art.shapes) {
        ComPtr<ID2D1Geometry> geometry;
        if (FAILED(brand_icons::build(factory_.Get(), {"", shape.path}, geometry.GetAddressOf()))) continue;
        ink->SetColor(sceneTone(shape.light));
        if (shape.stroke > 0) canvas->DrawGeometry(geometry.Get(), ink.Get(), shape.stroke);
        else canvas->FillGeometry(geometry.Get(), ink.Get());
    }
    if (FAILED(canvas->EndDraw()) || FAILED(canvas->GetBitmap(kept.bitmap.ReleaseAndGetAddressOf()))) return nullptr;
    if (FAILED(target_->CreateBitmapBrush(kept.bitmap.Get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                          D2D1::BrushProperties(), kept.brush.ReleaseAndGetAddressOf()))) return nullptr;
    return kept.brush.Get();
}

// The picture over a box, cut to its shape; `clip`: another shape than the rounded box.
void Renderer::scenePicture(int game, float x, float y, float w, float h, float radius, float alpha, ID2D1Geometry* clip, bool soft) {
    if (alpha < 0.004f || w <= 0 || h <= 0) return;
    auto* paint = sceneArt(game, soft);
    if (!paint) return;
    const float pixels = soft ? soft_pixels : art_pixels, size = std::max(w, h), zoom = size / pixels;
    // A wide one keeps the middle of the picture, a little above its centre.
    paint->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(x + (w - size) * 0.5f, y + (h - size) * (w > h ? 0.44f : 0.5f)));
    paint->SetOpacity(alpha);
    if (clip) target_->FillGeometry(clip, paint);
    else if (radius <= 0) target_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), paint);
    else target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + w, y + h), radius, radius), paint);
}

void Renderer::sceneBox(float x, float y, float w, float h, float radius, D2D1_COLOR_F ink) {
    if (ink.a < 0.004f || w <= 0 || h <= 0) return;
    brush(ink);
    if (radius <= 0) target_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), solid_.Get());
    else target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + w, y + h), radius, radius), solid_.Get());
}

void Renderer::sceneRing(float x, float y, float w, float h, float radius, float alpha) {
    if (alpha < 0.004f) return;
    auto ink = mixed(uiAccent(), D2D1::ColorF(1, 1, 1), 0.35f);
    ink.a = alpha;
    brush(ink);
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x - 3, y - 3, x + w + 3, y + h + 3), radius + 3, radius + 3), solid_.Get(), 2);
}

void Renderer::sceneCover(int game, float x, float y, float w, float h, float radius, float focus, bool named, float alpha) {
    if (x > 480 || x + w < 0) return;
    sceneBox(x + 1, y + 4, w - 2, h, radius, gray(0, 0.22f * alpha)); // Its shadow.
    scenePicture(game, x, y, w, h, radius, alpha);
    if (named) sceneName(game, x + w * 0.5f, y + h * 0.13f, std::max(6.0f, w * 0.115f), alpha, true);
    sceneRing(x, y, w, h, radius, focus * alpha);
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

void Renderer::sceneName(int game, float x, float y, float size, float alpha, bool centred) {
    std::wstring name = arts()[static_cast<size_t>(game)].name;
    for (auto& letter : name) if (letter >= L'a' && letter <= L'z') letter = static_cast<wchar_t>(letter - L'a' + L'A');
    sceneText(name, x + size * 0.03f, y + size * 0.07f, size, category_active_font_.Get(), gray(0, 0.45f * alpha), centred);
    sceneText(name, x, y, size, category_active_font_.Get(), gray(1, alpha), centred);
}

void Renderer::sceneBar(float x, float y, float w, float alpha, float h) { sceneBox(x, y, w, h, h * 0.5f, gray(1, alpha)); }
void Renderer::sceneGlass(float x, float y, float w, float h, float radius, float alpha) {
    auto fill = sceneTone(0.10f, alpha);
    sceneBox(x, y, w, h, radius, fill);
    brush(gray(1, 0.14f * std::min(1.0f, alpha * 2)));
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x + 0.5f, y + 0.5f, x + w - 0.5f, y + h - 0.5f), radius, radius), solid_.Get(), 1);
}
void Renderer::scenePlay(float x, float y, float w, float h, float focus) {
    sceneBox(x, y, w, h, h * 0.5f, gray(1, 0.95f));
    desktopGlyph(desktop_ui::glyph::play, x + w * 0.5f, y + h * 0.5f, h * 0.55f, gray(0.07f));
    sceneRing(x, y, w, h, h * 0.5f, focus);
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

// A game's picture behind everything, darkened; two of them cross-fade while the focus moves.
void Renderer::sceneBackdrop(int game, int next, float moved, float dark, bool soft) {
    scenePicture(game, 0, 0, 480, 270, 0, 1, nullptr, soft);
    if (next != game) scenePicture(next, 0, 0, 480, 270, 0, moved, nullptr, soft);
    sceneBox(0, 0, 480, 270, 0, sceneTone(0.02f, dark));
}

// Draws `paint` in the scene's own 480 x 270, fitted into the box and cut to its rounded corners.
void Renderer::sceneIn(D2D1_RECT_F box, float radius, const std::function<void()>& paint) {
    const float zoom = std::min((box.right - box.left) / 480.0f, (box.bottom - box.top) / 270.0f);
    if (zoom <= 0.01f) return;
    const float w = 480 * zoom, h = 270 * zoom, left = (box.left + box.right - w) * 0.5f, top = (box.top + box.bottom - h) * 0.5f;
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(left, top, left + w, top + h), radius, radius), shape.GetAddressOf()))) return;
    const OwnColours own(*this); // Its pictures and the words on them.
    sceneColours();
    target_->PushLayer(D2D1::LayerParameters(D2D1::RectF(left, top, left + w, top + h), shape.Get()), nullptr);
    D2D1_MATRIX_3X2_F upright{};
    target_->GetTransform(&upright);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(left, top) * upright);
    paint();
    target_->SetTransform(upright);
    target_->PopLayer();
    brush(gray(1, 0.14f));
    target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(left + 0.5f, top + 0.5f, left + w - 0.5f, top + h - 0.5f), radius, radius), solid_.Get(), 1);
}

// Układ ekranu głównego. With the focus on it the first game hands over to the second and takes it back.
void Renderer::drawLayoutScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    const float loop = std::fmod(time, 5.0f), moved = eased(loop, 0.2f, 0.75f) - eased(loop, 1.4f, 1.95f);
    const float ring = 0.75f + 0.25f * emphasis;
    sceneIn(picture, std::min(14.0f, (picture.bottom - picture.top) * 0.07f), [&] { sceneHome(option, moved, ring); });
}

void Renderer::sceneHome(int option, float moved, float ring) {
    const auto white = [](float alpha) { return gray(1, alpha); };
    const auto dark = [&](float alpha) { return sceneTone(0.02f, alpha); };
    const D2D1_RECT_F all = D2D1::RectF(0, 0, 480, 270);
    auto* const strong = settings_body_font_.Get();
    // The title of the focused game: one goes, the next comes.
    const auto title = [&](int game, int next, float x, float y, float size) {
        sceneName(game, x, y, size, std::max(0.0f, 1 - moved * 2));
        sceneName(next, x, y, size, std::max(0.0f, moved * 2 - 1));
    };
    switch (option) {
    default: { // Mist: the focused game large at the left, the others in its row.
        sceneBackdrop(emberfall, neon_run, moved, 0.12f);
        sceneShade(D2D1::RectF(0, 100, 480, 270), dark(0), dark(0.94f));
        title(emberfall, neon_run, 26, 76, 32);
        for (int k = 0; k < art_count + 1; ++k) {
            const float offset = static_cast<float>(k) - moved, focus = closeness(offset), size = std::lerp(52.0f, 92.0f, focus);
            sceneCover(k % art_count, along(offset, 24, 106, 58, 106), 234 - size, size, size, std::lerp(8.0f, 11.0f, focus), focus * ring, false, std::clamp(1 + offset, 0.0f, 1.0f));
        }
        sceneText(arts()[moved < 0.5f ? emberfall : neon_run].name, 26, 250, 10.5f, strong, white(0.95f));
        sceneGlass(392, 22, 68, 42, 9, 0.5f); sceneBar(400, 32, 34, 0.8f); sceneBar(400, 41, 48, 0.4f, 3); sceneBar(400, 48, 40, 0.4f, 3);
        break;
    }
    case 1: { // XMB: categories across, the open one's games down.
        sceneBackdrop(tidebound, orbit, moved, 0.45f, true);
        static constexpr int column[7] = {sugar_hills, neon_run, tidebound, ashgate, emberfall, sunscar, mosswood};
        for (int k = 0; k < 7; ++k) {
            const float size = k == 2 ? 46.0f : 34.0f;
            sceneCover(column[k], 20 + static_cast<float>(k) * 58 + (k > 2 ? 10.0f : k == 2 ? -2.0f : 0.0f), 57 - size * 0.5f, size, size, 8, 0, false, k == 2 ? 1.0f : 0.72f);
        }
        static constexpr int list[5] = {tidebound, orbit, mosswood, emberfall, sunscar};
        for (int k = 0; k < 5; ++k) {
            const float offset = static_cast<float>(k) - moved, focus = closeness(offset), size = std::lerp(30.0f, 40.0f, focus), y = 122 + along(offset, 0, 44, 39, 39);
            const float alpha = offset < 0 ? std::max(0.0f, 1 + offset * 1.6f) : 1 - 0.17f * offset;
            sceneCover(list[k], 157 - size * 0.5f, y - size * 0.5f, size, size, 6, focus * ring, false, alpha);
            sceneText(arts()[static_cast<size_t>(list[k])].name, 192, y, std::lerp(10.0f, 13.0f, focus), strong, white(alpha * std::lerp(0.75f, 1.0f, focus)));
        }
        title(tidebound, orbit, 330, 232, 24);
        break;
    }
    case 2: { // Flix: the game's picture above, rows of wide covers under it.
        sceneBackdrop(ashgate, neon_run, moved, 0.05f);
        sceneShade(D2D1::RectF(0, 40, 480, 200), dark(0), dark(0.96f));
        sceneBox(0, 200, 480, 70, 0, dark(0.96f));
        sceneGlass(150, 12, 180, 20, 10, 0.5f); sceneBox(153, 15, 50, 14, 7, white(0.28f));
        for (int k = 0; k < 3; ++k) sceneBar(216 + static_cast<float>(k) * 39, 20, 26, 0.55f, 4);
        title(ashgate, neon_run, 24, 121, 36);
        sceneText(tr(L"Ostatnio grane"), 25, 156, 10, strong, white(0.95f));
        static constexpr int first[4] = {ashgate, neon_run, sunscar, sugar_hills}, second[4] = {mosswood, tidebound, emberfall, orbit};
        for (int k = 0; k < 4; ++k) {
            const float x = 24 + static_cast<float>(k) * 132;
            scenePicture(first[k], x, 168, 124, 72, 8);
            sceneName(first[k], x + 62, 218, 13, 1, true);
            sceneRing(x, 168, 124, 72, 8, closeness(static_cast<float>(k) - moved) * ring);
            scenePicture(second[k], x, 252, 124, 72, 8, 0.6f);
        }
        break;
    }
    case 3: { // Metro: pages of tiles of several sizes.
        const bool light = metroLight();
        if (light) sceneBox(0, 0, 480, 270, 0, sceneTone(1.0f)); else sceneShade(all, sceneTone(0.20f), sceneTone(0.05f), true);
        const auto ink = [&](float alpha) { return light ? gray(0.06f, alpha) : white(alpha); };
        const std::wstring tabs[4] = {tr(L"Gry"), tr(L"Platformy"), tr(L"Kolekcje"), tr(L"Sklep")};
        float x = 24;
        for (int k = 0; k < 4; ++k) {
            sceneText(tabs[k], x, 28, 17, menu_font_.Get(), ink(k ? 0.45f : 1.0f));
            x += textAdvance(tabs[k], menu_font_.Get()) * 17 * 1.22f / std::max(1.0f, typeMetrics(menu_font_.Get()).line) + 15;
        }
        scenePicture(neon_run, 24, 50, 164, 164, 3); sceneName(neon_run, 36, 194, 20);
        static constexpr int two[2] = {sunscar, mosswood};
        for (int k = 0; k < 2; ++k) scenePicture(two[k], 196, 50 + static_cast<float>(k) * 84, 80, 80, 3);
        struct Tile { float tone; wchar_t icon; const wchar_t* label; };
        const Tile tiles[4] = {{0.47f, desktop_ui::glyph::library, tr(L"Biblioteka")}, {0.36f, desktop_ui::glyph::settings, tr(L"Ustawienia")},
                               {0.29f, desktop_ui::glyph::shop, tr(L"Sklepy")}, {0.41f, desktop_ui::glyph::game, tr(L"Emulacja")}};
        for (int k = 0; k < 4; ++k) {
            const float left = 284 + static_cast<float>(k % 2) * 84, top = 50 + static_cast<float>(k / 2) * 84;
            sceneBox(left, top, 80, 80, 3, sceneTone(tiles[k].tone));
            sceneGlyph(tiles[k].icon, left + 40, top + 33, 26, 0.95f);
            sceneText(tiles[k].label, left + 8, top + 68, 9, strong, white(0.95f), false, 70);
        }
        scenePicture(tidebound, 24, 222, 340, 26, 3); sceneBox(24, 222, 340, 26, 3, dark(0.3f));
        sceneText(tr(L"Pobieranie"), 34, 235, 9.5f, strong, white(0.95f)); sceneBar(262, 233, 92, 0.3f, 4); sceneBar(262, 233, 58, 0.95f, 4);
        scenePicture(sugar_hills, 452, 50, 60, 198, 3);
        sceneRing(24, 50, 164, 164, 3, (1 - moved) * ring);
        sceneRing(196, 50, 80, 80, 3, moved * ring);
        break;
    }
    case 4: { // PSfive: the game's picture on the whole screen, small tiles at the top.
        sceneBackdrop(orbit, neon_run, moved, 0.05f);
        sceneShade(D2D1::RectF(0, 0, 330, 270), dark(0.85f), dark(0), true);
        sceneText(tr(L"Gry"), 24, 18, 11, strong, white(1)); sceneBar(58, 16, 28, 0.5f, 4); sceneBar(96, 16, 34, 0.5f, 4);
        sceneText(L"20:41", 434, 18, 11, strong, white(0.9f));
        static constexpr int row[8] = {orbit, neon_run, tidebound, sugar_hills, sunscar, mosswood, ashgate, emberfall};
        for (int k = 0; k < 8; ++k) {
            const float offset = static_cast<float>(k) - moved, focus = closeness(offset), size = std::lerp(36.0f, 58.0f, focus);
            sceneCover(row[k], along(offset, 24, 68, 42, 68), 38, size, size, std::lerp(7.0f, 9.0f, focus), focus * ring, false, std::clamp(1 + offset * 1.4f, 0.0f, 1.0f));
        }
        sceneText(arts()[moved < 0.5f ? orbit : neon_run].name, 94, 88, 11, strong, white(std::abs(moved - 0.5f) * 2));
        title(orbit, neon_run, 24, 172, 32);
        scenePlay(24, 204, 76, 24); sceneBox(108, 204, 24, 24, 12, white(0.22f));
        for (int k = 0; k < 3; ++k) sceneGlass(24 + static_cast<float>(k) * 138, 244, 130, 44, 10, 0.5f);
        break;
    }
    case 5: { // Snitch: even covers, round shortcuts under them.
        sceneShade(all, sceneTone(0.30f), sceneTone(0.09f));
        sceneBox(24, 14, 20, 20, 10, white(0.5f)); sceneText(L"20:41", 428, 24, 11, strong, white(0.95f));
        static constexpr int row[7] = {sugar_hills, neon_run, emberfall, tidebound, mosswood, orbit, ashgate};
        sceneText(arts()[static_cast<size_t>(row[moved < 0.5f ? 0 : 1])].name, 73 + 106 * (moved < 0.5f ? 0.0f : 1.0f), 72, 13, strong, white(std::abs(moved - 0.5f) * 2), true);
        for (int k = 0; k < 5; ++k) sceneCover(row[k], 24 + static_cast<float>(k) * 106, 88, 98, 98, 5, closeness(static_cast<float>(k) - moved) * ring, true);
        static constexpr wchar_t icons[6] = {desktop_ui::glyph::library, desktop_ui::glyph::shop, desktop_ui::glyph::picture, desktop_ui::glyph::game, desktop_ui::glyph::settings, desktop_ui::glyph::power};
        for (int k = 0; k < 6; ++k) { sceneBox(126 + static_cast<float>(k) * 40, 212, 30, 30, 15, white(k ? 0.16f : 0.30f)); sceneGlyph(icons[k], 141 + static_cast<float>(k) * 40, 227, 16, 0.95f); }
        break;
    }
    case 6: { // Blades: pages lying over each other, their edges at the side.
        sceneBackdrop(sunscar, sunscar, 0, 0.62f, true);
        sceneText(tr(L"Gry"), 24, 26, 16, menu_font_.Get(), white(1));
        static constexpr int row[5] = {sunscar, tidebound, mosswood, ashgate, orbit};
        float x = 24;
        for (int k = 0; k < 5; ++k) {
            const float focus = closeness(static_cast<float>(k) - moved), w = std::lerp(64.0f, 166.0f, focus);
            if (x + w > 408) { target_->PushAxisAlignedClip(D2D1::RectF(0, 40, 406, 146), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); }
            scenePicture(row[k], x, 46, w, 94, 7);
            sceneName(row[k], x + std::lerp(32.0f, 12.0f, focus), std::lerp(56.0f, 122.0f, focus), std::lerp(7.0f, 17.0f, focus), std::abs(focus - 0.5f) * 2, focus < 0.5f);
            sceneRing(x, 46, w, 94, 7, focus * ring);
            if (x + w > 408) target_->PopAxisAlignedClip();
            x += w + 7;
        }
        static constexpr wchar_t icons[8] = {desktop_ui::glyph::library, desktop_ui::glyph::star, desktop_ui::glyph::download, desktop_ui::glyph::picture, desktop_ui::glyph::music, desktop_ui::glyph::history, desktop_ui::glyph::shop, desktop_ui::glyph::settings};
        for (int k = 0; k < 8; ++k) {
            const float left = 24 + static_cast<float>(k % 4) * 95, top = 154 + static_cast<float>(k / 4) * 50;
            sceneGlass(left, top, 88, 44, 8, 0.55f); sceneGlyph(icons[k], left + 15, top + 14, 13, 0.9f); sceneBar(left + 9, top + 30, 30 + static_cast<float>(k * 7 % 28), 0.7f, 4);
        }
        // Each edge bulges in the middle, as the pages' own.
        const std::wstring names[2] = {tr(L"Kolekcje"), tr(L"Znajomi")};
        for (int k = 0; k < 2; ++k) {
            const float left = 414 + static_cast<float>(k) * 33;
            ComPtr<ID2D1Geometry> edge;
            if (FAILED(brand_icons::build(factory_.Get(), {"", "M8 0H70V270H8V200Q8 180 2 166V104Q8 90 8 70Z", false, 0, 0, 270}, edge.GetAddressOf()))) break;
            D2D1_MATRIX_3X2_F upright{};
            target_->GetTransform(&upright);
            target_->SetTransform(D2D1::Matrix3x2F::Translation(left, 0) * upright);
            brush(sceneTone(k ? 0.30f : 0.42f)); target_->FillGeometry(edge.Get(), solid_.Get());
            brush(white(0.16f)); target_->DrawGeometry(edge.Get(), solid_.Get(), 1);
            target_->SetTransform(D2D1::Matrix3x2F::Rotation(90, D2D1::Point2F(0, 0)) * D2D1::Matrix3x2F::Translation(left + 20, 135) * upright);
            sceneText(names[k], 0, 0, 9.5f, strong, white(0.95f), true);
            target_->SetTransform(upright);
        }
        break;
    }
    case 7: { // Glassy: a list, the poster and the words on glass.
        sceneBackdrop(mosswood, emberfall, moved, 0.25f, true);
        sceneGlass(18, 20, 128, 230, 12, 0.45f);
        static constexpr int list[5] = {mosswood, emberfall, neon_run, tidebound, orbit};
        sceneBox(25, 30 + moved * 43, 114, 37, 8, white(0.20f));
        for (int k = 0; k < 5; ++k) {
            const float y = 30 + static_cast<float>(k) * 43;
            scenePicture(list[k], 30, y + 4, 29, 29, 5);
            sceneText(arts()[static_cast<size_t>(list[k])].name, 66, y + 18.5f, 10, strong, white(0.75f + 0.25f * closeness(static_cast<float>(k) - moved)), false, 70);
        }
        sceneGlass(156, 20, 146, 230, 12, 0.45f);
        scenePicture(mosswood, 170, 33, 118, 166, 8); scenePicture(emberfall, 170, 33, 118, 166, 8, moved);
        sceneBar(170, 212, 70, 0.9f, 5); sceneBar(170, 226, 118, 0.2f, 4); sceneBar(170, 226, 76, 0.85f, 4);
        sceneGlass(312, 20, 150, 92, 12, 0.45f);
        sceneName(mosswood, 387, 66, 19, std::max(0.0f, 1 - moved * 2), true); sceneName(emberfall, 387, 66, 19, std::max(0.0f, moved * 2 - 1), true);
        sceneGlass(312, 122, 150, 128, 12, 0.45f);
        sceneBar(325, 138, 118, 0.6f, 4); sceneBar(325, 148, 124, 0.6f, 4); sceneBar(325, 158, 86, 0.6f, 4);
        scenePlay(325, 216, 66, 20); sceneBox(400, 216, 20, 20, 10, white(0.22f));
        break;
    }
    case 8: { // Strips: slanted strips of the whole height, the focused one wide.
        sceneBox(0, 0, 480, 270, 0, dark(1));
        static constexpr int row[8] = {ashgate, neon_run, emberfall, tidebound, mosswood, sunscar, orbit, sugar_hills};
        constexpr float tilt = 19;
        float x = -52;
        for (int k = 0; k < 8 && x < 500; ++k) {
            const float focus = closeness(static_cast<float>(k) - 1 - moved), w = std::lerp(70.0f, 188.0f, focus);
            ComPtr<ID2D1PathGeometry> strip;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory_->CreatePathGeometry(strip.GetAddressOf())) || FAILED(strip->Open(sink.GetAddressOf()))) break;
            sink->BeginFigure(D2D1::Point2F(x + tilt, 0), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(x + w + tilt, 0)); sink->AddLine(D2D1::Point2F(x + w - tilt, 270)); sink->AddLine(D2D1::Point2F(x - tilt, 270));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) break;
            const float half = (w + 2 * tilt) * 0.5f, middle = x + w * 0.5f, wide = std::max(270.0f, half * 2);
            scenePicture(row[k], middle - wide * 0.5f, 0, wide, 270, 0, 1, strip.Get());
            brush(dark(0.45f * (1 - focus))); target_->FillGeometry(strip.Get(), solid_.Get());
            brush(white(0.9f * focus * ring)); target_->DrawGeometry(strip.Get(), solid_.Get(), 2.2f);
            x += w + 8;
        }
        sceneShade(D2D1::RectF(0, 150, 480, 270), gray(0, 0), gray(0, 0.75f));
        title(neon_run, emberfall, 74, 219, 26); sceneBar(75, 240, 62, 0.8f, 4);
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
    sceneIn(picture, 14, [&] {
        sceneHome(0, 0, 1);
        static constexpr wchar_t icons[6] = {desktop_ui::glyph::play, desktop_ui::glyph::star, desktop_ui::glyph::library, desktop_ui::glyph::folder, desktop_ui::glyph::settings, desktop_ui::glyph::remove};
        static constexpr float widths[6] = {46, 64, 54, 70, 40, 58};
        const auto rows = [&](int count, float x, float y, float w, float h, float step) {
            for (int k = 0; k < count; ++k) {
                const float top = y + static_cast<float>(k) * step;
                const bool here = k == lit;
                sceneBox(x, top, w, h, h * 0.5f, gray(1, here ? 0.95f * in : 0.07f * in));
                const auto ink = here ? gray(0.07f, in) : gray(1, 0.8f * in);
                desktopGlyph(icons[k], x + h * 0.62f, top + h * 0.5f, h * 0.52f, ink);
                sceneBox(x + h * 1.2f, top + h * 0.5f - 2, std::min(widths[k], w - h * 1.7f), 4, 2, ink);
            }
        };
        if (option == 0) {
            const float y = 88 + (1 - in) * 8;
            sceneGlass(128, y, 112, 108, 10, 0.94f * in);
            rows(4, 134, y + 6, 100, 22, 24.5f);
        } else if (option == 1) {
            sceneBox(0, 0, 480, 270, 0, sceneTone(0, 0.62f * in));
            const float y = 24 + (1 - in) * 10;
            sceneGlass(146, y, 188, 222, 14, 0.92f * in);
            sceneCover(emberfall, 158, y + 12, 40, 40, 7, 0, false, in);
            sceneText(arts()[emberfall].name, 208, y + 25, 13, settings_body_font_.Get(), gray(1, in)); sceneBar(208, y + 39, 56, 0.45f * in, 4);
            rows(5, 156, y + 62, 168, 26, 31);
        } else {
            sceneShade(D2D1::RectF(0, 0, 480, 270), sceneTone(0, 0.18f * in), sceneTone(0, 0.66f * in), true);
            const float x = 480 - 158 * in;
            sceneGlass(x, 8, 150, 254, 14, 0.92f);
            scenePicture(emberfall, x + 10, 18, 130, 62, 9); sceneName(emberfall, x + 20, 66, 14);
            rows(6, x + 10, 90, 130, 23, 27);
        }
    });
}

// Pasek i widżety: the bottom bar and the drawer (0), or everything in the side panel (1).
void Renderer::drawPanelScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    const bool moving = emphasis > 0.5f && time > 0;
    const float loop = std::fmod(time, 5.0f), bar_in = moving ? eased(loop, 0, 0.5f) : 1.0f, panel_in = moving ? eased(loop, option ? 0.0f : 0.7f, option ? 0.5f : 1.2f) : 1.0f;
    sceneIn(picture, 14, [&] {
        sceneHome(0, 0, 1);
        sceneShade(D2D1::RectF(0, 0, 480, 270), sceneTone(0, 0.10f * panel_in), sceneTone(0, 0.60f * panel_in), true);
        const float w = option ? 176.0f : 148.0f, x = 480 - (w + 8) * panel_in;
        sceneGlass(x, 8, w, 254, 14, 0.90f);
        sceneText(L"20:41", x + 13, 30, 19, menu_font_.Get(), gray(1));
        static constexpr wchar_t icons[8] = {desktop_ui::glyph::music, desktop_ui::glyph::game, desktop_ui::glyph::picture, desktop_ui::glyph::download, desktop_ui::glyph::people, desktop_ui::glyph::cloud, desktop_ui::glyph::bell, desktop_ui::glyph::settings};
        const float inside = option ? w - 34 : w;
        scenePicture(emberfall, x + 10, 48, inside - 20, 54, 8); sceneName(emberfall, x + 18, 90, 11);
        for (int k = 0; k < 6; ++k) {
            const float half = (inside - 27) * 0.5f, left = x + 10 + static_cast<float>(k % 2) * (half + 7), top = 110 + static_cast<float>(k / 2) * 48;
            sceneBox(left, top, half, 41, 8, gray(1, 0.09f));
            sceneGlyph(icons[k], left + 14, top + 13, 13, 0.9f); sceneBar(left + 8, top + 28, 20 + static_cast<float>(k * 9 % 21), 0.6f, 4);
        }
        if (option) { // Its rail: the lit section steps down.
            sceneBox(x + w - 32, 16, 1, 238, 0, gray(1, 0.16f));
            const int lit = moving ? static_cast<int>(loop / 0.9f) % 5 : 0;
            for (int k = 0; k < 8; ++k) {
                const float y = 32 + static_cast<float>(k) * 29.5f;
                if (k == lit) sceneBox(x + w - 28, y - 11.5f, 23, 23, 7, gray(1, 0.95f));
                desktopGlyph(icons[k], x + w - 16.5f, y, 13, k == lit ? gray(0.07f) : gray(1, 0.75f));
            }
        } else { // The bottom bar: round buttons in a pill.
            const float y = 270 - 42 * bar_in;
            sceneGlass(64, y, 216, 34, 17, 0.92f);
            for (int k = 0; k < 7; ++k) {
                const float cx = 84 + static_cast<float>(k) * 29.3f;
                if (k == 3) sceneBox(cx - 12, y + 5, 24, 24, 12, gray(1, 0.95f));
                desktopGlyph(icons[k], cx, y + 17, 13, k == 3 ? gray(0.07f) : gray(1, 0.8f));
            }
        }
    });
}

// Szczegóły gry: the whole page (0), or a card over the home (1).
void Renderer::drawDetailsScene(int option, D2D1_RECT_F picture) {
    sceneIn(picture, 14, [&] {
        const auto page = [&](float radius) {
            ComPtr<ID2D1RoundedRectangleGeometry> shape;
            if (radius > 0 && FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(0, 0, 480, 270), radius, radius), shape.GetAddressOf()))) return;
            if (shape) target_->PushLayer(D2D1::LayerParameters(D2D1::RectF(0, 0, 480, 270), shape.Get()), nullptr);
            scenePicture(tidebound, 0, 0, 480, 270, 0);
            sceneShade(D2D1::RectF(0, 0, 340, 270), sceneTone(0.02f, 0.85f), sceneTone(0.02f, 0), true);
            sceneShade(D2D1::RectF(0, 110, 480, 270), sceneTone(0.02f, 0), sceneTone(0.02f, 0.95f));
            sceneName(tidebound, 28, 74, 36);
            sceneBar(29, 104, 58, 0.8f); sceneBar(94, 104, 40, 0.5f); sceneBar(141, 104, 66, 0.5f);
            scenePlay(28, 124, 84, 28, 1);
            for (int k = 0; k < 3; ++k) { sceneBox(124 + static_cast<float>(k) * 36, 124, 28, 28, 14, gray(1, 0.20f)); }
            sceneGlyph(desktop_ui::glyph::star, 138, 138, 14, 0.95f); sceneGlyph(desktop_ui::glyph::picture, 174, 138, 14, 0.95f); sceneGlyph(desktop_ui::glyph::more, 210, 138, 14, 0.95f);
            sceneGlass(28, 176, 204, 74, 10, 0.6f);
            sceneBar(42, 190, 60, 0.9f, 5); sceneBar(42, 204, 172, 0.5f, 4); sceneBar(42, 214, 160, 0.5f, 4); sceneBar(42, 224, 116, 0.5f, 4);
            static constexpr wchar_t icons[2] = {desktop_ui::glyph::history, desktop_ui::glyph::star};
            const wchar_t* values[2] = {L"24 h", L"31/48"};
            for (int k = 0; k < 2; ++k) {
                const float x = 242 + static_cast<float>(k) * 108;
                sceneGlass(x, 176, 100, 74, 10, 0.6f); sceneGlyph(icons[k], x + 20, 195, 16, 0.9f);
                sceneText(values[k], x + 12, 226, 20, menu_font_.Get(), gray(1), false, 84);
            }
            if (shape) target_->PopLayer();
        };
        if (!option) { page(0); return; }
        sceneHome(0, 0, 0);
        sceneBox(0, 0, 480, 270, 0, sceneTone(0, 0.62f));
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(0.76f, 0.76f) * D2D1::Matrix3x2F::Translation(57.6f, 32.4f) * upright);
        page(16);
        brush(gray(1, 0.22f)); target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(0.5f, 0.5f, 479.5f, 269.5f), 16, 16), solid_.Get(), 1.2f);
        target_->SetTransform(upright);
    });
}
