// Renderer: the picture behind the screens: the cover-fit wallpaper, the focused game's
// background with its cross-fades and video (4:3 blurred), the LED/CRT grid over video, and the
// shelves' hero.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "artwork_fit.hpp"
#include "carousel.hpp"
#include "category_rail.hpp"
#include "../platform/user_config.hpp"
#include "ui_motion.hpp"

#include <d2d1effects.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

// One centred cover-fit for every still wallpaper. The slow Details zoom is
// continuous across navigation; layouts never lift or drift the picture.
void Renderer::drawWallpaper(ID2D1Bitmap* image, float opacity, float offset, CropFocus focus, float zoom, bool sharpen) {
    if (!image || opacity <= 0.001f) return;
    const auto pixels = image->GetSize();
    const float scale = std::max(viewport_.width / pixels.width, viewport_.height / pixels.height) *
                        std::clamp(context_->wallpaper_zoom, 1.0f, 1.01f) * zoom * depth_zoom_;
    const float width = pixels.width * scale, height = pixels.height * scale;
    // The focus (centred by default) at the screen's centre, never past the picture's edges.
    const float x = std::clamp(viewport_.width * 0.5f - focus.x * width, viewport_.width - width, 0.0f) + offset;
    const float y = std::clamp(viewport_.height * 0.5f - focus.y * height, viewport_.height - height, 0.0f);
    const auto dest = D2D1::RectF(x, y, x + width, y + height);
    if (sharpen) drawUpscaledBitmap(image, dest, opacity);
    else target_->DrawBitmap(image, dest, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

std::optional<Renderer::ArtworkPlace> Renderer::wholeArtwork(ID2D1Bitmap* image, float zoom, CropFocus focus) const {
    if (!image || artwork_fit_ == AppSettings::ArtworkFit::fill) return std::nullopt;
    const auto pixels = image->GetSize();
    if (pixels.width <= 0 || pixels.height <= 0 || pixels.width < pixels.height * 1.3f) return std::nullopt; // A poster or a square cover stands in.
    if (artwork_fit_ == AppSettings::ArtworkFit::automatic && artwork_fit::fills(pixels.width / pixels.height, viewport_.width / viewport_.height)) return std::nullopt;
    float scale = std::min(viewport_.width / pixels.width, viewport_.height / pixels.height);
    ArtworkPlace place;
    place.below = viewport_.height - pixels.height * scale > viewport_.height * 0.03f; // The free place is under it…
    if (!place.below && viewport_.width - pixels.width * scale <= viewport_.width * 0.03f) return std::nullopt; // …or at its left.
    // Very wide banners (e.g. 3840x1240 store heroes) would only cover ~half the screen height at fit-width;
    // gently zoom them up toward 72% height (capped at 1.42x) and respect horizontal CropFocus.
    if (place.below && pixels.height * scale < viewport_.height * 0.72f) {
        const float target = std::min(viewport_.height / pixels.height, std::min(scale * 1.42f, (viewport_.height * 0.72f) / pixels.height));
        scale = std::max(scale, target);
    }
    if (artwork_fit_ == AppSettings::ArtworkFit::automatic && artwork_zoom_ > 1) { // The player's own zoom, up to the whole screen.
        const float full = std::max(viewport_.width / pixels.width, viewport_.height / pixels.height);
        scale *= artwork_zoom_;
        if (scale >= full * 0.995f) return std::nullopt;
    }
    const float closer = std::clamp(context_->wallpaper_zoom, 1.0f, 1.01f) * depth_zoom_;
    const auto corner = [&](float width, float height) {
        const float x = place.below
            ? (width > viewport_.width ? std::clamp(viewport_.width * 0.5f - focus.x * width, viewport_.width - width, 0.0f)
                                       : (viewport_.width - width) * 0.5f)
            : viewport_.width - width;
        return D2D1::Point2F(x, place.below ? 0.0f : (viewport_.height - height) * 0.5f);
    };
    // The edge is the picture's own without `zoom`: two pictures of one shape keep one edge while either grows into place.
    const float width = pixels.width * scale * closer, height = pixels.height * scale * closer, reach = (place.below ? height : width) * 0.42f;
    place.edge = place.below ? height : corner(width, height).x;
    place.solid = place.below ? height - reach : place.edge + reach;
    const auto at = corner(width * zoom, height * zoom);
    place.dest = D2D1::RectF(at.x, at.y, at.x + width * zoom, at.y + height * zoom);
    return place;
}

bool Renderer::pushArtworkFade(const ArtworkPlace& place) {
    if (!artwork_fade_) {
        std::array<D2D1_GRADIENT_STOP, 13> stops{};
        for (size_t i = 0; i < stops.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(stops.size() - 1);
            stops[i] = {t, D2D1::ColorF(0, 0, 0, artworkFall(t))};
        }
        ComPtr<ID2D1GradientStopCollection> collection;
        if (FAILED(target_->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()), collection.GetAddressOf())) ||
            FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), collection.Get(), artwork_fade_.GetAddressOf()))) return false;
    }
    artwork_fade_->SetStartPoint(place.below ? D2D1::Point2F(0, place.solid) : D2D1::Point2F(place.solid, 0));
    artwork_fade_->SetEndPoint(place.below ? D2D1::Point2F(0, place.edge) : D2D1::Point2F(place.edge, 0));
    target_->PushLayer(D2D1::LayerParameters(D2D1::RectF(0, 0, viewport_.width, viewport_.height), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                             D2D1::IdentityMatrix(), 1.0f, artwork_fade_.Get()), nullptr);
    return true;
}

