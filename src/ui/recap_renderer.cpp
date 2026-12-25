// Podsumowanie (recap_view.hpp): words that rise from under their own line, coloured cards that open like the logo's
// gate, slats that close a scene; covers over their own blurred light. All of it on a canvas of 1080 × 1920, laid
// anywhere: the middle of the screen, or a film's whole frame.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "recap_view.hpp"
#include "../i18n/i18n.hpp"
#ifndef _WIN32
#include <bitmap_pixels.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

using namespace render_detail;
using namespace recap_ui;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace {
constexpr float base_size = 100; // The fonts' own size: drawn at any other through the transform.
const D2D1_COLOR_F night = D2D1::ColorF(0.031f, 0.031f, 0.039f), white = D2D1::ColorF(0.965f, 0.965f, 0.955f);
D2D1_COLOR_F faded(D2D1_COLOR_F color, float alpha) { color.a *= alpha; return color; }
D2D1_COLOR_F inkOf(const Paint& paint) { return paint.ink > 0.5f ? D2D1::ColorF(1, 1, 1) : D2D1::ColorF(0.047f, 0.047f, 0.059f); }
D2D1_COLOR_F paperOf(const Paint& paint) { return D2D1::ColorF(paint.r, paint.g, paint.b); }
}

void Renderer::resetRecapImages(size_t count) { recap_images_.clear(); recap_images_.resize(count); }
void Renderer::setRecapImage(size_t index, ImageBytes pixels) {
    if (index >= recap_images_.size() || !pixels || recap_images_[index].pixels == pixels) return;
    auto& image = recap_images_[index];
    image = {};
    image.short_edge = 900; // Shown large, and larger in a film.
    image.pixels = std::move(pixels);
    createBitmap(image);
}

bool Renderer::createRecapFonts() {
    if (recap_fonts_family_ == font_family_ && recap_bold_font_ && recap_semi_font_ && recap_text_font_) return true;
    recap_fonts_family_ = font_family_;
    recap_bold_font_.Reset(); recap_semi_font_.Reset(); recap_text_font_.Reset();
    return font(recap_bold_font_, base_size, DWRITE_FONT_WEIGHT_BOLD) && font(recap_semi_font_, base_size, DWRITE_FONT_WEIGHT_SEMI_BOLD) && font(recap_text_font_, base_size, DWRITE_FONT_WEIGHT_MEDIUM);
}

