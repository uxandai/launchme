// System → Wydajność → Efekty wysokiej jakości (AppSettings::hq_effects, Windows only): Direct2D's
// Gaussian blur in place of the stacked translucent layers the renderer draws otherwise. Shadows are
// blurred once per size and kept as bitmaps; the focus glow is the outline drawn into a surface and
// blurred onto the scene every frame. Each function returns false when the setting is off or the
// effect cannot be made, and the caller draws its usual layers. softShadow brings its own.
#include "renderer.hpp"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

bool Renderer::drawSoftShadow(D2D1_RECT_F r, float radius, float sigma, float drop, float alpha, float spread) {
#ifdef _WIN32
    if (!hq_effects_ || !target_ || alpha <= 0.003f || sigma <= 0.1f) return false;
    const float w = r.right - r.left + 2 * spread, h = r.bottom - r.top + 2 * spread;
    if (w < 1 || h < 1) return false;
    D2D1_MATRIX_3X2_F base{};
    target_->GetTransform(&base);
    const float scale = std::max(0.05f, std::sqrt(base._11 * base._11 + base._12 * base._12));
    // Sizes in steps of 8 DIPs, stretched to the exact size when drawn: a panel growing in does not make
    // a new shadow every frame, and a blurred edge hides a stretch of a few pixels.
    const float qw = std::ceil(w / 8) * 8, qh = std::ceil(h / 8) * 8;
    const float corner = std::clamp(radius + spread, 0.0f, std::min(qw, qh) * 0.5f);
    const auto q = [](float value, float step) { return static_cast<uint64_t>(std::max(0L, std::lround(value * step))); };
    const uint64_t key = (q(qw, 0.125f) & 0x3FFF) << 50 | (q(qh, 0.125f) & 0x3FFF) << 36 | (q(corner, 2) & 0x3FF) << 26 |
                         (q(sigma, 4) & 0x3FF) << 16 | (q(scale, 100) & 0xFFFF);
    auto found = soft_shadows_.find(key);
    if (found == soft_shadows_.end()) {
        if (soft_shadows_.size() >= 32)
            soft_shadows_.erase(std::min_element(soft_shadows_.begin(), soft_shadows_.end(),
                                                 [](const auto& a, const auto& b) { return a.second.used < b.second.used; }));
        SoftShadow made;
        made.pad = std::ceil(sigma * 3);
        const float bw = qw + 2 * made.pad, bh = qh + 2 * made.pad;
        // At device pixels, or half of them for a wide blur (which hides the difference), within 4096.
        const float res = std::min(scale * (sigma >= 12 ? 0.5f : 1.0f), 4096.0f / std::max(bw, bh));
        const auto pixels = D2D1::SizeU(static_cast<UINT32>(std::ceil(bw * res)), static_cast<UINT32>(std::ceil(bh * res)));
        const auto size = D2D1::SizeF(static_cast<float>(pixels.width), static_cast<float>(pixels.height));
        ComPtr<ID2D1BitmapRenderTarget> shape_rt, out_rt;
        ComPtr<ID2D1DeviceContext> out_ctx;
        ComPtr<ID2D1SolidColorBrush> ink;
        ComPtr<ID2D1Bitmap> shape;
        ComPtr<ID2D1Effect> blur;
        if (pixels.width < 1 || pixels.height < 1 ||
            FAILED(target_->CreateCompatibleRenderTarget(size, pixels, shape_rt.GetAddressOf())) ||
            FAILED(target_->CreateCompatibleRenderTarget(size, pixels, out_rt.GetAddressOf())) || FAILED(out_rt.As(&out_ctx)) ||
            FAILED(shape_rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), ink.GetAddressOf())) ||
            FAILED(out_ctx->CreateEffect(CLSID_D2D1GaussianBlur, blur.GetAddressOf()))) return false;
        shape_rt->BeginDraw();
        shape_rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        shape_rt->SetTransform(D2D1::Matrix3x2F::Scale(res, res));
        shape_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(made.pad, made.pad, made.pad + qw, made.pad + qh), corner, corner), ink.Get());
        if (FAILED(shape_rt->EndDraw()) || FAILED(shape_rt->GetBitmap(shape.GetAddressOf()))) return false;
        blur->SetInput(0, shape.Get());
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma * res);
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY);
        out_rt->BeginDraw();
        out_rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        out_ctx->DrawImage(blur.Get());
        if (FAILED(out_rt->EndDraw()) || FAILED(out_rt->GetBitmap(made.bitmap.GetAddressOf()))) return false;
        found = soft_shadows_.emplace(key, std::move(made)).first;
    }
    found->second.used = ++soft_shadow_clock_;
    const float pad = found->second.pad;
    const auto dest = D2D1::RectF(r.left - spread - pad, r.top - spread - pad + drop, r.right + spread + pad, r.bottom + spread + pad + drop);
    target_->DrawBitmap(found->second.bitmap.Get(), dest, shadowAlpha(std::min(alpha, 1.0f)), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    return true;
#else
    (void)r; (void)radius; (void)sigma; (void)drop; (void)alpha; (void)spread;
    return false;
#endif
}

