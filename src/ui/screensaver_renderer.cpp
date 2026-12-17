// Screensaver drawing: game backgrounds with a slow Ken Burns move, and the cached-music
// visualizer (small centered cover, title beneath, slowly drifting cover-derived ambient glows,
// and a real-time symmetrical spectrum). Every opacity is multiplied by saver_alpha_, the intro
// fade above the launcher screen.
#include "renderer.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using Item = screensaver::View::Item;

namespace {
constexpr float pi = std::numbers::pi_v<float>;
D2D1_COLOR_F color(float r, float g, float b, float a = 1.0f) { return D2D1::ColorF(r, g, b, a); }
// 0..1 from eight bits of a seed.
float unit(uint32_t seed, int shift) { return static_cast<float>((seed >> shift) & 0xFF) / 255.0f; }

// Rotate RGB hue by `deg` and ensure comfortable vibrancy so dark/muted covers still cast lush glows.
D2D1_COLOR_F paletteVariant(D2D1_COLOR_F src, float deg, float sat_boost = 1.0f, float lum_floor = 0.42f) {
    const float mx = std::max({src.r, src.g, src.b});
    const float mn = std::min({src.r, src.g, src.b});
    const float d = mx - mn;
    float h = 0.0f;
    if (d > 1e-4f) {
        if (mx == src.r) h = std::fmod((src.g - src.b) / d + 6.0f, 6.0f);
        else if (mx == src.g) h = (src.b - src.r) / d + 2.0f;
        else h = (src.r - src.g) / d + 4.0f;
        h *= 60.0f;
    } else {
        h = 210.0f; // Neutral cover fallback: cool cinematic cyan-blue.
    }
    float l = (mx + mn) * 0.5f;
    float s = d > 1e-4f ? d / (1.0f - std::abs(2.0f * l - 1.0f)) : 0.35f;
    h = std::fmod(h + deg + 360.0f, 360.0f);
    s = std::clamp(std::max(s, 0.38f) * sat_boost, 0.32f, 0.88f);
    l = std::clamp(std::max(l, lum_floor), 0.36f, 0.64f);
    const float c = (1.0f - std::abs(2.0f * l - 1.0f)) * s;
    const float x = c * (1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    const float m = l - c * 0.5f;
    float r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else { r = c; b = x; }
    return color(std::clamp(r + m, 0.0f, 1.0f), std::clamp(g + m, 0.0f, 1.0f), std::clamp(b + m, 0.0f, 1.0f), 1.0f);
}
} // namespace

void Renderer::setScreensaverImage(int slot, std::vector<uint8_t> bytes, bool hero, CropFocus focus) {
    if (slot < 0 || slot >= screensaver_slots) return;
    auto& image = saver_slots_[slot];
    image = Cover{};
    image.hero = hero; // Heroes keep what covers the screen; covers get an accent colour.
    image.focus = focus;
    image.pixels = bytes.empty() ? ImageBytes{} : std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
    createBitmap(image);
}

void Renderer::clearScreensaver() {
    for (auto& image : saver_slots_) image = Cover{};
    saver_glows_.clear();
}

Renderer::SlotState Renderer::screensaverSlot(int slot) const {
    if (slot < 0 || slot >= screensaver_slots) return SlotState::empty;
    const auto& image = saver_slots_[slot];
    if (!image.loaded()) return SlotState::empty;
    if (image.bitmap) return SlotState::ready;
    if (image.decoding) return SlotState::pending;
    // Uploaded without a bitmap: corrupt data. Without a target nothing was tried yet;
    // the first frame decodes it.
    return target_ ? SlotState::failed : SlotState::ready;
}

bool Renderer::createSaverResources() {
    if (!saver_layer_ && FAILED(target_->CreateLayer(saver_layer_.GetAddressOf()))) return false;
    const auto linear = [&](ComPtr<ID2D1LinearGradientBrush>& brush, const D2D1_GRADIENT_STOP* stops, UINT count) {
        if (brush) return true;
        ComPtr<ID2D1GradientStopCollection> collection;
        return SUCCEEDED(target_->CreateGradientStopCollection(stops, count, collection.GetAddressOf())) &&
               SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}),
                                                            collection.Get(), brush.GetAddressOf()));
    };
    const D2D1_GRADIENT_STOP mask[] = {{0, color(0, 0, 0, 1)}, {1, color(0, 0, 0, 0)}};
    const D2D1_GRADIENT_STOP sheen[] = {{0, color(1, 1, 1, 0)}, {0.5f, color(1, 1, 1, 1)}, {1, color(1, 1, 1, 0)}};
    const D2D1_GRADIENT_STOP shade[] = {{0, color(0, 0, 0, 0)}, {1, color(0, 0, 0, 1)}};
    if (!linear(saver_mask_, mask, 2) || !linear(saver_sheen_, sheen, 3) || !linear(saver_shade_, shade, 2)) return false;
    if (!saver_shadow_) {
        const D2D1_GRADIENT_STOP stops[] = {{0, color(0, 0, 0, 1)}, {0.55f, color(0, 0, 0, 0.42f)}, {1, color(0, 0, 0, 0)}};
        ComPtr<ID2D1GradientStopCollection> collection;
        if (FAILED(target_->CreateGradientStopCollection(stops, 3, collection.GetAddressOf())) ||
            FAILED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({0, 0}, {0, 0}, 1, 1),
                                                      collection.Get(), saver_shadow_.GetAddressOf()))) return false;
    }
    return true;
}