// Two pictures of different shapes cross-fading are added together, which a layer with a mask would not do: for that
// moment the edge fades in thin bands, ending on the screen's own pixels so that no seams show. The bands
// take the picture as it is, not its sharper copy.
void Renderer::drawArtworkBands(ID2D1Bitmap* image, const ArtworkPlace& place, float opacity) {
    const auto band = [&](float from, float to, const auto& paint) {
        const auto clip = place.below ? D2D1::RectF(0, from, viewport_.width, to) : D2D1::RectF(from, 0, to, viewport_.height);
        target_->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
        paint();
        target_->PopAxisAlignedClip();
    };
    D2D1_MATRIX_3X2_F world{};
    target_->GetTransform(&world);
    const float dots = std::max(0.25f, place.below ? world._22 : world._11), origin = place.below ? world._32 : world._31;
    const auto snapped = [&](float at) { return (std::round(at * dots + origin) - origin) / dots; };
    constexpr int bands = 40;
    const float edge = snapped(place.edge), solid = snapped(place.solid);
    band(place.below ? 0 : solid, place.below ? solid : viewport_.width, [&] { drawUpscaledBitmap(image, place.dest, opacity); });
    float from = solid;
    for (int i = 0; i < bands; ++i) {
        const float to = snapped(std::lerp(solid, edge, static_cast<float>(i + 1) / bands));
        if (to == from) continue;
        const float alpha = opacity * artworkFall((static_cast<float>(i) + 0.5f) / bands);
        band(std::min(from, to), std::max(from, to), [&] { target_->DrawBitmap(image, place.dest, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR); });
        from = to;
    }
}

void Renderer::drawArtwork(ID2D1Bitmap* image, float opacity, CropFocus focus, float zoom) {
    const auto place = opacity > 0.001f ? wholeArtwork(image, zoom, focus) : std::nullopt;
    if (!place) { drawWallpaper(image, opacity, 0, focus, zoom); return; }
    if (!pushArtworkFade(*place)) { drawArtworkBands(image, *place, opacity); return; }
    drawUpscaledBitmap(image, place->dest, opacity);
    target_->PopLayer();
}

float Renderer::artworkOpacity(float usual) const {
    return artwork_clarity_ >= 0.5f ? std::lerp(usual, 1.0f, artwork_clarity_ * 2 - 1) : usual * std::lerp(0.3f, 1.0f, artwork_clarity_ * 2);
}

float Renderer::artworkShade() const { return artwork_clarity_ > 0.5f ? std::lerp(1.0f, 0.42f, artwork_clarity_ * 2 - 1) : 1.0f; }

void Renderer::lightVeil(float brightness, float opacity, float floor) {
    if (!flipped() || opacity <= 0.003f) return;
    constexpr float page = 0.95f;
    const float now = std::lerp(page, brightness, std::min(opacity, 1.0f));
    if (now >= floor) return;
    const OwnColours own(*this);
    brush(D2D1::ColorF(page, page, 0.96f, (floor - now) / (page - now)));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
}

void Renderer::drawWallpapers(const Wallpaper& under, const Wallpaper& over) {
    const bool lower = under.image && under.opacity > 0.001f, upper = over.image && over.opacity > 0.001f;
    ComPtr<ID2D1DeviceContext> context;
    if (lower && upper) target_.As(&context);
    if (!context) {
        if (lower) drawArtwork(under.image, under.opacity, under.focus, under.zoom);
        if (upper) drawArtwork(over.image, over.opacity, over.focus, over.zoom);
        return;
    }
    // In a layer of their own, added together: (1 - f)·A + f·B, then laid over the screen once. Pictures of one
    // shape (a store's are) share the edge: that layer fades it for both.
    const auto from = wholeArtwork(under.image, under.zoom, under.focus), to = wholeArtwork(over.image, over.zoom, over.focus);
    const bool shared = from && to && from->below == to->below && std::abs(from->edge - to->edge) < 1 && pushArtworkFade(*to);
    if (!shared) target_->PushLayer(D2D1::LayerParameters(), nullptr);
    context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_ADD);
    const auto draw = [&](const Wallpaper& one, const std::optional<ArtworkPlace>& place) {
        if (!place) drawWallpaper(one.image, one.opacity, 0, one.focus, one.zoom);
        else if (shared) drawUpscaledBitmap(one.image, place->dest, one.opacity);
        else drawArtworkBands(one.image, *place, one.opacity);
    };
    draw(under, from);
    draw(over, to);
    context->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    target_->PopLayer();
}

void Renderer::stepHeroFade(const Cover* slot, const ImageBytes& picture) {
    // The frame's time: the clock, or detail_'s growth since the last frame when that is more.
    const auto now = std::chrono::steady_clock::now();
    const float wall = hero_frame_ == std::chrono::steady_clock::time_point{} ? 0.0f :
        std::clamp(std::chrono::duration<float>(now - hero_frame_).count(), 0.0f, 0.05f);
    hero_frame_ = now;
    const float grown = detail_ >= hero_detail_seen_ ? detail_ - hero_detail_seen_ : detail_; // Lower: it started again.
    hero_detail_seen_ = detail_;
    const float advance = std::max(wall, grown / 1.7f) / hero_fade_seconds;
    const bool ready = !picture || (slot && slot->bitmap);
    const auto bind = [&](HeroLayer& layer) {
        layer.pixels = picture; // Equal bytes from another load: compared by pointer from now on.
        if (slot && slot->bitmap) { layer.bitmap = slot->bitmap; layer.tone = slot->tone; layer.focus = slot->focus; layer.brightness = slot->brightness; }
    };
    if (hero_leaving_.pixels && !hero_leaving_.bitmap) { hero_leaving_ = {}; hero_mix_ = 1; } // Its bitmap is gone (a new target).
    hero_waiting_ = false;
    if (picture && samePicture(picture, hero_shown_.pixels)) bind(hero_shown_);
    else if (!picture && !hero_shown_.pixels) {}
    else if (hero_mix_ < 1 && picture && samePicture(picture, hero_leaving_.pixels)) {
        // Back to the picture fading out: the same cross-fade runs backwards from where it is.
        std::swap(hero_shown_, hero_leaving_);
        hero_mix_ = 1 - hero_mix_;
        bind(hero_shown_);
    } else if (hero_mix_ < 1 || !ready || detail_ < (picture ? hero_settle_detail : 0.999f)) {
        // A cross-fade under way finishes first; a picture still decoding, or a focus that only
        // passes through, waits. Without a picture the last one stays a little longer: a game's
        // background usually arrives a moment after its tile is focused.
        hero_waiting_ = ready;
    } else {
        hero_leaving_ = hero_shown_.pixels && hero_shown_.bitmap ? std::move(hero_shown_) : HeroLayer{};
        hero_shown_ = {};
        if (picture) bind(hero_shown_);
        hero_mix_ = 0;
    }
    hero_mix_ = std::min(1.0f, hero_mix_ + advance);
    if (!hero_leaving_.pixels && !hero_shown_.pixels) hero_mix_ = 1;
    const float level = smoothFade(hero_mix_);
    hero_shown_.level = hero_shown_.pixels ? level : 0.0f;
    hero_leaving_.level = 1.0f - level;
    if (hero_mix_ >= 1) hero_leaving_ = {};
}

