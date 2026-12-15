#include "renderer.hpp"
#include "launch_animation.hpp"
#include "renderer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;

namespace {
// Lift saturation and brightness of a game's dominant colour so the volumetric glow and orbital
// loader look luminous even on dark or muted artwork.
D2D1_COLOR_F luminousAccent(D2D1_COLOR_F c) {
    const float max_c = std::max({c.r, c.g, c.b});
    const float min_c = std::min({c.r, c.g, c.b});
    const float chroma = max_c - min_c;
    if (chroma < 0.06f) return D2D1::ColorF(0.62f, 0.78f, 1.0f, 1.0f); // Neutral art: crisp ice-blue.
    const float lift = max_c > 0.001f ? std::min(1.0f, 0.92f / max_c) : 1.0f;
    float r = c.r * lift, g = c.g * lift, b = c.b * lift;
    const float avg = (r + g + b) / 3.0f;
    r = std::clamp(avg + (r - avg) * 1.28f, 0.0f, 1.0f);
    g = std::clamp(avg + (g - avg) * 1.28f, 0.0f, 1.0f);
    b = std::clamp(avg + (b - avg) * 1.28f, 0.0f, 1.0f);
    return D2D1::ColorF(r, g, b, 1.0f);
}

// Secondary harmonic hue shifted gently for layered aurora depth.
D2D1_COLOR_F harmonicAccent(D2D1_COLOR_F c) {
    return D2D1::ColorF(
        std::clamp(c.r * 0.65f + c.b * 0.45f, 0.15f, 1.0f),
        std::clamp(c.g * 0.75f + c.r * 0.30f, 0.15f, 1.0f),
        std::clamp(c.b * 0.70f + c.g * 0.40f, 0.20f, 1.0f),
        1.0f);
}

} // namespace

