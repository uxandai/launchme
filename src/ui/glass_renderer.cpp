// Frosted glass: a panel shows the scene behind it blurred, under a tint (the PSfive buttons,
// dialogs, the power menu, the game menu). The scene drawn so far is copied from the target
// (CopyFromRenderTarget: it flushes the drawing before it) and blurred by Direct2D's Gaussian blur.
// On Linux the copy would render the whole scene so far again for every panel: there Impeller
// keeps the scene's recording and blurs what is behind the panel itself (launchme_d2d.h).
#include "renderer.hpp"
#include "desktop_theme.hpp"
#ifndef _WIN32
#include <optional>
#include <launchme_d2d.h>
#endif

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace {
using palette::gray;
}

ID2D1GradientStopCollection* Renderer::gradientStops(const D2D1_GRADIENT_STOP* stops, UINT32 count) {
    if (!target_ || !stops || !count || count > 4) return nullptr;
    GradientEntry wanted;
    wanted.count = count;
    std::array<D2D1_GRADIENT_STOP, 4> colours{};
    for (UINT32 i = 0; i < count; ++i) {
        const D2D1_GRADIENT_STOP stop{stops[i].position, shown(stops[i].color)};
        colours[i] = stop;
        const float values[] = {stop.position, stop.color.r, stop.color.g, stop.color.b, stop.color.a};
        std::copy(std::begin(values), std::end(values), wanted.key.begin() + i * 5);
    }
    const uint64_t use = ++gradient_uses_;
    for (auto& entry : gradient_cache_)
        if (entry.count == count && entry.key == wanted.key) { entry.used = use; return entry.stops.Get(); }
    if (FAILED(target_->CreateGradientStopCollection(colours.data(), count, wanted.stops.GetAddressOf()))) return nullptr;
    wanted.used = use;
    constexpr size_t limit = 64; // A size that changes every frame (a panel growing) makes a new one each time.
    if (gradient_cache_.size() >= limit) {
        auto oldest = std::min_element(gradient_cache_.begin(), gradient_cache_.end(),
                                       [](const GradientEntry& a, const GradientEntry& b) { return a.used < b.used; });
        *oldest = std::move(wanted);
        return oldest->stops.Get();
    }
    gradient_cache_.push_back(std::move(wanted));
    return gradient_cache_.back().stops.Get();
}

#ifdef _WIN32
// The small surfaces a blur is made on, at least sw × sh pixels, and their effects.
bool Renderer::frostTargets(UINT sw, UINT sh) {
    const auto pixels = target_->GetPixelSize();
    const auto ensureRt = [&](ComPtr<ID2D1BitmapRenderTarget>& rt, UINT rw, UINT rh, bool& recreated) -> bool {
        recreated = false;
        if (rt) {
            const auto cur = rt->GetPixelSize();
            if (cur.width >= rw && cur.height >= rh) return true;
        }
        rt.Reset();
        const UINT aw = std::min(pixels.width, ((rw + 127) / 128) * 128);
        const UINT ah = std::min(pixels.height, ((rh + 127) / 128) * 128);
        const auto sz = D2D1::SizeF(static_cast<float>(aw), static_cast<float>(ah));
        if (FAILED(target_->CreateCompatibleRenderTarget(sz, D2D1::SizeU(aw, ah), rt.GetAddressOf()))) return false;
        recreated = true;
        return true;
    };
    bool down_new = false, baked_new = false;
    if (!ensureRt(frost_down_rt_, sw, sh, down_new) || !ensureRt(frost_baked_rt_, sw, sh, baked_new)) return false;
    if (baked_new || !frost_baked_ctx_) {
        frost_baked_ctx_.Reset(); frost_crop_.Reset(); frost_baked_sat_.Reset(); frost_baked_blur_.Reset();
        if (FAILED(frost_baked_rt_.As(&frost_baked_ctx_))) return false;
    }
    if (!frost_crop_ && FAILED(frost_baked_ctx_->CreateEffect(CLSID_D2D1Crop, frost_crop_.GetAddressOf()))) return false;
    if (!frost_baked_blur_ && FAILED(frost_baked_ctx_->CreateEffect(CLSID_D2D1GaussianBlur, frost_baked_blur_.GetAddressOf()))) return false;
    return true;
}