float Renderer::stepCinematicFade(ID2D1Bitmap* candidate) {
    const auto now = std::chrono::steady_clock::now();
    const auto progress = [&] { return std::clamp(std::chrono::duration<float>(now - cinematic_changed_).count() / cinematic_fade_seconds, 0.0f, 1.0f); };
    cinematic_waiting_ = false;
    if (screen_changed_ && candidate && candidate == hero_shown_.bitmap.Get() && hero_shown_.level >= 0.999f) {
        // The same picture as the screen before: no fade at all.
        cinematic_hero_ = candidate;
        cinematic_previous_hero_.Reset();
        cinematic_changed_ = now - std::chrono::seconds(1);
    } else if (candidate != cinematic_hero_.Get()) {
        const float t = progress();
        if (t < 1 && candidate && candidate == cinematic_previous_hero_.Get()) {
            // Back to the picture fading out: the cross-fade runs backwards from where it is.
            std::swap(cinematic_hero_, cinematic_previous_hero_);
            std::swap(cinematic_focus_, cinematic_previous_focus_);
            cinematic_changed_ = now - std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>((1 - t) * cinematic_fade_seconds));
        } else if (t < 1 || detail_ < 0.30f) cinematic_waiting_ = t < 1 && detail_ >= 0.30f; // Held: the fade under way or a passing focus.
        else {
            cinematic_previous_hero_ = cinematic_hero_;
            cinematic_previous_focus_ = cinematic_focus_;
            cinematic_hero_ = candidate;
            cinematic_changed_ = now;
        }
    }
    // Keep each bitmap paired with its own crop while the selection moves ahead of the fade.
    if (candidate == cinematic_hero_.Get())
        cinematic_focus_ = candidate && selected_ < heroes_.size() && candidate == heroes_[selected_].bitmap.Get()
            ? heroes_[selected_].focus : CropFocus{};
    const float fade = smoothFade(progress());
    if (fade >= 1) cinematic_previous_hero_.Reset();
    return fade;
}