// One line at any size, `shown` of the way up from under its own foot. `align`: 0 from x, 0.5 around it, 1 up to it.
void Renderer::recapLine(const std::wstring& value, IDWriteTextFormat* format, float size, float x, float y, float align, D2D1_COLOR_F ink, float shown) {
    if (value.empty() || shown <= 0) return;
    const float scale = size / base_size, wide = textAdvance(value, format), left = x - wide * scale * align;
    target_->SetTransform(recap_world_);
    if (shown < 1) target_->PushAxisAlignedClip(D2D1::RectF(left - 24, y - size * 0.66f, left + wide * scale + 24, y + size * 0.62f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(left, y + (1 - shown) * size * 1.25f) * recap_world_);
    textLine(value, 0, 0, wide + 4, format, ink, DWRITE_TEXT_ALIGNMENT_LEADING);
    target_->SetTransform(recap_world_);
    if (shown < 1) target_->PopAxisAlignedClip();
}
// The size at which a line is no wider than that.
float Renderer::recapFit(const std::wstring& value, IDWriteTextFormat* format, float size, float width) {
    const float wide = textAdvance(value, format) * size / base_size;
    return wide > width ? size * width / wide : size;
}
// A few words over as many lines as they need, each word a little after the one ahead; returns their height.
// `anchor`: `y` is their top (0), middle (0.5) or foot (1).
float Renderer::recapWords(const std::wstring& value, IDWriteTextFormat* format, float size, float y, float anchor, float width, float seconds, D2D1_COLOR_F ink) {
    std::vector<std::wstring> words;
    for (size_t from = 0; from < value.size();) {
        const auto end = std::min(value.find(L' ', from), value.size());
        if (end > from) words.push_back(value.substr(from, end - from));
        from = end + 1;
    }
    if (words.empty()) return 0;
    for (const auto& word : words) size = recapFit(word, format, size, width);
    const float scale = size / base_size, space = textAdvance(L"a a", format) * scale - 2 * textAdvance(L"a", format) * scale;
    std::vector<float> widths;
    for (const auto& word : words) widths.push_back(textAdvance(word, format) * scale);
    const auto wrap = [&](float room) {
        std::vector<std::pair<size_t, size_t>> lines; // From, to.
        float at = 0;
        for (size_t i = 0; i < words.size(); ++i) {
            if (lines.empty() || at + space + widths[i] > room) { lines.push_back({i, i + 1}); at = widths[i]; }
            else { lines.back().second = i + 1; at += space + widths[i]; }
        }
        return lines;
    };
    // Lines of about one length: the narrowest that needs no more of them.
    auto lines = wrap(width);
    const float longest = *std::max_element(widths.begin(), widths.end());
    for (float room = width - 24; room >= longest; room -= 24) {
        auto tighter = wrap(room);
        if (tighter.size() > lines.size()) break;
        lines = std::move(tighter);
    }
    const float step = size * 1.04f, height = step * static_cast<float>(lines.size());
    float line_y = y - height * anchor + step * 0.5f;
    for (const auto& [from, to] : lines) {
        float wide = -space;
        for (size_t i = from; i < to; ++i) wide += widths[i] + space;
        float x = canvas_w * 0.5f - wide * 0.5f;
        for (size_t i = from; i < to; ++i) {
            recapLine(words[i], format, size, x, line_y, 0, ink, out5((seconds - static_cast<float>(i) * word_step) / word_for));
            x += widths[i] + space;
        }
        line_y += step;
    }
    return height;
}

Renderer::Cover* Renderer::recapImage(size_t index) { return index < recap_images_.size() && recap_images_[index].bitmap ? &recap_images_[index] : nullptr; }

// The scene's light: the picture as a soft blur over the whole canvas, drifting closer.
void Renderer::recapBackdrop(Cover* image, float seconds, float light) {
    brush(night);
    target_->FillRectangle(D2D1::RectF(0, 0, canvas_w, canvas_h), solid_.Get());
    auto* blur = image ? blurredArt(*image) : nullptr;
    if (!blur) {
        // No picture: the accent, from the top.
        const D2D1_GRADIENT_STOP list[] = {{0, uiAccent(0.34f)}, {1, uiAccent(0)}};
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> glow;
        if (SUCCEEDED(createStops(list, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(canvas_w * 0.5f, canvas_h * 0.1f), {}, 1100, 1300), stops.Get(), glow.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, 0, canvas_w, canvas_h), glow.Get());
        return;
    }
    const auto size = blur->GetSize();
    const float scale = std::max(canvas_w / size.width, canvas_h / size.height) * (1.12f + 0.012f * seconds);
    const float w = size.width * scale, h = size.height * scale;
    target_->DrawBitmap(blur, D2D1::RectF((canvas_w - w) * 0.5f, (canvas_h - h) * 0.5f, (canvas_w + w) * 0.5f, (canvas_h + h) * 0.5f), light, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

// A game's picture on a soft shadow; its name on the accent without one.
void Renderer::recapPicture(const Line& line, D2D1_RECT_F place, float radius, bool upright) {
    for (int i = 4; i > 0; --i) {
        const float grow = static_cast<float>(i) * 9;
        brush(D2D1::ColorF(0, 0, 0, 0.09f));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(place.left - grow, place.top - grow + 18, place.right + grow, place.bottom + grow + 18), radius + grow, radius + grow), solid_.Get());
    }
    auto* image = recapImage(upright ? line.poster : line.cover);
    if (!image) image = recapImage(upright ? line.cover : line.poster);
    if (image) { fillPoster(*image, place, radius, 1, false, nullptr); return; }
    brush(uiAccent(0.55f));
    target_->FillRoundedRectangle(corners::rect(place, radius, radius), solid_.Get());
    desktopGlyph(desktop_ui::glyph::game, (place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f, (place.right - place.left) * 0.4f, white);
}

void Renderer::recapBody(const std::vector<Scene>& scenes, size_t index, float seconds) {
    const auto& scene = scenes[index];
    constexpr float middle = canvas_w * 0.5f, room = canvas_w - 140;
    auto* const bold = recap_bold_font_.Get();
    auto* const semi = recap_semi_font_.Get();
    auto* const plain = recap_text_font_.Get();
    // The light of the most played game under every scene.
    Line star;
    for (const auto& one : scenes) if (one.kind == Kind::first && !one.lines.empty()) star = one.lines.front();
    auto* art = recapImage(star.poster);
    if (!art) art = recapImage(star.cover);
    const auto soft = D2D1::ColorF(0.80f, 0.80f, 0.83f);
    switch (scene.kind) {
    case Kind::opening: {
        recapBackdrop(art, seconds, 0.30f * smooth(seconds / 0.9f));
        const float size = std::min(recapFit(scene.title, bold, 300, room), recapFit(scene.text, bold, 300, room) * 1.6f);
        recapLine(scene.title, bold, size, middle, 860, 0.5f, white, out5((seconds - 0.25f) / 0.8f));
        recapLine(scene.text, bold, size, middle, 860 + size * 1.05f, 0.5f, uiAccent(), out5((seconds - 0.45f) / 0.8f));
        recapLine(scene.note, plain, recapFit(scene.note, plain, 58, room), middle, 860 - size * 0.86f, 0.5f, soft, out5((seconds - 0.85f) / 0.7f));
        break;
    }
    case Kind::hours: {
        recapBackdrop(art, seconds, 0.42f);
        const auto number = std::to_wstring(static_cast<int>(std::lround(static_cast<float>(scene.number) * out3((seconds - 0.25f) / 1.7f))));
        const float size = recapFit(std::to_wstring(scene.number), bold, 560, room);
        recapLine(number, bold, size, middle, 850, 0.5f, white, out5((seconds - 0.15f) / 0.8f));
        recapLine(scene.text, semi, recapFit(scene.text, semi, 110, room), middle, 850 + size * 0.62f + 40, 0.5f, uiAccent(), out5((seconds - 0.5f) / 0.7f));
        recapWords(scene.note, plain, 62, 850 + size * 0.62f + 170, 0, room, seconds - 1.5f, soft);
        break;
    }
    case Kind::first: {
        recapBackdrop(art, seconds, 0.50f);
        if (scene.lines.empty()) break;
        const auto& game = scene.lines.front();
        const bool upright = recapImage(game.poster) != nullptr;
        const float come = recap_ui::spring((seconds - 0.1f) / 0.9f, 1.1f), scale = (0.86f + 0.14f * come) * (1 + 0.010f * seconds);
        const float w = (upright ? 660.0f : 760.0f) * scale, h = (upright ? 990.0f : 760.0f) * scale, cy = 900;
        recapPicture(game, D2D1::RectF(middle - w * 0.5f, cy - h * 0.5f, middle + w * 0.5f, cy + h * 0.5f), 40 * scale, upright);
        recapWords(game.title, bold, 92, 350, 1, room, seconds - 0.45f, white);
        recapLine(game.value, bold, recapFit(game.value, bold, 120, room), middle, 1500, 0.5f, white, out5((seconds - 0.9f) / 0.7f));
        recapLine(scene.note, plain, recapFit(scene.note, plain, 54, room), middle, 1600, 0.5f, soft, out5((seconds - 1.2f) / 0.7f));
        break;
    }
    case Kind::top: {
        recapBackdrop(art, seconds, 0.32f);
        recapWords(scene.title, bold, 100, 400, 1, room, seconds - 0.1f, white);
        const float step = 236, first = 480;
        for (size_t i = 0; i < scene.lines.size(); ++i) {
            const auto& game = scene.lines[i];
            const float t = seconds - 0.35f - 0.16f * static_cast<float>(i), come = out5(t / 0.8f), y = first + step * static_cast<float>(i) + (1 - come) * 900;
            if (t <= 0) continue;
            recapPicture(game, D2D1::RectF(90, y, 280, y + 190), 26, false);
            const float left = 330, wide = canvas_w - 90 - left;
            // A long name goes out softly at the edge instead of shrinking.
            target_->PushAxisAlignedClip(D2D1::RectF(left, y - 10, canvas_w - 60, y + 200), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            recapLine(game.title, semi, std::max(46.0f, recapFit(game.title, semi, 64, wide)), left, y + 44, 0, white, 1);
            target_->PopAxisAlignedClip();
            recapLine(game.value, plain, 50, left, y + 112, 0, soft, 1);
            const float grown = out3((t - 0.35f) / 1.0f);
            brush(faded(white, 0.14f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, y + 162, left + wide, y + 176), 7, 7), solid_.Get());
            brush(uiAccent()); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(left, y + 162, left + std::max(14.0f, wide * game.share * grown), y + 176), 7, 7), solid_.Get());
        }
        break;
    }
    case Kind::trophies: {
        recapBackdrop(art, seconds, 0.32f);
        const auto number = std::to_wstring(static_cast<int>(std::lround(static_cast<float>(scene.number) * out3((seconds - 0.2f) / 1.5f))));
        recapLine(number, bold, recapFit(std::to_wstring(scene.number), bold, 380, room), middle, 420, 0.5f, white, out5((seconds - 0.1f) / 0.8f));
        recapLine(scene.text, semi, recapFit(scene.text, semi, 92, room), middle, 660, 0.5f, uiAccent(), out5((seconds - 0.4f) / 0.7f));
        recapLine(scene.note, plain, recapFit(scene.note, plain, 54, room), middle, 772, 0.5f, soft, out5((seconds - 0.8f) / 0.7f));
        recapLine(scene.title, semi, recapFit(scene.title, semi, 58, room), 90, 930, 0, white, out5((seconds - 1.0f) / 0.7f));
        const float step = 208, first = 1010;
        for (size_t i = 0; i < scene.lines.size(); ++i) {
            const auto& won = scene.lines[i];
            const float t = seconds - 1.15f - 0.18f * static_cast<float>(i), come = out5(t / 0.8f), y = first + step * static_cast<float>(i) + (1 - come) * 700;
            if (t <= 0) continue;
            recapPicture(won, D2D1::RectF(90, y, 254, y + 164), 26, false);
            const float left = 304, wide = canvas_w - 90 - left;
            target_->PushAxisAlignedClip(D2D1::RectF(left, y - 10, canvas_w - 60, y + 180), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            recapLine(won.title, semi, std::max(44.0f, recapFit(won.title, semi, 60, wide)), left, y + 34, 0, white, 1);
            recapLine(won.value, plain, std::max(38.0f, recapFit(won.value, plain, 46, wide)), left, y + 94, 0, soft, 1);
            recapLine(won.extra, semi, 42, left, y + 146, 0, uiAccent(), 1);
            target_->PopAxisAlignedClip();
        }
        break;
    }
    case Kind::days: {
        recapBackdrop(art, seconds, 0.32f);
        recapWords(scene.title, bold, 100, 440, 1, room, seconds - 0.1f, white);
        const auto count = static_cast<float>(scene.bars.size());
        const float left = 80, right = canvas_w - 80, foot = 1330, tall = 760, slot = (right - left) / std::max(1.0f, count), thick = slot * 0.68f;
        for (size_t i = 0; i < scene.bars.size(); ++i) {
            const float grown = recap_ui::spring((seconds - 0.35f - 1.0f * static_cast<float>(i) / count) / 0.75f, 0.9f), h = std::max(thick * 0.5f, tall * scene.bars[i] * grown);
            const float x = left + slot * (static_cast<float>(i) + 0.5f);
            brush(scene.bars[i] <= 0 ? faded(white, 0.14f) : static_cast<int>(i) == scene.best ? uiAccent() : faded(white, 0.82f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x - thick * 0.5f, foot - h, x + thick * 0.5f, foot), std::min(thick * 0.5f, 14.0f), std::min(thick * 0.5f, 14.0f)), solid_.Get());
        }
        recapWords(scene.text, semi, 72, 1420, 0, room, seconds - 1.5f, white);
        break;
    }
    case Kind::facts: {
        recapBackdrop(art, seconds, 0.32f);
        const float step = 1240.0f / static_cast<float>(std::max<size_t>(3, scene.lines.size())), first = 960 - step * static_cast<float>(scene.lines.size()) * 0.5f;
        for (size_t i = 0; i < scene.lines.size(); ++i) {
            const float t = seconds - 0.15f - 0.28f * static_cast<float>(i), y = first + step * (static_cast<float>(i) + 0.5f);
            const auto& fact = scene.lines[i];
            recapLine(fact.value, bold, recapFit(fact.value, bold, 190, room), middle, y - 36, 0.5f, i % 2 ? uiAccent() : white, out5(t / 0.75f));
            recapLine(fact.title, plain, recapFit(fact.title, plain, 56, room), middle, y + 90, 0.5f, soft, out5((t - 0.2f) / 0.7f));
        }
        break;
    }
    case Kind::closing: {
        recapBackdrop(art, seconds, 0.24f);
        // The mark lands, the name comes out from behind it.
        const float land = std::max(0.02f, recap_ui::spring(seconds / 0.7f, 2.0f)), name = smooth((seconds - 0.65f) / 0.75f);
        const float height = 190, full = height * 1025.0f / 200.0f, fit = std::min(1.0f, (room + 20) / full), tall = height * fit;
        const float mark = tall, all = full * fit, left = middle - std::lerp(mark, all, name) * 0.5f, y = 860;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(land, land, D2D1::Point2F(left + mark * 0.5f, y)) * recap_world_);
        drawLaunchmeLogo(left, y, tall, white, false, true);
        target_->SetTransform(recap_world_);
        if (name > 0) {
            target_->PushAxisAlignedClip(D2D1::RectF(left + mark * 1.04f, y - tall, left + mark + (all - mark) * name + 6, y + tall), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            drawLaunchmeLogo(left, y, tall, white);
            target_->PopAxisAlignedClip();
        }
        recapWords(scene.title, semi, 78, 1030, 0, room, seconds - 1.3f, white);
        recapWords(scene.text, plain, 50, 1150, 0, room, seconds - 1.7f, soft);
        break;
    }
    }
}