// What was drawn on frost_down_rt_ (its BeginDraw still open), blurred into frost_baked_rt_.
bool Renderer::frostBake(UINT sw, UINT sh, float small_sigma) {
    const auto small_rect = D2D1::RectF(0, 0, static_cast<float>(sw), static_cast<float>(sh));
    ComPtr<ID2D1Bitmap> down_bmp;
    if (FAILED(frost_down_rt_->EndDraw()) || FAILED(frost_down_rt_->GetBitmap(down_bmp.GetAddressOf()))) return false;
    frost_crop_->SetInput(0, down_bmp.Get());
    frost_crop_->SetValue(D2D1_CROP_PROP_RECT, small_rect);
    if (hq_effects_ && (frost_baked_sat_ || SUCCEEDED(frost_baked_ctx_->CreateEffect(CLSID_D2D1Saturation, frost_baked_sat_.GetAddressOf())))) {
        frost_baked_sat_->SetInputEffect(0, frost_crop_.Get());
        frost_baked_sat_->SetValue(D2D1_SATURATION_PROP_SATURATION, 1.3f);
        frost_baked_blur_->SetInputEffect(0, frost_baked_sat_.Get());
    } else {
        frost_baked_blur_->SetInputEffect(0, frost_crop_.Get());
    }
    frost_baked_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, small_sigma);
    frost_baked_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
    frost_baked_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION,
                                small_sigma >= 4.0f ? D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED : D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
    frost_baked_ctx_->BeginDraw();
    frost_baked_ctx_->SetTransform(D2D1::Matrix3x2F::Identity());
    frost_baked_ctx_->DrawImage(frost_baked_blur_.Get(), D2D1::Point2F(0, 0), small_rect,
                                D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_COPY);
    if (FAILED(frost_baked_ctx_->EndDraw())) return false;
    frost_baked_blur_->SetInput(0, nullptr);
    frost_crop_->SetInput(0, nullptr);
    return true;
}
#endif

bool Renderer::frostCapture(ID2D1Geometry* shape, float blur) {
    frost_ready_ = false;
    frost_native_ = false;
#ifdef _WIN32
    frost_baked_ready_ = false;
#endif
    if (!realizer_ || !shape || layered_) return false;
    D2D1_MATRIX_3X2_F world{};
    target_->GetTransform(&world);
    D2D1_RECT_F bounds{};
    if (FAILED(shape->GetBounds(&world, &bounds))) return false; // Device pixels: the transform holds the viewport scale.
    // The blur reaches about two standard deviations: copy that much around the shape too.
    if (hq_effects_) blur *= 1.15f; // Efekty wysokiej jakości: frostier.
    const float sigma = blur * viewport_.scale, reach = std::min(sigma * 2.2f, 96.0f * viewport_.scale);
    const auto pixels = target_->GetPixelSize();
    const auto edge = [](float value, UINT limit) { return static_cast<UINT>(std::clamp(value, 0.0f, static_cast<float>(limit))); };
    UINT left = edge(std::floor(bounds.left - reach), pixels.width), top = edge(std::floor(bounds.top - reach), pixels.height);
    UINT right = edge(std::ceil(bounds.right + reach), pixels.width), bottom = edge(std::ceil(bounds.bottom + reach), pixels.height);
    if (right <= left || bottom <= top) return false;
#ifndef _WIN32
    // The transition surface (main_target_) blurs the wallpaper and the UI together: the copy.
    if (!main_target_ && LaunchmeFrostCapture(target_.Get())) {
        frost_native_ = true;
        frost_bounds_ = D2D1::RectF(static_cast<float>(left), static_cast<float>(top), static_cast<float>(right), static_cast<float>(bottom));
        frost_sigma_ = sigma;
        frost_ready_ = true;
        return true;
    }
#endif
#ifdef _WIN32
    // Fast Windows path: copy only the needed region into one persistent target-sized bitmap (zero
    // texture churn while drawers slide), downsample 2x-4x for large blurs, and bake the Gaussian
    // blur ONCE into a small reusable render target so frostDraw is just a single DrawBitmap.
    const UINT w = right - left, h = bottom - top;
    const auto format = main_target_ ? main_target_->GetPixelFormat() : target_->GetPixelFormat();
    if (!frost_copy_ || frost_copy_->GetPixelSize().width != pixels.width || frost_copy_->GetPixelSize().height != pixels.height) {
        frost_copy_.Reset();
        if (FAILED(gpu_bitmap::create(target_.Get(), pixels, D2D1::BitmapProperties(format, 96, 96), frost_copy_.GetAddressOf()))) return false;
    }
    const auto origin = D2D1::Point2U(0, 0);
    const auto source = D2D1::RectU(left, top, right, bottom);
    if (FAILED(frost_copy_->CopyFromRenderTarget(&origin, main_target_ ? main_target_.Get() : target_.Get(), &source))) return false;
    if (main_target_) {
        if (!frost_foreground_ || frost_foreground_->GetPixelSize().width != pixels.width || frost_foreground_->GetPixelSize().height != pixels.height) {
            frost_foreground_.Reset();
            if (FAILED(gpu_bitmap::create(target_.Get(), pixels, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), frost_foreground_.GetAddressOf()))) return false;
        }
        if (FAILED(frost_foreground_->CopyFromRenderTarget(&origin, target_.Get(), &source))) return false;
    }
    const float down = sigma >= 12.0f ? 0.25f : sigma >= 5.0f ? 0.5f : 1.0f;
    const UINT sw = std::max<UINT>(1, static_cast<UINT>(std::ceil(static_cast<float>(w) * down)));
    const UINT sh = std::max<UINT>(1, static_cast<UINT>(std::ceil(static_cast<float>(h) * down)));
    if (!frostTargets(sw, sh)) return false;
    const auto small_rect = D2D1::RectF(0, 0, static_cast<float>(sw), static_cast<float>(sh));
    const auto copy_rect = D2D1::RectF(0, 0, static_cast<float>(w), static_cast<float>(h));
    frost_down_rt_->BeginDraw();
    frost_down_rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    frost_down_rt_->Clear(D2D1::ColorF(0, 0, 0, 0));
    frost_down_rt_->DrawBitmap(frost_copy_.Get(), small_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, copy_rect);
    if (main_target_) {
        frost_down_rt_->DrawBitmap(frost_foreground_.Get(), small_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, copy_rect);
    }
    if (!frostBake(sw, sh, sigma * down)) return false;
    frost_dest_rect_ = D2D1::RectF(static_cast<float>(left), static_cast<float>(top), static_cast<float>(right), static_cast<float>(bottom));
    frost_src_rect_ = small_rect;
    frost_baked_ready_ = true;
    frost_ready_ = true;
    return true;