void Renderer::drawBackground() {
    const float width = viewport_.width, height = viewport_.height;
    // Tapeta (wallpaper_renderer.cpp) where a screen had no picture: home tiles without a background
    // of their own (it gives way as a game's background fades in) and Settings with the menu screens.
    const auto screen = context_->screen;
    const bool home = screen == ScreenMode::shelves || screen == ScreenMode::platform_games;
    const bool menu_screen = screen == ScreenMode::settings || screen == ScreenMode::downloads || screen == ScreenMode::devices ||
                             screen == ScreenMode::glance || screen == ScreenMode::companion || screen == ScreenMode::plugin_page ||
                             screen == ScreenMode::screenshots || screen == ScreenMode::music || screen == ScreenMode::search;
    bool menu_wallpaper = false;
    // It waits while the focused game's own background is on its way (and an empty home for its library),
    // fading in and out instead of showing for the moment a background takes to load.
    const bool home_wallpaper = home && !context_->hide_game_background && wallpaper_places_.tiles && context_->library_mode != library_view::View::cinematic;
    {
        const auto now = std::chrono::steady_clock::now();
        const float dt = home_wallpaper_at_ == std::chrono::steady_clock::time_point{} ? 1.0f :
                         std::min(0.1f, std::chrono::duration<float>(now - home_wallpaper_at_).count());
        home_wallpaper_at_ = now;
        if (!home_wallpaper) home_wallpaper_mix_ = home_wallpaper_target_ = 1; // Back home, it stands as it was left.
        else {
            home_wallpaper_target_ = context_->home_background_pending ? 0.0f : 1.0f;
            home_wallpaper_mix_ += (home_wallpaper_target_ - home_wallpaper_mix_) * ui_motion::share(dt, 9.0f);
        }
        if (std::abs(home_wallpaper_mix_ - home_wallpaper_target_) <= 0.002f) home_wallpaper_mix_ = home_wallpaper_target_;
    }
    if (home_wallpaper) {
        // How much of the screen the backgrounds cover together: a cross-fade between two games keeps it
        // covered (the larger of the two levels dips to a half mid-way and let the wallpaper through).
        const float shown = hero_shown_.bitmap ? hero_shown_.level : 0.0f, leaving = hero_leaving_.bitmap ? hero_leaving_.level : 0.0f;
        const float presence = std::max({shown, leaving, 1.0f - (1.0f - shown) * (1.0f - leaving), leaving > 0.001f && shown > 0.001f ? 1.0f : 0.0f});
        if (presence < 0.999f) drawWallpaperBackdrop((1.0f - presence) * home_wallpaper_mix_);
    } else if (menu_screen && wallpaper_places_.menus) menu_wallpaper = drawWallpaperBackdrop(1.0f);
    // PSfive and Szczegóły use brighter artwork and their own shade. Still images
    // share the same full-screen crop; only the video's presentation follows this mix.
    const bool full_screen = context_->psfive || context_->glassy || (context_->showcase && !context_->hide_game_background) || context_->screen == ScreenMode::details;
    const float target_full = full_screen ? 1.0f : 0.0f;
    if (context_->screen != background_screen_) {
        full_screen_from_ = full_screen_mix_;
        background_screen_ = context_->screen;
    }
    full_screen_mix_ = context_->screen_transition < 0.999f ?
        std::lerp(full_screen_from_, target_full, smoothFade(context_->screen_transition)) : target_full;
    const float video_area = std::lerp(height * 0.88f, height, full_screen_mix_);
    auto drawVideoImage = [&](ID2D1Bitmap* bitmap, float opacity) {
        if (!bitmap || opacity <= 0.001f) return;
        const auto size = bitmap->GetPixelSize();
        const float zoom = 1.025f * std::max(width / size.width, video_area / size.height);
        const float art_width = size.width * zoom, art_height = size.height * zoom;
        const float art_x = (width - art_width) / 2 + 7.0f * std::sin(elapsed_ * 0.24f);
        const float art_y = (video_area - art_height) / 2 + 4.0f * std::sin(elapsed_ * 0.17f);
        target_->DrawBitmap(bitmap,
                            D2D1::RectF(art_x, art_y, art_x + art_width, art_y + art_height),
                            opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    };
    // A playing game video takes the picture's place over 600 ms (src/app/game_video.cpp), except
    // in Glassy where trailers play inside the top-right card and the full-screen backdrop stays bright.
    const float video = video_bitmap_ ? smoothFade(std::chrono::duration<float>(std::chrono::steady_clock::now() - video_started_).count() / 0.6f) : 0.0f;
    const float picture_share = context_->glassy ? 1.0f : (1.0f - video);
    const auto drawVideo = [&](float opacity) {
        if (!video_bitmap_ || opacity <= 0.001f) return;
        const auto size = video_bitmap_->GetPixelSize();
        if (!size.width || !size.height) return;
        if (static_cast<float>(size.width) / size.height >= 1.6f || artwork_fit_ == AppSettings::ArtworkFit::fill) { drawVideoImage(video_bitmap_.Get(), opacity); return; }
        // 4:3 and other narrow videos, unless the screen is to be filled: the whole frame, over a blurred full-screen copy of itself.
        if (realizer_ && !video_blur_) realizer_->CreateEffect(CLSID_D2D1GaussianBlur, video_blur_.GetAddressOf());
        if (realizer_ && video_blur_) {
            video_blur_->SetInput(0, video_bitmap_.Get());
            video_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 7.0f);
            video_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
            const float zoom = std::max(width / size.width, height / size.height);
            D2D1_MATRIX_3X2_F previous{};
            realizer_->GetTransform(&previous);
            realizer_->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) *
                D2D1::Matrix3x2F::Translation((width - size.width * zoom) / 2, (height - size.height * zoom) / 2) * previous);
            realizer_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                D2D1::IdentityMatrix(), opacity * 0.5f), nullptr);
            realizer_->DrawImage(video_blur_.Get());
            realizer_->PopLayer();
            realizer_->SetTransform(previous);
        } else drawVideoImage(video_bitmap_.Get(), opacity * 0.3f);
        const float scale = std::min(width / size.width, video_area / size.height);
        const float w = size.width * scale, h = size.height * scale, x = (width - w) / 2, y = (video_area - h) / 2;
        target_->DrawBitmap(video_bitmap_.Get(), D2D1::RectF(x, y, x + w, y + h), opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    };
    float art = 0; // How much video shows: the dot grid lies over video only, pictures stay clean.
    if (context_->hide_game_background) {
        // Discard the previous cross-fade so it cannot resurface when the next screen shows artwork.
        hero_shown_ = {}; hero_leaving_ = {}; hero_mix_ = 1; hero_waiting_ = false; sharpened_ = {};
        drawWallpaperBackdrop(1.0f);
    } else if (cards_ && !cards_->empty() && context_->library_mode == library_view::View::cinematic) {
        // Hold the last settled image during fast navigation; then cross-fade over 350 ms.
        auto* candidate = selected_ < heroes_.size() ? heroes_[selected_].bitmap.Get() : nullptr;
        const float fade = stepCinematicFade(candidate);
        // Kinowy plays the video in its focused tile (drawRectangularCard): the wallpaper stays.
        const float level = artworkOpacity(0.85f);
        drawWallpapers({cinematic_previous_hero_.Get(), level * (1 - fade), cinematic_previous_focus_}, {cinematic_hero_.Get(), level * fade, cinematic_focus_});
        lightVeil(selected_ < heroes_.size() ? heroes_[selected_].brightness : 0.35f, candidate ? level : 0.0f, 0.66f * std::lerp(0.8f, 1.0f, artworkShade()));
    } else if (cards_ && !cards_->empty()) {
        const Cover* slot = tile_backdrop_.bitmap ? &tile_backdrop_ : selected_ < heroes_.size() ? &heroes_[selected_] : nullptr;
        stepHeroFade(slot, slot && slot->loaded() ? slot->pixels : nullptr);
        // Borrowed game art stays a step below a game's own background. A stand-in logo stays faint.
        const bool grid = (context_->screen == ScreenMode::library || context_->screen == ScreenMode::search) &&
                          context_->library_mode == library_view::View::grid;
        // Szukaj (Tryb TV): the focused result's picture and video at half strength behind the results.
        const bool search = context_->screen == ScreenMode::search;
        const auto alpha = [&](const HeroLayer& layer) {
            if (layer.tone == HeroTone::logo) return 0.13f;
            if (grid || search) return 0.5f;
            return artworkOpacity(layer.tone == HeroTone::dimmed ? 0.60f : std::lerp(0.75f, 0.96f, full_screen_mix_));
        };
        // PSfive: the new picture comes in a little larger and settles (an ease-out over hero_zoom_seconds).
        float arriving = 1;
        if (context_->psfive && hero_shown_.bitmap) {
            const auto now = std::chrono::steady_clock::now();
            if (hero_shown_.bitmap.Get() != hero_zoom_bitmap_) { hero_zoom_bitmap_ = hero_shown_.bitmap.Get(); hero_zoom_at_ = now; }
            const float t = std::clamp(std::chrono::duration<float>(now - hero_zoom_at_).count() / hero_zoom_seconds, 0.0f, 1.0f);
            const float rest = 1.0f - t;
            arriving = 1.0f + 0.04f * rest * rest * rest;
        }
        drawWallpapers({hero_leaving_.bitmap.Get(), alpha(hero_leaving_) * hero_leaving_.level * picture_share, hero_leaving_.focus},
                       {hero_shown_.bitmap.Get(), alpha(hero_shown_) * hero_shown_.level * picture_share, hero_shown_.focus, arriving});
        // Pictures stay pictures: less of a veil than a wallpaper's, and less where the screen lays its own shade.
        const float leaving = alpha(hero_leaving_) * hero_leaving_.level * picture_share, shown = alpha(hero_shown_) * hero_shown_.level * picture_share;
        if (leaving + shown > 0.003f)
            lightVeil((hero_leaving_.brightness * leaving + hero_shown_.brightness * shown) / (leaving + shown), leaving + shown,
                      std::lerp(0.68f, 0.56f, full_screen_mix_) * std::lerp(0.8f, 1.0f, artworkShade()));
        if (!context_->glassy) {
            drawVideo((search ? 0.5f : artworkOpacity(std::lerp(0.8f, 0.96f, full_screen_mix_))) * video);
            art = video_bitmap_ ? video : 0.0f;
            if (video_bitmap_) lightVeil(0.35f, 0.9f * video, std::lerp(0.62f, 0.52f, full_screen_mix_));
        }
    } else if (hero_shown_.bitmap && !menu_wallpaper && (context_->screen == ScreenMode::settings || context_->screen == ScreenMode::downloads || context_->screen == ScreenMode::devices || context_->screen == ScreenMode::glance ||
                                     context_->screen == ScreenMode::companion || context_->screen == ScreenMode::screenshots || context_->screen == ScreenMode::music || context_->screen == ScreenMode::search)) {
        const float alpha = hero_shown_.tone == HeroTone::logo ? 0.13f : hero_shown_.tone == HeroTone::dimmed ? 0.32f : 0.75f;
        drawArtwork(hero_shown_.bitmap.Get(), alpha * hero_shown_.level * picture_share, hero_shown_.focus);
        lightVeil(hero_shown_.brightness, alpha * hero_shown_.level * picture_share, 0.80f);
    }
    drawBackgroundGrid(std::clamp(art, 0.0f, 1.0f));
    if (full_screen && full_screen_mix_ >= 0.999f) return; // PSfive and Szczegóły lay their own shade over the picture.
    const float shelf_shade = 1.0f - full_screen_mix_;
    const bool dir_home = screen == ScreenMode::shelves && !context_->flix && !context_->metro && context_->blades.empty() &&
                          !context_->strips && !context_->showcase && !context_->glassy && !context_->psfive;
    const float bottom_mult = dir_home && (backdrop_fade_mode_ == AppSettings::BackdropFade::left ||
                                           backdrop_fade_mode_ == AppSettings::BackdropFade::diagonal) ? 0.42f : 1.0f;
    if (backdrop_fade_ && shelf_shade > 0.002f) {
        backdrop_fade_->SetEndPoint(D2D1::Point2F(0, height));
        backdrop_fade_->SetOpacity(shelf_shade * (home ? artworkShade() : 1.0f) * bottom_mult);
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), backdrop_fade_.Get());
        backdrop_fade_->SetOpacity(1.0f);
    }
    if (dir_home && shelf_shade > 0.002f) drawBackdropDirectionFade(shelf_shade * artworkShade());
    if (aura_ && shelf_shade > 0.002f) {
        aura_->SetCenter(D2D1::Point2F(200, focusY() + 170));
        aura_->SetOpacity((heroes_.empty() || !heroes_[selected_].bitmap ? 1.0f : 0.22f) * shelf_shade);
        target_->FillRectangle(D2D1::RectF(0, 50, width, height), aura_.Get());
    }
}