void Renderer::drawScreensaver(const screensaver::View& view) {
    saver_alpha_ = std::clamp(view.opacity, 0.0f, 1.0f);
    const float width = viewport_.width, height = viewport_.height;
    const auto base = D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale);
    target_->SetTransform(base);
    brush(color(0.008f, 0.009f, 0.012f, saver_alpha_));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    if (!createSaverResources()) return;
    if (view.empty) {
        // Nothing to show: a dim screen and soft drifting accent glow.
        drawSaverGlow(uiAccent(), width * (0.5f + 0.28f * std::sin(view.time * 0.045f)),
                      height * (0.5f + 0.22f * std::sin(view.time * 0.031f + 1.3f)), width * 0.42f, 0.18f);
        if (view.style == screensaver::Style::visualizer) {
            const float cy = height * 0.5f;
            textLine(tr(L"Brak zapisanej muzyki z gier"), 80, cy - 16, width - 160,
                     psfive_name_font_.Get(), color(0.92f, 0.94f, 0.96f, 0.86f * saver_alpha_), DWRITE_TEXT_ALIGNMENT_CENTER);
            textLine(tr(L"Włącz „Muzyka z gier w tle” w Ustawieniach dźwięku, aby pobrać ścieżki do pamięci podręcznej."),
                     80, cy + 20, width - 160, settings_body_font_.Get(),
                     color(0.68f, 0.72f, 0.78f, 0.75f * saver_alpha_), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        return;
    }
    const auto draw = [&](const Item& item, float alpha) {
        if (item.slot < 0 || item.slot >= screensaver_slots || alpha <= 0.002f) return;
        switch (view.style) {
        case screensaver::Style::backgrounds: drawSaverHero(item, alpha); break;
        case screensaver::Style::visualizer: drawSaverVisualizer(item, alpha, view); break;
        }
        target_->SetTransform(base);
    };
    if (view.style == screensaver::Style::backgrounds) {
        // Opaque full-screen images: the outgoing one stays fully drawn beneath, so the
        // crossfade never dips through black.
        draw(view.previous, 1.0f);
        draw(view.current, view.current.alpha);
        saver_shade_->SetStartPoint({0, height - 300});
        saver_shade_->SetEndPoint({0, height});
        saver_shade_->SetOpacity(0.62f * saver_alpha_);
        target_->FillRectangle(D2D1::RectF(0, height - 300, width, height), saver_shade_.Get());
        // Titles share one spot: the old one fades out before the new one fades in.
        drawSaverTitle(view.previous.title, std::clamp(view.previous.alpha * 2 - 1, 0.0f, 1.0f));
        drawSaverTitle(view.current.title, view.previous.slot < 0 ? view.current.alpha : std::clamp(view.current.alpha * 2 - 1, 0.0f, 1.0f));
    } else {
        draw(view.previous, view.previous.alpha);
        draw(view.current, view.current.alpha);
    }
    // What the pad and keys do here besides waking it: open the shown game, step the slideshow.
    std::vector<InputHint> hints;
    if (view.can_open) hints.push_back({HintButton::accept, tr(L"Szczegóły")});
    if (view.can_step) hints.push_back({HintButton::shoulders, tr(L"Inna gra"), L"\u2190 \u2192"});
    const float hint_alpha = saver_alpha_ * std::clamp(view.current.age / screensaver::fade_seconds, 0.0f, 1.0f) * 0.85f;
    drawHintRow(hints, width - 58, height - 52, hint_alpha);
}

void Renderer::drawSaverGlow(D2D1_COLOR_F ink, float cx, float cy, float radius, float alpha) {
    const uint32_t key = static_cast<uint32_t>(std::clamp(ink.r, 0.0f, 1.0f) * 255) << 16 |
                         static_cast<uint32_t>(std::clamp(ink.g, 0.0f, 1.0f) * 255) << 8 |
                         static_cast<uint32_t>(std::clamp(ink.b, 0.0f, 1.0f) * 255);
    auto found = saver_glows_.find(key);
    if (found == saver_glows_.end()) {
        if (saver_glows_.size() >= 16) saver_glows_.clear();
        const D2D1_GRADIENT_STOP stops[] = {{0, color(ink.r, ink.g, ink.b, 1)}, {0.42f, color(ink.r, ink.g, ink.b, 0.36f)},
                                            {1, color(ink.r, ink.g, ink.b, 0)}};
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1RadialGradientBrush> glow;
        if (FAILED(target_->CreateGradientStopCollection(stops, 3, collection.GetAddressOf())) ||
            FAILED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({0, 0}, {0, 0}, 1, 1),
                                                      collection.Get(), glow.GetAddressOf()))) return;
        found = saver_glows_.emplace(key, std::move(glow)).first;
    }
    auto* glow = found->second.Get();
    glow->SetCenter({cx, cy});
    glow->SetRadiusX(radius);
    glow->SetRadiusY(radius);
    glow->SetOpacity(alpha * saver_alpha_);
    target_->FillEllipse(D2D1::Ellipse({cx, cy}, radius, radius), glow);
}