#else
    // The copy in steps of 256 pixels (more of the scene around it, never less): a panel that grows or
    // slides keeps using the same bitmaps instead of making new ones every frame.
    const auto grow = [](UINT& low, UINT& high, UINT limit) {
        constexpr UINT step = 256;
        const UINT size = std::min(limit, (high - low + step - 1) / step * step);
        if (low + size > limit) low = limit - size;
        high = low + size;
    };
    grow(left, right, pixels.width);
    grow(top, bottom, pixels.height);
    const auto size = D2D1::SizeU(right - left, bottom - top);
    ID2D1Bitmap* copy = nullptr;
    for (auto& bitmap : frost_bitmaps_) {
        if (!bitmap) continue;
        const auto current = bitmap->GetPixelSize();
        if (current.width == size.width && current.height == size.height) { copy = bitmap.Get(); break; }
    }
    if (!copy) {
        auto& slot = frost_bitmaps_[frost_next_++ % frost_bitmaps_.size()];
        slot.Reset();
        const auto format = main_target_ ? main_target_->GetPixelFormat() : target_->GetPixelFormat();
        if (FAILED(gpu_bitmap::create(target_.Get(), size, D2D1::BitmapProperties(format, 96, 96), slot.GetAddressOf()))) return false;
        copy = slot.Get();
    }
    // No layer or clip may be pushed here (CopyFromRenderTarget refuses them).
    const auto origin = D2D1::Point2U(0, 0);
    const auto source = D2D1::RectU(left, top, right, bottom);
    if (FAILED(copy->CopyFromRenderTarget(&origin, main_target_ ? main_target_.Get() : target_.Get(), &source))) return false;
    if (!frost_blur_ && FAILED(realizer_->CreateEffect(CLSID_D2D1GaussianBlur, frost_blur_.GetAddressOf()))) return false;
    if (main_target_) {
        // Glass sees the stationary wallpaper plus UI drawn so far, even while the
        // latter is rendered into the transparent transition surface.
        if (!frost_foreground_ || frost_foreground_->GetPixelSize().width != size.width || frost_foreground_->GetPixelSize().height != size.height) {
            frost_foreground_.Reset();
            if (FAILED(gpu_bitmap::create(target_.Get(), size, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), frost_foreground_.GetAddressOf()))) return false;
        }
        if (FAILED(frost_foreground_->CopyFromRenderTarget(&origin, target_.Get(), &source))) return false;
        if (!frost_composite_ && FAILED(realizer_->CreateEffect(CLSID_D2D1Composite, frost_composite_.GetAddressOf()))) return false;
        frost_composite_->SetInput(0, copy);
        frost_composite_->SetInput(1, frost_foreground_.Get());
        frost_blur_->SetInputEffect(0, frost_composite_.Get());
    } else frost_blur_->SetInput(0, copy);
    frost_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma);
    frost_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
    frost_origin_ = D2D1::Point2F(static_cast<float>(left), static_cast<float>(top));
    frost_ready_ = true;
    return true;
#endif
}

void Renderer::frostDraw(ID2D1Geometry* shape, float opacity) {
    if (!frost_ready_ || !shape || !realizer_ || opacity <= 0.004f) return;
#ifndef _WIN32
    if (frost_native_) {
        // The shape clips in the current transform; the blur lays the opacity over the scene itself.
        realizer_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                    D2D1::IdentityMatrix(), 1.0f), nullptr);
        LaunchmeFrostDraw(target_.Get(), frost_bounds_, frost_sigma_, std::min(opacity, 1.0f));
        realizer_->PopLayer();
        return;
    }
#endif
#ifdef _WIN32
    if (frost_baked_ready_ && frost_baked_rt_) {
        ComPtr<ID2D1Bitmap> baked;
        if (SUCCEEDED(frost_baked_rt_->GetBitmap(baked.GetAddressOf()))) {
            D2D1_MATRIX_3X2_F previous{};
            realizer_->GetTransform(&previous);
            realizer_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                        D2D1::IdentityMatrix(), std::min(opacity, 1.0f)), nullptr);
            realizer_->SetTransform(D2D1::Matrix3x2F::Identity());
            realizer_->DrawBitmap(baked.Get(), frost_dest_rect_, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, frost_src_rect_);
            realizer_->SetTransform(previous);
            realizer_->PopLayer();
            return;
        }
    }
