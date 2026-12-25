#include "setup_screen.hpp"

#include "../../src/ui/brand_icons.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;

namespace setup_ui {
namespace {
constexpr float middle = width * 0.5f, row_width = 540, row_height = 58, row_step = 66, button_width = 250, button_height = 58;
// The logo at the start, as Tryb TV's own (src/ui/boot_logo.hpp), a little slower: nothing waits for it here.
constexpr float arch_time = 0.75f, threshold = 0.66f, threshold_time = 0.22f, letters = 0.85f, letter_step = 0.045f, letter_time = 0.3f, controls = 1.15f;
// The symbol in res/launchme_logo.svg's units: legs 56 wide on a line of radius 72 about (128, 128).
constexpr float pi = std::numbers::pi_v<float>;
constexpr float foot = 228, arc_y = 128, arc_r = 72, leg = foot - arc_y, line_width = 56, arch_length = leg + pi * arc_r + leg;
struct Span { float from, to; };
constexpr Span letter_spans[] = {{286, 316}, {321, 412}, {417, 512}, {516, 611}, {614, 711}, {714, 809}, {814, 956}, {959, 1058}};

float ease(float t) { t = 1 - std::clamp(t, 0.0f, 1.0f); return 1 - t * t * t; }
float smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); }
D2D1_COLOR_F white(float alpha) { return D2D1::ColorF(1, 1, 1, alpha); }
D2D1_COLOR_F ink(float alpha) { return D2D1::ColorF(0.063f, 0.071f, 0.086f, alpha); }
constexpr float rows_top = 150;

D2D1_POINT_2F along(float distance) {
    if (distance <= leg) return {56, foot - distance};
    if (distance >= arch_length - leg) return {200, arc_y + (distance - (arch_length - leg))};
    const float angle = pi - (distance - leg) / arc_r;
    return {128 + arc_r * std::cos(angle), arc_y - arc_r * std::sin(angle)};
}
Rect box(float cx, float top, float w, float h) { return {cx - w * 0.5f, top, cx + w * 0.5f, top + h}; }
int count(const State& state) { const auto all = rows(state); return static_cast<int>(std::find(all.begin(), all.end(), Item::none) - all.begin()); }
float buttonTop(const State& state, float open) { return std::lerp(352.0f, rows_top + row_step * static_cast<float>(count(state)) + 16, open); }
}

std::array<Item, 4> rows(const State& state) {
    std::array<Item, 4> out{};
    size_t at = 0;
    out[at++] = Item::folder;
    out[at++] = Item::desktop;
    if (state.offers_steam) out[at++] = Item::steam;
    if (!state.update) out[at++] = Item::everyone;
    return out;
}

Rect place(const State& state, Item item) {
    if (item == Item::close) return state.page == Page::installing ? Rect{} : Rect{width - 60, 12, width - 16, 56};
    if (state.page == Page::done) return item == Item::start ? box(middle, 446, button_width, button_height) : Rect{};
    if (state.page != Page::welcome) return {};
    const float top = buttonTop(state, state.open ? 1.0f : 0.0f);
    if (item == Item::install) return box(middle, top, button_width, button_height);
    if (item == Item::options) return box(middle, top + button_height + 14, 180, 36);
    if (!state.open) return {};
    const auto all = rows(state);
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i] == item && item != Item::none) return box(middle, rows_top + row_step * static_cast<float>(i), row_width, row_height);
    return {};
}

Item hit(const State& state, float x, float y) {
    for (const auto item : {Item::close, Item::install, Item::options, Item::folder, Item::desktop, Item::steam, Item::everyone, Item::start}) {
        if (item == Item::folder && state.update) continue; // Its folder is where it is.
        if (place(state, item).contains(x, y)) return item;
    }
    return Item::none;
}

Item next(const State& state, Item from, int step) {
    std::array<Item, 8> order{};
    size_t size = 0;
    if (state.page == Page::done) order[size++] = Item::start;
    else if (state.page == Page::welcome) {
        if (state.open) for (const auto item : rows(state)) if (item != Item::none && !(item == Item::folder && state.update)) order[size++] = item;
        order[size++] = Item::install;
        order[size++] = Item::options;
    }
    if (!size) return Item::none;
    order[size++] = Item::close;
    const auto at = std::find(order.begin(), order.begin() + size, from);
    if (at == order.begin() + size) return state.page == Page::done ? Item::start : Item::install;
    return order[(static_cast<size_t>(at - order.begin()) + size + static_cast<size_t>(step + static_cast<int>(size))) % size];
}