// Settings → Interfejs → Siatka na tle: a fine grid of black dots over the background video
// (not pictures), like an LED/CRT mask. Its sharp detail at the screen's own resolution hides
// how soft an upscaled 480p trailer is. One cell per device pixel block, so
// the dots stay crisp at any DPI; larger screens get larger cells (about 360 rows of dots).
// Extra directional black fade over backdrop / video (Mist, PSFive, XMB, Snitch).
void Renderer::drawBackdropDirectionFade(float strength) {
    if (strength <= 0.002f || backdrop_fade_mode_ == AppSettings::BackdropFade::bottom) return;
    const float width = viewport_.width, height = viewport_.height;
    const auto stop = [](float pos, float a) {
        return D2D1_GRADIENT_STOP{pos, D2D1::ColorF(0.01f, 0.012f, 0.016f, a)};
    };
    const auto paintGrad = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, const D2D1_GRADIENT_STOP* stops, UINT32 count) {
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> grad;
        if (SUCCEEDED(createStops(stops, count, collection.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), collection.Get(), grad.GetAddressOf()))) {
            grad->SetOpacity(strength);
            target_->FillRectangle(D2D1::RectF(0, 0, width, height), grad.Get());
        }
    };
    if (backdrop_fade_mode_ == AppSettings::BackdropFade::left || backdrop_fade_mode_ == AppSettings::BackdropFade::both) {
        const D2D1_GRADIENT_STOP stops[] = {stop(0.0f, 0.84f), stop(0.40f, 0.42f), stop(0.72f, 0.0f)};
        paintGrad(D2D1::Point2F(0, 0), D2D1::Point2F(width * 0.72f, 0), stops, 3);
    }
    if (backdrop_fade_mode_ == AppSettings::BackdropFade::diagonal) {
        const D2D1_GRADIENT_STOP stops[] = {stop(0.0f, 0.90f), stop(0.45f, 0.46f), stop(0.78f, 0.0f)};
        paintGrad(D2D1::Point2F(0, height), D2D1::Point2F(width * 0.85f, 0), stops, 3);
    }
}