#endif
    D2D1_MATRIX_3X2_F previous{};
    realizer_->GetTransform(&previous);
    // The shape clips in the current transform; the copy goes back pixel for pixel where it came from.
    realizer_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                D2D1::IdentityMatrix(), std::min(opacity, 1.0f)), nullptr);
    realizer_->SetTransform(D2D1::Matrix3x2F::Translation(frost_origin_.x, frost_origin_.y));
    realizer_->DrawImage(frost_blur_.Get());
    realizer_->SetTransform(previous);
    realizer_->PopLayer();
}

Renderer::Glass Renderer::glassPanel(D2D1_ROUNDED_RECT panel, float blur) {
    Glass glass;
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(panel, shape.GetAddressOf()))) return glass;
    glass.shape = shape;
    // Efekt szkła 0%: a solid panel, no copy of the scene. Desktop dialogs also frost when glass > 0.
    glass.frosted = glass_level_ > 0.01f && frostCapture(shape.Get(), glassBlur(desktop_style_ ? blur * 0.85f : blur));
    return glass;
}

void Renderer::glassFill(const Glass& glass, D2D1_COLOR_F tint, float opacity) {
    if (!glass.shape) return;
    if (glass.frosted) {
        frostDraw(glass.shape.Get(), opacity);
        // The blurred scene shows through the tint (half of it at 100%); a light pane keeps more of its white, or
        // the dimmed scene behind a dialog would turn it grey.
        if (!desktop_style_) tint.a = flipped() ? tint.a > 0.88f ? 0.985f : tint.a * std::lerp(1.0f, glassTint(), 0.12f) : tint.a * glassTint();
    }
    tint.a *= opacity;
    if (desktop_style_) {
        // Desktop: frosted glass card in the theme's surface colour with top-left theme glow and specular rim.
        const float peak = std::max({tint.r, tint.g, tint.b}), chroma = peak - std::min({tint.r, tint.g, tint.b});
        if (peak < 0.16f && chroma < 0.04f) { const auto& card = desktop_theme::current().card; tint.r = card.r; tint.g = card.g; tint.b = card.b; }
        tint.a = (glass.frosted ? std::lerp(0.95f, 0.78f, glass_level_) : std::max(tint.a, 0.96f)) * opacity;
    }
    brush(tint);
    target_->FillGeometry(glass.shape.Get(), solid_.Get());
    if (desktop_style_) {
        if (desktop_glass_) glassColour(glass.shape.Get(), opacity);
        D2D1_RECT_F bounds{};
        if (SUCCEEDED(glass.shape->GetBounds(nullptr, &bounds))) {
            const float w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
            const auto& theme = desktop_theme::current();
            // Subtle theme-tuned gradient from top-left corner. The fade is the brush's opacity: the stops stay
            // the same frame after frame (gradientStops keeps them).
            const float fade = std::clamp(opacity, 0.0f, 1.0f);
            ComPtr<ID2D1RadialGradientBrush> glow;
            const D2D1_GRADIENT_STOP gstops[] = {
                {0.0f, D2D1::ColorF(theme.glow.r, theme.glow.g, theme.glow.b, 0.14f)},
                {0.50f, D2D1::ColorF(theme.glow.r, theme.glow.g, theme.glow.b, 0.045f)},
                {1.0f, D2D1::ColorF(theme.glow.r, theme.glow.g, theme.glow.b, 0.0f)},
            };
            if (auto* glow_stops = gradientStops(gstops, 3);
                glow_stops && SUCCEEDED(target_->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(bounds.left, bounds.top), D2D1::Point2F(0, 0),
                                                        std::max(140.0f, w * 0.72f), std::max(120.0f, h * 0.65f)),
                    D2D1::BrushProperties(fade), glow_stops, glow.GetAddressOf())))
                target_->FillGeometry(glass.shape.Get(), glow.Get());
            // Top glass sheen: light on a light pane too.
            const OwnColours own(*this);
            ComPtr<ID2D1LinearGradientBrush> sheen;
            const float sheen_a = 0.045f + 0.04f * glass_level_;
            const D2D1_GRADIENT_STOP sstops[] = {{0.0f, D2D1::ColorF(1, 1, 1, sheen_a)}, {1.0f, D2D1::ColorF(1, 1, 1, 0)}};
            if (auto* sheen_stops = gradientStops(sstops, 2);
                sheen_stops && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, bounds.top),
                    D2D1::Point2F(0, bounds.top + std::min(72.0f, h * 0.45f))), D2D1::BrushProperties(fade), sheen_stops, sheen.GetAddressOf())))
                target_->FillGeometry(glass.shape.Get(), sheen.Get());
            // The lit rim in the theme's border tint.
            const OwnColours page(*this, false);
            glassRim(glass.shape.Get(), (0.85f + 0.35f * glass_level_) * opacity, theme.border);
        }
        return;
    }
    if (glass.frosted) glassHighlight(glass.shape.Get(), opacity);
}