// The film at `seconds`, laid over `place`; `own`: a clip with round corners (the screen), none in a file's frame.
void Renderer::drawRecapStage(const std::vector<Scene>& scenes, float seconds, D2D1_RECT_F place) {
    if (scenes.empty() || !createRecapFonts()) return;
    const OwnColours own(*this); // Its own dark, in either theme.
    D2D1_MATRIX_3X2_F outside{};
    target_->GetTransform(&outside);
    const float scale = (place.right - place.left) / canvas_w;
    recap_world_ = D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(place.left, place.top) * outside;
    target_->SetTransform(recap_world_);
    const auto canvas = D2D1::RectF(0, 0, canvas_w, canvas_h);
    target_->PushAxisAlignedClip(canvas, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto at = recap_ui::place(scenes, seconds);
    const auto& scene = scenes[at.scene];
    const float opens = scene.card.empty() ? 0 : card_for, inside = at.time - opens, remaining = length(scene) - at.time;
    if (inside >= 0) recapBody(scenes, at.scene, inside);
    auto logo = white;
    if (!scene.card.empty() && inside < gate_for) {
        const auto& paint = paints[static_cast<size_t>(scene.paint) % paints.size()];
        const auto card = [&] {
            brush(paperOf(paint));
            target_->FillRectangle(canvas, solid_.Get());
            recapWords(scene.card, recap_bold_font_.Get(), 250, canvas_h * 0.5f - 20, 0.5f, canvas_w - 110, at.time - 0.05f, inkOf(paint));
        };
        if (inside < 0) { card(); logo = inkOf(paint); }
        else {
            // The card opens like the logo's gate onto the scene.
            const float t = inside / gate_for, k = std::max(0.02f, in3(t) * 14 + out3(t / 0.55f) * 0.9f), r = 100 * k, cx = canvas_w * 0.5f, cy = canvas_h * 0.5f + 40 * (1 - clamp01(t / 0.8f));
            ComPtr<ID2D1PathGeometry> walls;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(walls.GetAddressOf())) && SUCCEEDED(walls->Open(sink.GetAddressOf()))) {
                sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
                sink->BeginFigure({0, 0}, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine({canvas_w, 0}); sink->AddLine({canvas_w, canvas_h}); sink->AddLine({0, canvas_h});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->BeginFigure({cx - r, cy + r}, D2D1_FIGURE_BEGIN_FILLED);
                constexpr int steps = 48;
                for (int i = 0; i <= steps; ++i) {
                    const float angle = std::numbers::pi_v<float> * (1 - static_cast<float>(i) / steps);
                    sink->AddLine({cx + r * std::cos(angle), cy - r * std::sin(angle)});
                }
                sink->AddLine({cx + r, cy + r});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                ComPtr<ID2D1Layer> layer;
                if (SUCCEEDED(sink->Close()) && SUCCEEDED(target_->CreateLayer(nullptr, layer.GetAddressOf()))) {
                    target_->PushLayer(D2D1::LayerParameters(canvas, walls.Get()), layer.Get());
                    card();
                    target_->PopLayer();
                }
            }
            if (t < 0.55f) logo = inkOf(paint);
        }
    }
    if (at.scene + 1 < scenes.size() && !scenes[at.scene + 1].card.empty() && remaining < slats_for) {
        // The next card's colour comes up in slats, each a little later.
        constexpr int slats = 8;
        const float t = 1 - remaining / slats_for;
        brush(paperOf(paints[static_cast<size_t>(scenes[at.scene + 1].paint) % paints.size()]));
        for (int i = 0; i < slats; ++i) {
            const float up = clamp01(in3((t * 1.35f - 0.05f * static_cast<float>(i))));
            if (up > 0) target_->FillRectangle(D2D1::RectF(canvas_w * static_cast<float>(i) / slats, canvas_h * (1 - up), canvas_w * static_cast<float>(i + 1) / slats + 1, canvas_h), solid_.Get());
        }
    }
    // The small logo in the corner, until the large one comes.
    if (scene.kind != Kind::closing || inside < 0) drawLaunchmeLogo(64, 112, 46, faded(logo, 0.92f));
    target_->PopAxisAlignedClip();
    target_->SetTransform(outside);
}

