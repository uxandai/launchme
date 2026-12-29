// Tryb TV's sharper backgrounds (Interfejs → Tło i szkło): a game's background or a wallpaper noticeably smaller than its
// place on the screen goes through FSR 1.0 (EASU + RCAS) once, at that size, and the result is drawn like any picture until
// it changes. So the shader costs one pass per picture, not one per frame. Linux keeps its one-pass shader (Impeller).
#include "renderer.hpp"
#ifndef _WIN32
#include <launchme_d2d.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
// Native 4K (or near-native) images go straight through hardware filtering without running a shader.
constexpr float min_upscale_ratio = 1.12f;
constexpr float bg_rcas_con = 0.8408964f;    // exp2(-0.25f)
}

void Renderer::upscaleRelease() {
    sharpened_ = {};
#ifdef _WIN32
    upscale_effect_.Reset();
    upscale_constants_ = nullptr;
#endif
}

#ifdef _WIN32
// `image` at `width` x `height` pixels, sharpened: made when first asked for. The slow zoom and a cross-fade keep using it.
ID2D1Bitmap* Renderer::sharpenedPicture(ID2D1Bitmap* image, float width, float height) {
    const float most = static_cast<float>(std::min<UINT32>(target_->GetMaximumBitmapSize(), 5120));
    const float fit = std::min(1.0f, most / std::max(width, height));
    const auto wanted = D2D1::SizeU(static_cast<UINT32>(std::lround(width * fit)), static_cast<UINT32>(std::lround(height * fit)));
    for (auto& one : sharpened_) {
        if (one.source.Get() != image || !one.bitmap) continue;
        const float close = static_cast<float>(wanted.width) / static_cast<float>(one.size.width);
        if (close > 0.9f && close < 1.1f) { one.used = ++sharpened_used_; return one.bitmap.Get(); }
    }
    auto& slot = sharpened_[0].source.Get() == image || (sharpened_[1].source.Get() != image && sharpened_[0].used <= sharpened_[1].used) ? sharpened_[0] : sharpened_[1];
    slot = {};
    gpu_bitmap::Surface surface;
    if (FAILED(gpu_bitmap::surface(target_.Get(), wanted, surface))) return nullptr;
    const auto& context = surface.context;
    if (!upscale_effect_) {
        ComPtr<ID2D1Factory> base;
        ComPtr<ID2D1Factory1> factory;
        context->GetFactory(base.GetAddressOf());
        if (!base || FAILED(base.As(&factory))) return nullptr;
        if (upscale_registered_ != factory.Get()) {
            if (!upscale_filter::registerEffect(factory.Get())) return nullptr;
            upscale_registered_ = factory.Get();
        }
        if (FAILED(upscale_filter::create(context.Get(), upscale_effect_.GetAddressOf(), &upscale_constants_))) { upscale_effect_.Reset(); return nullptr; }
    }
    const auto from = image->GetPixelSize();
    auto& c = *upscale_constants_;
    c.src_width = c.crop_width = static_cast<float>(from.width);
    c.src_height = c.crop_height = static_cast<float>(from.height);
    c.out_width = static_cast<float>(wanted.width);
    c.out_height = static_cast<float>(wanted.height);
    c.crop_x = c.crop_y = 0;
    c.rcas_con = bg_rcas_con;
    c.opacity = 1;
    upscale_effect_->SetInput(0, image);
    upscale_effect_->SetValue(0, ++upscale_generation_);
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0, 0, 0, 0));
    context->DrawImage(upscale_effect_.Get(), D2D1::Point2F(0, 0), D2D1::RectF(0, 0, c.out_width, c.out_height), D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    const HRESULT drawn = context->EndDraw();
    upscale_effect_->SetInput(0, nullptr);
    context->SetTarget(nullptr);
    if (FAILED(drawn)) return nullptr;
    slot.bitmap = surface.bitmap;
#ifdef LAUNCHME_UI_TEST
    ++sharpened_for_test;
#endif
    slot.source = image;
    slot.size = wanted;
    slot.used = ++sharpened_used_;
    return slot.bitmap.Get();
}
#endif