bool Screen::initialize(ID2D1Factory* factory, IDWriteFactory* write) {
    factory_ = factory;
    write_ = write;
    if (FAILED(brand_icons::buildLogo(factory, logo_.ReleaseAndGetAddressOf())) || FAILED(brand_icons::buildLogoMark(factory, mark_.ReleaseAndGetAddressOf()))) return false;
    const auto make = [&](Format& out, float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT alignment) {
        for (const auto* family : {L"Segoe UI Variable Display", L"Segoe UI"}) {
            // A family that is not there would be replaced with another one: asked first.
            ComPtr<IDWriteFontCollection> fonts;
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(write->GetSystemFontCollection(fonts.GetAddressOf(), FALSE)) && SUCCEEDED(fonts->FindFamilyName(family, &index, &exists)) && !exists &&
                family != std::wstring_view(L"Segoe UI")) continue;
            if (SUCCEEDED(write->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-US", out.ReleaseAndGetAddressOf()))) break;
        }
        if (!out) return false;
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        out->SetTextAlignment(alignment);
        out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> sign;
        if (SUCCEEDED(write->CreateEllipsisTrimmingSign(out.Get(), sign.GetAddressOf()))) out->SetTrimming(&trimming, sign.Get());
        return true;
    };
    return make(title_, 40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER) && make(strong_, 16, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING) &&
           make(body_, 18, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER) && make(small_, 13.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING) &&
           make(button_, 19, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER) && make(ended_, 15, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void Screen::fill(const Rect& r, float radius, D2D1_COLOR_F color) {
    if (color.a <= 0.002f) return;
    brush_->SetColor(color);
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left, r.top, r.right, r.bottom), radius, radius), brush_.Get());
}

void Screen::ring(const Rect& r, float radius) {
    brush_->SetColor(white(0.95f));
    target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left - 4, r.top - 4, r.right + 4, r.bottom + 4), radius + 4, radius + 4), brush_.Get(), 2);
}

void Screen::text(const std::wstring& value, IDWriteTextFormat* format, const Rect& r, D2D1_COLOR_F color) {
    if (value.empty() || color.a <= 0.002f) return;
    brush_->SetColor(color);
    target_->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, D2D1::RectF(r.left, r.top, r.right, r.bottom), brush_.Get());
}

float Screen::hovered(const State& state, Item item) {
    auto& value = hover_[static_cast<size_t>(item)];
    const float wanted = state.hover == item ? 1.0f : 0.0f;
    value += (wanted - value) * (1 - std::exp(-step_ * 18));
    if (std::abs(wanted - value) < 0.004f) value = wanted; else moving_ = true;
    return value;
}

void Screen::glow(D2D1_POINT_2F at, float radius, float strength) {
    if (strength <= 0.004f) return;
    const auto shade = [&](float alpha) { return D2D1::ColorF(0.72f, 0.86f, 1.0f, alpha * strength); };
    const D2D1_GRADIENT_STOP data[] = {{0, shade(1)}, {0.18f, shade(0.62f)}, {0.40f, shade(0.25f)}, {0.68f, shade(0.06f)}, {1, shade(0)}};
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1RadialGradientBrush> light;
    if (SUCCEEDED(target_->CreateGradientStopCollection(data, 5, stops.GetAddressOf())) &&
        SUCCEEDED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(at, {}, radius, radius), stops.Get(), light.GetAddressOf())))
        target_->FillEllipse(D2D1::Ellipse(at, radius, radius), light.Get());
}