// Cinematic game launch screen: Ken Burns backdrop, radial vignette, subtle volumetric aurora
// glow in the game's colour, backlit logo, clean orbital loader, and a frosted status pill.
void Renderer::drawLaunchAnimation() {
    const float age = context_->launch_animation_seconds;
    const float ending = context_->launch_animation_ending;
    const float alpha = launch_animation::opacity(age, ending);
    if (alpha <= 0.001f) return;

    const float width = viewport_.width, height = viewport_.height;
    const float cx = width * 0.5f, cy = height * 0.45f;
    const auto index = context_->launch_artwork_index;
    const auto slot = [&](std::vector<Cover>& slots) -> Cover* {
        return index < slots.size() && slots[index].bitmap ? &slots[index] : nullptr;
    };

    Cover* hero = slot(heroes_);
    Cover* art = slot(posters_) ? slot(posters_) : slot(covers_);
    const D2D1_COLOR_F raw_accent = hero ? hero->accent : art ? art->accent : uiAccent();
    const D2D1_COLOR_F accent = luminousAccent(raw_accent);
    const D2D1_COLOR_F accent2 = harmonicAccent(accent);

    // 1. Solid black base so nothing bleeds through while fading.
    brush(D2D1::ColorF(0.01f, 0.012f, 0.018f, alpha));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());

    // 2. Ken Burns animated backdrop (smooth entrance zoom settle + slow cinematic breathing).
    {
        D2D1_MATRIX_3X2_F base{};
        target_->GetTransform(&base);
        const float bg_scale = launch_animation::backdropScale(age, ending);
        const float drift_x = launch_animation::backdropDriftX(age);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(bg_scale, bg_scale, D2D1::Point2F(cx, height * 0.5f)) *
                              D2D1::Matrix3x2F::Translation(drift_x, 0.0f) * base);
        if (hero) drawWallpaper(hero->bitmap.Get(), alpha * 0.92f, 0, hero->focus);
        else if (art) drawWallpaper(blurredArt(*art), alpha * 0.78f, 0, {}, 1, -1);
        target_->SetTransform(base);
    }

    // 3. Cinematic radial vignette + aperture reveal + bottom depth shade.
    {
        const float aperture = launch_animation::easeOutCubic(age / 0.75f);
        brush(D2D1::ColorF(0.01f, 0.012f, 0.018f, (launch_animation::dim + 0.24f * (1.0f - aperture)) * alpha));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());

        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> vignette;
        const D2D1_GRADIENT_STOP vstops[] = {
            {0.0f, D2D1::ColorF(0, 0, 0, 0.04f * alpha)},
            {0.52f, D2D1::ColorF(0, 0, 0, 0.28f * alpha)},
            {1.0f, D2D1::ColorF(0.01f, 0.012f, 0.02f, 0.82f * alpha)},
        };
        if (SUCCEEDED(target_->CreateGradientStopCollection(vstops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0),
                                                    width * (0.58f + 0.14f * aperture), height * (0.62f + 0.14f * aperture)),
                stops.Get(), vignette.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), vignette.Get());
    }

    // 4. Living volumetric aurora orbs in the game's accent colour.
    const auto drawGlowOrb = [&](float ox, float oy, float rx, float ry, D2D1_COLOR_F color, float strength) {
        if (strength <= 0.002f) return;
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> orb;
        const D2D1_GRADIENT_STOP gstops[] = {
            {0.0f, D2D1::ColorF(color.r, color.g, color.b, strength)},
            {0.45f, D2D1::ColorF(color.r, color.g, color.b, strength * 0.36f)},
            {1.0f, D2D1::ColorF(color.r, color.g, color.b, 0.0f)},
        };
        if (SUCCEEDED(target_->CreateGradientStopCollection(gstops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(ox, oy), D2D1::Point2F(0, 0), rx, ry),
                stops.Get(), orb.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), orb.Get());
    };
    {
        const float pulse = 0.88f + 0.12f * std::sin(age * 0.9f);
        const float ox1 = cx + std::sin(age * 0.35f) * width * 0.06f;
        const float oy1 = cy + std::cos(age * 0.28f) * height * 0.04f;
        drawGlowOrb(ox1, oy1, width * 0.38f, height * 0.34f, accent, 0.18f * pulse * alpha);

        const float ox2 = cx - std::sin(age * 0.30f + 1.2f) * width * 0.08f;
        const float oy2 = cy + height * 0.08f + std::cos(age * 0.24f) * height * 0.05f;
        drawGlowOrb(ox2, oy2, width * 0.32f, height * 0.28f, accent2, 0.11f * alpha);
    }

    // 5. Logo / title with soft backlight and cinematic entrance.
    const float shown = alpha * launch_animation::logo(age);
    const float scale = launch_animation::logoScale(age, ending);
    const float logo_cy = cy + launch_animation::logoOffsetY(age, ending);

    // Soft elliptical backlight directly behind the logo for instant legibility.
    drawGlowOrb(cx, logo_cy, std::min(width * 0.30f, 440.0f), std::min(height * 0.16f, 180.0f), accent, 0.20f * shown);

    float loader_top = logo_cy + 54.0f;
    if (auto* logo = slot(logos_)) {
        const auto pixels = logo->bitmap->GetPixelSize();
        const auto source = logo->has_ink_bounds ? logo->ink_bounds
                                                 : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
        const float w = source.right - source.left, h = source.bottom - source.top;
        if (w > 0 && h > 0) {
            const float box_w = std::min(width * 0.48f, 780.0f), box_h = std::min(height * 0.28f, 310.0f);
            const float fit = std::min(box_w / w, box_h / h) * scale;
            const float lw = w * fit, lh = h * fit;
            target_->DrawBitmap(logo->bitmap.Get(),
                                D2D1::RectF(cx - lw * 0.5f, logo_cy - lh * 0.5f, cx + lw * 0.5f, logo_cy + lh * 0.5f),
                                shown, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            loader_top = logo_cy + lh * 0.5f + 42.0f;
        }
    } else {
        const float box_w = std::min(width * 0.8f, 1200.0f);
        D2D1_MATRIX_3X2_F base{};
        target_->GetTransform(&base);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(cx, logo_cy)) * base);
        // Subtle glow shadow behind text title.
        textLine(context_->launch_animation_title, cx - box_w * 0.5f, logo_cy + 2.0f, box_w, hero_font_.Get(),
                 D2D1::ColorF(0, 0, 0, 0.55f * shown), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(context_->launch_animation_title, cx - box_w * 0.5f, logo_cy, box_w, hero_font_.Get(),
                 D2D1::ColorF(0.98f, 0.98f, 0.99f, shown), DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->SetTransform(base);
        loader_top = logo_cy + typeMetrics(hero_font_.Get()).line * 0.5f + 38.0f;
    }

    // 6. Travelling-light ring loader, matching the PS5-style focus ring and download bar sheen.
    const float radius = std::clamp(height * 0.025f, 20.0f, 30.0f);
    const float ring_y = std::min(height - 96.0f, loader_top + radius);
    const float pi = std::numbers::pi_v<float>;
    const float loader_alpha = shown * launch_animation::ease((age - 0.25f) / 0.5f);

    if (loader_alpha > 0.005f) {
        const auto ellipse = D2D1::Ellipse(D2D1::Point2F(cx, ring_y), radius, radius);
        constexpr float period = 1.6f; // Seconds per smooth full lap.
        const float angle = std::fmod(std::max(0.0f, age) / period, 1.0f) * 2.0f * pi - pi * 0.5f;
        const float dx = std::cos(angle) * radius, dy = std::sin(angle) * radius;

        // Translucent base ring + stronger accent-to-white travelling sheen (same language as quick_ring_ & downloads bar).
        ComPtr<ID2D1GradientStopCollection> rstops;
        ComPtr<ID2D1LinearGradientBrush> ring_brush;
        const D2D1_GRADIENT_STOP stops[] = {
            {0.00f, D2D1::ColorF(0.98f, 0.99f, 1.00f, 0.98f * loader_alpha)},
            {0.18f, D2D1::ColorF(accent.r * 0.45f + 0.55f, accent.g * 0.45f + 0.55f, accent.b * 0.45f + 0.55f, 0.86f * loader_alpha)},
            {0.44f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.44f * loader_alpha)},
            {1.00f, D2D1::ColorF(accent.r * 0.4f + 0.6f, accent.g * 0.4f + 0.6f, accent.b * 0.4f + 0.6f, 0.16f * loader_alpha)}
        };
        if (SUCCEEDED(target_->CreateGradientStopCollection(stops, 4, rstops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx + dx, ring_y + dy), D2D1::Point2F(cx - dx, ring_y - dy)),
                rstops.Get(), ring_brush.GetAddressOf()))) {
            target_->DrawEllipse(ellipse, ring_brush.Get(), 2.6f);
        } else {
            brush(D2D1::ColorF(0.95f, 0.96f, 0.98f, 0.85f * loader_alpha));
            target_->DrawEllipse(ellipse, solid_.Get(), 2.4f);
        }

        // 7. Frosted status pill underneath the loader.
        if (desktop_label_font_) {
            auto label = tr(L"Uruchamianie");
            if (age >= 3.0f && context_->sessions && cards_ && index < cards_->size()) {
                const auto session = context_->sessions->find(gameKey((*cards_)[index].game));
                if (session != context_->sessions->end())
                    label = session->second.running() ? tr(L"Oczekiwanie na okno gry") : tr(L"Oczekiwanie na start gry");
            }
            const std::wstring status = render_detail::upper(label);
            const float text_w = textAdvance(status, desktop_label_font_.Get());
            const float pill_w = text_w + 36.0f, pill_h = 26.0f;
            const float pill_top = ring_y + radius + 18.0f;
            if (pill_top + pill_h < height - 16.0f) {
                const D2D1_RECT_F pill_rect = D2D1::RectF(cx - pill_w * 0.5f, pill_top, cx + pill_w * 0.5f, pill_top + pill_h);
                const auto pill_rr = D2D1::RoundedRect(pill_rect, pill_h * 0.5f, pill_h * 0.5f);
                brush(D2D1::ColorF(0.06f, 0.07f, 0.10f, 0.44f * loader_alpha));
                target_->FillRoundedRectangle(pill_rr, solid_.Get());
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * loader_alpha));
                target_->DrawRoundedRectangle(pill_rr, solid_.Get(), 1.0f);
                textLine(status, pill_rect.left, (pill_rect.top + pill_rect.bottom) * 0.5f, pill_w,
                         desktop_label_font_.Get(), D2D1::ColorF(0.95f, 0.96f, 0.98f, 0.88f * loader_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
    }
}
