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

// Deterministic pseudo-random in [0, 1) for bokeh particles.
float hash01(int seed) {
    const float x = std::sin(static_cast<float>(seed) * 127.1f + 311.7f) * 43758.5453f;
    return x - std::floor(x);
}
} // namespace

// Cinematic game launch screen: Ken Burns backdrop, radial vignette, breathing volumetric aurora
// glow in the game's colour, rising bokeh embers, backlit logo with anamorphic light flare sweep,
// multi-ring orbital loader with sonar pulse, and a frosted status pill.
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
        const float pulse = 0.85f + 0.15f * std::sin(age * 1.1f);
        const float ox1 = cx + std::sin(age * 0.42f) * width * 0.08f;
        const float oy1 = cy + std::cos(age * 0.34f) * height * 0.05f;
        drawGlowOrb(ox1, oy1, width * 0.38f, height * 0.34f, accent, 0.26f * pulse * alpha);

        const float ox2 = cx - std::sin(age * 0.36f + 1.2f) * width * 0.11f;
        const float oy2 = cy + height * 0.08f + std::cos(age * 0.29f) * height * 0.06f;
        drawGlowOrb(ox2, oy2, width * 0.32f, height * 0.28f, accent2, 0.18f * alpha);
    }

    // 5. Rising luminous bokeh / ember particles.
    {
        constexpr int count = 24;
        for (int i = 0; i < count; ++i) {
            const float h1 = hash01(i * 3 + 1);
            const float h2 = hash01(i * 3 + 2);
            const float h3 = hash01(i * 3 + 3);
            const float depth = 0.42f + 0.58f * h3;
            const float speed = (0.045f + 0.055f * depth);
            const float y_norm = 1.0f - std::fmod(h2 + age * speed, 1.0f);
            // Smooth fade-in at bottom, fade-out near top.
            const float env = std::min(1.0f, std::min(y_norm / 0.18f, (1.0f - y_norm) / 0.22f));
            const float twinkle = 0.65f + 0.35f * std::sin(age * (1.8f + 2.2f * h1) + static_cast<float>(i) * 1.7f);
            const float p_alpha = env * twinkle * (0.28f + 0.42f * depth) * alpha;
            if (p_alpha <= 0.008f) continue;
            const float px = h1 * width + std::sin(age * (0.5f + 0.4f * h3) + static_cast<float>(i) * 2.1f) * (18.0f * depth);
            const float py = y_norm * height;
            const float radius = (2.0f + 5.0f * h3 * h3) * (height / 1080.0f + 0.35f);
            const bool warm_white = (i % 3 == 0);
            const D2D1_COLOR_F col = warm_white ? D2D1::ColorF(0.96f, 0.98f, 1.0f, 1.0f) : accent;
            // Soft outer halo + crisp bright core.
            brush(D2D1::ColorF(col.r, col.g, col.b, p_alpha * 0.24f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, py), radius * 2.4f, radius * 2.4f), solid_.Get());
            brush(D2D1::ColorF(col.r, col.g, col.b, p_alpha * 0.85f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, py), radius * 0.62f, radius * 0.62f), solid_.Get());
        }
    }

    // 6. Logo / title with soft backlight and cinematic entrance.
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

    // 7. Anamorphic horizontal light flare sweep on intro (and soft periodic shimmer).
    if (const float flare = launch_animation::flarePhase(age); flare >= 0.0f && flare <= 1.0f) {
        const float env = std::sin(flare * std::numbers::pi_v<float>);
        const float fx = cx + (flare - 0.5f) * std::min(width * 0.65f, 880.0f);
        const float fy = logo_cy;
        const float streak_w = std::min(width * 0.34f, 460.0f) * (0.65f + 0.35f * env);
        const float streak_h = 3.0f + 4.0f * env;
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> flare_brush;
        const D2D1_GRADIENT_STOP fstops[] = {
            {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.72f * env * shown)},
            {0.32f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.38f * env * shown)},
            {1.0f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.0f)},
        };
        if (SUCCEEDED(target_->CreateGradientStopCollection(fstops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(fx, fy), D2D1::Point2F(0, 0), streak_w, streak_h * 4.5f),
                stops.Get(), flare_brush.GetAddressOf())))
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fx, fy), streak_w, streak_h * 4.5f), flare_brush.Get());
    }

    // 8. Multi-ring orbital loader + sonar pulse ripple.
    const float radius = std::clamp(height * 0.028f, 22.0f, 34.0f);
    const float ring_y = std::min(height - 96.0f, loader_top + radius);
    const float pi = std::numbers::pi_v<float>;
    const float loader_alpha = shown * launch_animation::ease((age - 0.25f) / 0.5f);

    if (loader_alpha > 0.005f) {
        // Expanding sonar pulse ring.
        const float rip = launch_animation::ripple(age);
        const float rip_ease = launch_animation::easeOutCubic(rip);
        const float rip_r = radius * (0.6f + 1.35f * rip_ease);
        const float rip_a = (1.0f - rip) * (1.0f - rip) * 0.38f * loader_alpha;
        if (rip_a > 0.004f) {
            brush(D2D1::ColorF(accent.r, accent.g, accent.b, rip_a));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, ring_y), rip_r, rip_r), solid_.Get(), 1.4f);
        }

        // Subtle outer frosted track.
        brush(D2D1::ColorF(1, 1, 1, 0.13f * loader_alpha));
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, ring_y), radius, radius), solid_.Get(), 1.5f);

        // Helper to draw an open circular arc.
        const auto drawArc = [&](float r, float start, float sweep, D2D1_COLOR_F ink, float stroke_w) {
            if (ink.a <= 0.003f || std::abs(sweep) < 0.01f) return;
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory_->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) return;
            const auto pt = [&](float a) { return D2D1::Point2F(cx + std::cos(a) * r, ring_y + std::sin(a) * r); };
            sink->BeginFigure(pt(start), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(pt(start + sweep), D2D1::SizeF(r, r), 0,
                                          sweep >= 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                          std::abs(sweep) > pi ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(sink->Close())) {
                brush(ink);
                target_->DrawGeometry(path.Get(), solid_.Get(), stroke_w, roundStroke());
            }
        };

        // Primary luminous comet arc (clockwise) with tapered glow tail.
        const float head_angle = age * 2.55f - pi * 0.5f;
        drawArc(radius, head_angle - 2.1f, 2.1f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.22f * loader_alpha), 5.0f);
        drawArc(radius, head_angle - 1.75f, 1.75f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.82f * loader_alpha), 2.4f);
        drawArc(radius, head_angle - 0.55f, 0.55f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.92f * loader_alpha), 2.2f);

        // Glowing head orb at the leading edge of the comet.
        const float hx = cx + std::cos(head_angle) * radius;
        const float hy = ring_y + std::sin(head_angle) * radius;
        brush(D2D1::ColorF(accent.r, accent.g, accent.b, 0.34f * loader_alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hx, hy), 6.5f, 6.5f), solid_.Get());
        brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f * loader_alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hx, hy), 2.5f, 2.5f), solid_.Get());

        // Inner counter-rotating crisp white arc.
        const float inner_r = radius * 0.64f;
        const float inner_angle = -age * 1.85f + 0.8f;
        drawArc(inner_r, inner_angle, 1.35f, D2D1::ColorF(0.95f, 0.97f, 1.0f, 0.55f * loader_alpha), 1.6f);

        // Central breathing core dot.
        const float core_pulse = 0.75f + 0.25f * std::sin(age * 3.0f);
        brush(D2D1::ColorF(accent.r, accent.g, accent.b, 0.28f * core_pulse * loader_alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, ring_y), 5.5f * core_pulse, 5.5f * core_pulse), solid_.Get());
        brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.88f * loader_alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, ring_y), 2.2f, 2.2f), solid_.Get());

        // 9. Sleek frosted status pill underneath the orbital loader.
        if (desktop_label_font_) {
            const std::wstring status = render_detail::upper(tr(L"Uruchamianie"));
            const float text_w = textAdvance(status, desktop_label_font_.Get());
            const float pill_w = text_w + 36.0f, pill_h = 26.0f;
            const float pill_top = ring_y + radius + 18.0f;
            if (pill_top + pill_h < height - 16.0f) {
                const D2D1_RECT_F pill_rect = D2D1::RectF(cx - pill_w * 0.5f, pill_top, cx + pill_w * 0.5f, pill_top + pill_h);
                const auto pill_rr = D2D1::RoundedRect(pill_rect, pill_h * 0.5f, pill_h * 0.5f);
                brush(D2D1::ColorF(0.06f, 0.07f, 0.10f, 0.46f * loader_alpha));
                target_->FillRoundedRectangle(pill_rr, solid_.Get());
                // Subtle shimmer travelling across the pill.
                const float sh = std::fmod(age * 0.45f, 1.0f);
                const float sx = pill_rect.left - 30.0f + (pill_w + 60.0f) * sh;
                ComPtr<ID2D1GradientStopCollection> sstops;
                ComPtr<ID2D1LinearGradientBrush> shimmer;
                const D2D1_GRADIENT_STOP sgrad[] = {
                    {0.0f, D2D1::ColorF(1, 1, 1, 0.0f)},
                    {0.5f, D2D1::ColorF(accent.r, accent.g, accent.b, 0.22f * loader_alpha)},
                    {1.0f, D2D1::ColorF(1, 1, 1, 0.0f)},
                };
                if (SUCCEEDED(target_->CreateGradientStopCollection(sgrad, 3, sstops.GetAddressOf())) &&
                    SUCCEEDED(target_->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(sx - 36.0f, pill_top), D2D1::Point2F(sx + 36.0f, pill_top)),
                        sstops.Get(), shimmer.GetAddressOf())))
                    target_->FillRoundedRectangle(pill_rr, shimmer.Get());
                brush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f * loader_alpha));
                target_->DrawRoundedRectangle(pill_rr, solid_.Get(), 1.0f);
                textLine(status, pill_rect.left, (pill_rect.top + pill_rect.bottom) * 0.5f, pill_w,
                         desktop_label_font_.Get(), D2D1::ColorF(0.95f, 0.96f, 0.98f, 0.90f * loader_alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
    }
}
