// The Blades home (hub_layout.hpp): the open blade's page and the other blades beside it as upright tabs. The first page
// has the recent games, the focused one unfolded into its picture (as on the library's Ściana), and the places' tiles.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "hub_layout.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace render_detail;
using Microsoft::WRL::ComPtr;
using palette::gray;

namespace render_detail { D2D1_COLOR_F pageTone(D2D1_COLOR_F accent, float light); } // wall_renderer.cpp

namespace {
D2D1_COLOR_F faded(D2D1_COLOR_F c, float alpha) { c.a = alpha; return c; }
}

Renderer::Cover* Renderer::placeImage(size_t slot, const ImageBytes& bytes) {
    if (!bytes) return nullptr;
    if (slot >= place_images_.size()) place_images_.resize(slot + 1);
    return dialogImage(place_images_[slot], bytes);
}

bool Renderer::beginEdgeFade(D2D1_RECT_F area, float reach) {
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> fade;
    const float part = std::clamp(reach / std::max(1.0f, area.bottom - area.top), 0.001f, 0.45f);
    const D2D1_GRADIENT_STOP list[] = {{0, D2D1::ColorF(1, 1, 1, 0)}, {part, D2D1::ColorF(1, 1, 1, 1)}, {1 - part, D2D1::ColorF(1, 1, 1, 1)}, {1, D2D1::ColorF(1, 1, 1, 0)}};
    if (FAILED(createStops(list, 4, stops.GetAddressOf())) ||
        FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, area.top), D2D1::Point2F(0, area.bottom)), stops.Get(), fade.GetAddressOf()))) return false;
    target_->PushLayer(D2D1::LayerParameters(area, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1, fade.Get()), nullptr);
    return true;
}

// A place: its icon at the top, its name and one line about it at the foot, its pictures behind or beside them.
void Renderer::drawPlace(const places::Tile& tile, D2D1_RECT_F r, float focus, size_t slot) {
    constexpr float radius = 18, pad = 20;
    const float w = r.right - r.left, h = r.bottom - r.top;
    const auto shape = corners::rect(r, radius, radius);
    softShadow(r, radius, 12, 6, 0.28f);
    brush(flipped() ? cardFill() : D2D1::ColorF(0.085f, 0.092f, 0.106f, 0.84f));
    target_->FillRoundedRectangle(shape, solid_.Get());
    if (glass_colour_) {
        ComPtr<ID2D1RoundedRectangleGeometry> pane;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, pane.GetAddressOf()))) glassColour(pane.Get(), 1);
    }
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
    if (tile.person || (tile.id == places::Id::profile && !tile.key.empty())) { // Someone's picture.
        const auto face = D2D1::RectF(r.left + pad, r.top + pad, r.left + pad + 56, r.top + pad + 56);
        if (tile.person) friendPicture(tile.person, tile.title, tile.network, face, 1);
        else drawAvatar(tile.key, face, 1);
    } else if (tile.id == places::Id::settings_category) drawSettingsIcon(tile.category, r.left + pad + 13, r.top + pad + 12, gray(0.96f));
    else desktopGlyph(tile.icon, r.left + pad + 13, r.top + pad + 12, 27, gray(0.96f));
    if (tile.badge > 0) draw(ui::Chip{.text = std::to_wstring(tile.badge), .left = r.left + pad + 36, .y = r.top + pad + 11, .tone = ui::Tone::accent, .solid = true});
    const float text_y = r.bottom - pad - (tile.progress >= 0 ? 12.0f : 0.0f);
    const bool told = !tile.text.empty();
    labelLine(tile.title, r.left + pad, text_y - (told ? 27.0f : 8.0f), words, menu_font_.Get(), gray(0.97f));
    if (told) fadingLine(tile.text, r.left + pad, text_y - 5, words, friend_status_font_.Get(), gray(on_picture ? 0.82f : 0.64f), focus > 0.5f);
    if (tile.progress >= 0) draw(ui::Bar{.left = r.left + pad, .right = r.right - pad, .y = r.bottom - pad + 2, .value = tile.progress});
    own.reset();
    if (focus > 0.004f) {
        const float out = focusOutset(3.2f);
        ComPtr<ID2D1RoundedRectangleGeometry> ring;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(r.left - out, r.top - out, r.right + out, r.bottom + out), radius + out, radius + out), ring.GetAddressOf())))
            drawCoverOutline(ring.Get(), uiAccent(), focus, false);
    }
}