void Renderer::drawUpscaledBitmap(ID2D1Bitmap* image, const D2D1_RECT_F& dest, float opacity) {
    if (!image || opacity <= 0.001f || !target_) return;
    opacity = std::clamp(opacity, 0.0f, 1.0f);
    const auto drawLinear = [&] {
        target_->DrawBitmap(image, dest, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    };
    // Animated artwork's frames go straight through: they change in place 30 times a second.
    if (!wallpaper_upscale_ || low_memory_ || layered_ || (context_ && context_->desktop_window) || liveBitmap(image)) {
        drawLinear();
        return;
    }
    const auto src_px = image->GetPixelSize();
    if (src_px.width < 64 || src_px.height < 64 || dest.right <= dest.left || dest.bottom <= dest.top) {
        drawLinear();
        return;
    }
    D2D1_MATRIX_3X2_F world{};
    target_->GetTransform(&world);
    if (std::abs(world._12) > 1e-4f || std::abs(world._21) > 1e-4f || world._11 <= 0.0f || world._22 <= 0.0f) {
        drawLinear();
        return;
    }
    const float full_w = (dest.right - dest.left) * world._11;
    const float full_h = (dest.bottom - dest.top) * world._22;
    const float ratio = std::max(full_w / static_cast<float>(src_px.width), full_h / static_cast<float>(src_px.height));
    if (ratio < min_upscale_ratio) {
        drawLinear();
        return;
    }
#ifdef _WIN32
    if (auto* sharp = sharpenedPicture(image, full_w, full_h)) target_->DrawBitmap(sharp, dest, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    else drawLinear();
#else
    if (!LaunchmeUpscaleDraw(target_.Get(), image, dest, opacity)) drawLinear();
#endif
}

#ifdef LAUNCHME_UI_TEST
void Renderer::waitForGpuForTest() {
#ifdef _WIN32
    ComPtr<ID3D11Query> done;
    const D3D11_QUERY_DESC event{D3D11_QUERY_EVENT, 0};
    if (!swap_ || FAILED(swap_.device3d()->CreateQuery(&event, done.GetAddressOf()))) return;
    ComPtr<ID3D11DeviceContext> context;
    swap_.device3d()->GetImmediateContext(context.GetAddressOf());
    context->End(done.Get());
    while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) YieldProcessor();
#endif
}

double Renderer::sharpenCostForTest(unsigned width, unsigned height, unsigned to_width, unsigned to_height) {
#ifdef _WIN32
    ComPtr<ID2D1DeviceContext> context;
    if (!target_ || FAILED(target_.As(&context))) return -1;
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    ComPtr<ID2D1Bitmap1> picture, read;
    std::vector<uint32_t> noise(static_cast<size_t>(width) * height);
    for (size_t i = 0; i < noise.size(); ++i) noise[i] = 0xff000000u | static_cast<uint32_t>(i * 2654435761u >> 8);
    if (FAILED(context->CreateBitmap(D2D1::SizeU(width, height), noise.data(), width * 4, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, format), picture.GetAddressOf()))) return -1;
    const auto pass = [&]() -> ID2D1Bitmap* { sharpened_ = {}; return sharpenedPicture(picture.Get(), static_cast<float>(to_width), static_cast<float>(to_height)); };
    const auto await = [&](ID2D1Bitmap* made) { // A pixel read back: everything before it is done.
        if (!made) return false;
        const auto one = D2D1::RectU(0, 0, 1, 1);
        if (!read && FAILED(context->CreateBitmap(D2D1::SizeU(1, 1), nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, made->GetPixelFormat()), read.GetAddressOf()))) return false;
        D2D1_MAPPED_RECT mapped{};
        if (FAILED(read->CopyFromBitmap(nullptr, made, &one)) || FAILED(read->Map(D2D1_MAP_OPTIONS_READ, &mapped))) return false;
        read->Unmap();
        return true;
    };
    if (!await(pass())) return -1; // The first one compiles the shaders.
    constexpr int passes = 20;
    const auto from = std::chrono::steady_clock::now();
    for (int i = 0; i < passes; ++i) if (!await(pass())) return -1;
    const double spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() / passes;
    sharpened_ = {};
    return spent;
#else
    (void)width; (void)height; (void)to_width; (void)to_height;
    return 0;
#endif
}
#endif