// Full screen with a slow pan and zoom; direction and path vary per game.
void Renderer::drawSaverHero(const Item& item, float alpha) {
    const auto& image = saver_slots_[item.slot];
    if (!image.bitmap) return;
    const auto size = image.bitmap->GetSize();
    const float width = viewport_.width, height = viewport_.height;
    const float t = std::clamp(item.age / (screensaver::item_seconds + screensaver::fade_seconds + 1.5f), 0.0f, 1.0f);
    const bool zoom_in = (item.seed & 1) != 0;
    const float zoom = zoom_in ? std::lerp(1.05f, 1.17f, t) : std::lerp(1.17f, 1.05f, t);
    const float factor = std::max(width / size.width, height / size.height) * zoom;
    const float w = size.width * factor, h = size.height * factor;
    const float from_x = 0.2f + 0.6f * unit(item.seed, 8), from_y = 0.25f + 0.5f * unit(item.seed, 16);
    const float to_x = 1 - from_x, to_y = 0.25f + 0.5f * unit(item.seed, 24);
    const float left = -(w - width) * std::lerp(from_x, to_x, t), top = -(h - height) * std::lerp(from_y, to_y, t);
    target_->DrawBitmap(image.bitmap.Get(), D2D1::RectF(left, top, left + w, top + h), alpha * saver_alpha_,
                        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

// Cached-music visualizer: slowly drifting cover-derived ambient glows, small centered square cover,
// game title directly below, and a larger real-time symmetrical audio visualizer.
void Renderer::drawSaverVisualizer(const Item& item, float alpha, const screensaver::View& view) {
    auto& image = saver_slots_[item.slot];
    if (!image.bitmap || !image.brush) return;
    const float a = alpha * saver_alpha_;
    const float width = viewport_.width, height = viewport_.height;
    const float t = view.time + static_cast<float>(item.seed % 628) * 0.03f;

    float bass = 0.0f, mid = 0.0f, energy = 0.0f;
    for (int i = 0; i < 4; ++i) bass += view.spectrum[static_cast<size_t>(i)];
    for (int i = 4; i < 12; ++i) mid += view.spectrum[static_cast<size_t>(i)];
    for (float v : view.spectrum) energy += v;
    bass /= 4.0f; mid /= 8.0f; energy /= static_cast<float>(view.spectrum.size());

    // 1. Slowly drifting ambient colors derived from the cover's palette.
    const auto primary = paletteVariant(image.accent, 0.0f, 1.12f, 0.44f);
    const auto warm = paletteVariant(image.accent, 46.0f, 1.05f, 0.42f);
    const auto cool = paletteVariant(image.accent, -56.0f, 1.05f, 0.40f);

    const float g1x = width * (0.34f + 0.24f * std::sin(t * 0.13f) + 0.08f * std::cos(t * 0.07f));
    const float g1y = height * (0.32f + 0.22f * std::cos(t * 0.11f));
    drawSaverGlow(primary, g1x, g1y, width * 0.48f * (1.0f + 0.09f * bass), 0.27f * alpha);

    const float g2x = width * (0.68f + 0.22f * std::cos(t * 0.09f + 1.1f));
    const float g2y = height * (0.66f + 0.20f * std::sin(t * 0.12f + 0.7f));
    drawSaverGlow(warm, g2x, g2y, width * 0.46f * (1.0f + 0.07f * mid), 0.22f * alpha);

    const float g3x = width * (0.50f + 0.30f * std::sin(t * 0.08f + 2.4f));
    const float g3y = height * (0.24f + 0.26f * std::sin(t * 0.10f + 1.9f));
    drawSaverGlow(cool, g3x, g3y, width * 0.42f * (1.0f + 0.06f * energy), 0.19f * alpha);

    // 2. Centered small square cover with soft breathing aura behind it.
    const float settle = 0.96f + 0.04f * alpha;
    const float cover_size = std::clamp(height * 0.25f, 168.0f, 240.0f) * settle;
    const float cx = width * 0.5f;
    const float cover_cy = height * 0.36f;
    const float half = cover_size * 0.5f;

    drawSaverGlow(primary, cx, cover_cy, cover_size * 1.45f * (1.0f + 0.12f * bass), 0.24f * alpha);

    const auto cover_rect = D2D1::RectF(cx - half, cover_cy - half, cx + half, cover_cy + half);
    const auto cover_rr = D2D1::RoundedRect(cover_rect, 18.0f, 18.0f);
    fillImage(image, cover_rect, 18.0f, a);
    brush(color(1.0f, 1.0f, 1.0f, 0.18f * a));
    target_->DrawRoundedRectangle(cover_rr, solid_.Get(), 1.2f);

    // 3. Game title centered cleanly directly underneath the cover.
    const float title_y = cover_rect.bottom + 34.0f;
    const float title_w = std::min(width - 140.0f, 820.0f);
    if (!item.title.empty()) {
        textLine(item.title, cx - title_w * 0.5f, title_y + 1.5f, title_w,
                 psfive_name_font_.Get(), color(0, 0, 0, 0.55f * a), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(item.title, cx - title_w * 0.5f, title_y, title_w,
                 psfive_name_font_.Get(), color(0.96f, 0.97f, 0.99f, 0.96f * a), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // 4. Larger silky symmetrical audio visualizer centered beneath the title.
    constexpr int bars = 32;
    const float vis_w = std::clamp(width * 0.50f, 460.0f, 820.0f);
    const float vis_left = cx - vis_w * 0.5f;
    const float vis_cy = std::min(height - 120.0f, title_y + 120.0f);
    const float max_half_h = std::clamp(height * 0.115f, 64.0f, 110.0f);
    const float step = vis_w / static_cast<float>(bars);
    const float bar_w = std::max(5.0f, step * 0.54f);

    // Delicate center baseline.
    brush(color(1.0f, 1.0f, 1.0f, 0.08f * a));
    target_->FillRectangle(D2D1::RectF(vis_left, vis_cy - 0.5f, vis_left + vis_w, vis_cy + 0.5f), solid_.Get());

    for (int i = 0; i < bars; ++i) {
        // Mirror around center so bass punches cleanly in the middle and highs fan outward.
        const float dist = std::abs(static_cast<float>(i) - (bars - 1) * 0.5f) / ((bars - 1) * 0.5f); // 0 center .. 1 edge
        const float fidx = dist * 16.5f;
        const int i0 = std::clamp(static_cast<int>(fidx), 0, 19);
        const int i1 = std::min(19, i0 + 1);
        const float frac = fidx - static_cast<float>(i0);
        const float spec = std::lerp(view.spectrum[static_cast<size_t>(i0)], view.spectrum[static_cast<size_t>(i1)], frac);
        // Gentle idle shimmer so even quiet intros feel subtly alive.
        const float shimmer = 0.03f + 0.025f * std::sin(view.time * 2.2f + static_cast<float>(i) * 0.35f);
        const float envelope = 1.0f - 0.22f * dist * dist;
        const float level = std::clamp(std::max(spec * 1.18f, shimmer) * envelope, 0.025f, 1.0f);
        const float half_h = std::max(3.5f, level * max_half_h);
        const float bx = vis_left + static_cast<float>(i) * step + (step - bar_w) * 0.5f;
        const auto bar_rect = D2D1::RectF(bx, vis_cy - half_h, bx + bar_w, vis_cy + half_h);
        const float r = bar_w * 0.5f;
        // Blend from cover accent at outer edges to warm luminous white on loud peaks.
        const float peak_white = std::clamp(level * 0.65f + (1.0f - dist) * 0.22f, 0.0f, 0.85f);
        const auto bar_tint = color(
            std::lerp(primary.r, 1.0f, peak_white),
            std::lerp(primary.g, 1.0f, peak_white),
            std::lerp(primary.b, 1.0f, peak_white),
            (0.42f + 0.56f * level) * a);
        brush(bar_tint);
        target_->FillRoundedRectangle(D2D1::RoundedRect(bar_rect, r, r), solid_.Get());
    }
}

void Renderer::drawSaverTitle(const std::wstring& title, float alpha) {
    const float a = alpha * saver_alpha_;
    if (title.empty() || a < 0.01f) return;
    const float y = viewport_.height - 70, width = viewport_.width * 0.55f;
    text(title, 58, y + 1.5f, width, 36, menu_font_.Get(), color(0, 0, 0, 0.6f * a));
    text(title, 57, y, width, 36, menu_font_.Get(), color(0.94f, 0.95f, 0.96f, 0.9f * a));
}
