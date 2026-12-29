// Small motion every screen shares: the last frame fading out over the new one, buttons that light up and give way
// under a press, switches whose knob slides, counts that roll. All of it by the clock; none of it holds input back.
#include "renderer.hpp"
#include "ui_motion.hpp"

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
        FAILED(gpu_bitmap::create(target_.Get(), pixels, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), fading_frame_.GetAddressOf()))) return;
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
        if (FAILED(gpu_bitmap::create(target_.Get(), pixels, D2D1::BitmapProperties(target_->GetPixelFormat(), 96, 96), last_frame_.GetAddressOf()))) return;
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
        entry.value += (value - entry.value) * ui_motion::share(std::clamp(std::chrono::duration<float>(now - entry.stamp).count(), 0.0f, 0.05f), 14.0f);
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

// ---- Things on their way -------------------------------------------------------------------------------------------
float Renderer::motionAge(std::chrono::steady_clock::time_point from) const {
#ifdef LAUNCHME_UI_TEST
    (void)from;
    return motion_at_for_test >= 0 ? motion_at_for_test : 10.0f;
#else
    return since(from);
#endif
}

Renderer::Moved::Moved(Renderer& renderer, const D2D1_MATRIX_3X2_F& way, float alpha) : renderer_(renderer), layer_(alpha < 0.999f) {
    renderer_.target_->GetTransform(&before_);
    renderer_.target_->SetTransform(way * before_);
    if (layer_) renderer_.target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), std::max(0.0f, alpha)), nullptr);
}
Renderer::Moved::~Moved() {
    if (layer_) renderer_.target_->PopLayer();
    renderer_.target_->SetTransform(before_);
}

// A / Enter held on a tile: it gives way a little and its frame is drawn round it, closed when the menu opens.
float Renderer::holdScale(bool held) {
    if (!moves()) return 1;
    return 1 - 0.04f * smoothHover(0x7A01u, held && context_->enter_hold > 0);
}

void Renderer::drawHoldCharge(ID2D1Geometry* shape, float alpha) {
    const float share = context_->enter_hold;
    float length = 0;
    if (!shape || share <= 0 || alpha < 0.004f || FAILED(shape->ComputeLength(nullptr, &length)) || length <= 0) return;
    ui_animating_ = true;
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory_->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) return;
    const int steps = std::max(2, static_cast<int>(length * share / 5));
    for (int i = 0; i <= steps; ++i) {
        D2D1_POINT_2F point{}, tangent{};
        shape->ComputePointAtLength(length * share * static_cast<float>(i) / static_cast<float>(steps), nullptr, &point, &tangent);
        if (i) sink->AddLine(point); else sink->BeginFigure(point, D2D1_FIGURE_BEGIN_HOLLOW);
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return;
    const float strength = alpha * std::min(1.0f, share * 9.0f);
    for (const auto& [width, opacity] : {std::pair{9.f, .06f}, {5.f, .13f}, {2.4f, .78f}}) {
        brush(uiAccent(strength * opacity));
        target_->DrawGeometry(path.Get(), solid_.Get(), width, roundStroke());
    }
}

// Another game: the name shown so far is let go; how far the new one has come (0: only with the background, as after a screen change).
float Renderer::heroNameChange(const std::string& key) {
    const bool fresh = !moves() || hero_name_frame_ + 2 < frame_seq_;
    hero_name_frame_ = frame_seq_;
    if (fresh) { hero_name_ = {key}; hero_name_left_ = {}; hero_name_quick_ = false; }
    else if (key != hero_name_.key) {
        hero_name_left_ = std::exchange(hero_name_, HeroName{key});
        hero_name_at_ = std::chrono::steady_clock::now();
        hero_name_quick_ = true;
    }
    if (!hero_name_quick_) return 0;
    const float age = motionAge(hero_name_at_);
    if (age < 0.28f) ui_animating_ = true;
    return easeOut((age - 0.04f) / 0.24f);
}

void Renderer::drawLeavingHeroName(float alpha) {
    auto& name = hero_name_left_;
    if (name.alpha <= 0) return;
    const float gone = easeOut(motionAge(hero_name_at_) / 0.12f), ink = name.alpha * (1 - gone) * alpha;
    if (gone >= 0.999f) { name = {}; return; }
    ui_animating_ = true;
    auto at = name.at; at.top -= 6 * gone; at.bottom -= 6 * gone;
    if (name.logo.bitmap) drawLogo(name.logo, at, ink, name.source);
    else text(name.text, at.left, at.top, at.right - at.left, at.bottom - at.top, hero_font_.Get(), D2D1::ColorF(0.93f, 0.96f, 0.95f, ink));
}

void Renderer::leaveCard(const GameCard& card, size_t index) {
    if (index >= covers_.size() || card.opacity < 0.3f || card.size <= 0 || card.parked) return;
    std::erase_if(leaving_cards_, [&](const auto& gone) { return motionAge(gone.started) >= 0.14f; }); // Where no row draws them they only wait here.
    const bool square = std::abs(card.aspect - 1) < 0.01f;
    const Cover* picture = index < posters_.size() && posters_[index].bitmap && !square ? &posters_[index] : covers_[index].bitmap ? &covers_[index] : nullptr;
    if (!picture) return;
    leaving_cards_.push_back({D2D1::RectF(card.x, card.y, card.x + card.width(), card.y + card.size), *picture, card.opacity, std::chrono::steady_clock::now()});
}

void Renderer::drawLeavingCards() {
    std::erase_if(leaving_cards_, [&](const auto& card) { return !moves() || motionAge(card.started) >= 0.14f; });
    for (auto& card : leaving_cards_) {
        ui_animating_ = true;
        const float left = 1 - easeOut(motionAge(card.started) / 0.14f), scale = 0.86f + 0.14f * left;
        const float x = (card.at.right - card.at.left) * (1 - scale) * 0.5f, y = (card.at.bottom - card.at.top) * (1 - scale) * 0.5f;
        const auto r = D2D1::RectF(card.at.left + x, card.at.top + y, card.at.right - x, card.at.bottom - y);
        if (const auto shape = tileShape(r, tile_shape_)) fillImage(card.picture, r, 0, left * card.alpha, false, shape.Get());
    }
}

std::pair<float, float> Renderer::listWait(uint32_t key, bool loading) {
    auto& wait = list_waits_[key];
    if (!wait.last_frame || wait.last_frame + 2 < frame_seq_) wait = {};
    wait.last_frame = frame_seq_;
    if (loading != wait.loading) { wait.loading = loading; wait.at = std::chrono::steady_clock::now(); }
    const float age = motionAge(wait.at);
    if (loading) {
        const float in = age < 0.15f ? 0.0f : moves() ? easeOut((age - 0.15f) / 0.16f) : 1.0f;
        wait.shown |= in > 0;
        ui_animating_ = true;
        return {in, 0.0f};
    }
    if (!wait.shown || !moves() || age >= 0.16f) { wait.shown = false; return {0.0f, 1.0f}; }
    ui_animating_ = true;
    const float in = easeOut(age / 0.16f);
    return {1 - in, in};
}
