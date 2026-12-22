// Retro home layout (src/ui/retro_layout.hpp, src/app/retro.cpp): an old computer's screen. Everything
// is square: thick frames, a pixel font (Press Start 2P, Renderer::loadLocalFonts), cursors and arrows
// built from "pixels", the poster redrawn tiny and enlarged without smoothing.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "retro_layout.hpp"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

namespace {
D2D1_COLOR_F rgb(uint32_t value, float alpha = 1) {
    return D2D1::ColorF(((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, (value & 255) / 255.0f, alpha);
}
float luma(uint32_t value) { return 0.299f * ((value >> 16) & 255) + 0.587f * ((value >> 8) & 255) + 0.114f * (value & 255); }
}

// 0: a list row (24 px), 1: tiny (16 px), 2: the header (24 px), 3: large (40 px). The pixel font is
// drawn at multiples of its 8 px grid; without its file, the interface's font in bold.
IDWriteTextFormat* Renderer::retroFont(int which) {
    constexpr float sizes[]{24, 16, 24, 40};
    which = std::clamp(which, 0, 3);
    auto& format = retro_fonts_[static_cast<size_t>(which)];
    if (format) return format.Get();
    const float size = sizes[which] * (handheld_ ? 0.8f : 1.0f);
    if (!pixel_fonts_ || FAILED(dwrite_->CreateTextFormat(L"Press Start 2P", pixel_fonts_.Get(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                          DWRITE_FONT_STRETCH_NORMAL, size, L"pl-PL", format.GetAddressOf()))) {
        format.Reset();
        if (!font(format, size * 1.1f, DWRITE_FONT_WEIGHT_BOLD)) return menu_font_.Get();
        return format.Get();
    }
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> sign;
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(format.Get(), sign.GetAddressOf()))) format->SetTrimming(&trimming, sign.Get());
    return format.Get();
}

// The poster tiny_width pixels wide (made once per bitmap and theme); a one-colour theme's display
// shows it in two of its tones, from the darker to the lighter.
ID2D1Bitmap* Renderer::retroPoster(Cover& image, int theme_index) {
    if (!image.bitmap) return nullptr;
    if (retro_pixel_ && retro_pixel_source_ == image.bitmap && retro_pixel_theme_ == theme_index) return retro_pixel_.Get();
    retro_pixel_.Reset(); retro_pixel_source_.Reset();
    const auto size = image.bitmap->GetSize();
    if (size.width < 1 || size.height < 1) return nullptr;
    const float w = retro_layout::tiny_width, h = std::max(2.0f, std::round(w * size.height / size.width));
    const auto pixels = D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h));
    const auto destination = D2D1::RectF(0, 0, w, h);
    ComPtr<ID2D1BitmapRenderTarget> surface;
    if (FAILED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(w, h), pixels, surface.GetAddressOf()))) return nullptr;
    surface->BeginDraw();
    surface->Clear(D2D1::ColorF(0, 0, 0, 0));
    ComPtr<ID2D1DeviceContext> context;
    if (SUCCEEDED(surface.As(&context)))
        context->DrawBitmap(image.bitmap.Get(), &destination, 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, nullptr, nullptr);
    else surface->DrawBitmap(image.bitmap.Get(), destination, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    ComPtr<ID2D1Bitmap> tiny;
    if (FAILED(surface->EndDraw()) || FAILED(surface->GetBitmap(tiny.GetAddressOf()))) return nullptr;
    const auto& theme = retro_layout::theme(theme_index);
    if (theme.mono) {
        const uint32_t dark = luma(theme.screen) < luma(theme.ink) ? theme.screen : theme.ink;
        const uint32_t light = dark == theme.screen ? theme.ink : theme.screen;
        const auto from = rgb(dark), to = rgb(light);
        // Brightness (a little more contrast) mapped from the darker tone to the lighter one.
        const float k = 1.2f;
        const float dr = (to.r - from.r) * k, dg = (to.g - from.g) * k, db = (to.b - from.b) * k;
        const float lift = -0.1f;
        ComPtr<ID2D1BitmapRenderTarget> tinted;
        ComPtr<ID2D1DeviceContext> tinted_context;
        ComPtr<ID2D1Effect> matrix;
        if (SUCCEEDED(target_->CreateCompatibleRenderTarget(D2D1::SizeF(w, h), pixels, tinted.GetAddressOf())) &&
            SUCCEEDED(tinted.As(&tinted_context)) && SUCCEEDED(tinted_context->CreateEffect(CLSID_D2D1ColorMatrix, matrix.GetAddressOf()))) {
            matrix->SetInput(0, tiny.Get());
            const D2D1_MATRIX_5X4_F values{0.299f * dr, 0.299f * dg, 0.299f * db, 0,
                                                 0.587f * dr, 0.587f * dg, 0.587f * db, 0,
                                                 0.114f * dr, 0.114f * dg, 0.114f * db, 0,
                                                 0, 0, 0, 1,
                                                 from.r + lift * dr, from.g + lift * dg, from.b + lift * db, 0};
            matrix->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, values);
            matrix->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE);
            tinted->BeginDraw();
            tinted->Clear(D2D1::ColorF(0, 0, 0, 0));
            tinted_context->DrawImage(matrix.Get());
            ComPtr<ID2D1Bitmap> result;
            if (SUCCEEDED(tinted->EndDraw()) && SUCCEEDED(tinted->GetBitmap(result.GetAddressOf()))) tiny = result;
        }
    }
    retro_pixel_ = tiny;
    retro_pixel_source_ = image.bitmap;
    retro_pixel_theme_ = theme_index;
    return retro_pixel_.Get();
}