void Renderer::drawHubPage() {
    const auto& layout = context_->hub_page;
    const auto& cards = *cards_;
    const float launch = smoothFade(context_->launch_progress);
    if (layout.kind == hub_layout::Kind::games_and_places) {
        const float poster = 2.0f / 3.0f, wide = layout.wide() / layout.rowHeight();
        const auto unfolded = [&](const GameCard& card) { return std::clamp((card.aspect - poster) / std::max(0.01f, wide - poster), 0.0f, 1.0f); };
        // No edge of its own at the sides: the row goes on under the blades, whose curve cuts it (drawn after the page).
        target_->PushAxisAlignedClip(D2D1::RectF(0, layout.top - 34, layout.width, layout.top + layout.rowHeight() + 38), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const float previous_corner = squircle_corner_;
        squircle_corner_ = 0.4f;
        for (size_t i = 0; i < cards.size(); ++i) {
            const auto& card = cards[i];
            if (i == selected_ || unfolded(card) > 0.02f || card.x > viewport_.width || card.x + card.width() < 0) continue;
            drawRectangularCard(card, i, 1.0f);
        }
        for (size_t i = 0; i < cards.size(); ++i) if (i != selected_ && unfolded(cards[i]) > 0.02f) drawWallCard(cards[i], i, 1, unfolded(cards[i]));
        squircle_corner_ = previous_corner;
        if (selected_ < cards.size()) drawWallCard(cards[selected_], selected_, 1, unfolded(cards[selected_]));
        target_->PopAxisAlignedClip();
        const auto cells = layout.grid().cells(context_->places);
        for (size_t i = 0; i < cells.size(); ++i) if (static_cast<int>(i) != context_->place_focus) drawPlace(context_->places[i], box(cells[i]), 0, 8 * i);
        if (const int at = context_->place_focus; at >= 0 && at < static_cast<int>(cells.size())) drawPlace(context_->places[static_cast<size_t>(at)], box(cells[static_cast<size_t>(at)]), 1, 8 * static_cast<size_t>(at));
    } else if (layout.kind == hub_layout::Kind::board) {
        const auto cells = layout.grid().cells(context_->places);
        for (size_t i = 0; i < cells.size(); ++i) if (static_cast<int>(i) != context_->place_focus) drawPlace(context_->places[i], box(cells[i]), 0, 8 * i);
        if (const int at = context_->place_focus; at >= 0 && at < static_cast<int>(cells.size())) drawPlace(context_->places[static_cast<size_t>(at)], box(cells[static_cast<size_t>(at)]), 1, 8 * static_cast<size_t>(at));
    } else {
        // The rows come up under the title and end over the hints, fading at both.
        const auto area = D2D1::RectF(layout.left - 24, layout.top - 24, layout.width - layout.right + 24, layout.bottom() + 14);
        const bool faded_ends = beginEdgeFade(area, 22);
        if (!faded_ends) target_->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const bool tiles = layout.kind == hub_layout::Kind::tiles;
        const float previous_corner = squircle_corner_;
        if (!tiles) squircle_corner_ = 0.4f;
        const auto tile = [&](size_t i) {
            const auto& card = cards[i];
            if (card.y > area.bottom || card.y + card.size + hub_layout::Layout::name < area.top) return;
            if (!tiles) { drawRectangularCard(card, i, 1.0f); return; }
            drawCard(card, i);
            textLine(card.game.name, card.x + 4, card.y + card.size + 21, card.width() - 8, friend_name_font_.Get(), gray(i == selected_ ? 0.97f : 0.72f, card.opacity));
        };
        for (size_t i = 0; i < cards.size(); ++i) if (i != selected_) tile(i);
        if (selected_ < cards.size()) tile(selected_);
        squircle_corner_ = previous_corner;
        if (faded_ends) endEdgeFade(); else target_->PopAxisAlignedClip();
    }
    if (launch > 0.001f) {
        brush(D2D1::ColorF(0.008f, 0.012f, 0.016f, launch * 0.82f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    }
}

void Renderer::drawBlades() {
    const float width = viewport_.width, height = viewport_.height;
    const auto& page = context_->hub_page;
    drawPsfiveBackdrop(0);
    {
        const bool light = flipped();
        const OwnColours own(*this);
        brush(light ? D2D1::ColorF(0.955f, 0.96f, 0.97f, 0.62f) : D2D1::ColorF(0.02f, 0.024f, 0.03f, 0.42f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, height), solid_.Get());
    }
    beginScreenForeground();
    drawQuickShade();
    drawHubPage();
    // The open blade's name over the page (or the categories' strip, home_chrome_renderer.cpp), LB and RB beside it.
    constexpr float title_y = 70;
    if (!context_->hub_tabs) {
        const float title = std::ceil(textAdvance(context_->blade_title, settings_heading_font_.Get()));
        const float cap = context_->blade_back ? drawShoulderHint(true, page.left, title_y, 1, false) + 20 : 0.0f;
        textLine(context_->blade_title, page.left + cap, title_y, title + 8, settings_heading_font_.Get(), gray(0.97f));
        if (context_->blade_next) drawShoulderHint(true, page.left + cap + title + 20, title_y, 1);
        // On a blade of games: which one has the focus.
        if (page.kind == hub_layout::Kind::posters && selected_ < cards_->size() && isGame((*cards_)[selected_].game)) {
            const float from = page.left + cap + title + (context_->blade_next ? 96 : 32), to = width - page.right - 220;
            if (to > from + 80) textLine((*cards_)[selected_].game.name, from, title_y + 5, to - from, category_font_.Get(), gray(0.7f));
        }
    }
    if (!context_->home_clock.empty())
        textLine(context_->home_clock, width - page.right - 200, title_y, 200, psfive_clock_font_.Get(), gray(0.95f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    if (context_->blades.empty()) return;
    // One blade: a sheet from its bulging edge outwards.
    const bool light = flipped();
    auto tone = light ? D2D1::ColorF(0.83f, 0.85f, 0.89f) : selected_ < cards_->size() ? pictureTone(selected_, 0.17f) : D2D1::ColorF(0.17f, 0.18f, 0.2f);
    // Odcień szkła, once chosen, is the sheets' own colour instead of the game's: as much of it as Siła odcienia says.
    if (glass_colour_ && glass_level_ > 0.01f) {
        const D2D1_COLOR_F wanted = light ? D2D1_COLOR_F(D2D1::ColorF(glass_colour_)) : render_detail::pageTone(D2D1::ColorF(glass_colour_), 0.17f);
        const float much = std::clamp(glass_colour_level_ * (light ? 0.3f : 1.8f), 0.0f, 1.0f);
        tone = D2D1::ColorF(std::lerp(tone.r, wanted.r, much), std::lerp(tone.g, wanted.g, much), std::lerp(tone.b, wanted.b, much));
    }
    ComPtr<ID2D1RectangleGeometry> all;
    const bool frosted = SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(0, 0, width, height), all.GetAddressOf())) && frostCapture(all.Get(), 22);
    int depth_left = 0, depth_right = 0;
    for (const auto& blade : context_->blades) {
        const bool left = blade.left;
        const float base = blade.x, outside = left ? -90.0f : width + 90;
        ComPtr<ID2D1PathGeometry> shape, rim;
        ComPtr<ID2D1GeometrySink> sink, line_sink;
        if (FAILED(factory_->CreatePathGeometry(shape.GetAddressOf())) || FAILED(shape->Open(sink.GetAddressOf())) ||
            FAILED(factory_->CreatePathGeometry(rim.GetAddressOf())) || FAILED(rim->Open(line_sink.GetAddressOf()))) return;
        constexpr int parts = 48;
        const auto at = [&](int i) {
            const float y = -4 + (height + 8) * static_cast<float>(i) / parts, out = corners::square ? 0.0f : blade_layout::lean(y, height);
            return D2D1::Point2F(left ? base + out : base - out, y);
        };
        sink->BeginFigure(D2D1::Point2F(outside, -4), D2D1_FIGURE_BEGIN_FILLED);
        line_sink->BeginFigure(at(0), D2D1_FIGURE_BEGIN_HOLLOW);
        for (int i = 0; i <= parts; ++i) { sink->AddLine(at(i)); if (i) line_sink->AddLine(at(i)); }
        sink->AddLine(D2D1::Point2F(outside, height + 4));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED); line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close()) || FAILED(line_sink->Close())) return;
        std::optional<OwnColours> own(std::in_place, *this); // Its shades are chosen for each theme.
        for (int layer = 6; layer >= 1; --layer) { brush(D2D1::ColorF(0, 0, 0, light ? 0.02f : 0.055f)); target_->DrawGeometry(rim.Get(), solid_.Get(), 5.0f * static_cast<float>(layer)); }
        if (frosted) frostDraw(shape.Get(), 1);
        // Lighter towards its edge, as a sheet bent towards the light; the ones further out lie deeper.
        const float deep = 1.0f - 0.16f * static_cast<float>(left ? depth_left++ : depth_right++);
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> sheet;
        const auto lit = [&](float k) {
            const float m = light ? 0.88f + 0.08f * k * deep : k * deep;
            return D2D1::ColorF(std::min(1.0f, tone.r * m + 0.012f), std::min(1.0f, tone.g * m + 0.013f), std::min(1.0f, tone.b * m + 0.016f), frosted ? 0.78f : 0.97f);
        };
        const D2D1_GRADIENT_STOP list[] = {{0, lit(0.72f)}, {0.72f, lit(1.15f)}, {0.93f, lit(1.75f)}, {1, lit(1.35f)}};
        const float from = left ? base - blade_layout::strip : base + blade_layout::strip, to = left ? base + blade_layout::bulge : base - blade_layout::bulge;
        if (SUCCEEDED(createStops(list, 4, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(from, 0), D2D1::Point2F(to, 0)), stops.Get(), sheet.GetAddressOf())))
            target_->FillGeometry(shape.Get(), sheet.Get());
        glassColour(shape.Get(), 1);
        brush(light ? D2D1::ColorF(1, 1, 1, 0.9f) : D2D1::ColorF(1, 1, 1, 0.30f)); target_->DrawGeometry(rim.Get(), solid_.Get(), 1.4f);
        own.reset();
        // Its name along it, its icon under the name; both stand on the bulge.
        const float cx = base + (left ? 1.0f : -1.0f) * (blade_layout::bulge * 0.5f - blade_layout::strip * 0.5f + (corners::square ? -12.0f : 6.0f)), cy = height * 0.43f;
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        target_->SetTransform(D2D1::Matrix3x2F::Rotation(left ? -90.0f : 90.0f, D2D1::Point2F(cx, cy)) * upright);
        textLine(blade.title, cx - height * 0.2f, cy, height * 0.4f, category_font_.Get(), gray(0.9f), DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->SetTransform(upright);
        desktopGlyph(blade.icon, cx, height * 0.68f, 24, gray(0.8f));
    }
}