void Renderer::drawBackgroundGrid(float art) {
    // The CRT filter has its own lines and mask: a grid under them would be doubled.
    if (crt_.on && context_ && !context_->desktop_window) return;
    const float strength = background_grid_ * art;
    if (strength <= 0.003f) return;
    const float physical = viewport_.height * viewport_.scale;
    const int cell = std::clamp(static_cast<int>(std::lround(physical / 360.0f)), 3, 12);
    const auto style = background_grid_style_;
    if (!grid_mask_ || grid_mask_cell_ != cell || grid_mask_style_ != style) {
        grid_mask_.Reset();
        grid_mask_cell_ = cell;
        grid_mask_style_ = style;
        // One cell of black (premultiplied BGRA: alpha only). Every pattern darkens about a third
        // of the picture, so the slider means the same strength for each.
        std::vector<uint8_t> pixels(static_cast<size_t>(cell) * cell * 4, 0);
        const int line = std::max(1, static_cast<int>(std::lround(cell / 3.0f)));
        for (int y = 0; y < cell; ++y) for (int x = 0; x < cell; ++x) {
            float alpha = 0;
            if (style == AppSettings::GridStyle::lines) {
                // CRT scanlines: a dark band under every row of the picture.
                alpha = y >= cell - line ? 1.0f : 0.0f;
            } else if (style == AppSettings::GridStyle::mesh) {
                // A mesh around every "pixel": thin dark lines on its top and left edges.
                const int thin = std::max(1, line / 2);
                const float covered = 1.0f - static_cast<float>((cell - thin) * (cell - thin)) / static_cast<float>(cell * cell);
                alpha = x < thin || y < thin ? std::min(1.0f, 0.34f / covered) : 0.0f;
            } else {
                // LED dots: one antialiased dot per cell (4x4 samples per pixel).
                const float centre = cell * 0.5f, radius = cell * 0.34f;
                int inside = 0;
                for (int sy = 0; sy < 4; ++sy) for (int sx = 0; sx < 4; ++sx) {
                    const float dx = x + (sx + 0.5f) / 4 - centre, dy = y + (sy + 0.5f) / 4 - centre;
                    inside += dx * dx + dy * dy <= radius * radius;
                }
                alpha = inside / 16.0f;
            }
            pixels[(static_cast<size_t>(y) * cell + x) * 4 + 3] = static_cast<uint8_t>(std::lround(alpha * 255));
        }
        ComPtr<ID2D1Bitmap> bitmap;
        const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        if (FAILED(gpu_bitmap::create(target_.Get(), D2D1::SizeU(cell, cell), pixels.data(), cell * 4, properties, bitmap.GetAddressOf())) ||
            FAILED(target_->CreateBitmapBrush(bitmap.Get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
                D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR), grid_mask_.GetAddressOf()))) return;
    }
    // The scene is drawn scaled by viewport_.scale: undo it, so one texel is one device pixel.
    grid_mask_->SetTransform(D2D1::Matrix3x2F::Scale(1.0f / viewport_.scale, 1.0f / viewport_.scale));
    grid_mask_->SetOpacity(std::min(strength, 1.0f));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), grid_mask_.Get());
}

