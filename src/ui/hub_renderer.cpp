// Kafle and Blades (hub_layout.hpp): the category's games in a row, the focused one unfolded into its picture (as on
// the library's Ściana), and the places' tiles under them. Blades puts the same page between upright tabs.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "hub_layout.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace {
D2D1_COLOR_F faded(D2D1_COLOR_F c, float alpha) { c.a = alpha; return c; }
}

Renderer::Cover* Renderer::placeImage(size_t slot, const ImageBytes& bytes) {
    if (!bytes) return nullptr;
    if (slot >= place_images_.size()) place_images_.resize(slot + 1);
    return dialogImage(place_images_[slot], bytes);
}

// A place: its icon at the top, its name and one line about it at the foot, its pictures behind or beside them.
void Renderer::drawPlace(const places::Tile& tile, D2D1_RECT_F r, float focus, size_t slot) {
    constexpr float radius = 18, pad = 20;
    const float w = r.right - r.left, h = r.bottom - r.top;
    const auto shape = corners::rect(r, radius, radius);
    softShadow(r, radius, 12, 6, 0.28f);
    brush(flipped() ? cardFill() : D2D1::ColorF(0.085f, 0.092f, 0.106f, 0.84f));
    target_->FillRoundedRectangle(shape, solid_.Get());
    bool on_picture = false;
    if (tile.pictures.size() == 1) {
        if (auto* image = placeImage(slot, tile.pictures.front())) {
            fillImage(*image, r, corners::square ? 0 : radius, reveal(*image));
            on_picture = true;
        }
    } else if (tile.pictures.size() > 1) { // Covers standing at the right.
        const float cover_h = h - 2 * pad + 8, cover_w = cover_h * 2.0f / 3.0f, room = w * 0.62f;
        const int shown = std::min<int>(static_cast<int>(tile.pictures.size()), static_cast<int>((room + 8) / (cover_w + 8)));
        for (int i = 0; i < shown; ++i) {
            const float x = r.right - pad + 4 - static_cast<float>(shown - i) * (cover_w + 8) + 8, y = r.top + (h - cover_h) * 0.5f;
            const auto place = D2D1::RectF(x, y, x + cover_w, y + cover_h);
            if (auto* image = placeImage(slot + static_cast<size_t>(i), tile.pictures[static_cast<size_t>(i)])) fillImage(*image, place, corners::square ? 0.0f : 9.0f, reveal(*image));
            else { brush(gray(1, 0.06f)); target_->FillRoundedRectangle(corners::rect(place, 9, 9), solid_.Get()); }
        }
    }
    std::optional<OwnColours> own;
    if (on_picture) { // Dark at the left and the foot, where the words are.
        own.emplace(*this);
        ComPtr<ID2D1RoundedRectangleGeometry> clip;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, clip.GetAddressOf()))) {
            for (const bool down : {false, true}) {
                ComPtr<ID2D1GradientStopCollection> stops;
                ComPtr<ID2D1LinearGradientBrush> shade;
                const D2D1_GRADIENT_STOP list[] = {{0, D2D1::ColorF(0.02f, 0.024f, 0.03f, down ? 0.0f : 0.72f)}, {1, D2D1::ColorF(0.02f, 0.024f, 0.03f, down ? 0.82f : 0.0f)}};
                if (SUCCEEDED(createStops(list, 2, stops.GetAddressOf())) &&
                    SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, down ? r.top + h * 0.3f : r.top),
                                                                                                    D2D1::Point2F(down ? r.left : r.left + w * 0.7f, down ? r.bottom : r.top)), stops.Get(), shade.GetAddressOf())))
                    target_->FillGeometry(clip.Get(), shade.Get());
            }
        }
    }
    if (focus > 0.004f && !on_picture) { brush(gray(1, 0.07f * focus)); target_->FillRoundedRectangle(shape, solid_.Get()); }
    ComPtr<ID2D1RoundedRectangleGeometry> rim;
    if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, rim.GetAddressOf()))) glassRim(rim.Get(), 0.5f);
    const float words = (tile.pictures.size() > 1 ? w * 0.4f : w - 2 * pad);
    desktopGlyph(tile.icon, r.left + pad + 13, r.top + pad + 12, 27, gray(0.96f));
    if (tile.badge > 0) draw(ui::Chip{.text = std::to_wstring(tile.badge), .left = r.left + pad + 36, .y = r.top + pad + 11, .tone = ui::Tone::accent, .solid = true});
    const float text_y = r.bottom - pad - (tile.progress >= 0 ? 12.0f : 0.0f);
    const bool told = !tile.text.empty();
    textLine(tile.title, r.left + pad, text_y - (told ? 27.0f : 8.0f), words, menu_font_.Get(), gray(0.97f));
    if (told) textLine(tile.text, r.left + pad, text_y - 5, words, friend_status_font_.Get(), gray(on_picture ? 0.82f : 0.64f));
    if (tile.progress >= 0) draw(ui::Bar{.left = r.left + pad, .right = r.right - pad, .y = r.bottom - pad + 2, .value = tile.progress});
    own.reset();
    if (focus > 0.004f) {
        const float out = focusOutset(3.2f);
        ComPtr<ID2D1RoundedRectangleGeometry> ring;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(r.left - out, r.top - out, r.right + out, r.bottom + out), radius + out, radius + out), ring.GetAddressOf())))
            drawCoverOutline(ring.Get(), uiAccent(), focus, false);
    }
}

