#include "renderer.hpp"
#include "launch_animation.hpp"
#include "big_box_view.hpp"
#include "renderer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;

namespace {
// Lift saturation and brightness of a game's dominant colour so the
// loader looks luminous even on dark or muted artwork.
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

} // namespace

// The game as a thing: its poster, its square cover, or what it came on (a disc turns, a cartridge sways under the lamp).
float Renderer::drawLaunchPicture(float cx, float cy, float age, float scale, float alpha) {
    using Centre = AppSettings::LaunchCentre;
    auto* const art = launch_art_[0].bitmap ? &launch_art_[0] : nullptr;
    if (!art) return 0;
    alpha *= reveal(*art);
    const float room = viewport_.height;
    if (context_->launch_centre == Centre::medium) {
        const auto kind = big_box::kindOf(context_->launch_platform);
        const float sway = std::sin(age * 0.7f) * 0.55f;
        if (game_case::bareDisc(kind)) {
            const float radius = room * 0.225f * scale;
            drawGameDisc(cx, cy, radius, alpha, std::fmod(age * 38.0f, 360.0f), art, launch_art_[1].bitmap ? &launch_art_[1] : nullptr, false, context_->launch_animation_title);
            return cy + radius;
        }
        const float aspect = media_relief::aspect(kind.shape), w = std::min(room * 0.42f * std::sqrt(aspect), room * 0.40f * aspect) * scale, h = w / aspect;
        drawGameCartridge(D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f), alpha, kind, context_->launch_platform, art, false,
                          context_->launch_animation_title, sway, std::cos(age * 0.5f) * 0.25f);
        return cy + h * 0.5f;
    }
    const auto pixels = art->bitmap->GetPixelSize();
    // The poster in its own proportions (some are nearly square); the cover always square.
    const float ratio = context_->launch_centre == Centre::square || !pixels.height ? 1.0f : std::clamp(static_cast<float>(pixels.width) / static_cast<float>(pixels.height), 0.5f, 1.0f);
    const float h = room * (ratio > 0.9f ? 0.40f : 0.48f) * scale, w = h * ratio, radius = 18.0f * scale;
    const auto r = D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f);
    for (int layer = 4; layer >= 1; --layer) { // Its shadow: soft, a little below.
        const float spread = 5.0f * static_cast<float>(layer);
        brush(D2D1::ColorF(0, 0, 0, 0.10f * alpha));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(r.left - spread, r.top - spread + 12, r.right + spread, r.bottom + spread + 12), radius + spread, radius + spread), solid_.Get());
    }
    fillImage(*art, r, radius, alpha);
    brush(D2D1::ColorF(1, 1, 1, 0.14f * alpha));
    target_->DrawRoundedRectangle(corners::rect(r, radius, radius), solid_.Get(), 1.0f);
    return r.bottom;
}