// Odcień szkła: a light colour of the player's over a pane, more of it at the top, where the light falls.
void Renderer::glassColour(ID2D1Geometry* shape, float opacity) {
    if (!shape || !glass_colour_ || glass_level_ <= 0.01f || opacity <= 0.003f) return;
    D2D1_RECT_F b{};
    if (FAILED(shape->GetBounds(nullptr, &b))) return;
    const OwnColours own(*this);
    const auto part = [&](int shift) { return static_cast<float>((glass_colour_ >> shift) & 255) / 255.0f; };
    const float a = glass_colour_level_ * (flipped() ? 0.20f : 0.30f);
    const D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(part(16), part(8), part(0), a)}, {1.0f, D2D1::ColorF(part(16), part(8), part(0), a * 0.55f)}};
    ComPtr<ID2D1LinearGradientBrush> tint;
    if (auto* collection = gradientStops(stops, 2);
        collection && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, b.top), D2D1::Point2F(0, b.bottom)),
                                                                   D2D1::BrushProperties(std::clamp(opacity, 0.0f, 1.0f)), collection, tint.GetAddressOf())))
        target_->FillGeometry(shape, tint.Get());
}

void Renderer::glassHighlight(ID2D1Geometry* shape, float opacity) {
    if (!shape || glass_level_ <= 0.01f || opacity <= 0.003f || (desktop_style_ && !desktop_glass_)) return;
    glassColour(shape, opacity);
    // Frosted: a faint milky light over the blur, most of it at the top (the frost scatters the light
    // from above), then the rim lit from above. The light stays light on a light pane; its rim is a fine dark edge.
    D2D1_RECT_F bounds{};
    std::optional<OwnColours> own(std::in_place, *this);
    if (SUCCEEDED(shape->GetBounds(nullptr, &bounds))) {
        const float h = std::max(1.0f, bounds.bottom - bounds.top), g = glass_level_;
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.07f * g)},
                                            {std::clamp(110.0f / h, 0.05f, 0.6f), D2D1::ColorF(1, 1, 1, 0.022f * g)},
                                            {1.0f, D2D1::ColorF(1, 1, 1, 0.014f * g)}};
        ComPtr<ID2D1LinearGradientBrush> frost;
        if (auto* collection = gradientStops(stops, 3);
            collection && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, bounds.top),
                D2D1::Point2F(0, bounds.bottom)), D2D1::BrushProperties(std::clamp(opacity, 0.0f, 1.0f)), collection, frost.GetAddressOf())))
            target_->FillGeometry(shape, frost.Get());
    }
    own.reset();
    glassRim(shape, (0.7f + 0.5f * glass_level_) * opacity);
}

void Renderer::glassRim(ID2D1Geometry* shape, float strength, D2D1_COLOR_F light) {
    if (!shape || strength <= 0.003f) return;
    D2D1_RECT_F b{};
    if (FAILED(shape->GetBounds(nullptr, &b))) return;
    const float w = b.right - b.left, h = b.bottom - b.top;
    if (w < 1 || h < 1) return;
    if (flipped()) { // No light falls on a dark edge: an even hairline.
        brush(D2D1::ColorF(light.r, light.g, light.b, std::min(0.16f, 0.11f * strength)));
        target_->DrawGeometry(shape, solid_.Get(), 1.0f);
        return;
    }
    // Up to full strength the stops are the same every frame and the brush's opacity carries the strength
    // (a fading panel reuses them); stronger, the stops themselves are brighter.
    const float fade = std::min(strength, 1.0f), boost = strength > 1.0f ? strength : 1.0f;
    const auto ink = [&](float alpha) { return D2D1::ColorF(light.r, light.g, light.b, std::min(1.0f, alpha * boost)); };
    // The whole edge: bright along the top, fading down the sides, a faint catch-light along the bottom
    // where the light leaves the pane.
    {
        const float top = std::clamp(36.0f / h, 0.08f, 0.4f);
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, ink(0.2f)}, {top, ink(0.085f)}, {std::max(top + 0.05f, 0.78f), ink(0.04f)}, {1.0f, ink(0.09f)}};
        ComPtr<ID2D1LinearGradientBrush> edge;
        if (auto* collection = gradientStops(stops, 4);
            collection && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, b.top), D2D1::Point2F(0, b.bottom)),
                                                                       D2D1::BrushProperties(fade), collection, edge.GetAddressOf())))
            target_->DrawGeometry(shape, edge.Get(), 1.0f);
    }
    // Where the light falls: the top's left third and down the left side, brighter, fading out along both.
    {
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, ink(0.42f)}, {0.45f, ink(0.13f)}, {1.0f, ink(0)}};
        ComPtr<ID2D1RadialGradientBrush> spot;
        if (auto* collection = gradientStops(stops, 3);
            collection && SUCCEEDED(target_->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(b.left + w * 0.26f, b.top), D2D1::Point2F(0, 0),
                                                    std::max(w * 0.55f, 48.0f), std::max(std::min(h, 260.0f) * 0.95f, 30.0f)),
                D2D1::BrushProperties(fade), collection, spot.GetAddressOf())))
            target_->DrawGeometry(shape, spot.Get(), 1.0f);
    }
}