void Renderer::drawHubPage(const hub_layout::Layout& layout, int columns) {
    const auto& cards = *cards_;
    const float launch = smoothFade(context_->launch_progress);
    const float poster = 2.0f / 3.0f, wide = layout.wide() / layout.rowHeight();
    const auto unfolded = [&](const GameCard& card) { return std::clamp((card.aspect - poster) / std::max(0.01f, wide - poster), 0.0f, 1.0f); };
    // The row runs under the page's edges and fades there.
    target_->PushAxisAlignedClip(D2D1::RectF(context_->blades.empty() ? 0 : layout.left - 24, layout.top - 30, context_->blades.empty() ? viewport_.width : layout.width - layout.right + 24, layout.top + layout.rowHeight() + 34),
                                 D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float previous_corner = squircle_corner_;
    squircle_corner_ = 0.4f;
    for (size_t i = 0; i < cards.size(); ++i) {
        const auto& card = cards[i];
        if (i == selected_ || unfolded(card) > 0.02f || card.x > viewport_.width || card.x + card.width() < 0) continue;
        drawRectangularCard(card, i, i < selected_ ? 0.55f : 1.0f);
    }
    for (size_t i = 0; i < cards.size(); ++i) if (i != selected_ && unfolded(cards[i]) > 0.02f) drawWallCard(cards[i], i, 1, unfolded(cards[i]));
    squircle_corner_ = previous_corner;
    if (selected_ < cards.size()) drawWallCard(cards[selected_], selected_, 1, unfolded(cards[selected_]));
    target_->PopAxisAlignedClip();
    const auto cells = layout.grid(columns).cells(context_->places);
    for (size_t i = 0; i < cells.size(); ++i) if (static_cast<int>(i) != context_->place_focus) drawPlace(context_->places[i], box(cells[i]), 0, 8 * i);
    if (const int at = context_->place_focus; at >= 0 && at < static_cast<int>(cells.size())) drawPlace(context_->places[static_cast<size_t>(at)], box(cells[static_cast<size_t>(at)]), 1, 8 * static_cast<size_t>(at));
    if (launch > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    }
}

void Renderer::drawHub() {
    drawPsfiveBackdrop(0);
    beginScreenForeground();
    drawQuickShade();
    drawHubPage({viewport_.width, viewport_.height}, viewport_.width / std::max(1.0f, viewport_.height) > 2.0f ? 8 : 6);
    if (!context_->home_clock.empty())
        textLine(context_->home_clock, viewport_.width - 57 - 200, 55, 200, psfive_clock_font_.Get(), gray(0.95f), DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void Renderer::drawBlades() {
    const float width = viewport_.width, height = viewport_.height;
    const blade_layout::Layout layout{width, height, static_cast<int>(context_->blades.size()), context_->blade};
    drawPsfiveBackdrop(0);
    brush(D2D1::ColorF(0.02f, 0.024f, 0.03f, 0.42f));
    target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    beginScreenForeground();
    // One blade: everything from its bulging edge outwards. The ones nearer the page lie deeper.
    const auto tone = selected_ < cards_->size() ? pictureTone(selected_, 0.17f) : D2D1::ColorF(0.17f, 0.18f, 0.2f);
    ComPtr<ID2D1RectangleGeometry> all;
    const bool frosted = SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(0, 0, width, height), all.GetAddressOf())) && frostCapture(all.Get(), 22);
    const auto blade = [&](int index) {
        const bool left = index < layout.current;
        const auto r = layout.tab(index);
        const float base = left ? r.right - blade_layout::bulge : r.left + blade_layout::bulge, outside = left ? -20.0f : width + 20;
        ComPtr<ID2D1PathGeometry> shape, rim;
        ComPtr<ID2D1GeometrySink> sink, line_sink;
        if (FAILED(factory_->CreatePathGeometry(shape.GetAddressOf())) || FAILED(shape->Open(sink.GetAddressOf())) ||
            FAILED(factory_->CreatePathGeometry(rim.GetAddressOf())) || FAILED(rim->Open(line_sink.GetAddressOf()))) return;
        constexpr int parts = 48;
        const auto at = [&](int i) {
            const float y = -4 + (height + 8) * static_cast<float>(i) / parts, lean = corners::square ? 0.0f : layout.edge(y);
            return D2D1::Point2F(left ? base + lean : base - lean, y);
        };
        sink->BeginFigure(D2D1::Point2F(outside, -4), D2D1_FIGURE_BEGIN_FILLED);
        line_sink->BeginFigure(at(0), D2D1_FIGURE_BEGIN_HOLLOW);
        for (int i = 0; i <= parts; ++i) { sink->AddLine(at(i)); if (i) line_sink->AddLine(at(i)); }
        sink->AddLine(D2D1::Point2F(outside, height + 4));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED); line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close()) || FAILED(line_sink->Close())) return;
        for (int layer = 6; layer >= 1; --layer) { brush(D2D1::ColorF(0, 0, 0, 0.055f)); target_->DrawGeometry(rim.Get(), solid_.Get(), 5.0f * static_cast<float>(layer)); }
        if (frosted) frostDraw(shape.Get(), 1);
        // Lighter towards its edge, as a sheet bent towards the light; the ones further out lie deeper.
        const float deep = 1.0f - 0.16f * static_cast<float>(std::abs(index - layout.current) - 1);
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> sheet;
        const auto lit = [&](float k) { return D2D1::ColorF(std::min(1.0f, tone.r * k * deep + 0.012f), std::min(1.0f, tone.g * k * deep + 0.013f), std::min(1.0f, tone.b * k * deep + 0.016f), frosted ? 0.78f : 0.97f); };
        const D2D1_GRADIENT_STOP list[] = {{0, lit(0.72f)}, {0.72f, lit(1.15f)}, {0.93f, lit(1.75f)}, {1, lit(1.35f)}};
        const float from = left ? base - blade_layout::strip : base + blade_layout::strip, to = left ? base + blade_layout::bulge : base - blade_layout::bulge;
        if (SUCCEEDED(createStops(list, 4, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(from, 0), D2D1::Point2F(to, 0)), stops.Get(), sheet.GetAddressOf())))
            target_->FillGeometry(shape.Get(), sheet.Get());
        brush(gray(1, 0.30f)); target_->DrawGeometry(rim.Get(), solid_.Get(), 1.4f);
        // Its name along it, its icon under the name; both stand on the bulge.
        const auto& tab = context_->blades[static_cast<size_t>(index)];
        const float cx = base + (left ? 1.0f : -1.0f) * (blade_layout::bulge * 0.5f - blade_layout::strip * 0.5f + (corners::square ? -12.0f : 6.0f)), cy = height * 0.43f;
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        target_->SetTransform(D2D1::Matrix3x2F::Rotation(left ? -90.0f : 90.0f, D2D1::Point2F(cx, cy)) * upright);
        textLine(tab.title, cx - 200, cy, 400, category_font_.Get(), gray(0.9f), DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->SetTransform(upright);
        desktopGlyph(tab.icon, cx, height * 0.66f, 24, gray(0.8f));
    };
    const auto page = layout.page();
    drawHubPage(page, 6);
    for (int i = layout.current - 1; i >= 0; --i) blade(i);
    for (int i = layout.current + 1; i < layout.count; ++i) blade(i);
    // The open blade's name over the page, LB and RB beside it.
    if (layout.current >= 0 && layout.current < layout.count) {
        const auto& open = context_->blades[static_cast<size_t>(layout.current)];
        const float cy = 72, title = std::ceil(textAdvance(open.title, settings_heading_font_.Get()));
        const float cap = layout.current > 0 ? drawShoulderHint(true, page.left, cy, 1, false) + 20 : 0.0f;
        textLine(open.title, page.left + cap, cy, title + 8, settings_heading_font_.Get(), gray(0.97f));
        if (layout.current + 1 < layout.count) drawShoulderHint(true, page.left + cap + title + 20, cy, 1);
    }
    if (!context_->home_clock.empty())
        textLine(context_->home_clock, width - page.right - 200, 72, 200, psfive_clock_font_.Get(), gray(0.95f), DWRITE_TEXT_ALIGNMENT_TRAILING);
}
