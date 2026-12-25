// Small motion every screen shares: the last frame fading out over the new one, buttons that light up and give way
// under a press, switches whose knob slides, counts that roll. All of it by the clock; none of it holds input back.
#include "renderer.hpp"

#include <algorithm>
#include <cmath>

#ifndef _WIN32
#include <launchme_d2d.h>
#endif

using Microsoft::WRL::ComPtr;

namespace {
constexpr float fade_seconds = 0.12f, press_in = 0.08f, press_out = 0.12f, roll_seconds = 0.2f;
float since(std::chrono::steady_clock::time_point from) { return std::chrono::duration<float>(std::chrono::steady_clock::now() - from).count(); }
float easeOut(float t) { const float inv = 1.0f - std::clamp(t, 0.0f, 1.0f); return 1.0f - inv * inv * inv; }
}

// ---- The last frame ------------------------------------------------------------------------------------------------
// Right after BeginDraw. On Windows the last frame was kept as it was drawn; elsewhere its recording is drawn once more.
void Renderer::beginFrameFade() {
    if (context_->fade_serial == fade_serial_) return;
    fade_serial_ = context_->fade_serial;
#ifdef LAUNCHME_UI_TEST
    if (!frame_fade_for_test) return;
#endif
    fade_started_.reset();
    const auto pixels = target_->GetPixelSize();
#ifdef _WIN32
    if (!last_frame_ || last_frame_->GetPixelSize().width != pixels.width || last_frame_->GetPixelSize().height != pixels.height) { fading_frame_.Reset(); return; }
    std::swap(fading_frame_, last_frame_);
#else
    fading_frame_.Reset();
    if (!pixels.width || !pixels.height ||
        FAILED(target_->CreateBitmap(pixels, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), fading_frame_.GetAddressOf()))) return;
    if (!LaunchmeLastFrame(target_.Get(), fading_frame_.Get())) fading_frame_.Reset();
#endif
}

// At the frame's very end. The clock starts with the first frame shown: a screen slow to open does not eat its fade.
void Renderer::drawFrameFade() {
    if (!fading_frame_) return;
    if (!fade_started_) fade_started_ = std::chrono::steady_clock::now();
    float t = since(*fade_started_) / fade_seconds;
#ifdef LAUNCHME_UI_TEST
    if (fade_at_for_test >= 0) t = fade_at_for_test;
#endif
    const auto size = target_->GetSize();
    if (t >= 1 || context_->launch_animation_seconds >= 0 || context_->exit_progress >= 0) { fading_frame_.Reset(); return; }
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    target_->DrawBitmap(fading_frame_.Get(), D2D1::RectF(0, 0, size.width, size.height), 1 - t, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    target_->SetTransform(saved);
    ui_animating_ = true;
}

void Renderer::keepFrame() {
#ifdef _WIN32
#ifdef LAUNCHME_UI_TEST
    if (!frame_fade_for_test) return;
#endif
    const auto pixels = target_->GetPixelSize();
    if (!context_->keep_frame || !pixels.width || !pixels.height) { last_frame_.Reset(); return; }
    if (!last_frame_ || last_frame_->GetPixelSize().width != pixels.width || last_frame_->GetPixelSize().height != pixels.height) {
        last_frame_.Reset();
        if (FAILED(target_->CreateBitmap(pixels, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), last_frame_.GetAddressOf()))) return;
    }
    if (FAILED(last_frame_->CopyFromRenderTarget(nullptr, target_.Get(), nullptr))) last_frame_.Reset();
#endif
}

// ---- Controls ------------------------------------------------------------------------------------------------------
uint64_t Renderer::placeKey(D2D1_RECT_F r) const {
    uint64_t key = 0xB0770Aull + static_cast<uint64_t>(painted_screen_);
    for (const float edge : {r.left, r.top, r.right, r.bottom})
        key = (key ^ static_cast<uint64_t>(static_cast<int64_t>(std::lround(edge)))) * 0x9E3779B97F4A7C15ull, key ^= key >> 29;
    return key;
}

float Renderer::pressScale(bool target) {
    const float at = context_ ? context_->press_seconds : -1;
    if (!target || at < 0 || at >= press_in + press_out) return 1;
    ui_animating_ = true;
    return at < press_in ? 1 - 0.03f * easeOut(at / press_in) : 0.97f + 0.03f * easeOut((at - press_in) / press_out);
}

float Renderer::smoothNumber(uint64_t key, float value) {
#ifdef LAUNCHME_UI_TEST
    (void)key;
    return value;
#else
    const auto now = std::chrono::steady_clock::now();
    auto& entry = hover_anims_[key];
    if (!entry.last_frame || entry.last_frame + 2 < frame_seq_) entry.value = value;
    else if (std::abs(value - entry.value) <= std::abs(value) * 0.002f) entry.value = value;
    else {
        entry.value += (value - entry.value) * (1 - std::exp(-std::clamp(std::chrono::duration<float>(now - entry.stamp).count(), 0.0f, 0.05f) * 14.0f));
        ui_animating_ = true;
    }
    entry.stamp = now;
    entry.last_frame = frame_seq_;
    return entry.value;
#endif
}

void Renderer::rollCount(uint64_t key, const std::wstring& text, float left, float cy, float width, float height, IDWriteTextFormat* font, D2D1_COLOR_F ink) {
    auto& entry = count_anims_[key];
    if (!entry.last_frame || entry.last_frame + 2 < frame_seq_) entry = {text, {}, {}, 0}; // Shown fresh: as it is.
    else if (entry.text != text) { entry.old = std::exchange(entry.text, text); entry.started = std::chrono::steady_clock::now(); }
    entry.last_frame = frame_seq_;
    const float t = entry.old.empty() ? 1.0f : easeOut(since(entry.started) / roll_seconds);
#ifdef LAUNCHME_UI_TEST
    entry.old.clear();
#endif
    if (t >= 0.999f || entry.old.empty()) { entry.old.clear(); textLine(text, left, cy, width, font, ink, DWRITE_TEXT_ALIGNMENT_CENTER); return; }
    ui_animating_ = true;
    target_->PushAxisAlignedClip(D2D1::RectF(left - 4, cy - height * 0.5f, left + width + 4, cy + height * 0.5f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    auto out = ink, in = ink;
    out.a *= 1 - t; in.a *= t;
    textLine(entry.old, left, cy - height * t, width, font, out, DWRITE_TEXT_ALIGNMENT_CENTER);
    textLine(text, left, cy + height * (1 - t), width, font, in, DWRITE_TEXT_ALIGNMENT_CENTER);
    target_->PopAxisAlignedClip();
}
