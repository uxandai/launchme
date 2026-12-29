// Gablota (showcase_layout.hpp): the page's ground, the names, Graj and "…"; the box and what lay in it are Big Box's
// (big_box_renderer.cpp). The page has colours of its own, in the light interface too; what stands over it (the tabs, the
// clock, the hints) is drawn light or dark after it (showcaseChrome).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "brand_icons.hpp"
#include "showcase_layout.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace {
using Ground = AppSettings::ShowcaseGround;
D2D1_COLOR_F faded(D2D1_COLOR_F c, float alpha) { c.a *= alpha; return c; }
D2D1_COLOR_F mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) { return D2D1::ColorF(std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t), std::lerp(a.b, b.b, t), std::lerp(a.a, b.a, t)); }
float brightness(D2D1_COLOR_F c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; } // As the eye takes the page, not WCAG's contrast.
constexpr float base = 100; // The names' font size; a name is laid out once and scaled.
constexpr size_t most_names = 40;

struct Look { D2D1_COLOR_F ink, on, soft; float dim; };
Look lookOf(Ground ground, D2D1_COLOR_F deep, D2D1_COLOR_F plain) {
    if (ground == Ground::solid) return brightness(plain) > 0.45f ? Look{D2D1::ColorF(0x1C211E), plain, D2D1::ColorF(0x1C211E, 0.10f), 0.40f} : Look{D2D1::ColorF(0xF6F3EC), plain, gray(1, 0.15f), 0.42f};
    switch (ground) {
    case Ground::night: return {D2D1::ColorF(0xF5EFE4), D2D1::ColorF(0x14110F), gray(1, 0.13f), 0.34f};
    case Ground::paper: return {D2D1::ColorF(0x1D1A17), D2D1::ColorF(0xF4ECDB), D2D1::ColorF(0x1D1A17, 0.12f), 0.36f};
    case Ground::colour: return {D2D1::ColorF(0xFFF4DE), deep, D2D1::ColorF(0xFFF4DE, 0.20f), 0.42f};
    default: return {D2D1::ColorF(0xFFF6E8), D2D1::ColorF(0x14110F), gray(1, 0.16f), 0.45f};
    }
}
// A cover's colour as a page: as strong and as light as it takes for pale words to read on it; a grey cover stays grey.
D2D1_COLOR_F pageColour(D2D1_COLOR_F accent) {
    const float high = std::max({accent.r, accent.g, accent.b}), low = std::min({accent.r, accent.g, accent.b}), span = high - low;
    const float strength = high > 0.001f ? span / high : 0;
    // Towards its own hue at the strength wanted, then to one brightness.
    const float wanted = strength < 0.14f ? strength : std::clamp(strength, 0.62f, 0.86f);
    const auto channel = [&](float c) { return span > 0.001f ? 1 - (high - c) / span * wanted : 1.0f; };
    D2D1_COLOR_F c = D2D1::ColorF(channel(accent.r), channel(accent.g), channel(accent.b));
    const float scale = std::min(0.86f, 0.44f / std::max(0.05f, brightness(c)));
    return D2D1::ColorF(c.r * scale, c.g * scale, c.b * scale);
}
}

bool Renderer::showcaseDarkInk() const {
    return context_ && context_->showcase && (context_->showcase_ground == Ground::paper || (context_->showcase_ground == Ground::solid && brightness(showcasePlain()) > 0.45f));
}

D2D1_COLOR_F Renderer::showcasePlain() const {
    using Colour = AppSettings::ShowcaseColour;
    if (context_->showcase_colour == Colour::box) return showcase_colour_;
    if (context_->showcase_colour == Colour::accent) return uiAccent();
    return D2D1::ColorF(settings_ui::showcase_colour_values[static_cast<size_t>(context_->showcase_colour)]);
}

IDWriteTextFormat* Renderer::showcaseFont(bool thin) {
    auto& format = showcase_fonts_[thin ? 0 : 1];
    if (format) return format.Get();
    const auto weight = thin ? DWRITE_FONT_WEIGHT_EXTRA_LIGHT : DWRITE_FONT_WEIGHT_BOLD;
    if (!lexend_fonts_ || FAILED(dwrite_->CreateTextFormat(L"Lexend", lexend_fonts_.Get(), weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, base, L"pl-PL",
                                                           format.ReleaseAndGetAddressOf()))) {
        if (!font(format, base, weight)) return nullptr;
    }
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return format.Get();
}

Renderer::ShowcaseLine Renderer::showcaseLine(const std::wstring& words, bool thin) {
    ShowcaseLine line;
    auto* format = showcaseFont(thin);
    if (!format || words.empty() || FAILED(dwrite_->CreateTextLayout(words.c_str(), static_cast<UINT32>(words.size()), format, 100000, 400, line.layout.GetAddressOf()))) return {};
    ComPtr<IDWriteTextLayout1> spaced;
    if (SUCCEEDED(line.layout.As(&spaced))) spaced->SetCharacterSpacing(0, thin ? -5.0f : -4.2f, 0, {0, static_cast<UINT32>(words.size())});
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(line.layout->GetMetrics(&metrics))) return {};
    line.width = metrics.width; line.height = metrics.height;
    return line;
}