bool Renderer::frostPane(D2D1_RECT_F pane, float opacity) {
    if (desktop_style_ || (!theme_main_target_ && glass_level_ <= 0.01f) || pane.right - pane.left < 2 || opacity <= 0.004f) return false;
    ComPtr<ID2D1RectangleGeometry> shape;
    if (FAILED(factory_->CreateRectangleGeometry(pane, shape.GetAddressOf())) || !frostCapture(shape.Get(), (theme_main_target_ ? std::max(36.0f, glassBlur(48.0f)) : glassBlur(24.0f)))) return false;
    frostDraw(shape.Get(), opacity);
    // The drawer's open edge lit as the glass panels' rims: brighter at the top, fading down.
    if (pane.right < viewport_.width - 1 && pane.bottom - pane.top > 8) {
        const float a = 0.7f + 0.5f * glass_level_; // The fade: the brush's opacity (the same stops every frame).
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.24f * a)}, {0.35f, D2D1::ColorF(1, 1, 1, 0.08f * a)}, {1.0f, D2D1::ColorF(1, 1, 1, 0.04f * a)}};
        ComPtr<ID2D1LinearGradientBrush> edge;
        if (auto* collection = gradientStops(stops, 3);
            collection && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, pane.top), D2D1::Point2F(0, pane.bottom)),
                                                                       D2D1::BrushProperties(std::clamp(opacity, 0.0f, 1.0f)), collection, edge.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(pane.right - 1, pane.top, pane.right, pane.bottom), edge.Get());
    }
    return true;
}

// drawBackground and drawFrostedBackdrop(1) in one: nothing of the sharp scene is seen, so it is drawn at a quarter of the
// size at once, a sixteenth of the pixels, and only blurred from there. false: nothing was drawn, the two are called.
bool Renderer::drawFrostedScene() {
#ifdef _WIN32
    if (desktop_style_ || layered_ || main_target_ || !realizer_ || glass_level_ <= 0.01f) return false;
    constexpr float down = 0.25f;
    const auto pixels = target_->GetPixelSize();
    const UINT sw = std::max<UINT>(1, static_cast<UINT>(std::ceil(static_cast<float>(pixels.width) * down)));
    const UINT sh = std::max<UINT>(1, static_cast<UINT>(std::ceil(static_cast<float>(pixels.height) * down)));
    if (!frostTargets(sw, sh)) return false;
    const auto screen = target_;
    const auto screen_realizer = realizer_;
    const float scale = viewport_.scale;
    target_ = frost_down_rt_;
    realizer_.Reset();
    target_.As(&realizer_);
    viewport_.scale = scale * down;
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale));
    target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
    drawBackground();
    target_ = screen;
    realizer_ = screen_realizer;
    viewport_.scale = scale;
    ComPtr<ID2D1Bitmap> baked;
    if (!frostBake(sw, sh, glassBlur(34) * (hq_effects_ ? 1.15f : 1.0f) * scale * down) || FAILED(frost_baked_rt_->GetBitmap(baked.GetAddressOf()))) return false;
    const D2D1_RECT_F whole = D2D1::RectF(0, 0, viewport_.width, viewport_.height);
    target_->DrawBitmap(baked.Get(), whole, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0, 0, static_cast<float>(sw), static_cast<float>(sh)));
    brush(D2D1::ColorF(0.018f, 0.020f, 0.026f, std::lerp(0.9f, 0.7f, glass_level_)));
    target_->FillRectangle(whole, solid_.Get());
    return true;
#else
    return false;
#endif
}

void Renderer::drawFrostedBackdrop(float dim) {
    const D2D1_RECT_F screen = D2D1::RectF(0, 0, viewport_.width, viewport_.height);
    if (desktop_style_) {
        // The desktop window barely dims what is behind a dialog, as desktop apps do (a full-screen page
        // almost hides it).
        const OwnColours own(*this, dim < 0.999f);
        brush(D2D1::ColorF(0.02f, 0.022f, 0.027f, dim >= 0.999f ? 0.86f : std::clamp(dim * 0.2f, 0.0f, 0.14f)));
        target_->FillRectangle(screen, solid_.Get());
        return;
    }
    bool frosted = false;
    if (glass_level_ > 0.01f) {
        ComPtr<ID2D1RectangleGeometry> shape;
        if (SUCCEEDED(factory_->CreateRectangleGeometry(screen, shape.GetAddressOf())) && frostCapture(shape.Get(), glassBlur(34))) {
            frostDraw(shape.Get());
            frosted = true;
        }
    }
    // Without glass the scene is only a faint tint under an almost opaque dark layer.
    brush(D2D1::ColorF(0.018f, 0.020f, 0.026f, std::min(1.0f, frosted ? std::lerp(0.9f, 0.7f, glass_level_) * dim : std::max(dim, 0.95f))));
    target_->FillRectangle(screen, solid_.Get());
}

// ---- Buttons ----