// The arch as far as `share` of its length, a filled shape along its line, in the logo's units.
void Screen::arch(float share, bool light, float strength) {
    const float drawn = arch_length * std::clamp(share, 0.0f, 1.0f);
    if (drawn > 1) {
        const auto edge = [](float distance, float side) {
            const auto p = along(distance);
            if (distance <= leg) return D2D1::Point2F(p.x - side, p.y);
            if (distance >= arch_length - leg) return D2D1::Point2F(p.x + side, p.y);
            const float angle = pi - (distance - leg) / arc_r;
            return D2D1::Point2F(p.x + side * std::cos(angle), p.y - side * std::sin(angle));
        };
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(path.GetAddressOf())) && SUCCEEDED(path->Open(sink.GetAddressOf()))) {
            constexpr int steps = 96;
            sink->BeginFigure(edge(0, line_width * 0.5f), D2D1_FIGURE_BEGIN_FILLED);
            for (int i = 1; i <= steps; ++i) sink->AddLine(edge(drawn * static_cast<float>(i) / steps, line_width * 0.5f));
            for (int i = steps; i >= 0; --i) sink->AddLine(edge(drawn * static_cast<float>(i) / steps, -line_width * 0.5f));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) target_->FillGeometry(path.Get(), brush_.Get());
        }
    }
    if (light) glow(along(drawn), 60, strength);
}

void Screen::button(const State& state, Item item, const std::wstring& label, float drop, float alpha) {
    auto r = place(state, item);
    r.top += drop; r.bottom += drop;
    const float over = hovered(state, item), press = state.pressed == item && state.hover == item ? 0.97f : 1.0f;
    const float w = (r.right - r.left) * press * 0.5f, h = (r.bottom - r.top) * press * 0.5f, cy = (r.top + r.bottom) * 0.5f;
    const Rect shape{middle - w, cy - h, middle + w, cy + h};
    const float tone = 0.93f + 0.07f * over;
    fill(shape, h, D2D1::ColorF(tone, tone, tone, alpha));
    text(label, button_.Get(), shape, ink(alpha));
    if (state.focus == item) ring(shape, h);
}

void Screen::row(const State& state, Item item, float drop, float alpha) {
    auto r = place(state, item);
    if (r.right <= r.left) return;
    r.top += drop; r.bottom += drop;
    const bool fixed = item == Item::folder && state.update;
    fill(r, 16, white((0.05f + (fixed ? 0.0f : 0.045f * hovered(state, item))) * alpha));
    const auto say = [&](Text title, const std::wstring& about, float right) {
        text(state.texts[title], strong_.Get(), {r.left + 20, r.top + 9, right, r.top + 31}, white(0.96f * alpha));
        text(about, small_.Get(), {r.left + 20, r.top + 30, right, r.top + 50}, white(0.55f * alpha));
    };
    if (item == Item::folder) {
        say(folder, state.path, r.right - 130);
        if (!fixed) text(state.texts[change], ended_.Get(), {r.right - 140, r.top, r.right - 20, r.bottom}, white(0.78f * alpha));
    } else {
        const bool on = item == Item::desktop ? state.with_desktop : item == Item::steam ? state.with_steam : state.for_everyone;
        say(item == Item::desktop ? desktop : item == Item::steam ? steam : everyone,
            state.texts[item == Item::desktop ? desktop_about : item == Item::steam ? steam_about : everyone_about], r.right - 84);
        auto& slid = on_[static_cast<size_t>(item)];
        const float wanted = on ? 1.0f : 0.0f;
        if (slid < 0) slid = wanted;
        slid += (wanted - slid) * (1 - std::exp(-step_ * 20));
        if (std::abs(wanted - slid) < 0.004f) slid = wanted; else moving_ = true;
        const float cy = (r.top + r.bottom) * 0.5f;
        const Rect track{r.right - 64, cy - 13, r.right - 20, cy + 13};
        fill(track, 13, white((0.15f + 0.80f * slid) * alpha));
        const float x = track.left + 13 + 18 * slid, shade = 1 - 0.92f * slid;
        brush_->SetColor(D2D1::ColorF(shade, shade, shade, alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, cy), 9, 9), brush_.Get());
    }
    if (state.focus == item) ring(r, 16);
}

void Screen::settle(const State& state) {
    clock_ = 60;
    open_ = state.open ? 1.0f : 0.0f;
    installing_ = state.page == Page::welcome ? 0.0f : 1.0f;
    done_ = state.page == Page::done ? 1.0f : 0.0f;
    share_ = state.page == Page::done ? 1.0f : state.share;
    for (size_t i = 0; i < hover_.size(); ++i) hover_[i] = static_cast<size_t>(state.hover) == i && i ? 1.0f : 0.0f;
    on_.fill(-1);
}