// A game's name: whole on one line (the ones above and below), and as the page's title, in as many lines as let it stand largest.
Renderer::ShowcaseName& Renderer::showcaseName(const std::wstring& words, bool thin, float room) {
    const auto key = (thin ? L"t" : L"b") + words;
    auto found = showcase_names_.find(key);
    if (found != showcase_names_.end() && found->second.room == room) { found->second.used = frame_seq_; return found->second; }
    if (found == showcase_names_.end() && showcase_names_.size() >= most_names)
        showcase_names_.erase(std::min_element(showcase_names_.begin(), showcase_names_.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; }));
    auto& name = showcase_names_[key];
    name = {};
    name.room = room; name.used = frame_seq_;
    name.whole = showcaseLine(words, thin);
    std::vector<std::wstring> parts;
    for (size_t at = 0; at < words.size();) {
        const size_t end = std::min(words.find(L' ', at), words.size());
        if (end > at) parts.push_back(words.substr(at, end - at));
        at = end + 1;
    }
    std::vector<float> widths;
    for (const auto& part : parts) widths.push_back(showcaseLine(part, thin).width);
    const float space = base * (thin ? 0.20f : 0.22f), largest = thin ? 1.60f : 1.48f; // `room` and the sizes are in the page's 1080 lines.
    const auto broken = [&](float size) {
        std::vector<std::wstring> lines;
        float across = 0;
        for (size_t i = 0; i < parts.size(); ++i) {
            const float wide = widths[i] * size;
            if (wide > room) return std::vector<std::wstring>{};
            if (lines.empty() || across + space * size + wide > room) { lines.push_back(parts[i]); across = wide; }
            else { lines.back() += L' ' + parts[i]; across += space * size + wide; }
        }
        return lines;
    };
    std::vector<std::wstring> lines;
    float size = largest;
    for (; size > 0.56f; size -= 0.04f) {
        lines = broken(size);
        if (!lines.empty() && (lines.size() <= 2 || (lines.size() == 3 && size <= 1.12f))) break;
        lines.clear();
    }
    if (lines.empty()) { lines = {words}; size = std::clamp(room / std::max(1.0f, name.whole.width), 0.30f, 0.56f); }
    for (const auto& one : lines) name.lines.push_back(showcaseLine(one, thin));
    name.size = size;
    return name;
}

// The whole name out of focus, by `sigma` of its font size, small: it is drawn enlarged.
ID2D1Bitmap* Renderer::showcaseBlur(ShowcaseName& name, bool far_one, D2D1_COLOR_F ink, bool thin) {
    auto& kept = name.blurs[far_one ? 1 : 0];
    if (kept.bitmap && kept.target == target_.Get() && kept.ink == ink.r + ink.g * 8 + ink.b * 64) return kept.bitmap.Get();
    kept = {};
    if (!name.whole.layout) return nullptr;
    const float sigma = far_one ? (thin ? 12.0f : 16.0f) : (thin ? 3.8f : 5.4f), scale = far_one ? 0.25f : 0.5f;
    kept.pad = std::ceil(sigma * 3);
    const float w = std::min(name.whole.width, 3000.0f) + 2 * kept.pad, h = name.whole.height + 2 * kept.pad;
    const auto pixels = D2D1::SizeU(static_cast<UINT32>(std::ceil(w * scale)), static_cast<UINT32>(std::ceil(h * scale)));
    const auto size = D2D1::SizeF(static_cast<float>(pixels.width), static_cast<float>(pixels.height));
    ComPtr<ID2D1BitmapRenderTarget> sharp, out;
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1SolidColorBrush> pen;
    ComPtr<ID2D1Bitmap> words;
    ComPtr<ID2D1Effect> blur;
    if (FAILED(target_->CreateCompatibleRenderTarget(size, pixels, sharp.GetAddressOf())) || FAILED(target_->CreateCompatibleRenderTarget(size, pixels, out.GetAddressOf())) ||
        FAILED(out.As(&context)) || FAILED(sharp->CreateSolidColorBrush(D2D1::ColorF(ink.r, ink.g, ink.b, 1), pen.GetAddressOf())) ||
        FAILED(context->CreateEffect(CLSID_D2D1GaussianBlur, blur.GetAddressOf()))) return nullptr;
    sharp->BeginDraw();
    sharp->Clear(D2D1::ColorF(ink.r, ink.g, ink.b, 0));
    sharp->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    sharp->DrawTextLayout({kept.pad, kept.pad}, name.whole.layout.Get(), pen.Get());
    if (FAILED(sharp->EndDraw()) || FAILED(sharp->GetBitmap(words.GetAddressOf()))) return nullptr;
    blur->SetInput(0, words.Get());
    blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma * scale);
    blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
    out->BeginDraw();
    out->Clear(D2D1::ColorF(0, 0, 0, 0));
    context->DrawImage(blur.Get());
    if (FAILED(out->EndDraw()) || FAILED(out->GetBitmap(kept.bitmap.GetAddressOf()))) { kept = {}; return nullptr; }
    kept.target = target_.Get(); kept.ink = ink.r + ink.g * 8 + ink.b * 64; kept.width = size.width / scale; kept.height = size.height / scale;
    return kept.bitmap.Get();
}