namespace {
D2D1_COLOR_F rgbColor(uint32_t rgb, float alpha) {
    return D2D1::ColorF(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}
// The idle tint over the scene buttons usually sit on (`scene`: its grey): what the caption is read against.
D2D1_COLOR_F overScene(D2D1_COLOR_F c, float scene) {
    return D2D1::ColorF(c.r * c.a + scene * (1 - c.a), c.g * c.a + scene * (1 - c.a), c.b * c.a + scene * (1 - c.a), 1);
}
}

D2D1_COLOR_F Renderer::buttonFill(float alpha) const { return rgbColor(button_rgb_ ? button_rgb_ : ui_accent_, alpha); }

// PSfive's "Graj": grey over the blur (alone where effects are missing), light on a dark picture,
// darker on a bright one. Tinted: the focused colour, deepened so it stays a background; dark: an
// almost black glass.
D2D1_COLOR_F Renderer::buttonIdleTint(float hovered, bool enabled, float alpha) const {
    const float lift = enabled ? 0.07f * hovered : 0.0f, a = (enabled ? 0.56f : 0.34f) * alpha;
    switch (button_idle_) {
    case AppSettings::ButtonIdle::tinted: {
        const auto fill = buttonFill();
        const float peak = std::max({fill.r, fill.g, fill.b, 0.001f}), scale = std::min(1.0f, 0.46f / peak);
        // Greys (white, the default fill) keep the neutral glass a touch lighter instead of a hue.
        const float chroma = peak - std::min({fill.r, fill.g, fill.b});
        if (chroma < 0.08f) return D2D1::ColorF(0.3f + lift, 0.305f + lift, 0.32f + lift, a);
        return D2D1::ColorF(fill.r * scale + lift, fill.g * scale + lift, fill.b * scale + lift, std::min(1.0f, a * 1.25f));
    }
    case AppSettings::ButtonIdle::dark: return D2D1::ColorF(0.07f + lift, 0.075f + lift, 0.085f + lift, std::min(1.0f, a * 1.4f));
    default: return D2D1::ColorF(0.25f + lift, 0.255f + lift, 0.27f + lift, a);
    }
}

D2D1_COLOR_F Renderer::buttonInk(float focus, bool enabled, float alpha) const {
    // Light on the idle glass unless the tint is light itself; on the focused fill, whichever ink
    // contrasts more (dark on the default white).
    const auto idle_tint = shown(buttonIdleTint(0, true, 1));
    const bool idle_dark = !desktop_style_ && scheme::darkInkOn(overScene(idle_tint, flipped() ? 0.945f : 0.06f)) != flipped();
    const bool lit_dark = darkInkOnColor(buttonFill());
    const float idle = idle_dark ? (enabled ? 0.05f : 0.38f) : (enabled ? 0.97f : 0.5f);
    const float lit = lit_dark ? (enabled ? 0.05f : 0.42f) : (enabled ? 0.97f : 0.62f);
    return palette::gray(std::lerp(idle, lit, std::clamp(focus, 0.0f, 1.0f)), alpha);
}

void Renderer::drawButtonGlass(D2D1_RECT_F r, float alpha, bool frosted, float hovered, bool enabled) {
    if (alpha <= 0.004f || r.right - r.left < 1 || r.bottom - r.top < 1) return;
    if (desktop_style_) {
        // The desktop window: a quiet outlined button with corners like its own controls.
        const auto shape = corners::rect(r, 8, 8);
        brush(D2D1::ColorF(1, 1, 1, (enabled ? 0.055f + 0.045f * hovered : 0.03f) * alpha));
        target_->FillRoundedRectangle(shape, solid_.Get());
        brush(D2D1::ColorF(1, 1, 1, (enabled ? 0.1f + 0.08f * hovered : 0.1f) * alpha));
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 7.5f, 7.5f), solid_.Get(), 1);
        return;
    }
    const auto shape = pill(r);
    if (frosted && glass_level_ > 0.01f) {
        ComPtr<ID2D1RoundedRectangleGeometry> geometry;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, geometry.GetAddressOf())) && frostCapture(geometry.Get(), 12))
            frostDraw(geometry.Get(), alpha);
    }
    // On a light panel, white or pale grey, the glass's own tint would not show: a veil of grey does on both.
    if (flipped() && !frosted && button_idle_ != AppSettings::ButtonIdle::tinted) brush(gray(1, (enabled ? 0.095f + 0.055f * hovered : 0.05f) * alpha));
    else brush(buttonIdleTint(hovered, enabled, alpha));
    target_->FillRoundedRectangle(shape, solid_.Get());
    if (frosted && flipped()) { // White glass over a pale picture: a fine edge keeps it a button.
        brush(gray(1, 0.10f * alpha));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 1.0f);
    }
}

void Renderer::drawButtonFocus(D2D1_RECT_F r, float alpha) {
    if (alpha <= 0.004f) return;
    brush(buttonFill(alpha));
    target_->FillRoundedRectangle(desktop_style_ ? corners::rect(r, 8, 8) : pill(r), solid_.Get()); // Desktop: a light primary button.
}