bool Screen::draw(ID2D1RenderTarget* target, const State& state, float seconds) {
    target_ = target;
    if (!brush_ && FAILED(target->CreateSolidColorBrush(white(1), brush_.GetAddressOf()))) return false;
    step_ = std::clamp(seconds, 0.0f, 0.05f); // A held frame slows it down rather than skipping.
    clock_ += step_;
    moving_ = clock_ < controls + 0.4f;
    const auto towards = [&](float& value, bool on, float time) {
        const float wanted = on ? 1.0f : 0.0f;
        if (value == wanted) return;
        value = std::clamp(value + (on ? step_ : -step_) / time, 0.0f, 1.0f);
        moving_ = true;
    };
    if (state.page == Page::welcome) towards(open_, state.open, 0.26f); // Leaving, it stays as it stood.
    towards(installing_, state.page != Page::welcome, 0.42f);
    const float wanted = state.page == Page::done ? 1.0f : state.page == Page::installing ? state.share : 0.0f;
    if (installing_ >= 1 && share_ < wanted) { // Even a quick installation is seen to fill up.
        share_ = std::min(wanted, share_ + std::max(0.10f, std::min(1.4f, (wanted - share_) * 5)) * step_);
        moving_ = true;
    }
    towards(done_, state.page == Page::done && filled(), 0.30f);

    D2D1_MATRIX_3X2_F screen{};
    target->GetTransform(&screen);
    const auto base = *D2D1::Matrix3x2F::ReinterpretBaseType(&screen);
    // The ground: a hair lighter at the top.
    {
        const D2D1_GRADIENT_STOP data[] = {{0, D2D1::ColorF(0.071f, 0.082f, 0.108f)}, {1, D2D1::ColorF(0.043f, 0.050f, 0.064f)}};
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> ground;
        if (SUCCEEDED(target->CreateGradientStopCollection(data, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, height)), stops.Get(), ground.GetAddressOf())))
            target->FillRectangle(D2D1::RectF(0, 0, width, height), ground.Get());
    }

    // One screen goes before the other comes.
    const float open = smooth(open_), gone = smooth(installing_ / 0.45f), away = smooth((installing_ - 0.45f) / 0.55f), end = smooth(done_);
    // The whole logo: the symbol first, alone in the middle, then the name beside it.
    if (gone < 1) {
        const float size = std::lerp(92.0f, 60.0f, open), unit = size / 200, named = smooth((clock_ - letters + 0.05f) / 0.4f);
        const float x = middle - std::lerp(128.0f, 540.0f, named) * unit, y = std::lerp(206.0f, 88.0f, open) - 128 * unit;
        const auto placed = D2D1::Matrix3x2F::Scale(unit, unit) * D2D1::Matrix3x2F::Translation(x, y) * base;
        const float alpha = 1 - gone;
        target->SetTransform(placed);
        if (clock_ >= letters + 0.8f) { // Drawn: one shape, that fades as one.
            brush_->SetColor(white(0.97f * alpha));
            target->FillGeometry(logo_.Get(), brush_.Get());
        } else {
            brush_->SetColor(D2D1::ColorF(0.97f, 0.97f, 0.97f));
            arch(ease(clock_ / arch_time), true, 0.9f * ease(clock_ / 0.12f) * (1 - ease((clock_ - arch_time) / 0.35f)));
            if (const float slid = ease((clock_ - threshold) / threshold_time); slid > 0) target->FillRectangle(D2D1::RectF(82, 172, 84 + 44 * slid, foot), brush_.Get());
            int index = 0;
            for (const auto& [from, to] : letter_spans) {
                const float come = ease((clock_ - letters - letter_step * static_cast<float>(index++)) / letter_time);
                if (come <= 0.004f) continue;
                target->SetTransform(placed);
                target->PushAxisAlignedClip(D2D1::RectF(from, 0, to, 300), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                target->SetTransform(D2D1::Matrix3x2F::Translation(0, (1 - come) * 34) * placed);
                brush_->SetColor(white(0.97f * come));
                target->FillGeometry(logo_.Get(), brush_.Get());
                target->PopAxisAlignedClip();
            }
        }
        target->SetTransform(base);
        // The line under it, the button and the options.
        const float shown = ease((clock_ - controls) / 0.35f), alpha_controls = shown * alpha, rise = (1 - shown) * 14;
        text(state.texts[tagline], body_.Get(), {60, 280 + rise, width - 60, 310 + rise}, white(0.6f * alpha_controls * (1 - open)));
        if (open > 0.004f)
            for (const auto item : rows(state)) if (item != Item::none) {
                auto settled = state;
                settled.open = true;
                settled.page = Page::welcome;
                row(settled, item, (1 - open) * 18, open * alpha_controls);
            }
        const float drop = buttonTop(state, open) - buttonTop(state, state.open ? 1.0f : 0.0f) + rise;
        auto welcome = state;
        welcome.page = Page::welcome;
        button(welcome, Item::install, state.texts[install], drop, alpha_controls);
        auto more = place(welcome, Item::options);
        more.top += drop; more.bottom += drop;
        text(state.error.empty() ? state.texts[state.open ? fewer_options : options] : state.error, body_.Get(),
             state.error.empty() ? more : Rect{30, more.top, width - 30, more.bottom},
             state.error.empty() ? white((0.55f + 0.4f * hovered(state, Item::options)) * alpha_controls) : D2D1::ColorF(1.0f, 0.55f, 0.50f, alpha_controls));
        if (state.focus == Item::options) ring(more, 20);
    }
    // The symbol alone: its arch is the progress.
    if (away > 0) {
        constexpr float size = 150, unit = size / 200;
        const auto placed = D2D1::Matrix3x2F::Scale(unit, unit) * D2D1::Matrix3x2F::Translation(middle - 128 * unit, 212 - 128 * unit) * base;
        target->SetTransform(placed);
        brush_->SetColor(white(0.12f * away)); // The way ahead.
        target->FillGeometry(mark_.Get(), brush_.Get());
        const auto full = D2D1::ColorF(0.97f, 0.97f, 0.97f, away); // Not see-through: its two parts overlap by a hair.
        brush_->SetColor(full);
        if (filled()) target->FillGeometry(mark_.Get(), brush_.Get());
        else {
            if (const float slid = ease((share_ - 0.18f) / 0.10f); slid > 0) target->FillRectangle(D2D1::RectF(82, 172, 84 + 44 * slid, foot), brush_.Get());
            arch(share_, true, (0.55f + 0.25f * std::sin(clock_ * 4)) * away); // Its light breathes: also before the first file.
        }
        target->SetTransform(base);
        const float working = away * (1 - end);
        text(std::to_wstring(static_cast<int>(share_ * 100 + 0.001f)) + L"%", title_.Get(), {0, 332, width, 388}, white(0.97f * working));
        text(state.texts[state.finishing || filled() ? finishing : copying], body_.Get(), {60, 392, width - 60, 422}, white(0.6f * working));
        const float rise = (1 - end) * 14;
        text(state.texts[done], title_.Get(), {0, 326 + rise, width, 382 + rise}, white(0.97f * end));
        text(state.texts[done_about], body_.Get(), {60, 384 + rise, width - 60, 414 + rise}, white(0.6f * end));
        if (end > 0) {
            auto finished = state;
            finished.page = Page::done;
            button(finished, Item::start, state.texts[start], rise, end);
        }
        if (!filled()) moving_ = true;
    }
    // Close, while there is a choice.
    if (const auto r = place(state, Item::close); r.right > r.left) {
        fill(r, 12, white(0.10f * hovered(state, Item::close)));
        const float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
        brush_->SetColor(white(0.55f + 0.4f * hovered(state, Item::close)));
        target->DrawLine(D2D1::Point2F(cx - 6, cy - 6), D2D1::Point2F(cx + 6, cy + 6), brush_.Get(), 1.6f);
        target->DrawLine(D2D1::Point2F(cx + 6, cy - 6), D2D1::Point2F(cx - 6, cy + 6), brush_.Get(), 1.6f);
        if (state.focus == Item::close) ring(r, 12);
    }
    return moving_;
}
}