void Renderer::drawShowcaseGround(D2D1_COLOR_F colour, D2D1_COLOR_F deep) {
    const float width = viewport_.width, height = viewport_.height;
    const auto page = D2D1::RectF(0, 0, width, height);
    const auto ground = context_->showcase_ground;
    const auto fill = [&](D2D1_COLOR_F c) { brush(c); target_->FillRectangle(page, solid_.Get()); };
    const auto along = [&](D2D1_POINT_2F from, D2D1_POINT_2F to, std::initializer_list<D2D1_GRADIENT_STOP> list) {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> gradient;
        const std::vector<D2D1_GRADIENT_STOP> all(list);
        if (SUCCEEDED(createStops(all.data(), static_cast<UINT32>(all.size()), stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), stops.Get(), gradient.GetAddressOf()))) target_->FillRectangle(page, gradient.Get());
    };
    const auto glow = [&](float x, float y, float rx, float ry, D2D1_COLOR_F c) {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> gradient;
        // Down to nothing along a curve, so no edge of it shows.
        D2D1_GRADIENT_STOP list[7];
        for (int i = 0; i < 7; ++i) { const float t = static_cast<float>(i) / 6; list[i] = {t, faded(c, (1 - smoothFade(t)) * (1 - t * 0.35f))}; }
        if (SUCCEEDED(createStops(list, 7, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({x, y}, {0, 0}, rx, ry), stops.Get(), gradient.GetAddressOf()))) target_->FillRectangle(page, gradient.Get());
    };
    if (ground == Ground::solid) { // Nothing but it; across, the box and its words on a band of it, the line on a paler page.
        const auto plain = showcasePlain();
        fill(plain);
        if (context_->showcase_across) {
            const showcase_layout::Layout layout{width, height, true};
            const bool pale = brightness(plain) > 0.45f;
            fill(pale ? mix(plain, D2D1::ColorF(0xFFFBF0), 0.55f) : mix(plain, D2D1::ColorF(0x000000), 0.30f));
            brush(plain);
            target_->FillRectangle(D2D1::RectF(0, layout.bandTop(), width, layout.bandFoot()), solid_.Get());
        }
        return;
    }
    if (ground == Ground::wallpaper || ground == Ground::game) {
        fill(D2D1::ColorF(0x0B0A0A));
        if (ground == Ground::game) drawBackground(); else drawWallpaperBackdrop(1);
        const auto dark = [](float alpha) { return D2D1::ColorF(0.031f, 0.028f, 0.028f, alpha); };
        along({0, 0}, {width, 0}, {{0, dark(0.30f)}, {0.42f, dark(0.42f)}, {1, dark(0.72f)}}); // Darker under the names.
    } else if (ground == Ground::night) {
        fill(D2D1::ColorF(0x0B0A0A));
        glow(width * 0.27f, height * 0.56f, width * 0.46f, height * 0.66f, faded(deep, 0.85f));
    } else if (ground == Ground::paper) {
        fill(D2D1::ColorF(0xE9DFCB));
        glow(width * 0.27f, height * 0.52f, width * 0.42f, height * 0.60f, D2D1::ColorF(0xFFF8E8, 0.9f));
    } else {
        fill(colour);
        along({width * 0.12f, height * 0.1f}, {width, height * 0.45f}, {{0, faded(deep, 0)}, {0.35f, faded(deep, 0.02f)}, {1, faded(deep, 0.66f)}});
    }
    // A grain, as of a print; it hides the steps of the gradients too.
    if (!showcase_grain_ || showcase_grain_target_ != target_.Get()) {
        constexpr uint32_t side = 256;
        std::vector<uint32_t> pixels(side * side);
        uint32_t seed = 0x9E3779B9;
        for (auto& pixel : pixels) {
            seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
            const int value = static_cast<int>(seed >> 24) - 128;
            const auto alpha = static_cast<uint32_t>(std::abs(value) / 4); // Up to an eighth.
            pixel = value > 0 ? alpha << 24 | alpha << 16 | alpha << 8 | alpha : alpha << 24;
        }
        ComPtr<ID2D1Bitmap> bitmap;
        showcase_grain_.Reset();
        const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (SUCCEEDED(gpu_bitmap::create(target_.Get(), D2D1::SizeU(side, side), pixels.data(), side * 4, properties, bitmap.GetAddressOf())))
            target_->CreateBitmapBrush(bitmap.Get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP), showcase_grain_.GetAddressOf());
        showcase_grain_target_ = target_.Get();
    }
    if (showcase_grain_) {
        showcase_grain_->SetTransform(D2D1::Matrix3x2F::Scale(1 / viewport_.scale, 1 / viewport_.scale)); // One grain a pixel.
        showcase_grain_->SetOpacity(ground == Ground::paper ? 0.62f : ground == Ground::colour ? 0.50f : 0.34f);
        target_->FillRectangle(page, showcase_grain_.Get());
    }
}