void Renderer::drawLogo(const Cover& logo, D2D1_RECT_F dest, float opacity, const D2D1_RECT_F& source) {
    if (!logo.bitmap || opacity <= 0.003f) return;
    if (flipped() && logo.ink_tone != InkTone::strong) {
        // FillOpacityMask needs aliased drawing; the mask keeps its own smooth edges.
        const auto mode = target_->GetAntialiasMode();
        target_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        const auto print = [&](float dx, float dy, float alpha) {
            solid_->SetColor(D2D1::ColorF(0.06f, 0.06f, 0.06f, alpha * opacity));
            const auto at = D2D1::RectF(dest.left + dx, dest.top + dy, dest.right + dx, dest.bottom + dy);
            target_->FillOpacityMask(logo.bitmap.Get(), solid_.Get(), D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &at, &source);
        };
        if (logo.ink_tone == InkTone::light) print(0, 0, 0.94f);
        else {
            const float edge = std::clamp((dest.bottom - dest.top) * 0.014f, 0.7f, 1.8f);
            for (const auto& [dx, dy] : {std::pair{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}, {0.7f, 0.7f}, {-0.7f, 0.7f}}) print(dx * edge, dy * edge, 0.42f);
            print(0, edge * 2.4f, 0.22f);
        }
        target_->SetAntialiasMode(mode);
        if (logo.ink_tone == InkTone::light) return;
    }
    target_->DrawBitmap(logo.bitmap.Get(), dest, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
}

void Renderer::drawHero() {
    if (cards_->empty()) return;
    // A store's, console's or studio's tile is its own logo: no name over the row as well.
    const auto kind = (*cards_)[selected_].game.kind;
    const auto key = kind == GameKind::platform || kind == GameKind::pc_platform ? std::string{} : gameKey((*cards_)[selected_].game);
    const float menu = 1.0f - smoothFade(context_->category_menu_progress), fade = smoothFade(detail_) * menu;
    const float named = std::max(fade, heroNameChange(key) * menu); // The name is there before the background has changed.
    drawLeavingHeroName(menu);
    if (key.empty()) return;
    const float inset = context_->category_rail ? category_rail::Layout{viewport_.width, viewport_.height}.right() : 0;
    const auto& logo = logos_[selected_];
    const auto* resume = context_->save_resume && !context_->save_resume->empty() ? context_->save_resume : nullptr;
    const bool facts = !context_->hero_facts.empty();
    const bool has_summary = resume != nullptr || !context_->mist_summary.empty();
    const bool reason = !facts && !has_summary && !context_->pick_reason.empty() && !context_->mist_top;
    const float middle = inset + (viewport_.width - inset) * 0.5f;
    const bool centered = context_->logo_center && !context_->mist_top;
    float left = context_->mist_top ? 72.0f : inset + 72.0f;
    const float max_block_w = std::min(viewport_.width - left - 96.0f, 720.0f);
    const float max_logo_w = std::min(max_block_w, 640.0f);

    // Measure available vertical room so Mist fits logo + summary + stats cleanly even with tall vertical posters.
    const float zone_top = context_->mist_top ? context_->mist_bottom + 36.0f : 78.0f;
    const float zone_bottom = context_->mist_top ? viewport_.height - 96.0f
                                                 : (context_->shelf_top > 0 ? context_->shelf_top - 22.0f : 440.0f);
    const float avail = std::max(120.0f, zone_bottom - zone_top);
    const float facts_h = facts ? 34.0f : reason ? 34.0f : 0.0f;
    const float facts_gap = facts ? (resume ? 24.0f : 14.0f) : reason ? 14.0f : 0.0f;
    const int summary_lines = !has_summary ? 0 : (avail - facts_h - facts_gap >= 230.0f ? 2 : avail - facts_h - facts_gap >= 185.0f ? 1 : 0);
    std::wstring summary_text;
    float summary_h = 0.0f;
    const float summary_gap = resume ? 26.0f : summary_lines > 0 ? 14.0f : 0.0f;
    if (resume) {
        summary_h = drawSaveResume(*resume, left, 0, max_block_w, fade, true, true, false);
    } else if (summary_lines > 0) {
        summary_text = shortSummary(context_->mist_summary, max_block_w, psfive_summary_font_.Get(), summary_lines);
        if (!summary_text.empty()) summary_h = paragraph(summary_text, left, 0, max_block_w, psfive_summary_font_.Get(), palette::gray(0.9f, fade), summary_lines, false);
    }
    const float below_logo = (summary_h > 0 ? summary_gap + summary_h : 0.0f) + (facts || reason ? facts_gap + facts_h : 0.0f);
    const float most_height = std::clamp(avail - below_logo - 6.0f, 76.0f, context_->mist_top ? 164.0f : 178.0f);

    float logo_h = 0.0f, logo_w = 0.0f;
    const bool draw_logo = !context_->title_text && logo.bitmap;
    if (draw_logo) {
        const auto size = logo.bitmap->GetPixelSize();
        const auto source = logo.has_ink_bounds ? logo.ink_bounds :
                            D2D1::RectF(0, 0, static_cast<float>(size.width), static_cast<float>(size.height));
        const float ink_width = std::max(1.0f, source.right - source.left), ink_height = std::max(1.0f, source.bottom - source.top);
        const float factor = std::min(max_logo_w / ink_width, most_height / ink_height);
        logo_w = ink_width * factor;
        logo_h = ink_height * factor;
    } else if (context_->mist_top || context_->title_text || (!context_->logo_pending && !logo.decoding)) {
        logo_h = 78.0f;
        logo_w = std::min(viewport_.width - inset - 185.0f, textAdvance((*cards_)[selected_].game.name, hero_font_.Get()));
    }
    const float total_h = logo_h + below_logo;
    const float block_top = context_->mist_top
        ? zone_top
        : std::clamp(zone_top + (avail - total_h) * 0.44f, zone_top, std::max(zone_top, zone_bottom - total_h));
    float center = centered ? middle : left + std::max(logo_w * 0.5f, 255.0f);

    if (draw_logo) {
        const auto size = logo.bitmap->GetPixelSize();
        const auto source = logo.has_ink_bounds ? logo.ink_bounds :
                            D2D1::RectF(0, 0, static_cast<float>(size.width), static_cast<float>(size.height));
        if (centered) left = middle - logo_w * 0.5f;
        const float top = block_top + (1.0f - named) * 8.0f;
        drawLogo(logo, D2D1::RectF(left, top, left + logo_w, top + logo_h), named * reveal(logo), source);
        if (hero_name_.logo.bitmap != logo.bitmap) hero_name_.logo = logo;
        hero_name_.at = D2D1::RectF(left, top, left + logo_w, top + logo_h); hero_name_.source = source; hero_name_.alpha = named * reveal(logo);
        center = left + logo_w * 0.5f;
    } else if (logo_h > 0.0f) {
        const auto& name = (*cards_)[selected_].game.name;
        const float box = viewport_.width - inset - 185.0f;
        if (centered) left = middle - std::min(box, logo_w) * 0.5f;
        const float top = block_top + (1.0f - named) * 12.0f;
        text(name, left - 2, top, box, 92, hero_font_.Get(), color(0.93f, 0.96f, 0.95f, named));
        hero_name_.logo = {}; hero_name_.text = name; hero_name_.at = D2D1::RectF(left - 2, top, left - 2 + box, top + 92); hero_name_.alpha = named;
        center = left - 2 + std::min(box, logo_w) * 0.5f;
    }

    float cursor_y = block_top + logo_h;
    if (summary_h > 0.0f && fade > 0.004f) {
        cursor_y += summary_gap;
        const float sum_x = centered ? std::max(inset + 72.0f, middle - max_block_w * 0.5f) : (context_->mist_top ? 72.0f : inset + 72.0f);
        const float lift = (1.0f - fade) * 6.0f;
        if (resume) {
            drawSaveResume(*resume, sum_x, cursor_y + lift, max_block_w, fade, true, true, true);
        } else {
            paragraph(summary_text, sum_x + 1.0f, cursor_y + 1.5f + lift, max_block_w, psfive_summary_font_.Get(), D2D1::ColorF(0, 0, 0, 0.58f * fade), summary_lines);
            paragraph(summary_text, sum_x, cursor_y + lift, max_block_w, psfive_summary_font_.Get(), D2D1::ColorF(0.91f, 0.94f, 0.96f, 0.92f * fade), summary_lines);
        }
        cursor_y += summary_h;
    }
    if (facts) {
        cursor_y += facts_gap;
        const float min_left = context_->mist_top ? 72.0f : inset + 72.0f;
        drawHeroFacts(centered ? middle : min_left, cursor_y, min_left, fade);
    } else if (reason) {
        cursor_y += facts_gap;
        const float width = std::min(viewport_.width - inset - 185, textAdvance(context_->pick_reason, menu_font_.Get()) + 4), x = std::max(inset + 56, center - width * 0.5f);
        textLine(context_->pick_reason, x + 1, cursor_y + 1.5f, width, menu_font_.Get(), D2D1::ColorF(0, 0, 0, 0.55f * fade), DWRITE_TEXT_ALIGNMENT_CENTER);
        textLine(context_->pick_reason, x, cursor_y, width, menu_font_.Get(), palette::text(fade), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

// The default home's facts under the logo: a clean minimalist inline metadata row (platform mark
// followed by values separated by subtle dots, no pill or headings), left-aligned with the logo
// (or centred when Logo na środku is on).
void Renderer::drawHeroFacts(float center, float top, float min_left, float alpha) {
    const auto& facts = context_->hero_facts;
    if (facts.empty() || alpha < 0.004f) return;
    constexpr float dot_gap = 28.0f, mark_height = 24.0f, mark_width = 130.0f;
    auto* const font = category_font_.Get();
    const auto markWidth = [&](const std::wstring& platform) {
        const auto found = platform_badges_.find(platform);
        if (found == platform_badges_.end() || !found->second.bitmap || wordOnlyBadge(platform)) return std::min(mark_width, textAdvance(platform, font));
        const auto& badge = found->second;
        const auto size = badge.bitmap->GetPixelSize();
        const auto source = badge.has_ink_bounds ? badge.ink_bounds : D2D1::RectF(0, 0, static_cast<float>(size.width), static_cast<float>(size.height));
        const float w = source.right - source.left, h = source.bottom - source.top;
        return w < 1 || h < 1 ? 0.0f : w * std::min(mark_width / w, mark_height / h);
    };
    struct Part { bool platform = false; std::wstring value; float width = 0; };
    std::vector<Part> parts;
    const bool has_platform = !context_->hero_platform.empty();
    if (has_platform) {
        if (const float w = markWidth(context_->hero_platform); w > 0.5f)
            parts.push_back({true, context_->hero_platform, w});
    }
    for (size_t i = 0; i < facts.size(); ++i) {
        if (has_platform && i + 1 == facts.size()) continue; // Already placed first as the platform mark.
        if (facts[i].value.empty()) continue;
        parts.push_back({false, facts[i].value, std::min(300.0f, textAdvance(facts[i].value, font) + 2.0f)});
    }
    if (parts.empty()) return;
    float total = 0.0f;
    for (const auto& p : parts) total += p.width;
    total += dot_gap * static_cast<float>(parts.size() - 1);
    const bool align_left = std::abs(center - min_left) < 1.0f;
    float x = align_left ? min_left : std::max(min_left, center - total * 0.5f);
    const float cy = top + 16.0f;
    const auto ink = flipped() ? palette::gray(0.10f, 0.95f * alpha) : D2D1::ColorF(0.95f, 0.97f, 0.98f, 0.95f * alpha);
    const auto dot_ink = flipped() ? palette::gray(0.2f, 0.36f * alpha) : D2D1::ColorF(1, 1, 1, 0.42f * alpha);
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            brush(dot_ink);
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x - dot_gap * 0.5f, cy), 2.6f, 2.6f), solid_.Get());
        }
        if (parts[i].platform) {
            drawPlatformMark(parts[i].value, x, cy, mark_height, mark_width, alpha, font);
        } else {
            if (!flipped()) textLine(parts[i].value, x + 1.0f, cy + 1.5f, parts[i].width, font, D2D1::ColorF(0, 0, 0, 0.62f * alpha));
            textLine(parts[i].value, x, cy, parts[i].width, font, ink);
        }
        x += parts[i].width + dot_gap;
    }
}

