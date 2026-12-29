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
struct PlacePalette { D2D1_COLOR_F top, bottom; };
PlacePalette placeTone(const places::Tile& tile, D2D1_COLOR_F accent) {
    using places::Id;
    const auto rgb = [](uint32_t hex, float a = 0.94f) {
        return D2D1::ColorF(((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, a);
    };
    const auto mix = [](D2D1_COLOR_F a, D2D1_COLOR_F b, float t, float alpha = 0.94f) {
        return D2D1::ColorF(std::lerp(a.r, b.r, t), std::lerp(a.g, b.g, t), std::lerp(a.b, b.b, t), alpha);
    };
    switch (tile.id) {
    case Id::library:      return {rgb(0x18556E), rgb(0x0D3042)};
    case Id::stores:       return {rgb(0x284D94), rgb(0x162C59)};
    case Id::downloads:    return {rgb(0x19695B), rgb(0x0E3D36)};
    case Id::screenshots:  return {rgb(0x523B87), rgb(0x2D1F4F)};
    case Id::glance:       return {rgb(0x73328E), rgb(0x411B54)};
    case Id::assistant:    return {rgb(0x8C2D5B), rgb(0x521936)};
    case Id::music:        return {rgb(0x8F501F), rgb(0x522C10)};
    case Id::friends:      return {rgb(0x1E5E8F), rgb(0x103657)};
    case Id::person:       return {rgb(0x1D5C6E), rgb(0x103542)};
    case Id::profile:      return {mix(D2D1::ColorF(0.08f, 0.10f, 0.13f), accent, 0.44f), mix(D2D1::ColorF(0.05f, 0.06f, 0.08f), accent, 0.24f)};
    case Id::achievements: return {rgb(0x8A661A), rgb(0x4F380C)};
    case Id::phone:        return {rgb(0x1B667D), rgb(0x0F3B4A)};
    case Id::profiles:     return {rgb(0x463E8C), rgb(0x262152)};
    case Id::settings_category: {
        static constexpr std::pair<uint32_t, uint32_t> tones[] = {
            {0x1B5773, 0x0F3347}, {0x2B4D8C, 0x182C54}, {0x1A6658, 0x0F3B34},
            {0x5A3A82, 0x331F4D}, {0x7D4920, 0x472811}, {0x38526E, 0x1F3042},
        };
        const auto& pair = tones[static_cast<size_t>(std::max(0, tile.category)) % std::size(tones)];
        return {rgb(pair.first), rgb(pair.second)};
    }
    default:               return {rgb(0x23384D), rgb(0x142130)};
    }
}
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
    softShadow(r, radius, 12, 6, 0.32f);
    // Metro-inspired rich coloured tiles: light text & icons over a diagonal colour gradient,
    // staying vibrant in both dark and light schemes.
    std::optional<OwnColours> own(std::in_place, *this);
    const auto tone = placeTone(tile, uiAccent());
    {
        const D2D1_GRADIENT_STOP stops[] = {{0.0f, tone.top}, {1.0f, tone.bottom}};
        ComPtr<ID2D1LinearGradientBrush> fill;
        if (auto* list = gradientStops(stops, 2);
            list && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.bottom)), list, fill.GetAddressOf())))
            target_->FillRoundedRectangle(shape, fill.Get());
        else {
            brush(tone.top);
            target_->FillRoundedRectangle(shape, solid_.Get());
        }
    }
    // Subtle top-left sheen for depth.
    {
        const D2D1_GRADIENT_STOP sheen[] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.11f)}, {0.55f, D2D1::ColorF(1, 1, 1, 0.0f)}};
        ComPtr<ID2D1LinearGradientBrush> gloss;
        if (auto* list = gradientStops(sheen, 2);
            list && SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.left, r.bottom)), list, gloss.GetAddressOf())))
            target_->FillRoundedRectangle(shape, gloss.Get());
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
            else { brush(gray(1, 0.08f)); target_->FillRoundedRectangle(corners::rect(place, 9, 9), solid_.Get()); }
        }
    }
    if (on_picture) { // Dark at the left and the foot, where the words are.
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
    if (focus > 0.004f && !on_picture) { brush(gray(1, 0.09f * focus)); target_->FillRoundedRectangle(shape, solid_.Get()); }
    ComPtr<ID2D1RoundedRectangleGeometry> rim;
    if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape, rim.GetAddressOf()))) glassRim(rim.Get(), 0.65f);
    const float words = (tile.pictures.size() > 1 ? w * 0.4f : w - 2 * pad);
    if (tile.person || (tile.id == places::Id::profile && !tile.key.empty())) { // Someone's picture.
        const auto face = D2D1::RectF(r.left + pad, r.top + pad, r.left + pad + 56, r.top + pad + 56);
        if (tile.person) friendPicture(tile.person, tile.title, tile.network, face, 1);
        else drawAvatar(tile.key, face, 1);
    } else if (tile.id == places::Id::settings_category) drawSettingsIcon(tile.category, r.left + pad + 15, r.top + pad + 14, gray(0.98f));
    else if (tile.id == places::Id::glance) drawGlanceGlyph(r.left + pad + 15, r.top + pad + 14, 32, gray(0.98f));
    else desktopGlyph(tile.icon, r.left + pad + 15, r.top + pad + 14, 30, gray(0.98f));
    if (tile.badge > 0) draw(ui::Chip{.text = std::to_wstring(tile.badge), .left = r.left + pad + 38, .y = r.top + pad + 12, .tone = ui::Tone::accent, .solid = true});
    const float text_y = r.bottom - pad - (tile.progress >= 0 ? 12.0f : 0.0f);
    const bool told = !tile.text.empty();
    const bool two_lines = told && h >= 160 && tile.pictures.size() < 2 && textAdvance(tile.text, friend_status_font_.Get()) > words;
    if (two_lines) textGroup(tile.title, tile.text, r.left + pad, text_y - 27, words, menu_font_.Get(), gray(0.99f), friend_status_font_.Get(), gray(0.84f), 2);
    else labelLine(tile.title, r.left + pad, text_y - (told ? 27.0f : 8.0f), words, menu_font_.Get(), gray(0.99f));
    if (told && !two_lines) fadingLine(tile.text, r.left + pad, text_y - 5, words, friend_status_font_.Get(), gray(0.84f), focus > 0.5f);
    if (tile.progress >= 0) draw(ui::Bar{.left = r.left + pad, .right = r.right - pad, .y = r.bottom - pad + 2, .value = tile.progress});
    own.reset();
    if (focus > 0.004f && !context_->focus_ring) {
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
        const float poster = layout.posterAspect(), wide = layout.wide() / layout.rowHeight();
        const auto unfolded = [&](const GameCard& card) { return std::clamp((card.aspect - poster) / std::max(0.01f, wide - poster), 0.0f, 1.0f); };
        // No edge of its own at the sides: the row goes on under the blades, whose curve cuts it (drawn after the page).
        target_->PushAxisAlignedClip(D2D1::RectF(0, layout.top() - 34, layout.width, layout.top() + layout.rowHeight() + 38), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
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
        const auto cells = layout.grid().cells(context_->places.size());
        for (size_t i = 0; i < cells.size(); ++i) if (static_cast<int>(i) != context_->place_focus) drawPlace(context_->places[i], box(cells[i]), 0, 8 * i);
        if (const int at = context_->place_focus; at >= 0 && at < static_cast<int>(cells.size())) {
            drawPlace(context_->places[static_cast<size_t>(at)], box(cells[static_cast<size_t>(at)]), 1, 8 * static_cast<size_t>(at));
            if (context_->focus_ring) {
                const auto& fr = *context_->focus_ring;
                const float out = focusOutset(3.2f);
                ComPtr<ID2D1RoundedRectangleGeometry> ring;
                if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(fr.x - out, fr.y - out, fr.x + fr.width + out, fr.y + fr.height + out), 18.0f + out, 18.0f + out), ring.GetAddressOf())))
                    drawCoverOutline(ring.Get(), uiAccent(), 1.0f, false);
            }
        }
    } else if (layout.kind == hub_layout::Kind::board) {
        const auto cells = layout.grid().cells(context_->places.size());
        for (size_t i = 0; i < cells.size(); ++i) if (static_cast<int>(i) != context_->place_focus) drawPlace(context_->places[i], box(cells[i]), 0, 8 * i);
        if (const int at = context_->place_focus; at >= 0 && at < static_cast<int>(cells.size())) {
            drawPlace(context_->places[static_cast<size_t>(at)], box(cells[static_cast<size_t>(at)]), 1, 8 * static_cast<size_t>(at));
            if (context_->focus_ring) {
                const auto& fr = *context_->focus_ring;
                const float out = focusOutset(3.2f);
                ComPtr<ID2D1RoundedRectangleGeometry> ring;
                if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(fr.x - out, fr.y - out, fr.x + fr.width + out, fr.y + fr.height + out), 18.0f + out, 18.0f + out), ring.GetAddressOf())))
                    drawCoverOutline(ring.Get(), uiAccent(), 1.0f, false);
            }
        }
    } else {
        // The rows come up under the title and end over the hints, fading at both.
        const auto area = D2D1::RectF(layout.left - 24, hub_layout::Layout::head - 24, layout.width - layout.right + 24, layout.bottom() + 14);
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
    const bool frosted = glass_level_ > 0.01f && SUCCEEDED(factory_->CreateRectangleGeometry(D2D1::RectF(0, 0, width, height), all.GetAddressOf())) && frostCapture(all.Get(), glassBlur(18));
    const auto blade_shape = corners::square && context_->blade_shape == blade_layout::Shape::classic ? blade_layout::Shape::straight : context_->blade_shape;
    const float bulge_used = blade_shape == blade_layout::Shape::straight ? 0.0f : blade_layout::bulge;
    const int shape_key = static_cast<int>(blade_shape);
    if (!blade_left_shape_ || !blade_right_shape_ || std::abs(blade_cache_height_ - height) > 0.5f || blade_cache_shape_ != shape_key) {
        blade_left_shape_.Reset(); blade_left_rim_.Reset(); blade_right_shape_.Reset(); blade_right_rim_.Reset();
        blade_cache_height_ = height; blade_cache_shape_ = shape_key;
        const auto build = [&](bool left, ComPtr<ID2D1PathGeometry>& shape, ComPtr<ID2D1PathGeometry>& rim) {
            ComPtr<ID2D1GeometrySink> sink, line_sink;
            if (FAILED(factory_->CreatePathGeometry(shape.GetAddressOf())) || FAILED(shape->Open(sink.GetAddressOf())) ||
                FAILED(factory_->CreatePathGeometry(rim.GetAddressOf())) || FAILED(rim->Open(line_sink.GetAddressOf()))) return;
            constexpr int parts = 48;
            const float far_side = left ? -(width + 120.0f) : (width + 120.0f);
            const auto at = [&](int i) {
                const float y = -4 + (height + 8) * static_cast<float>(i) / parts, out = blade_layout::lean(y, height, blade_shape);
                return D2D1::Point2F(left ? out : -out, y);
            };
            sink->BeginFigure(D2D1::Point2F(far_side, -4), D2D1_FIGURE_BEGIN_FILLED);
            line_sink->BeginFigure(at(0), D2D1_FIGURE_BEGIN_HOLLOW);
            for (int i = 0; i <= parts; ++i) { sink->AddLine(at(i)); if (i) line_sink->AddLine(at(i)); }
            sink->AddLine(D2D1::Point2F(far_side, height + 4));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED); line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (FAILED(sink->Close()) || FAILED(line_sink->Close())) { shape.Reset(); rim.Reset(); }
        };
        build(true, blade_left_shape_, blade_left_rim_);
        build(false, blade_right_shape_, blade_right_rim_);
    }
    int depth_left = 0, depth_right = 0;
    D2D1_MATRIX_3X2_F base_transform{};
    target_->GetTransform(&base_transform);
    for (const auto& blade : context_->blades) {
        const bool left = blade.left;
        const float base = blade.x;
        ID2D1PathGeometry* shape = left ? blade_left_shape_.Get() : blade_right_shape_.Get();
        ID2D1PathGeometry* rim = left ? blade_left_rim_.Get() : blade_right_rim_.Get();
        if (!shape || !rim) continue;
        target_->SetTransform(D2D1::Matrix3x2F::Translation(base, 0) * base_transform);
        std::optional<OwnColours> own(std::in_place, *this); // Its shades are chosen for each theme.
        for (int layer = 3; layer >= 1; --layer) { brush(D2D1::ColorF(0, 0, 0, light ? 0.036f : 0.095f)); target_->DrawGeometry(rim, solid_.Get(), 9.0f * static_cast<float>(layer)); }
        if (frosted) {
            target_->SetTransform(base_transform);
            ComPtr<ID2D1TransformedGeometry> shifted;
            if (SUCCEEDED(factory_->CreateTransformedGeometry(shape, D2D1::Matrix3x2F::Translation(base, 0), shifted.GetAddressOf())))
                frostDraw(shifted.Get(), 1);
            target_->SetTransform(D2D1::Matrix3x2F::Translation(base, 0) * base_transform);
        }
        // Lighter towards its edge, as a sheet bent towards the light; the ones further out lie deeper.
        const float deep = 1.0f - 0.16f * static_cast<float>(left ? depth_left++ : depth_right++);
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> sheet;
        const auto lit = [&](float k) {
            const float m = light ? 0.88f + 0.08f * k * deep : k * deep;
            return D2D1::ColorF(std::min(1.0f, tone.r * m + 0.012f), std::min(1.0f, tone.g * m + 0.013f), std::min(1.0f, tone.b * m + 0.016f), frosted ? 0.78f : 0.97f);
        };
        const D2D1_GRADIENT_STOP list[] = {{0, lit(0.72f)}, {0.72f, lit(1.15f)}, {0.93f, lit(1.75f)}, {1, lit(1.35f)}};
        const float from = left ? -blade_layout::strip : blade_layout::strip, to = left ? bulge_used : -bulge_used;
        if (SUCCEEDED(createStops(list, 4, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(from, 0), D2D1::Point2F(to, 0)), stops.Get(), sheet.GetAddressOf())))
            target_->FillGeometry(shape, sheet.Get());
        glassColour(shape, 1);
        brush(light ? D2D1::ColorF(1, 1, 1, 0.9f) : D2D1::ColorF(1, 1, 1, 0.30f)); target_->DrawGeometry(rim, solid_.Get(), 1.4f);
        own.reset();
        target_->SetTransform(base_transform);
        // Clean vertical blade title centered on the tab (no icons, compact readable type).
        const float cx = blade_shape == blade_layout::Shape::straight
            ? base + (left ? -blade_layout::strip * 0.5f : blade_layout::strip * 0.5f)
            : base + (left ? 1.0f : -1.0f) * (bulge_used * 0.5f - blade_layout::strip * 0.5f + 4.0f);
        const float cy = height * 0.5f;
        target_->SetTransform(D2D1::Matrix3x2F::Rotation(left ? -90.0f : 90.0f, D2D1::Point2F(cx, cy)) * base_transform);
        textLine(blade.title, cx - height * 0.24f, cy, height * 0.48f, toast_font_.Get(), gray(0.90f), DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->SetTransform(base_transform);
    }
}