D2D1_COLOR_F Renderer::drawButton(D2D1_RECT_F r, float focus, float alpha, bool frosted, bool hovered, bool enabled) {
    focus = std::clamp(focus, 0.0f, 1.0f);
    // Lit and dimmed over a moment; a focus on its way (a gliding frame) is as it comes.
    const auto place = placeKey(r);
    const bool target = focus >= 0.5f;
    if (focus <= 0 || focus >= 1) focus = smoothHover(place, target);
    if (const float scale = pressScale(target && enabled); scale < 1) {
        const float x = (r.right - r.left) * (1 - scale) * 0.5f, y = (r.bottom - r.top) * (1 - scale) * 0.5f;
        r = D2D1::RectF(r.left + x, r.top + y, r.right - x, r.bottom - y);
    }
    if (focus < 0.999f) drawButtonGlass(r, alpha, frosted, smoothHover(place ^ 0x40BE7ull, hovered), enabled);
    drawButtonFocus(r, focus * alpha * (enabled ? 1.0f : 0.55f));
    if (enabled && (hovered || target) && context_ && context_->press_seconds >= 0 && context_->press_seconds < .16f) {
        const float t = context_->press_seconds / .16f;
        const float pulse = alpha * (1 - t) * (1 - t);
        const auto shape = desktop_style_ ? corners::rect(r, 8, 8) : pill(r);
        brush(uiAccent(.30f * pulse));
        target_->FillRoundedRectangle(shape, solid_.Get());
        brush(D2D1::ColorF(1, 1, 1, .54f * pulse));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 2.f);
        ui_animating_ = true;
    }
    return buttonInk(focus, enabled, alpha);
}

D2D1_COLOR_F Renderer::drawPrimary(D2D1_RECT_F r, float focus, float alpha, bool hovered, bool enabled) {
    focus = std::clamp(focus, 0.0f, 1.0f);
    const auto ink = drawButton(r, focus, alpha, false, hovered, enabled);
    if (focus <= 0 || focus >= 1) focus = smoothHover(placeKey(r), focus >= 0.5f); // As drawButton shows it.
    const float rest = (1 - focus) * alpha * (enabled ? 1.0f : 0.4f);
    if (rest <= 0.004f) return ink;
    const auto shape = desktop_style_ ? corners::rect(r, 8, 8) : pill(r);
    brush(uiAccent((hovered ? 0.34f : 0.24f) * rest));
    target_->FillRoundedRectangle(shape, solid_.Get());
    brush(uiAccent(0.75f * rest));
    target_->DrawRoundedRectangle(shape, solid_.Get(), 1.5f);
    return ink;
}

void Renderer::drawKeyCap(D2D1_RECT_F r, float alpha, bool enabled) {
    if (alpha <= 0.004f) return;
    // Interfejs → Wygląd podpowiedzi: light glass, white with dark ink, or an outline.
    const auto style = hintStyle();
    using Style = AppSettings::HintStyle;
    if (style == Style::outline || style == Style::museum) {
        const float edge = style == Style::outline ? 1.8f : 1.3f, in = edge * 0.5f;
        const auto shape = style == Style::outline ? pill(r) : corners::rect(r, 6, 6);
        brush(gray(0, 0.22f * alpha)); // Its symbol reads over any picture.
        target_->FillRoundedRectangle(shape, solid_.Get());
        brush(gray(0.94f, (enabled ? style == Style::outline ? 0.95f : 0.75f : 0.35f) * alpha));
        target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + in, r.top + in, r.right - in, r.bottom - in), shape.radiusX - in, shape.radiusY - in), solid_.Get(), edge);
        return;
    }
    if (style == Style::white || style == Style::solid) brush(gray(0.96f, (enabled ? 0.95f : 0.4f) * alpha));
    else brush(gray(1, (enabled ? 0.2f : 0.07f) * alpha));
    target_->FillRoundedRectangle(pill(r), solid_.Get());
}

AppSettings::HintStyle Renderer::hintStyle() const {
    return hint_style_shown_ ? *hint_style_shown_ : context_ ? context_->hint_style : AppSettings::HintStyle::glass;
}

D2D1_COLOR_F Renderer::keyCapInk(float alpha) const {
    const auto style = hintStyle();
    return style == AppSettings::HintStyle::white || style == AppSettings::HintStyle::solid ? gray(0.07f, alpha) : gray(0.94f, alpha);
}

bool Renderer::darkInkOnColor(D2D1_COLOR_F c) const { return scheme::darkInkOn(shown(c)) != flipped(); }

D2D1_COLOR_F Renderer::inkOn(D2D1_COLOR_F fill, float alpha) const { return gray(darkInkOnColor(fill) ? 0.06f : 0.98f, alpha); }

void Renderer::drawBackArrow(D2D1_RECT_F r, D2D1_COLOR_F ink, float size) {
    const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
    const float wing = size * 0.85f;
    auto* stroke = roundStroke();
    brush(ink);
    target_->DrawLine(D2D1::Point2F(cx - size, cy), D2D1::Point2F(cx + size, cy), solid_.Get(), 2.1f, stroke);
    target_->DrawLine(D2D1::Point2F(cx - size, cy), D2D1::Point2F(cx - size + wing, cy - wing), solid_.Get(), 2.1f, stroke);
    target_->DrawLine(D2D1::Point2F(cx - size, cy), D2D1::Point2F(cx - size + wing, cy + wing), solid_.Get(), 2.1f, stroke);
}

void Renderer::tvModalShadow(D2D1_RECT_F r, float radius, float alpha) {
    const OwnColours own(*this);
    if (alpha <= 0.004f) return;
    // A wide shadow, a little lower than the panel, and a closer contact one.
    if (corners::square) radius = 0;
    softShadow(r, radius, 22, 14, 0.62f * alpha, 2);
    softShadow(r, radius, 6, 4, 0.28f * alpha);
}