void Renderer::drawShowcase() {
    const showcase_layout::Layout layout{viewport_.width, viewport_.height, context_->showcase_across};
    const float u = layout.unit(), left = layout.titleLeft(), room = layout.titleWidth();
    const bool thin = context_->showcase_thin;
    const auto& cards = *cards_;
    const auto& card = cards[selected_];
    const auto& game = card.game;
    // The page's colour follows the box; while its cover is on the way the last one stays.
    const Cover* image = selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] : selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    if (image || !isGame(game)) showcase_wanted_ = pageColour(image && isGame(game) ? image->accent : D2D1::ColorF(0.30f, 0.36f, 0.46f));
    const float dt = std::clamp(elapsed_ - showcase_at_, 0.0f, 0.1f);
    const bool fresh = showcase_at_ < 0 || elapsed_ - showcase_at_ > 1;
    showcase_at_ = elapsed_;
    showcase_colour_ = fresh ? showcase_wanted_ : mix(showcase_colour_, showcase_wanted_, 1 - std::exp(-dt * 7));
    if (std::abs(showcase_colour_.r - showcase_wanted_.r) + std::abs(showcase_colour_.g - showcase_wanted_.g) + std::abs(showcase_colour_.b - showcase_wanted_.b) > 0.004f) ui_animating_ = true;
    else showcase_colour_ = showcase_wanted_;
    const auto deep = D2D1::ColorF(showcase_colour_.r * 0.50f, showcase_colour_.g * 0.44f, showcase_colour_.b * 0.44f);
    const auto look = lookOf(context_->showcase_ground, deep, showcasePlain());
    {
        const OwnColours own(*this);
        drawShowcaseGround(showcase_colour_, deep);
        beginScreenForeground();
        const float glide = std::clamp(context_->showcase_glide, 0.0f, static_cast<float>(cards.size() - 1));
        showcase_rows_.clear();
        const auto nameOf = [&](size_t i) -> ShowcaseName& { return showcaseName(thin ? unicode_text::lower(cards[i].game.name.get()) : std::wstring(cards[i].game.name.get()), thin, room / u); };
        const auto high = [&](const ShowcaseName& name) { return static_cast<float>(name.lines.size()) * name.size * base * (thin ? 1.0f : 0.93f) * u; };
        const auto under = static_cast<size_t>(glide);
        const float whole = std::lerp(high(nameOf(under)), high(nameOf(std::min(under + 1, cards.size() - 1))), glide - std::floor(glide));
        const float top = layout.middle() - whole * 0.5f, facts = top + whole + 34 * u, foot = facts + (32 + 34 + 72) * u;
        D2D1_MATRIX_3X2_F at{}; target_->GetTransform(&at);
        const float beside = look.dim * (thin ? 1.5f : 1.0f), beyond = look.dim * (thin ? 0.8f : 0.45f);
        const auto place = [&](float d) { return d < 0 ? top - 138 * u + (d + 1) * 98 * u : foot + 48 * u + (d - 1) * 118 * u; }; // The top of the name d places away.
        const size_t first = static_cast<size_t>(std::max(0.0f, std::floor(glide - showcase_layout::reach))), last = std::min(cards.size() - 1, static_cast<size_t>(std::ceil(glide + showcase_layout::reach)));
        if (layout.across) drawShowcaseLine(layout, look.ink, glide);
        const bool timeline = context_->showcase_timeline && !layout.across;
        std::vector<ShowcaseStop> stops; // The line's dots, from the top.
        const auto middleOf = [&](float d, float tall) { return std::lerp(place(std::abs(d) < 1 ? (d < 0 ? -1.0f : 1.0f) : d) + tall * 0.5f, layout.middle(), smoothFade(std::clamp(1 - std::abs(d), 0.0f, 1.0f))); };
        for (size_t i = first; i <= last; ++i) {
            const float d = static_cast<float>(i) - glide, away = std::abs(d);
            const float alpha = cards[i].opacity * std::clamp(showcase_layout::reach - away, 0.0f, 1.0f);
            if (alpha < 0.004f) continue;
            auto& name = nameOf(i);
            const float open = std::clamp(1 - away, 0.0f, 1.0f), sharp = smoothFade(std::clamp(open * 1.9f - 0.9f, 0.0f, 1.0f)), soft = 1 - smoothFade(std::clamp(open * 1.7f, 0.0f, 1.0f));
            if (layout.across && away >= 1) continue; // The others are on the line.
            const float aside = layout.across ? d * 90 * u : 0;
            const float y = layout.across ? layout.middle() - high(name) * 0.5f : std::lerp(place(away < 1 ? (d < 0 ? -1.0f : 1.0f) : d), layout.middle() - high(name) * 0.5f, smoothFade(open));
            if (sharp > 0.004f) {
                const float size = name.size * u, line = size * base * (thin ? 1.0f : 0.93f);
                brush(faded(look.ink, alpha * sharp));
                for (size_t n = 0; n < name.lines.size(); ++n) {
                    const auto& one = name.lines[n];
                    if (!one.layout) continue;
                    target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(left + aside, y + static_cast<float>(n) * line + (line - one.height * size) * 0.5f) * at);
                    target_->DrawTextLayout({0, 0}, one.layout.Get(), solid_.Get());
                }
                target_->SetTransform(at);
            }
            if (!layout.across && soft > 0.004f && name.whole.width > 1) {
                const float outer = std::clamp(away - 1, 0.0f, 1.0f);
                const float size = std::min(std::lerp(0.92f, 0.66f, outer) * u, room / name.whole.width);
                const auto draw = [&](bool far_one, float opacity) {
                    if (opacity < 0.004f) return;
                    if (auto* blur = showcaseBlur(name, far_one, look.ink, thin)) {
                        const auto& kept = name.blurs[far_one ? 1 : 0];
                        const float x = left - kept.pad * size, t = y - kept.pad * size;
                        target_->DrawBitmap(blur, D2D1::RectF(x, t, x + kept.width * size, t + kept.height * size), opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    } else { // No blur on this target: the name itself, paler.
                        brush(faded(look.ink, opacity * 0.6f));
                        target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(left, y) * at);
                        target_->DrawTextLayout({0, 0}, name.whole.layout.Get(), solid_.Get());
                        target_->SetTransform(at);
                    }
                };
                draw(false, alpha * soft * beside * (1 - outer)); draw(true, alpha * soft * std::lerp(beside, beyond, outer) * outer);
            }
            const float tall = i == selected_ ? high(name) : name.whole.height * std::min(0.92f * u, room / std::max(1.0f, name.whole.width));
            if (!layout.across || i == selected_) showcase_rows_.emplace_back(i, D2D1::RectF(left, y, left + room, y + tall));
            if (timeline) {
                const auto dated = std::find_if(context_->showcase_dates.begin(), context_->showcase_dates.end(), [&](const auto& one) { return one.first == i; });
                stops.push_back({middleOf(d, name.whole.height * std::min(0.92f * u, room / std::max(1.0f, name.whole.width))), alpha * std::lerp(0.55f, 1.0f, open), open, false, dated == context_->showcase_dates.end() ? std::wstring{} : dated->second});
            }
        }
        if (timeline) {
            if (!context_->showcase_origin.empty()) { // The console the row's games are for, a step before the first (or after the last).
                const float d = (context_->showcase_origin_last ? static_cast<float>(cards.size()) : -1.0f) - glide, alpha = std::clamp(showcase_layout::reach - std::abs(d), 0.0f, 1.0f);
                if (alpha > 0.004f) stops.insert(context_->showcase_origin_last ? stops.end() : stops.begin(), {middleOf(d, 60 * u), alpha * 0.8f, 0, true, context_->showcase_origin_date});
            }
            drawShowcaseTimeline(layout, look.ink, stops);
        }
        // What the game is and what to do with it.
        const float told = card.opacity * smoothFade(detail_) * smoothFade(std::clamp(1 - std::abs(static_cast<float>(selected_) - glide) * 2, 0.0f, 1.0f));
        if (told > 0.004f) {
            textLine(context_->showcase_facts, left + 3 * u, facts + 16 * u, room, sidebar_font_.Get(), faded(look.ink, 0.78f * told));
            const float y = facts + (32 + 34) * u, h = 72 * u;
            const float wide = std::max(250 * u, std::ceil(textAdvance(context_->showcase_action, psfive_button_font_.Get())) + 84 * u);
            showcase_actions_[0] = D2D1::RectF(left, y, left + wide, y + h);
            showcase_actions_[1] = D2D1::RectF(left + wide + 16 * u, y, left + wide + 16 * u + h, y + h);
            const int count = isGame(game) ? 2 : 1;
            for (int i = 0; i < count; ++i) {
                const auto& r = showcase_actions_[static_cast<size_t>(i)];
                const bool on = context_->showcase_focus == i;
                brush(faded(on ? look.ink : look.soft, told));
                target_->FillRoundedRectangle(pill(r), solid_.Get());
                const auto ink = faded(on ? look.on : look.ink, told);
                if (i == 0) textLine(context_->showcase_action, r.left, (r.top + r.bottom) * 0.5f, r.right - r.left, psfive_button_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                else {
                    brush(ink);
                    for (int dot = -1; dot <= 1; ++dot)
                        target_->FillEllipse(D2D1::Ellipse({(r.left + r.right) * 0.5f + static_cast<float>(dot) * 11 * u, (r.top + r.bottom) * 0.5f}, 3.4f * u, 3.4f * u), solid_.Get());
                    if (context_->showcase_hold && !on) { // Left and Right change the game here: the pad's way to the menu, beside it.
                        const bool light = std::exchange(light_, showcaseDarkInk());
                        const InputHint hold{HintButton::accept, tr(L"Przytrzymaj"), {}};
                        const float cy = (r.top + r.bottom) * 0.5f, x = r.right + 16 * u;
                        const float wide_glyph = [&] { const OwnColours page(*this, false); return drawHintGlyph(hold, x, cy, 0.9f * told); }(); // The page's ink, as the hints at its foot.
                        light_ = light;
                        textLine(hold.label, x + wide_glyph + 8 * u, cy, 200 * u, settings_body_font_.Get(), faded(look.ink, 0.62f * told));
                    }
                }
            }
            if (count == 1) showcase_actions_[1] = {};
        } else showcase_actions_ = {};
        if (const float launch = smoothFade(context_->launch_progress); launch > 0.001f) { // Everything but the box steps back.
            brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
            target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
        }
        const float shown = card.opacity * smoothFade(detail_);
        if (isGame(game)) drawFocusedBox(card, shown, true, &layout);
        else { // A tile of the home: the store's or the console's logo, or its sign.
            const float cx = layout.titleLeft() * 0.5f, cy = layout.middle(), side = 330 * u;
            Cover* logo = selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
            if (context_->showcase_console || context_->showcase_console_due) {
                if (context_->showcase_console) {
                    const auto r = layout.console();
                    drawConsole(context_->showcase_console, D2D1::RectF(r.left, r.top, r.right, r.bottom), context_->big_box && context_->big_box->key == gameKey(game) ? *context_->big_box : big_box::State{}, shown);
                }
            } else if (logoTile(game) && logo) {
                const auto pixels = logo->bitmap->GetPixelSize();
                const auto source = logo->has_ink_bounds ? logo->ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
                const float w = source.right - source.left, h = source.bottom - source.top;
                if (w > 0 && h > 0) {
                    const float k = std::min(side * 1.5f / w, side * 0.7f / h);
                    const auto to = D2D1::RectF(cx - w * k * 0.5f, cy - h * k * 0.5f, cx + w * k * 0.5f, cy + h * k * 0.5f);
                    if (showcaseDarkInk() && logo->has_ink_bounds) { // A white mark on a pale page: in the page's ink.
                        const auto mode = target_->GetAntialiasMode();
                        target_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
                        brush(faded(look.ink, shown * reveal(*logo)));
                        target_->FillOpacityMask(logo->bitmap.Get(), solid_.Get(), D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &to, &source);
                        target_->SetAntialiasMode(mode);
                    } else target_->DrawBitmap(logo->bitmap.Get(), to, shown * reveal(*logo), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
                }
            } else if (game.kind == GameKind::all || game.kind == GameKind::category) {
                const float cell = side * 0.30f, gap = cell * 0.26f;
                brush(faded(look.ink, 0.92f * shown));
                for (int tile = 0; tile < 4; ++tile) {
                    const float x = tile % 2 ? cx + gap * 0.5f : cx - gap * 0.5f - cell, y = tile / 2 ? cy + gap * 0.5f : cy - gap * 0.5f - cell;
                    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + cell, y + cell), cell * 0.16f, cell * 0.16f), solid_.Get());
                }
            } else if (logoTile(game)) { // No logo of its own (Gacha), or not here yet: its mark.
                const auto key = game.kind == GameKind::platform ? brand_icons::consoleKey(game.platform) : brand_icons::sourceKey(game.source);
                if (!desktopBrand(key, cx, cy, side * 0.72f, faded(look.ink, 0.92f * shown))) drawXmbTileIcon(card, selected_, cx - side * 0.5f, cy - side * 0.5f, side, shown, look.ink);
            } else drawXmbTileIcon(card, selected_, cx - side * 0.5f, cy - side * 0.5f, side, shown, look.ink);
        }
    }
}