// One frame of the film in full size, off the screen, and its pixels back.
bool Renderer::recapFilmFrame(const std::vector<Scene>& scenes, float seconds, std::vector<uint8_t>& pixels) {
    constexpr auto width = static_cast<UINT32>(canvas_w), height = static_cast<UINT32>(canvas_h);
    if (!recap_surface_) {
        const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (FAILED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(canvas_w, canvas_h), D2D1::SizeU(width, height), format, recap_surface_.GetAddressOf()))) return false;
    }
    const auto screen = target_;
    const auto screen_realizer = realizer_; // The logo is drawn through it, so it goes along.
    target_ = recap_surface_;
    realizer_.Reset();
    target_.As(&realizer_);
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    target_->Clear(night);
    drawRecapStage(scenes, seconds, D2D1::RectF(0, 0, canvas_w, canvas_h));
    const bool drawn = SUCCEEDED(target_->EndDraw());
    target_ = screen;
    realizer_ = screen_realizer;
    ComPtr<ID2D1Bitmap> picture;
    if (!drawn || FAILED(recap_surface_->GetBitmap(picture.GetAddressOf()))) return false;
#ifdef _WIN32
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1Bitmap1> readable;
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, picture->GetPixelFormat(), 96, 96);
    D2D1_MAPPED_RECT mapped{};
    if (FAILED(target_.As(&context)) || FAILED(context->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0, &properties, readable.GetAddressOf())) ||
        FAILED(readable->CopyFromBitmap(nullptr, picture.Get(), nullptr)) || FAILED(readable->Map(D2D1_MAP_OPTIONS_READ, &mapped))) return false;
    pixels.resize(static_cast<size_t>(width) * height * 4);
    for (UINT32 y = 0; y < height; ++y) std::copy_n(mapped.bits + static_cast<size_t>(mapped.pitch) * y, static_cast<size_t>(width) * 4, pixels.data() + static_cast<size_t>(width) * 4 * y);
    readable->Unmap();
    return true;