float Renderer::videoFade() const {
    if (!video_bitmap_) return 0;
    return smoothFade(std::chrono::duration<float>(std::chrono::steady_clock::now() - video_started_).count() / 0.6f);
}

bool Renderer::drawVideoIn(D2D1_RECT_F rect, ID2D1Geometry* clip, float opacity) {
    const float shown = videoFade() * opacity;
    if (shown <= 0.001f) return false;
    const auto size = video_bitmap_->GetPixelSize();
    const float w = rect.right - rect.left, h = rect.bottom - rect.top;
    if (!size.width || !size.height || w < 1 || h < 1) return false;
    // Cover-fit: it fills the rectangle, centred, cut on the longer side.
    const float zoom = std::max(w / size.width, h / size.height);
    const float vw = size.width * zoom, vh = size.height * zoom;
    const auto destination = D2D1::RectF(rect.left + (w - vw) * 0.5f, rect.top + (h - vh) * 0.5f, rect.left + (w + vw) * 0.5f, rect.top + (h + vh) * 0.5f);
    if (clip) target_->PushLayer(D2D1::LayerParameters(rect, clip), nullptr);
    else target_->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target_->DrawBitmap(video_bitmap_.Get(), destination, shown, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    if (clip) target_->PopLayer(); else target_->PopAxisAlignedClip();
    return true;
}

void Renderer::drawTrailerFullscreen() {
    const OwnColours own(*this);
    if (!context_->trailer_fullscreen) return;
    const float alpha = modalEntrance(82, 0.22f);
    const float width = viewport_.width, height = viewport_.height;
    brush(color(0, 0, 0, alpha));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    if (video_bitmap_) {
        const auto size = video_bitmap_->GetPixelSize();
        if (size.width && size.height) {
            const float scale = std::min(width / size.width, height / size.height);
            const float vw = size.width * scale, vh = size.height * scale;
            const float vx = (width - vw) * 0.5f, vy = (height - vh) * 0.5f;
            target_->DrawBitmap(video_bitmap_.Get(), D2D1::RectF(vx, vy, vx + vw, vy + vh), alpha,
                                D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
    }
    if (context_->trailer_fullscreen_loading) {
        ui_animating_ = true;
        const std::wstring label = tr(L"Ładowanie dźwięku…");
        const float text_w = std::ceil(textAdvance(label, settings_body_font_.Get()));
        const float cy = hintsCenterY();
        constexpr float h = 38.0f, left = 56.0f;
        const float pill_w = 18.0f + 16.0f + 10.0f + text_w + 18.0f;
        const auto pill_rect = D2D1::RectF(left, cy - h * 0.5f, left + pill_w, cy + h * 0.5f);
        const auto shape = corners::rect(pill_rect, h * 0.5f, h * 0.5f);
        const auto glass = glassPanel(shape, 14);
        glassFill(glass, D2D1::ColorF(0.04f, 0.045f, 0.055f, 0.62f), alpha);
        const float cx = left + 26.0f;
        const float phase = std::fmod(elapsed_ * 4.2f, 6.2831853f);
        for (int i = 0; i < 3; ++i) {
            const float a = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(phase - i * 1.1f));
            brush(palette::gray(0.95f, a * alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 5.0f + i * 5.0f, cy), 2.1f, 2.1f), solid_.Get());
        }
        textLine(label, left + 44.0f, cy, text_w + 6.0f, settings_body_font_.Get(), palette::gray(0.88f, alpha));
    }
}