// Cinematic game launch screen: Ken Burns backdrop, radial vignette, the logo (or what the user
// chose), launchme's symbol drawing itself, what is being waited for and the ways out of it.
void Renderer::drawLaunchAnimation() {
    const OwnColours own(*this);
    const float age = context_->launch_animation_seconds;
    const float ending = context_->launch_animation_ending;
    const float alpha = launch_animation::opacity(age, ending);
    if (alpha <= 0.001f) return;

    const float width = viewport_.width, height = viewport_.height;
    const float cx = width * 0.5f, cy = height * 0.45f;
    const auto index = context_->launch_artwork_index;
    const auto slot = [&](CoverSlots& slots) -> Cover* {
        return index < slots.size() && slots[index].bitmap ? &slots[index] : nullptr;
    };

    Cover* hero = slot(heroes_);
    Cover* art = slot(posters_) ? slot(posters_) : slot(covers_);
    const D2D1_COLOR_F raw_accent = hero ? hero->accent : art ? art->accent : uiAccent();
    const D2D1_COLOR_F accent = luminousAccent(raw_accent);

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
        if (hero) drawArtwork(hero->bitmap.Get(), alpha * 0.92f, hero->focus);
        else if (art) drawWallpaper(blurredArt(*art), alpha * 0.78f, 0, {}, 1, false);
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
        if (SUCCEEDED(createStops(vstops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0),
                                                    width * (0.58f + 0.14f * aperture), height * (0.62f + 0.14f * aperture)),
                stops.Get(), vignette.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), vignette.Get());
    }

    // 4. Logo / title with its entrance.
    const float shown = alpha * launch_animation::logo(age);
    const float scale = launch_animation::logoScale(age, ending);
    const float logo_cy = cy + launch_animation::logoOffsetY(age, ending);

    using Centre = AppSettings::LaunchCentre;
    const auto centre = context_->launch_centre;
    const bool pictured = centre == Centre::poster || centre == Centre::square || centre == Centre::medium;
    float loader_top = logo_cy + 54.0f;
    if (const float foot = pictured ? drawLaunchPicture(cx, logo_cy, age, scale, shown) : 0; foot > 0) loader_top = foot + 38.0f;
    else if (centre == Centre::none) loader_top = cy;
    else if (auto* logo = centre == Centre::name ? nullptr : slot(logos_)) {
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

    // 5. launchme's symbol, drawn by a point of light in the game's colour and taken away again, until the game is there.
    const float radius = std::clamp(height * 0.036f, 28.0f, 42.0f);
    const float ring_y = std::min(height - 118.0f, loader_top + radius);
    const float loader_alpha = context_->launch_status ? shown * launch_animation::ease((age - 0.25f) / 0.5f) : 0;

    if (loader_alpha > 0.005f) {
        drawLogoLoop(cx, ring_y, radius * 2, age - 0.25f, accent, loader_alpha);

        // 6. What is being waited for, in the pill every screen uses.
        auto label = tr(L"Uruchamianie");
        if (age >= 3.0f && context_->sessions && cards_ && index < cards_->size()) {
            const auto session = context_->sessions->find(gameKey((*cards_)[index].game));
            if (session != context_->sessions->end())
                label = session->second.running() ? tr(L"Oczekiwanie na okno gry") : tr(L"Oczekiwanie na start gry");
        }
        // Glass like the rest of Tryb TV, with a sheen passing in the logo's rhythm.
        const float text_w = std::min(textAdvance(label, menu_font_.Get()), width - 120.0f), pill_h = 42.0f, pill_w = text_w + 48.0f;
        const float pill_y = ring_y + radius + 26.0f + pill_h * 0.5f;
        const auto pill_r = D2D1::RectF(cx - pill_w * 0.5f, pill_y - pill_h * 0.5f, cx + pill_w * 0.5f, pill_y + pill_h * 0.5f);
        if (pill_r.bottom < height - 16.0f) {
            brush(D2D1::ColorF(0.01f, 0.012f, 0.018f, 0.34f * loader_alpha)); // Readable over any picture.
            target_->FillRoundedRectangle(corners::rect(pill_r, pill_h * 0.5f, pill_h * 0.5f), solid_.Get());
            drawButtonGlass(pill_r, loader_alpha, false);
            const float sweep = std::fmod(age / 2.75f, 1.0f) * 1.6f - 0.3f, sx = pill_r.left + pill_w * sweep;
            const D2D1_GRADIENT_STOP sheen[] = {{0, D2D1::ColorF(1, 1, 1, 0)}, {0.5f, D2D1::ColorF(accent.r * 0.4f + 0.6f, accent.g * 0.4f + 0.6f, accent.b * 0.4f + 0.6f, 0.16f * loader_alpha)}, {1, D2D1::ColorF(1, 1, 1, 0)}};
            ComPtr<ID2D1GradientStopCollection> sheen_stops;
            ComPtr<ID2D1LinearGradientBrush> sheen_brush;
            if (SUCCEEDED(createStops(sheen, 3, sheen_stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(sx - pill_w * 0.28f, 0), D2D1::Point2F(sx + pill_w * 0.28f, 0)),
                                                             sheen_stops.Get(), sheen_brush.GetAddressOf())))
                target_->FillRoundedRectangle(corners::rect(pill_r, pill_h * 0.5f, pill_h * 0.5f), sheen_brush.Get());
            textLine(label, pill_r.left + 24.0f, pill_y, text_w + 2, menu_font_.Get(), D2D1::ColorF(0.97f, 0.97f, 0.98f, loader_alpha));
        }
        // The ways out, small, under it.
        if (const auto& hints = context_->launch_hints; !hints.empty()) {
            const float row = hintRowWidth(hints);
            drawHintRow(hints, cx + row * 0.5f, std::min(pill_r.bottom + 32.0f, height - 24.0f), 0.85f * loader_alpha);
        }
    }
}