void Renderer::drawRetro() {
    const OwnColours own(*this);
    if (!context_->retro_view) return;
    const auto& v = *context_->retro_view;
    const auto& t = retro_layout::theme(v.theme);
    const float width = viewport_.width, height = viewport_.height;
    constexpr float px = retro_layout::pixel;
    const auto fill = [&](float left, float top, float right, float bottom, D2D1_COLOR_F ink) {
        brush(ink);
        target_->FillRectangle(D2D1::RectF(left, top, right, bottom), solid_.Get());
    };
    const auto box = [&](float left, float top, float right, float bottom, D2D1_COLOR_F ink, float stroke) {
        fill(left, top, right, top + stroke, ink);
        fill(left, bottom - stroke, right, bottom, ink);
        fill(left, top + stroke, left + stroke, bottom - stroke, ink);
        fill(right - stroke, top + stroke, right, bottom - stroke, ink);
    };
    // A triangle of pixels pointing right (`direction` 1), left (-1), up (2) or down (-2), centred on (cx, cy).
    const auto arrow = [&](float cx, float cy, int direction, D2D1_COLOR_F ink, float unit = retro_layout::pixel) {
        constexpr int rows = 7;
        for (int i = 0; i < rows; ++i) {
            const int reach = std::min(i, rows - 1 - i) + 1;
            if (direction == 1 || direction == -1) {
                const float y = cy + (i - rows / 2.0f) * unit;
                const float x = direction == 1 ? cx - 2 * unit : cx + 2 * unit - reach * unit;
                fill(x, y, x + reach * unit, y + unit, ink);
            } else {
                const float x = cx + (i - rows / 2.0f) * unit;
                const float y = direction == 2 ? cy + 2 * unit - reach * unit : cy - 2 * unit;
                fill(x, y, x + unit, y + reach * unit, ink);
            }
        }
    };

    fill(0, 0, width, height, rgb(t.border));
    const auto f = retro_layout::frame(width, height);
    fill(f.left, f.top, f.right, f.bottom, rgb(t.screen));
    beginScreenForeground();
    // The tube's lines: a darker row of pixels every fourth.
    brush(D2D1::ColorF(0, 0, 0, luma(t.screen) > 128 ? 0.07f : 0.22f));
    for (float y = f.top + 2; y < f.bottom; y += 4) target_->FillRectangle(D2D1::RectF(f.left, y, f.right, y + 1.5f), solid_.Get());

    // Frame: a thick outer line and a thin inner one; the dividers under the header, over the footer and between the columns.
    const auto frame_ink = rgb(t.frame);
    box(f.left, f.top, f.right, f.bottom, frame_ink, 2 * px);
    box(f.left + 4 * px, f.top + 4 * px, f.right - 4 * px, f.bottom - 4 * px, rgb(t.frame, 0.55f), px * 0.5f);
    const float header = retro_layout::headerBottom(width, height), footer = retro_layout::footerTop(width, height);
    fill(f.left + 4 * px, header - px, f.right - 4 * px, header, frame_ink);
    fill(f.left + 4 * px, header + px, f.right - 4 * px, header + 1.5f * px, rgb(t.frame, 0.55f));
    fill(f.left + 4 * px, footer, f.right - 4 * px, footer + px, frame_ink);
    const float split = retro_layout::split(width, height);
    for (float y = header + 6 * px; y < footer - 4 * px; y += 4 * px) fill(split - px * 0.5f, y, split + px * 0.5f, y + 2 * px, rgb(t.frame, 0.6f));
    if (t.stripes) { // Four slanted colour stripes in the footer's right corner, as on the old loading screens.
        constexpr uint32_t stripes[]{0xD70000, 0xD7D700, 0x00D700, 0x00D7D7};
        const float right = f.right - 4 * px - 1, bottom = f.bottom - 4 * px - 1, top = footer + px + 1;
        for (int i = 0; i < 4; ++i) {
            const float offset = 150 - i * 22.0f;
            for (float step = 0; bottom - step > top; step += px) {
                const float x = right - offset + step, y = bottom - step;
                if (x + 18 > right) break;
                fill(x, std::max(top, y - px), x + 18, y, rgb(stripes[i]));
            }
        }
    }

    // Header: the name on the left, the category between its arrows in the middle, the clock on the right.
    const auto ink = rgb(t.ink), dim = rgb(t.dim);
    const float header_y = (f.top + header) * 0.5f + 2;
    textLine(v.brand, f.left + 9 * px, header_y, 320, retroFont(2), ink);
    textLine(v.clock, f.right - 9 * px - 260, header_y, 260, retroFont(2), ink, DWRITE_TEXT_ALIGNMENT_TRAILING);
    const auto prev = retro_layout::categoryPrev(width, height), next = retro_layout::categoryNext(width, height);
    textLine(v.category, prev.right + 6, header_y, next.left - prev.right - 12, retroFont(2), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    const auto arrow_ink = [&](bool shown, bool hover) { return !shown ? rgb(t.dim, 0.35f) : hover ? rgb(t.bar) : ink; };
    arrow((prev.left + prev.right) * 0.5f, header_y, -1, arrow_ink(v.has_prev, v.arrow_hover == 0));
    arrow((next.left + next.right) * 0.5f, header_y, 1, arrow_ink(v.has_next, v.arrow_hover == 1));

    // Footer: the counter, the blinking PRESS START, the library's size.
    const float footer_y = (footer + f.bottom) * 0.5f;
    textLine(v.counter, f.left + 9 * px, footer_y, 360, retroFont(1), dim);
    if (v.blink) textLine(v.press_start, f.left, footer_y, f.right - f.left, retroFont(1), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    textLine(v.library, f.right - 9 * px - (t.stripes ? 160 : 0) - 420, footer_y, 420, retroFont(1), dim, DWRITE_TEXT_ALIGNMENT_TRAILING);

    if (scanning_ || cards_->empty()) { drawEmptyState(); return; }

    // The list: the focused row filled, the cursor blinking before its name.
    const auto list = retro_layout::list(width, height);
    for (size_t i = 0; i < v.rows.size(); ++i) {
        const size_t index = v.first + i;
        const auto r = retro_layout::row(index, v.first, width, height);
        const auto& row = v.rows[i];
        const float cy = (r.top + r.bottom) * 0.5f;
        const bool focused = index == selected_;
        auto text_ink = row.dim ? dim : ink;
        if (focused) {
            fill(r.left - 3 * px, r.top + px, r.right, r.bottom - px, rgb(t.bar));
            text_ink = rgb(t.bar_ink);
            if (v.blink) arrow(r.left + 3 * px, cy, 1, text_ink);
        } else if (static_cast<int>(index) == v.row_hover) box(r.left - 3 * px, r.top + px, r.right, r.bottom - px, rgb(t.dim), px * 0.5f);
        const float tag_width = row.tag.empty() ? 0.0f : textAdvance(row.tag, retroFont(1)) + 4 * px;
        textLine(row.name, r.left + 10 * px, cy + 1, r.right - r.left - 13 * px - tag_width, retroFont(0), text_ink);
        if (!row.tag.empty()) textLine(row.tag, r.right - tag_width - 2 * px, cy + 1, tag_width, retroFont(1), text_ink, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    // More above or below: tiny arrows at the list's right edge.
    const size_t shown = retro_layout::visibleRows(width, height);
    if (v.first > 0) arrow(list.right - 2 * px, list.top - 3 * px, 2, dim, px * 0.75f);
    if (v.first + shown < cards_->size()) arrow(list.right - 2 * px, list.bottom + 2 * px, -2, dim, px * 0.75f);

    // The poster in a double frame; without art, a question mark on the empty cartridge.
    const auto poster = retro_layout::poster(width, height);
    box(poster.left - 3 * px, poster.top - 3 * px, poster.right + 3 * px, poster.bottom + 3 * px, frame_ink, px);
    const auto inner = D2D1::RectF(poster.left, poster.top, poster.right, poster.bottom);
    Cover* art = selected_ < posters_.size() && posters_[selected_].bitmap ? &posters_[selected_] :
                 selected_ < covers_.size() && covers_[selected_].bitmap ? &covers_[selected_] : nullptr;
    const bool pixels = art && v.pixel_art;
    ID2D1Bitmap* tiny = pixels ? retroPoster(*art, v.theme) : nullptr;
    if (tiny) {
        // Cover-fit: the middle of the tiny picture fills the frame.
        const auto s = tiny->GetSize();
        const float frame_aspect = (inner.right - inner.left) / (inner.bottom - inner.top);
        D2D1_RECT_F source{0, 0, s.width, s.height};
        if (s.width / s.height > frame_aspect) {
            const float keep = s.height * frame_aspect;
            source.left = std::floor((s.width - keep) * 0.5f); source.right = source.left + keep;
        } else {
            const float keep = s.width / frame_aspect;
            source.top = std::floor((s.height - keep) * 0.5f); source.bottom = source.top + keep;
        }
        target_->DrawBitmap(tiny, inner, reveal(*art), D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &source);
    } else if (art) {
        fillPoster(*art, inner, 0, reveal(*art), false, nullptr);
    } else {
        fill(inner.left, inner.top, inner.right, inner.bottom, rgb(t.dim, 0.25f));
        textLine(L"?", inner.left, (inner.top + inner.bottom) * 0.5f, inner.right - inner.left, retroFont(3), dim, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Under the poster: the name, its platform and year, then the facts with dotted leaders.
    const auto panel = retro_layout::panel(width, height);
    float y = poster.bottom + 3 * px + 34;
    if (identifyingGame((*cards_)[selected_].game)) identifyingMark((*cards_)[selected_].game, panel.right - 10, y, 6, ink);
    textLine(v.title, panel.left, y, panel.right - panel.left - 24, retroFont(1), ink);
    y += 30;
    if (!v.platform.empty()) { textLine(v.platform, panel.left, y, panel.right - panel.left, retroFont(1), dim); y += 30; }
    y += 10;
    for (const auto& [label, value] : v.facts) {
        if (y > panel.bottom - 8) break;
        const float label_width = textAdvance(label, retroFont(1));
        const float value_width = std::min(textAdvance(value, retroFont(1)), (panel.right - panel.left) * 0.55f);
        textLine(label, panel.left, y, panel.right - panel.left, retroFont(1), dim);
        textLine(value, panel.right - value_width - 2, y, value_width + 2, retroFont(1), ink, DWRITE_TEXT_ALIGNMENT_TRAILING);
        for (float x = panel.left + label_width + 2 * px; x + px < panel.right - value_width - 2 * px; x += 3 * px)
            fill(x, y + px, x + px, y + 2 * px, rgb(t.dim, 0.8f));
        y += 30;
    }
}
