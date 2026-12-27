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
    // Sizes in steps of 8 DIPs (32 for wide blurs), stretched to the exact size when drawn: a panel
    // growing or sliding in does not re-blur a new shadow every frame.
    const float step = sigma >= 16.0f ? 32.0f : 8.0f;
    const float qw = std::ceil(w / step) * step, qh = std::ceil(h / step) * step;
    const float corner = std::clamp(radius + spread, 0.0f, std::min(qw, qh) * 0.5f);
    const auto q = [](float value, float mul) { return static_cast<uint64_t>(std::max(0L, std::lround(value * mul))); };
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
        // Wide blurs carry no high-frequency detail: baking at quarter/half resolution is visually identical and far cheaper.
        const float factor = sigma >= 16.0f ? 0.25f : sigma >= 10.0f ? 0.4f : 0.75f;
        const float res = std::min(scale * factor, 1024.0f / std::max(bw, bh));
        const auto pixels = D2D1::SizeU(std::max(1u, static_cast<UINT32>(std::ceil(bw * res))), std::max(1u, static_cast<UINT32>(std::ceil(bh * res))));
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
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, sigma >= 12.0f ? D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED : D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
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
    if (!hq_effects_ || !shape || !target_ || (opacity <= 0.004f && inner_opacity <= 0.004f)) return false;
    D2D1_RECT_F bounds{};
    if (FAILED(shape->GetBounds(nullptr, &bounds))) return false;
    // The outline in the current transform's units, rasterized at half DIP resolution and baked through
    // GaussianBlur into a reusable target, then composited directly via DrawBitmap (avoiding full-screen
    // PushLayer allocations and 4K-resolution blur passes).
    const float pad = std::ceil(std::max(sigma, inner_sigma) * 3 + width);
    const auto origin = D2D1::Point2F(std::floor(bounds.left - pad), std::floor(bounds.top - pad));
    const float needed_w = std::ceil((bounds.right + pad - origin.x) / 64.0f) * 64.0f;
    const float needed_h = std::ceil((bounds.bottom + pad - origin.y) / 64.0f) * 64.0f;
    if (needed_w > 4096 || needed_h > 4096) return false;
    constexpr float scale = 0.5f;
    const UINT sw = std::max(1u, static_cast<UINT>(std::ceil(needed_w * scale)));
    const UINT sh = std::max(1u, static_cast<UINT>(std::ceil(needed_h * scale)));
    const auto ensureRt = [&](ComPtr<ID2D1BitmapRenderTarget>& rt, bool& recreated) -> bool {
        recreated = false;
        if (rt) {
            const auto cur = rt->GetPixelSize();
            if (cur.width >= sw && cur.height >= sh) return true;
        }
        const UINT cur_w = rt ? rt->GetPixelSize().width : 0u;
        const UINT cur_h = rt ? rt->GetPixelSize().height : 0u;
        rt.Reset();
        const UINT aw = ((std::max(cur_w, sw) + 63u) / 64u) * 64u;
        const UINT ah = ((std::max(cur_h, sh) + 63u) / 64u) * 64u;
        const auto sz = D2D1::SizeF(static_cast<float>(aw), static_cast<float>(ah));
        if (FAILED(target_->CreateCompatibleRenderTarget(sz, D2D1::SizeU(aw, ah), rt.GetAddressOf()))) return false;
        recreated = true;
        return true;
    };
    bool shape_new = false;
    if (!ensureRt(glow_shape_rt_, shape_new)) return false;
    if (shape_new) glow_shape_ink_.Reset();
    if (!glow_shape_ink_ && FAILED(glow_shape_rt_->CreateSolidColorBrush(ink, glow_shape_ink_.GetAddressOf()))) return false;
    glow_shape_ink_->SetColor(shown(D2D1::ColorF(ink.r, ink.g, ink.b, 1.0f)));
    glow_shape_rt_->BeginDraw();
    glow_shape_rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    glow_shape_rt_->Clear(D2D1::ColorF(0, 0, 0, 0));
    glow_shape_rt_->SetTransform(D2D1::Matrix3x2F::Translation(-origin.x, -origin.y) * D2D1::Matrix3x2F::Scale(scale, scale));
    glow_shape_rt_->DrawGeometry(shape, glow_shape_ink_.Get(), width);
    ComPtr<ID2D1Bitmap> shape_bmp;
    if (FAILED(glow_shape_rt_->EndDraw()) || FAILED(glow_shape_rt_->GetBitmap(shape_bmp.GetAddressOf()))) return false;

    const auto small_rect = D2D1::RectF(0, 0, static_cast<float>(sw), static_cast<float>(sh));
    const auto dest_rect = D2D1::RectF(origin.x, origin.y, origin.x + static_cast<float>(sw) / scale, origin.y + static_cast<float>(sh) / scale);
    const auto layer = [&](float deviation, float alpha) {
        if (alpha <= 0.004f || deviation <= 0.1f) return;
        const size_t slot = glow_next_++ % glow_targets_.size();
        bool baked_new = false;
        if (!ensureRt(glow_targets_[slot], baked_new)) return;
        if (baked_new || !glow_ctxs_[slot]) {
            glow_ctxs_[slot].Reset(); glow_crops_[slot].Reset(); glow_blurs_[slot].Reset();
            if (FAILED(glow_targets_[slot].As(&glow_ctxs_[slot]))) return;
        }
        if (!glow_crops_[slot] && FAILED(glow_ctxs_[slot]->CreateEffect(CLSID_D2D1Crop, glow_crops_[slot].GetAddressOf()))) return;
        if (!glow_blurs_[slot] && FAILED(glow_ctxs_[slot]->CreateEffect(CLSID_D2D1GaussianBlur, glow_blurs_[slot].GetAddressOf()))) return;
        if (glow_stamps_[slot] == elapsed_) target_->Flush();
        glow_stamps_[slot] = elapsed_;
        const float dev = deviation * scale;
        glow_crops_[slot]->SetInput(0, shape_bmp.Get());
        glow_crops_[slot]->SetValue(D2D1_CROP_PROP_RECT, small_rect);
        glow_blurs_[slot]->SetInputEffect(0, glow_crops_[slot].Get());
        glow_blurs_[slot]->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
        glow_blurs_[slot]->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION,
                                    dev >= 3.0f ? D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED : D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
        glow_blurs_[slot]->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, dev);
        glow_ctxs_[slot]->BeginDraw();
        glow_ctxs_[slot]->SetTransform(D2D1::Matrix3x2F::Identity());
        glow_ctxs_[slot]->DrawImage(glow_blurs_[slot].Get(), D2D1::Point2F(0, 0), small_rect,
                                    D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_COPY);
        ComPtr<ID2D1Bitmap> baked;
        if (SUCCEEDED(glow_ctxs_[slot]->EndDraw()) && SUCCEEDED(glow_targets_[slot]->GetBitmap(baked.GetAddressOf()))) {
            target_->DrawBitmap(baked.Get(), dest_rect, std::min(1.0f, alpha * ink.a),
                                D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, small_rect);
        }
        glow_blurs_[slot]->SetInput(0, nullptr);
        glow_crops_[slot]->SetInput(0, nullptr);
    };
    layer(sigma, opacity);
    layer(inner_sigma, inner_opacity);
    return true;
#else
    (void)shape; (void)ink; (void)width; (void)sigma; (void)opacity; (void)inner_sigma; (void)inner_opacity;
    return false;
#endif
}
