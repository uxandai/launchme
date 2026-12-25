// Gablota (showcase_layout.hpp): the page's ground, the names, Graj and "…"; the box and what lay in it are Big Box's
// (big_box_renderer.cpp). The page has colours of its own, in the light interface too; what stands over it (the tabs, the
// clock, the hints) is drawn light or dark after it (showcaseChrome).
#include "renderer.hpp"
#include "renderer_internal.hpp"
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
Look lookOf(Ground ground, D2D1_COLOR_F deep) {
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
    return context_ && context_->showcase && context_->showcase_ground == Ground::paper;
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
        if (SUCCEEDED(target_->CreateBitmap(D2D1::SizeU(side, side), pixels.data(), side * 4, properties, bitmap.GetAddressOf())))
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
    const showcase_layout::Layout layout{viewport_.width, viewport_.height};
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
    const auto look = lookOf(context_->showcase_ground, deep);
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
        for (size_t i = first; i <= last; ++i) {
            const float d = static_cast<float>(i) - glide, away = std::abs(d);
            const float alpha = cards[i].opacity * std::clamp(showcase_layout::reach - away, 0.0f, 1.0f);
            if (alpha < 0.004f) continue;
            auto& name = nameOf(i);
            const float open = std::clamp(1 - away, 0.0f, 1.0f), sharp = smoothFade(std::clamp(open * 1.9f - 0.9f, 0.0f, 1.0f)), soft = 1 - smoothFade(std::clamp(open * 1.7f, 0.0f, 1.0f));
            const float y = std::lerp(place(away < 1 ? (d < 0 ? -1.0f : 1.0f) : d), layout.middle() - high(name) * 0.5f, smoothFade(open));
            if (sharp > 0.004f) {
                const float size = name.size * u, line = size * base * (thin ? 1.0f : 0.93f);
                brush(faded(look.ink, alpha * sharp));
                for (size_t n = 0; n < name.lines.size(); ++n) {
                    const auto& one = name.lines[n];
                    if (!one.layout) continue;
                    target_->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Translation(left, y + static_cast<float>(n) * line + (line - one.height * size) * 0.5f) * at);
                    target_->DrawTextLayout({0, 0}, one.layout.Get(), solid_.Get());
                }
                target_->SetTransform(at);
            }
            if (soft > 0.004f && name.whole.width > 1) {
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
            showcase_rows_.emplace_back(i, D2D1::RectF(left, y, left + room, y + tall));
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
                target_->FillRoundedRectangle(D2D1::RoundedRect(r, h * 0.5f, h * 0.5f), solid_.Get());
                const auto ink = faded(on ? look.on : look.ink, told);
                if (i == 0) textLine(context_->showcase_action, r.left, (r.top + r.bottom) * 0.5f, r.right - r.left, psfive_button_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                else {
                    brush(ink);
                    for (int dot = -1; dot <= 1; ++dot)
                        target_->FillEllipse(D2D1::Ellipse({(r.left + r.right) * 0.5f + static_cast<float>(dot) * 11 * u, (r.top + r.bottom) * 0.5f}, 3.4f * u, 3.4f * u), solid_.Get());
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
            if (logoTile(game) && logo) {
                const auto pixels = logo->bitmap->GetPixelSize();
                const auto source = logo->has_ink_bounds ? logo->ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
                const float w = source.right - source.left, h = source.bottom - source.top;
                if (w > 0 && h > 0) {
                    const float k = std::min(side * 1.5f / w, side * 0.7f / h);
                    target_->DrawBitmap(logo->bitmap.Get(), D2D1::RectF(cx - w * k * 0.5f, cy - h * k * 0.5f, cx + w * k * 0.5f, cy + h * k * 0.5f), shown * reveal(*logo), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
                }
            } else if (game.kind == GameKind::all || game.kind == GameKind::category) {
                const float cell = side * 0.30f, gap = cell * 0.26f;
                brush(faded(look.ink, 0.92f * shown));
                for (int tile = 0; tile < 4; ++tile) {
                    const float x = tile % 2 ? cx + gap * 0.5f : cx - gap * 0.5f - cell, y = tile / 2 ? cy + gap * 0.5f : cy - gap * 0.5f - cell;
                    target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + cell, y + cell), cell * 0.16f, cell * 0.16f), solid_.Get());
                }
            } else drawXmbTileIcon(card, selected_, cx - side * 0.5f, cy - side * 0.5f, side, shown);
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