// A round shadow, on a floor or behind a disc: whole as far as `core` of its radii, then down to nothing without a step.
void Renderer::softEllipse(D2D1_POINT_2F centre, float rx, float ry, float alpha, float core) {
    if (alpha <= 0.003f || rx < 1 || ry < 1) return;
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> gradient;
    D2D1_GRADIENT_STOP list[9];
    for (int i = 0; i < 9; ++i) { const float t = static_cast<float>(i) / 8; list[i] = {core + (1 - core) * t, D2D1::ColorF(0, 0, 0, alpha * (1 - t) * (1 - t) * (1 + 2 * t))}; }
    if (SUCCEEDED(createStops(list, 9, stops.GetAddressOf())) &&
        SUCCEEDED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(centre, {0, 0}, rx, ry), stops.Get(), gradient.GetAddressOf())))
        target_->FillEllipse(D2D1::Ellipse(centre, rx, ry), gradient.Get());
}

void Renderer::softShadow(D2D1_RECT_F r, float radius, float sigma, float drop, float alpha, float spread) {
    if (drawSoftShadow(r, radius, sigma, drop, alpha, spread) || alpha <= 0.003f || sigma <= 0.1f) return;
    // Under the shape's edge a blurred shadow is half as dark, and gone two sigmas out. Each layer adds a little
    // less than the one inside it, so the sum bends to nothing instead of stopping.
    const float reach = sigma * 2;
    const int layers = std::clamp(static_cast<int>(std::lround(reach * 0.8f)), 5, 24);
    const float whole = shadowAlpha(std::min(alpha, 1.0f)) * 0.5f, weights = static_cast<float>(layers * (layers + 1)) * 0.5f;
    for (int layer = layers; layer >= 1; --layer) {
        const float grow = spread + reach * static_cast<float>(layer) / static_cast<float>(layers);
        brush(D2D1::ColorF(0, 0, 0, whole * static_cast<float>(layers - layer + 1) / weights));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left - grow, r.top - grow + drop, r.right + grow, r.bottom + grow + drop),
                                                        radius + grow, radius + grow), solid_.Get());
    }
}

bool Renderer::drawBlurredStroke(ID2D1Geometry* shape, D2D1_COLOR_F ink, float width, float sigma, float opacity, float inner_sigma, float inner_opacity) {
#ifdef _WIN32
    if (!hq_effects_ || !shape || !realizer_ || (opacity <= 0.004f && inner_opacity <= 0.004f)) return false;
    D2D1_RECT_F bounds{};
    if (FAILED(shape->GetBounds(nullptr, &bounds))) return false;
    // The outline in the current transform's units, in a transparent surface around it, then blurred
    // back onto the scene under the same transform (also inside a tile's or row's clip).
    const float pad = std::ceil(std::max(sigma, inner_sigma) * 3 + width);
    const auto origin = D2D1::Point2F(std::floor(bounds.left - pad), std::floor(bounds.top - pad));
    const float needed_w = std::ceil((bounds.right + pad - origin.x) / 64) * 64;
    const float needed_h = std::ceil((bounds.bottom + pad - origin.y) / 64) * 64;
    if (needed_w > 4096 || needed_h > 4096) return false;
    const auto available = glow_target_ ? glow_target_->GetSize() : D2D1::SizeF(0, 0);
    if (available.width < needed_w || available.height < needed_h) {
        glow_ink_.Reset(); glow_target_.Reset();
        if (FAILED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(std::max(available.width, needed_w), std::max(available.height, needed_h)),
                                                         glow_target_.GetAddressOf()))) return false;
    }
    if (!glow_ink_ && FAILED(glow_target_->CreateSolidColorBrush(ink, glow_ink_.GetAddressOf()))) return false;
    if (!glow_blur_ && FAILED(realizer_->CreateEffect(CLSID_D2D1GaussianBlur, glow_blur_.GetAddressOf()))) return false;
    // A second glow in the same frame redraws the surface: what the scene still has to draw from it goes first.
    if (glow_stamp_ == elapsed_) target_->Flush();
    glow_stamp_ = elapsed_;
    glow_ink_->SetColor(shown(D2D1::ColorF(ink.r, ink.g, ink.b, 1)));
    glow_target_->BeginDraw();
    glow_target_->Clear(D2D1::ColorF(0, 0, 0, 0));
    glow_target_->SetTransform(D2D1::Matrix3x2F::Translation(-origin.x, -origin.y));
    glow_target_->DrawGeometry(shape, glow_ink_.Get(), width);
    ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(glow_target_->EndDraw()) || FAILED(glow_target_->GetBitmap(bitmap.GetAddressOf()))) return false;
    glow_blur_->SetInput(0, bitmap.Get());
    glow_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
    glow_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY);
    const auto layer = [&](float deviation, float alpha) {
        if (alpha <= 0.004f || deviation <= 0.1f) return;
        glow_blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, deviation);
        realizer_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                    D2D1::IdentityMatrix(), std::min(1.0f, alpha * ink.a)), nullptr);
        realizer_->DrawImage(glow_blur_.Get(), origin);
        realizer_->PopLayer();
    };
    layer(sigma, opacity);
    layer(inner_sigma, inner_opacity);
    glow_blur_->SetInput(0, nullptr);
    return true;
#else
    (void)shape; (void)ink; (void)width; (void)sigma; (void)opacity; (void)inner_sigma; (void)inner_opacity;
    return false;
#endif
}