// Across: a line at the foot with a tick for every card, over each its name and date; the focused one's in full, on a bar.
void Renderer::drawShowcaseLine(const showcase_layout::Layout& layout, D2D1_COLOR_F ink, float glide) {
    const float u = layout.unit(), y = layout.line(), pitch = layout.pitch();
    brush(faded(ink, 0.20f));
    target_->FillRectangle(D2D1::RectF(0, y - 0.75f * u, viewport_.width, y + 0.75f * u), solid_.Get());
    const auto& cards = *cards_;
    const int around = static_cast<int>(std::ceil(viewport_.width * 0.5f / pitch)) + 1, middle = static_cast<int>(std::lround(glide));
    for (int i = std::max(0, middle - around); i <= std::min(static_cast<int>(cards.size()) - 1, middle + around); ++i) {
        const float x = layout.stop(static_cast<float>(i) - glide), near_one = smoothFade(std::clamp(1 - std::abs(static_cast<float>(i) - glide), 0.0f, 1.0f));
        const float opacity = cards[static_cast<size_t>(i)].opacity, words = std::lerp(0.52f, 1.0f, near_one) * opacity, room = pitch - 34 * u;
        brush(faded(ink, 0.35f * opacity));
        target_->FillRectangle(D2D1::RectF(x - 0.75f * u, y - 5 * u, x + 0.75f * u, y + 5 * u), solid_.Get());
        std::wstring name = cards[static_cast<size_t>(i)].game.name.get();
        if (context_->showcase_thin) name = unicode_text::lower(name);
        const auto dated = std::find_if(context_->showcase_dates.begin(), context_->showcase_dates.end(), [&](const auto& one) { return one.first == static_cast<size_t>(i); });
        const bool date = dated != context_->showcase_dates.end();
        textLine(name, x - room * 0.5f, y - (date ? 66 : 34) * u, room, near_one > 0.5f ? button_font_.Get() : settings_body_font_.Get(), faded(ink, words), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (date) textLine(dated->second, x - room * 0.5f, y - 34 * u, room, toast_sub_font_.Get(), faded(ink, words * 0.72f), DWRITE_TEXT_ALIGNMENT_CENTER);
        showcase_rows_.emplace_back(static_cast<size_t>(i), D2D1::RectF(x - pitch * 0.5f, y - 90 * u, x + pitch * 0.5f, y + 14 * u));
    }
    if (!context_->showcase_origin.empty()) {
        const float x = layout.stop((context_->showcase_origin_last ? static_cast<float>(cards.size()) : -1.0f) - glide), room = pitch - 34 * u;
        if (x > -pitch && x < viewport_.width + pitch) {
            brush(faded(ink, 0.75f));
            target_->DrawEllipse(D2D1::Ellipse({x, y}, 5.5f * u, 5.5f * u), solid_.Get(), 2 * u);
            textLine(context_->showcase_origin, x - room * 0.5f, y - 66 * u, room, settings_body_font_.Get(), faded(ink, 0.62f), DWRITE_TEXT_ALIGNMENT_CENTER);
            textLine(context_->showcase_origin_date, x - room * 0.5f, y - 34 * u, room, toast_sub_font_.Get(), faded(ink, 0.45f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    const float half = 62 * u, at = layout.stop(std::round(glide) - glide) * 0.35f + viewport_.width * 0.5f * 0.65f;
    brush(faded(context_->showcase_ground == Ground::solid ? mix(ink, D2D1::ColorF(0x4E9A86), 0.72f) : ink, 1));
    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(at - half, y - 2.4f * u, at + half, y + 2.4f * u), 2.4f * u, 2.4f * u), solid_.Get());
}

// Down beside the names: a thin line with a dot for each and its year; the row's console is a ring, its name beside it.
void Renderer::drawShowcaseTimeline(const showcase_layout::Layout& layout, D2D1_COLOR_F ink, const std::vector<ShowcaseStop>& stops) {
    const float u = layout.unit(), x = layout.titleLeft() - 30 * u;
    const auto line = [&](float from, float to, float a, float b) { // Fading from one opacity to the other.
        if (to - from < 1) return;
        const D2D1_GRADIENT_STOP list[2]{{0, faded(ink, a * 0.42f)}, {1, faded(ink, b * 0.42f)}};
        ComPtr<ID2D1GradientStopCollection> colours;
        ComPtr<ID2D1LinearGradientBrush> gradient;
        if (SUCCEEDED(createStops(list, 2, colours.GetAddressOf())) && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({x, from}, {x, to}), colours.Get(), gradient.GetAddressOf())))
            target_->FillRectangle(D2D1::RectF(x - 0.75f * u, from, x + 0.75f * u, to), gradient.Get());
    };
    const auto radius = [&](const ShowcaseStop& stop) { return (stop.origin ? 5.5f : 3.4f + 2.6f * smoothFade(stop.focus)) * u; };
    for (size_t i = 0; i < stops.size(); ++i) {
        const auto& stop = stops[i];
        const float r = radius(stop), gap = r + 5 * u;
        if (i + 1 < stops.size()) line(stop.y + gap, stops[i + 1].y - radius(stops[i + 1]) - 5 * u, stop.alpha, stops[i + 1].alpha);
        const D2D1_ELLIPSE dot = D2D1::Ellipse({x, stop.y}, r, r);
        brush(faded(ink, stop.alpha));
        if (stop.origin) target_->DrawEllipse(dot, solid_.Get(), 2 * u); else target_->FillEllipse(dot, solid_.Get());
        if (stop.origin) textLine(context_->showcase_origin + (stop.date.empty() ? L"" : L"  ·  " + stop.date), layout.titleLeft() + 3 * u, stop.y, layout.titleWidth(), sidebar_font_.Get(), faded(ink, stop.alpha * 0.85f));
        else if (!stop.date.empty()) textLine(stop.date, x - 82 * u, stop.y, 70 * u, toast_sub_font_.Get(), faded(ink, stop.alpha * std::lerp(0.75f, 1.0f, stop.focus)), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    // On past what is seen, to nothing.
    const auto more = [&](bool up) {
        const auto& end = up ? stops.front() : stops.back();
        const float gap = radius(end) + 5 * u;
        if (up) line(end.y - gap - 60 * u, end.y - gap, 0, end.alpha); else line(end.y + gap, end.y + gap + 60 * u, end.alpha, 0);
    };
    if (stops.empty()) return;
    if (!(stops.front().origin || (context_->showcase_origin_last || context_->showcase_origin.empty()) && !showcase_rows_.empty() && showcase_rows_.front().first == 0)) more(true);
    if (!(stops.back().origin || (!context_->showcase_origin_last || context_->showcase_origin.empty()) && !showcase_rows_.empty() && showcase_rows_.back().first + 1 == cards_->size())) more(false);
}

// A console in its square, over its shadow: its model as it is turned, else its picture.
void Renderer::drawConsole(const console_model::Exhibit& console, D2D1_RECT_F r, const big_box::State& state, float alpha) {
    if (r.right - r.left < 8) return;
    auto& kept = console_;
    const bool fresh = !(kept.of == console);
    if (fresh) { kept = {}; kept.of = console; }
    ID2D1Bitmap* bitmap = nullptr;
#ifdef _WIN32
    if (ComPtr<ID2D1DeviceContext> context; console.model && SUCCEEDED(target_.As(&context))) {
        const console_model::View view{static_cast<int>(std::lround((r.right - r.left) * viewport_.scale)), -state.shownYaw(), console_model::rest_pitch - state.shownPitch(), 1.0f};
        bitmap = console3d_.render(device3d(), context.Get(), console.model, view);
        if (fresh || !(kept.view == view)) { kept.outline = console_model::outline(*console.model, view); kept.view = view; }
    }
#endif
    if (!bitmap && console.picture && !kept.bitmap) {
        const auto image = decodeImage(wic_.Get(), *console.picture, {});
        if (!image.valid() || image.pixels.empty()) return;
        gpu_bitmap::create(target_.Get(), D2D1::SizeU(image.width, image.height), image.pixels.data(), image.width * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), kept.bitmap.GetAddressOf());
        auto& foot = kept.outline = {1, 0, 0};
        const auto covered = [&](uint32_t x, uint32_t y) { return image.pixels[(static_cast<size_t>(y) * image.width + x) * 4 + 3] >= 128; };
        const auto across = [&](uint32_t x) { return static_cast<float>(x) / static_cast<float>(image.width); };
        for (uint32_t y = image.height; y-- > 0;)
            for (uint32_t x = 0; x < image.width; ++x) {
                if (!covered(x, y)) continue;
                if (foot.foot <= 0) foot.foot = static_cast<float>(y + 1) / static_cast<float>(image.height);
                if (static_cast<float>(y) / static_cast<float>(image.height) > foot.foot - 0.2f) { foot.left = std::min(foot.left, across(x)); foot.right = std::max(foot.right, across(x)); }
            }
    }
    if (!bitmap) bitmap = kept.bitmap.Get();
    if (!bitmap || alpha < 0.003f) return; // Made before it is seen: the first frame of its entrance does not wait for it.
    const float side = r.right - r.left;
    const auto& foot = kept.outline;
    if (foot.right > foot.left) softEllipse({r.left + side * (foot.left + foot.right) * 0.5f, r.top + side * (foot.foot - 0.035f)}, side * (foot.right - foot.left) * 0.60f, side * 0.07f, 0.34f * alpha, 0.30f);
    target_->DrawBitmap(bitmap, r, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void Renderer::drawShowcaseOption(settings_ui::Id id, int index, D2D1_RECT_F r, D2D1_COLOR_F ink, D2D1_COLOR_F soft) {
    using settings_ui::Id;
    const float w = r.right - r.left, h = r.bottom - r.top, cy = (r.top + r.bottom) * 0.5f;
    const auto bar = [&](float x0, float y, float x1, float thick, D2D1_COLOR_F c) { brush(c); target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0, y - thick * 0.5f, x1, y + thick * 0.5f), thick * 0.5f, thick * 0.5f), solid_.Get()); };
    if (id == Id::showcase_letters) {
        auto words = showcaseLine(index == 0 ? L"aa" : L"Aa", index == 0);
        if (!words.layout) return;
        D2D1_MATRIX_3X2_F at{}; target_->GetTransform(&at);
        const float k = h * 1.05f / words.height;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation((r.left + r.right - words.width * k) * 0.5f, cy - words.height * k * 0.5f) * at);
        brush(ink); target_->DrawTextLayout({0, 0}, words.layout.Get(), solid_.Get());
        target_->SetTransform(at);
    } else if (id == Id::showcase_order) { // Years along the line; the rows' own order has none.
        static constexpr const wchar_t* years[3][3]{{L"", L"", L""}, {L"1989", L"2004", L"2026"}, {L"2026", L"2004", L"1989"}};
        const float y = cy + (index ? h * 0.24f : 0);
        bar(r.left, y, r.right, 1.4f, soft);
        for (int i = 0; i < 3; ++i) {
            const float x = r.left + w * (0.13f + 0.30f * static_cast<float>(i));
            brush(i == 0 ? ink : soft); target_->FillEllipse(D2D1::Ellipse({x, y}, 3.6f, 3.6f), solid_.Get());
            if (index) textLine(years[std::clamp(index, 0, 2)][i], x - w * 0.17f, y - 15, w * 0.34f, toast_sub_font_.Get(), i == 0 ? ink : soft, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    } else { // A small page: the box, its name, and the other names under it or along the foot.
        const bool across = id == Id::showcase_across && index == 1;
        const bool page = id == Id::showcase_ground;
        const auto of = static_cast<Ground>(std::clamp(index, 0, 5));
        const float side = std::min(w, h * 1.78f), left = (r.left + r.right - side) * 0.5f, right = left + side;
        if (page) {
            const auto frame = D2D1::RoundedRect(D2D1::RectF(left, r.top, right, r.bottom), 5, 5);
            const auto fill = of == Ground::night ? D2D1::ColorF(0x0B0A0A) : of == Ground::colour ? D2D1::ColorF(0x8A4B3C) : of == Ground::paper ? D2D1::ColorF(0xE9DFCB) :
                              of == Ground::wallpaper ? D2D1::ColorF(0x2F4B66) : of == Ground::game ? D2D1::ColorF(0x3A5A46) : D2D1::ColorF(0xDDE4DC);
            brush(fill); target_->FillRoundedRectangle(frame, solid_.Get());
            if (of == Ground::wallpaper || of == Ground::game) { // A picture: hills or a sun.
                brush(gray(1, 0.35f)); target_->FillEllipse(D2D1::Ellipse({right - side * 0.2f, r.top + h * 0.3f}, h * 0.12f, h * 0.12f), solid_.Get());
                target_->PushAxisAlignedClip(D2D1::RectF(left + 1, r.top, right - 1, r.bottom - 1), D2D1_ANTIALIAS_MODE_ALIASED);
                brush(gray(0, 0.30f)); target_->FillEllipse(D2D1::Ellipse({right - side * 0.15f, r.bottom + h * 0.15f}, side * 0.5f, h * 0.45f), solid_.Get());
                target_->PopAxisAlignedClip();
            }
            brush(gray(1, 0.16f)); target_->DrawRoundedRectangle(frame, solid_.Get(), 1);
        }
        const bool dark = page && (of == Ground::paper || of == Ground::solid);
        const auto pen = page ? (dark ? D2D1::ColorF(0x1D1A17, 0.85f) : D2D1::ColorF(0xFFF6E8, 0.92f)) : ink;
        const auto pale = page ? faded(pen, 0.4f) : soft;
        const float foot = across ? r.bottom - h * 0.36f : r.bottom - h * 0.14f, top = r.top + h * (across ? 0.0f : 0.14f), x = left + side * 0.10f;
        brush(pen); target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, top, x + (foot - top) * 0.72f, foot), 2, 2), solid_.Get());
        const float text = left + side * 0.48f, middle = (top + foot) * 0.5f;
        bar(text, middle, right - side * 0.08f, 5, pen);
        if (across) {
            bar(left, r.bottom - 5, right, 1.4f, pale);
            for (int i = 0; i < 4; ++i) { const float at = left + side * (0.14f + 0.24f * static_cast<float>(i)); bar(at - side * 0.06f, r.bottom - 12, at + side * 0.06f, 3, i == 1 ? pen : pale); }
        } else {
            bar(text, middle - h * 0.26f, right - side * 0.2f, 3.4f, pale); bar(text, middle + h * 0.26f, right - side * 0.16f, 3.4f, pale);
        }
    }
}

int Renderer::showcaseRowAt(float x, float y) const {
    for (const auto& [index, r] : showcase_rows_) if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return static_cast<int>(index);
    return -1;
}

int Renderer::showcaseActionAt(float x, float y) const {
    for (int i = 0; i < 2; ++i) if (const auto& r = showcase_actions_[static_cast<size_t>(i)]; r.right > r.left && x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    return -1;
}

std::optional<settings_ui::Rect> Renderer::showcaseActionRect(int action) const {
    const auto& r = showcase_actions_[static_cast<size_t>(std::clamp(action, 0, 1))];
    if (r.right <= r.left) return std::nullopt;
    return settings_ui::Rect{r.left, r.top, r.right, r.bottom};
}