#else
    return lm_d2d::readPixels(picture.Get(), pixels);
#endif
}
std::optional<std::vector<std::vector<uint8_t>>> Renderer::takeRecapFilm() {
    if (std::exchange(recap_film_failed_, false)) { recap_film_.clear(); return std::nullopt; }
    return std::exchange(recap_film_, {});
}

void Renderer::drawRecap() {
    const auto* state = context_ ? context_->recap : nullptr;
    if (!state || state->alpha <= 0.003f || !createProfileFonts()) return;
    if (state->film.empty()) recap_surface_.Reset();
    else if (createRecapFonts())
        for (const float at : state->film) {
            std::vector<uint8_t> pixels;
            if (!recapFilmFrame(state->scenes, at, pixels)) { recap_film_failed_ = true; break; }
            recap_film_.push_back(std::move(pixels));
        }
    const OwnColours own(*this);
    const Layout layout{viewport_.width, viewport_.height};
    ComPtr<ID2D1Layer> fade;
    const float alpha = smooth(state->alpha);
    const bool fading = alpha < 0.999f && SUCCEEDED(target_->CreateLayer(nullptr, fade.GetAddressOf()));
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), alpha), fade.Get());
    brush(night);
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    // The film's own light goes on beside it.
    if (auto* art = recapImage(0)) if (auto* blur = blurredArt(*art)) {
        const auto size = blur->GetSize();
        const float scale = std::max(viewport_.width / size.width, viewport_.height / size.height), w = size.width * scale, h = size.height * scale;
        target_->DrawBitmap(blur, D2D1::RectF((viewport_.width - w) * 0.5f, (viewport_.height - h) * 0.5f, (viewport_.width + w) * 0.5f, (viewport_.height + h) * 0.5f), 0.16f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    const auto back = box(layout.close());
    drawBackArrow(back, drawButton(back, 0, 1, false), 6.0f);
    const auto stage = box(layout.stage());
    if (state->scenes.empty()) {
        textLine(tr(L"Jeszcze nie ma czego podsumować"), 40, viewport_.height * 0.5f - 18, viewport_.width - 80, profile_value_font_.Get(), white, DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(tr(L"Pograj z launchme choć godzinę, a zrobi się z tego film."), 40, viewport_.height * 0.5f + 26, viewport_.width - 80, profile_body_font_.Get(), gray(0.70f), DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        ComPtr<ID2D1RoundedRectangleGeometry> frame;
        ComPtr<ID2D1Layer> round;
        const bool clipped = SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(stage, 24, 24), frame.GetAddressOf())) && SUCCEEDED(target_->CreateLayer(nullptr, round.GetAddressOf()));
        if (clipped) target_->PushLayer(D2D1::LayerParameters(stage, frame.Get()), round.Get());
        drawRecapStage(state->scenes, state->time, stage);
        // How far it is: a strip for every scene, as stories have.
        const auto now = recap_ui::place(state->scenes, state->time);
        const float count = static_cast<float>(state->scenes.size()), gap = 5, wide = (stage.right - stage.left - 36 - gap * (count - 1)) / count;
        const auto& scene = state->scenes[now.scene];
        const bool dark = now.time < card_for && !scene.card.empty() && paints[static_cast<size_t>(scene.paint) % paints.size()].ink < 0.5f;
        for (size_t i = 0; i < state->scenes.size(); ++i) {
            const float x = stage.left + 18 + static_cast<float>(i) * (wide + gap), done = i < now.scene ? 1.0f : i > now.scene ? 0.0f : now.time / length(scene);
            brush(gray(dark ? 0.0f : 1.0f, 0.25f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, stage.top + 14, x + wide, stage.top + 18), 2, 2), solid_.Get());
            if (done > 0) { brush(gray(dark ? 0.05f : 1.0f, 0.95f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, stage.top + 14, x + wide * done, stage.top + 18), 2, 2), solid_.Get()); }
        }
        if (state->paused) desktopGlyph(desktop_ui::glyph::play, (stage.left + stage.right) * 0.5f, stage.bottom - 44, 26, white);
        if (clipped) target_->PopLayer();
    }
    if (layout.sides()) {
        const int count = static_cast<int>(state->choices.size()), first = layout.first(state->choice, count);
        for (int i = first; i < std::min(count, first + static_cast<int>(Layout::choices_shown)); ++i)
            draw(ui::Pick{.r = layout.choice(i - first), .text = state->choices[static_cast<size_t>(i)], .selected = i == state->choice, .font = profile_title_font_.Get()});
        if (!state->scenes.empty()) {
            // What can be done, with the button that does it.
            const auto save = layout.button(0);
            const bool saving = state->saving >= 0;
            const auto text = saving ? tr(L"Zapisywanie filmu…") + std::wstring(L" ") + std::to_wstring(static_cast<int>(state->saving * 100)) + L"%" : std::wstring(tr(L"Zapisz film"));
            const auto ink = drawButton(box(save), 0, 1, false, false, !saving);
            const float mid = (save.top + save.bottom) * 0.5f;
            if (saving) { brush(uiAccent(0.9f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(save.left + 18, save.bottom - 7, save.left + 18 + (save.right - save.left - 36) * state->saving, save.bottom - 4), 1.5f, 1.5f), solid_.Get()); }
            desktopGlyph(desktop_ui::glyph::download, save.left + 28, mid, 18, ink);
            labelLine(text, save.left + 48, mid, save.right - save.left - 60, profile_title_font_.Get(), ink);
            if (!saving) {
                const InputHint key{HintButton::search, {}, L"F"};
                drawHintGlyph(key, save.right - 18 - hintGlyphWidth(key), mid, 1);
            }
            textLine(tr(L"Pion 1080 × 1920, bez dźwięku"), save.left + 4, save.bottom + 20, save.right - save.left, profile_small_font_.Get(), gray(0.62f));
            float y = save.bottom + 78;
            {
                const InputHint hint{HintButton::accept, state->paused ? tr(L"Odtwórz") : tr(L"Pauza"), {}};
                const float wide = drawHintGlyph(hint, save.left + 4, y, 1);
                textLine(hint.label, save.left + 16 + wide, y, 180, profile_body_font_.Get(), gray(0.82f));
                y += 40;
            }
            for (const auto& line : {std::wstring(L"←  →   ") + tr(L"Scena"), std::wstring(L"↑  ↓   ") + tr(L"Miesiąc")}) {
                textLine(line, save.left + 8, y, 260, profile_body_font_.Get(), gray(0.62f));
                y += 34;
            }
        }
    }
    if (fading) target_->PopLayer();
}
