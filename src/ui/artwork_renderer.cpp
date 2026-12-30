#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "file_browser_view.hpp"

using Microsoft::WRL::ComPtr;

namespace {
D2D1_COLOR_F shade(float value, float alpha = 1) { return D2D1::ColorF(value, value, value, alpha); }
using render_detail::box;
}

void Renderer::resetArtworkThumbnails(size_t count) {
    artwork_thumbnails_.clear();
    artwork_thumbnails_.resize(count);
    artwork_animations_.clear();
    artwork_animations_.resize(count);
}

void Renderer::growArtworkThumbnails(size_t count) {
    if (count > artwork_thumbnails_.size()) artwork_thumbnails_.resize(count);
    if (count > artwork_animations_.size()) artwork_animations_.resize(count);
}

void Renderer::releaseArtworkThumbnail(size_t index) {
    if (index < artwork_thumbnails_.size()) artwork_thumbnails_[index] = {};
    if (index < artwork_animations_.size()) artwork_animations_[index] = {};
}

void Renderer::setArtworkThumbnail(size_t index, ImageBytes bytes, bool logo) {
    if (index >= artwork_thumbnails_.size()) return;
    auto& image = artwork_thumbnails_[index];
    image = {};
    image.hero = true;
    image.logo = logo;
    if (bytes && !bytes->empty()) image.pixels = std::move(bytes);
    createBitmap(image);
}

// A type drawn as a small picture in its own proportions, fitted in the rectangle (the "Z dysku" board, the lists).
void Renderer::drawKindIllustration(ArtworkKind kind, float left, float top, float right, float bottom, bool lit) {
    const float aspect = kind == ArtworkKind::hero ? 2.4f : kind == ArtworkKind::landscape ? 920.0f / 430.0f : kind == ArtworkKind::poster ? 2.0f / 3.0f :
                         kind == ArtworkKind::scan ? 0.78f : kind == ArtworkKind::logo ? 2.2f : 1.0f;
    const float room_w = right - left, room_h = bottom - top;
    float w = std::min(room_w, room_h * aspect), h = w / aspect;
    const float x = (left + right - w) * 0.5f, y = (top + bottom - h) * 0.5f;
    const auto body = D2D1::ColorF(1, 1, 1, lit ? 0.20f : 0.11f), edge = D2D1::ColorF(1, 1, 1, lit ? 0.75f : 0.38f);
    if (kind == ArtworkKind::disc) {
        const float r = std::min(w, h) * 0.5f, cx = (left + right) * 0.5f, cy = (top + bottom) * 0.5f;
        brush(body); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
        brush(edge); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get(), 1.5f);
        brush(D2D1::ColorF(0.04f, 0.045f, 0.055f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.22f, r * 0.22f), solid_.Get());
        brush(edge); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.22f, r * 0.22f), solid_.Get(), 1.2f);
        return;
    }
    const float radius = std::min(w, h) * 0.08f + 2;
    const auto shape = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), radius, radius);
    brush(body); target_->FillRoundedRectangle(shape, solid_.Get());
    brush(edge); target_->DrawRoundedRectangle(shape, solid_.Get(), 1.5f);
    if (kind == ArtworkKind::scan) { // Box spine strip on left + top header bar.
        const float sp = std::max(5.0f, w * 0.16f);
        brush(edge);
        target_->DrawLine(D2D1::Point2F(x + sp, y + 1.5f), D2D1::Point2F(x + sp, y + h - 1.5f), solid_.Get(), 1.2f);
        target_->DrawLine(D2D1::Point2F(x + sp, y + h * 0.18f), D2D1::Point2F(x + w - 1.5f, y + h * 0.18f), solid_.Get(), 1.2f);
    } else if (kind == ArtworkKind::logo) { // Two bars of lettering.
        const float bar = h * 0.14f;
        for (float row : {0.30f, 0.58f}) {
            const float by = y + h * row, bw = w * (row < 0.4f ? 0.62f : 0.40f), bx = x + (w - bw) * 0.5f;
            brush(edge); target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bar), bar * 0.5f, bar * 0.5f), solid_.Get());
        }
    } else if (kind == ArtworkKind::hero) { // A horizon over a sky.
        brush(edge); target_->FillRectangle(D2D1::RectF(x + 1.5f, y + h * 0.66f, x + w - 1.5f, y + h * 0.66f + 1.5f), solid_.Get());
    }
}

// "Set" mark of a type: a filled dot when the player has chosen an artwork for it, an empty ring when not.
void Renderer::drawSetDot(float cx, float cy, bool set, D2D1_COLOR_F ink) {
    if (set) { brush(ink); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 5.0f, 5.0f), solid_.Get()); return; }
    ink.a *= 0.55f;
    brush(ink); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.5f, 4.5f), solid_.Get(), 1.5f);
}

// A wallpaper's tile: the picture covers it, as it will the screen, with the tile's corners.
void Renderer::fillCell(ID2D1Bitmap* picture, D2D1_RECT_F r, D2D1_RECT_F source, float opacity) {
    const float w = r.right - r.left, h = r.bottom - r.top, sw = source.right - source.left, sh = source.bottom - source.top;
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
    const float scale = std::max(w / sw, h / sh), cut_x = (sw - w / scale) * 0.5f, cut_y = (sh - h / scale) * 0.5f;
    const auto part = D2D1::RectF(source.left + cut_x, source.top + cut_y, source.right - cut_x, source.bottom - cut_y);
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    ComPtr<ID2D1BitmapBrush> fill;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(r, 12, 12), shape.GetAddressOf())) ||
        FAILED(target_->CreateBitmapBrush(picture, fill.GetAddressOf()))) { target_->DrawBitmap(picture, r, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &part); return; }
    const auto size = picture->GetSize();
    const auto pixels = picture->GetPixelSize();
    const float dip_x = size.width / static_cast<float>(std::max(1u, pixels.width)), dip_y = size.height / static_cast<float>(std::max(1u, pixels.height));
    fill->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    fill->SetTransform(D2D1::Matrix3x2F::Scale(scale / dip_x, scale / dip_y) * D2D1::Matrix3x2F::Translation(r.left - part.left * scale, r.top - part.top * scale));
    fill->SetOpacity(opacity);
    target_->FillGeometry(shape.Get(), fill.Get());
}

bool Renderer::drawArtworkPreview(uint32_t id, D2D1_RECT_F r) {
    if (!id || context_->artwork_preview_id != id || !wallpaper_preview_video_) return false;
    const auto size = wallpaper_preview_video_->GetPixelSize();
    if (!size.width || !size.height) return false;
    const float sw = static_cast<float>(size.width), sh = static_cast<float>(size.height);
    fillCell(wallpaper_preview_video_.Get(), r, D2D1::RectF(0, 0, sw, sh), 1.0f);
    return true;
}

void Renderer::drawArtworkBrowser() {
    target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
    if (!context_->artwork_browser) return;
    const auto& state = *context_->artwork_browser;
    // The applied wallpaper stays behind the gallery, well under it: the pictures to choose from are what is looked at.
    if ((wallpaper_places_.artwork || state.wallpaper) && drawWallpaperBackdrop(1.0f)) {
        brush(D2D1::ColorF(0.012f, 0.014f, 0.018f, 0.88f));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    }
    const auto layout = state.layout(viewport_.width, viewport_.height);
    const auto base = layout.base();
    const auto fill = [&](settings_ui::Rect r, D2D1_COLOR_F color, float radius = 12) {
        brush(color);
        target_->FillRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get());
    };
    const auto outline = [&](settings_ui::Rect r, D2D1_COLOR_F color, float thickness = 1) {
        brush(color);
        target_->DrawRoundedRectangle(corners::rect(box(r), 12, 12), solid_.Get(), thickness);
    };
    // Same header, rail and spacing as Settings (settings_ui::Layout).
    const auto center = [](settings_ui::Rect r) { return (r.top + r.bottom) * 0.5f; };
    textGroup(state.game.name, {}, layout.left(), settings_ui::Layout::heading_cap_top, layout.right() - layout.left(),
              settings_heading_font_.Get(), shade(0.95f), settings_body_font_.Get(), shade(0.64f), 1, true);
    const auto search = layout.searchBox(), clear = layout.clearButton();
    draw(ui::Field{.r = search, .focused = state.search_focus});
    // Informative magnifier on the left and subtle A/Enter prompt on the right inside the field (not buttons).
    drawSearchGlyph(search.left + 23.0f, center(search), 7.5f, shade(state.search_focus ? 0.72f : 0.50f), 1.9f);
    const InputHint submit_hint{HintButton::accept, {}, {}};
    const float prompt_w = hintGlyphWidth(submit_hint);
    const float prompt_x = search.right - 14.0f - prompt_w;
    const float text_left = search.left + 44.0f, text_right = prompt_x - 12.0f;
    // The typed text's extent: a caret after it, or a highlight when the next key replaces it.
    float ink = 0;
    if (!state.query.empty()) {
        DWRITE_TEXT_METRICS metrics{};
        if (const auto measured = text_layouts_.get(dwrite_.Get(), state.query, menu_font_.Get(), 4096, 40); measured && SUCCEEDED(measured->GetMetrics(&metrics)))
            ink = std::min(metrics.widthIncludingTrailingWhitespace, text_right - text_left);
    }
    if (state.search_focus && state.query_selected && ink > 0)
        fill({text_left - 3, center(search) - 15, text_left + ink + 3, center(search) + 15}, uiAccent(0.35f), 4);
    const std::wstring placeholder = state.boot_video ? tr(L"Szukaj animacji, np. cyberpunk, playstation, matrix") :
                                     state.wallpaper ? tr(L"Szukaj tapet, np. nature, cyberpunk, space") :
                                     tr(L"Nazwa gry, Steam AppID lub link SteamGridDB");
    textLine(state.query.empty() ? placeholder : state.query, text_left, center(search),
             text_right - text_left, menu_font_.Get(), shade(state.query.empty() ? 0.45f : 0.92f));
    if (state.search_focus && !state.query_selected) line(text_left + ink + 2, center(search) - 14, text_left + ink + 2, center(search) + 14, shade(0.92f), 1.6f);
    drawHintGlyph(submit_hint, prompt_x, center(search), state.search_focus ? 0.82f : 0.45f);
    // Square "×" clear button outside the field (shape follows TV corner style via drawButton).
    {
        const float clear_alpha = state.query.empty() ? 0.35f : 1.0f;
        const auto clear_ink = drawButton(box(clear), 0, clear_alpha, false);
        desktopGlyph(0xE711, (clear.left + clear.right) * 0.5f, center(clear), 14.0f, clear_ink);
    }
    // "Kadruj" (covers and backgrounds): the crop editor, white with the focus.
    if (state.croppable()) {
        const auto crop = layout.cropButton();
        const auto crop_ink = drawButton(box(crop), state.crop_focus ? 1.0f : 0.0f, 1, false);
        textLine(tr(L"Kadruj"), crop.left, center(crop), crop.right - crop.left, button_font_.Get(), crop_ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    // Source dropdown at the row's right end: compact provider name with chevron, white with the focus.
    if (state.providerChoice()) {
        const auto source = layout.providerButton();
        const auto source_ink = drawButton(box(source), state.provider_focus ? 1.0f : 0.0f, 1, false);
        const float arrow = source.right - 24, cy = center(source), d = state.provider_open ? -1.0f : 1.0f;
        textLine(artwork_ui::providerName(state.activeProvider()), source.left + 18, cy, arrow - source.left - 28,
                 button_font_.Get(), source_ink);
        line(arrow - 5, cy - 3 * d, arrow, cy + 3 * d, source_ink, 1.8f);
        line(arrow, cy + 3 * d, arrow + 5, cy - 3 * d, source_ink, 1.8f);
    }
    // The rail: the types, then "Z dysku…" as a glass pill; one white pill glides to the focused entry
    // (ViewContext::artwork_glide). Back: the small circle with a dot at the top left, white with the focus.
    const bool rail_focus = state.railFocus();
    const bool type_focus = rail_focus && !state.railButton();
    const auto back = layout.backButton();
    {
        const auto circle = backCircle(back.left, back.top, back.right, back.bottom);
        const auto back_ink = drawButton(circle, rail_focus && state.back_focus ? 1.0f : 0.0f, 1, false);
        drawBackArrow(circle, back_ink);
    }
    if (!type_focus) draw(ui::Entry{.r = base.rail(state.category), .current = true}); // The type in view.
    drawButtonGlass(box(layout.localButton()), 1, false);
    if (rail_focus && !state.back_focus) {
        const auto target = state.local_focus ? layout.localButton() : base.rail(state.category);
        auto r = box(target);
        if (context_->artwork_glide) { const auto& g = *context_->artwork_glide; r = D2D1::RectF(g.left, g.top, g.right, g.bottom); }
        drawButtonFocus(r);
    }
    for (int i = 0; i < state.railCount(); ++i) {
        const auto r = base.rail(i);
        const bool active = state.category == i, focus = active && type_focus;
        textLine(tr(state.railName(i)), r.left + 25, center(r), r.right - r.left - 74,
                 category_font_.Get(), focus ? shade(0.08f) : active ? shade(0.95f) : shade(0.57f));
        if (!state.picker()) drawSetDot(r.right - 28, center(r), state.custom[static_cast<size_t>(i)], focus ? shade(0.08f) : shade(0.85f));
    }
    // "Z dysku…" opens the type/file panel.
    const auto caption = [&](settings_ui::Rect r, const std::wstring& label, bool focus) {
        textLine(label, r.left + 25, center(r), r.right - r.left - 50, menu_font_.Get(), buttonInk(rail_focus && focus ? 1.0f : 0.0f));
    };
    caption(layout.localButton(), tr(L"Z dysku…"), state.local_focus);
    if (!state.status.empty()) textLine(state.status, layout.left(), search.bottom + 24, layout.right() - layout.left(),
                                        settings_body_font_.Get(), shade(0.64f));
    const float scroll = context_->artwork_scroll_glide.value_or(state.scroll);
    target_->PushAxisAlignedClip(D2D1::RectF(layout.left() - 4, layout.top - 4, layout.right() + 4, layout.bottom()),
                                 D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (state.results_mode) {
        for (size_t i = 0; i < state.games.size(); ++i) {
            const auto r = layout.gameRow(i, scroll);
            if (r.bottom < layout.top || r.top >= layout.bottom()) continue;
            draw(ui::Entry{.r = r, .focused = state.gallery && state.selected == i, .plate = true});
            // Same-titled games differ by their year ("Revenant (1999)" / "Revenant (2024)").
            const auto& game = state.games[i];
            text(game.year ? game.name + L" (" + std::to_wstring(game.year) + L")" : game.name,
                 r.left + 18, r.top + 12, r.right - r.left - 36, 36, menu_font_.Get(), shade(0.91f));
        }
        target_->PopAxisAlignedClip(); return;
    }
    // A cell still on its way pulses (a skeleton), each a little after the one before.
    const auto pulse = [&](settings_ui::Rect r, size_t i) {
        fill(r, shade(1, 0.035f + 0.03f * (0.5f + 0.5f * std::sin(elapsed_ * 2.6f - static_cast<float>(i) * 0.35f))));
        skeleton_at_ = std::chrono::steady_clock::now(); // Keeps the frames coming (animating()).
    };
    std::optional<settings_ui::Rect> focus_cell;
    for (size_t i = 0; i < state.assets.size(); ++i) {
        const auto r = layout.cell(i, scroll);
        if (r.bottom < layout.top || r.top >= layout.bottom()) continue;
        const auto& asset = state.assets[i];
        const bool selected = state.gallery && state.selected == i;
        const float hv = smoothHover(0x7100u + static_cast<uint32_t>(i), context_->artwork_hover_cell == static_cast<int>(i) && !selected);
        fill(r, shade(0.06f + 0.035f * hv));
        if (selected) focus_cell = r;
        if (asset.id == artwork_ui::no_scan_id) desktopGlyph(0xE733, (r.left + r.right) * 0.5f, center(r), 44, shade(selected ? 0.9f : 0.55f));
        const bool live = asset.id == artwork_ui::no_scan_id || state.videoWallpapers() && context_->artwork_motion_index == i && drawArtworkPreview(asset.id, box(r));
        if (!live && i < artwork_thumbnails_.size() && artwork_thumbnails_[i].bitmap) {
            const auto& image = artwork_thumbnails_[i];
            const auto size = image.bitmap->GetPixelSize();
            const auto source = image.has_ink_bounds ? image.ink_bounds :
                D2D1::RectF(0, 0, static_cast<float>(size.width), static_cast<float>(size.height));
            if (state.picker()) fillCell(image.bitmap.Get(), box(r), source, state.applying && !selected ? 0.55f : 1.0f);
            else {
            const float margin = state.kind() == ArtworkKind::logo ? 24.0f : 5.0f;
            const float scale = std::min((r.right - r.left - margin * 2) / (source.right - source.left),
                                         (r.bottom - r.top - margin * 2) / (source.bottom - source.top));
            const float w = (source.right - source.left) * scale, h = (source.bottom - source.top) * scale;
            const float x = (r.left + r.right - w) * 0.5f, y = (r.top + r.bottom - h) * 0.5f;
            target_->DrawBitmap(image.bitmap.Get(), D2D1::RectF(x, y, x + w, y + h), state.applying && !selected ? 0.55f : 1.0f,
                                 D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            }
        } else if (!live && state.missing.contains(asset.id)) // No small picture of it: what it is, not a wait without an end.
            drawPlaceGlyph(asset.preview.empty() ? file_browser::Icon::pictures : file_browser::Icon::videos, (r.left + r.right) * 0.5f, center(r), shade(0.5f));
        else if (!live && !asset.current) pulse(r, i);
        outline(r, shade(1, 0.12f + 0.36f * hv), 1.0f + 0.9f * hv); // Hover rim; focused outline springs on its own (below).
        float badge_left = r.left + 10;
        if (asset.animated) { // The badge also identifies animations before hover.
            const settings_ui::Rect badge{badge_left, r.top + 10, badge_left + 110, r.top + 38};
            fill(badge, shade(0.04f, 0.72f), 14);
            textLine(tr(L"Animowana"), badge.left, center(badge), badge.right - badge.left, toast_sub_font_.Get(), shade(0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
            badge_left = badge.right + 6;
        }
        if (asset.width >= 3840 || asset.height >= 2160) {
            const settings_ui::Rect badge{badge_left, r.top + 10, badge_left + 46, r.top + 38};
            fill(badge, shade(0.04f, 0.72f), 14);
            textLine(L"4K", badge.left, center(badge), badge.right - badge.left, toast_sub_font_.Get(), shade(0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        if (asset.id == state.applied_id) {
            const float x = r.right - 20, y = r.top + 20;
            brush(shade(0.95f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 11, 11), solid_.Get());
            line(x - 5, y, x - 1, y + 4, shade(0.10f), 1.7f);
            line(x - 1, y + 4, x + 6, y - 4, shade(0.10f), 1.7f);
        }
        // ScreenScraper / ES-DE media carry no dimensions: their source label alone; the art in use says so.
        const auto size = asset.width && asset.height ? std::to_wstring(asset.width) + L" × " + std::to_wstring(asset.height) : std::wstring{};
        const std::wstring about = asset.current ? (asset.id == state.applied_id ? std::wstring(tr(L"W użyciu")) : std::wstring{}) :
                                   size.empty() ? asset.author : size + (asset.author.empty() ? L"" : L" · " + asset.author);
        text(about, r.left + 3, r.bottom + 8, r.right - r.left - 6, 27, toast_sub_font_.Get(), shade(selected ? 0.72f : 0.44f));
    }
    // The page on its way: the cells it will fill pulse after the pictures there are.
    if (state.loading || state.loading_more)
        for (size_t i = state.assets.size(); i < state.assets.size() + 40; ++i) {
            const auto r = layout.cell(i, scroll);
            if (r.top >= layout.bottom()) break;
            if (r.bottom >= layout.top) pulse(r, i);
        }
    // The focused picture's outline, springing from one to the next (ViewContext::artwork_cell_glide).
    if (focus_cell) {
        auto r = *focus_cell;
        if (const auto& glide = context_->artwork_cell_glide) r = {glide->left, glide->top, glide->right, glide->bottom};
        outline(r, shade(0.95f, 0.85f), 2.5f);
    }
    target_->PopAxisAlignedClip();
    const float maximum = layout.maxScroll(state.assets.size());
    draw(ui::Scrollbar{.x = layout.right() + 15, .top = layout.top, .bottom = layout.bottom(), .offset = scroll, .range = maximum});
    // "Źródło"'s open list over the gallery: smooth dropdown entrance, focused row lit, active checked.
    if (state.provider_open && state.providerChoice()) {
        const float ease = modalEntrance(16, 0.14f);
        const auto list = layout.providerList();
        D2D1_MATRIX_3X2_F pbase{}; target_->GetTransform(&pbase);
        const bool pfading = ease < 0.999f;
        target_->SetTransform(D2D1::Matrix3x2F::Translation(0, -10.0f * (1.0f - ease)) * pbase);
        if (pfading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
        tvModalShadow(box(list), 16, ease);
        fill(list, shade(0.09f, 0.98f), 16);
        if (panel_borders_) { brush(shade(1, 0.16f)); target_->DrawRoundedRectangle(corners::rect(box(list), 16, 16), solid_.Get(), 1.0f); }
        const auto offered = state.shown();
        for (int i = 0; i < static_cast<int>(offered.size()); ++i) {
            const auto r = layout.providerRow(i);
            const bool focused = state.provider_row == i;
            const auto row_ink = draw(ui::Entry{.r = r, .focused = focused});
            const auto provider = offered[static_cast<size_t>(i)];
            textLine(artwork_ui::providerName(provider), r.left + 18, center(r), r.right - r.left - 60, menu_font_.Get(), focused ? row_ink : shade(0.91f));
            if (provider == state.activeProvider()) {
                const float y = center(r);
                const auto mark = focused ? shade(0.08f) : uiAccent();
                line(r.right - 31, y, r.right - 26, y + 5, mark, 2);
                line(r.right - 26, y + 5, r.right - 17, y - 5, mark, 2);
            }
        }
        if (pfading) target_->PopLayer();
        target_->SetTransform(pbase);
    }
    if (!state.local_open) return;
    // "Z dysku…" panel: smooth modal entrance, artwork type choices, then "Wskaż plik…".
    const float lease = modalEntrance(17, 0.16f);
    brush(shade(0, 0.78f * lease));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    const auto panel = layout.localPanel();
    D2D1_MATRIX_3X2_F lbase{}; target_->GetTransform(&lbase);
    const float lscale = 0.96f + 0.04f * lease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(lscale, lscale, D2D1::Point2F((panel.left + panel.right) * 0.5f, (panel.top + panel.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 14.0f * (1.0f - lease)) * lbase);
    tvModalShadow(box(panel), 18, lease);
    const bool lfading = lease < 0.999f;
    if (lfading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), lease), nullptr);
    fill(panel, shade(0.07f), 18);
    if (panel_borders_) {
        brush(shade(1, 0.16f)); // Panel corners (18), not the 12 px of outline().
        target_->DrawRoundedRectangle(corners::rect(box(panel), 18, 18), solid_.Get(), 1.0f);
    }
    textGroup(tr(L"Grafika z dysku"), {}, panel.left + 28, panel.top + 28, panel.right - panel.left - 56,
              category_font_.Get(), shade(0.95f), settings_body_font_.Get(), shade(0.62f), 1, true);
    for (int i = 0; i < static_cast<int>(artwork_ui::kinds.size()); ++i) {
        const auto r = layout.localChoice(i);
        const bool focused = state.local_row == i, chosen = state.local_kind == i;
        fill(r, shade(1, focused ? 0.11f : 0.05f), 14);
        if (chosen) { brush(uiAccent(0.9f)); target_->DrawRoundedRectangle(corners::rect(box(r), 14, 14), solid_.Get(), 2.0f); }
        drawKindIllustration(artwork_ui::kinds[static_cast<size_t>(i)], r.left + 34, r.top + 18, r.right - 34, r.bottom - 52, focused || chosen);
        textLine(tr(artwork_ui::names[i]), r.left + 12, r.bottom - 26, r.right - r.left - 24, settings_body_font_.Get(), shade(0.91f), DWRITE_TEXT_ALIGNMENT_CENTER);
        drawSetDot(r.right - 20, r.top + 20, state.custom[static_cast<size_t>(i)], shade(0.9f)); // Set already: a filled dot.
    }
    textLine(tr(L"Pełna kropka: grafika już ustawiona"), panel.left + 28, layout.localPick().top - 11, panel.right - panel.left - 56,
             toast_sub_font_.Get(), shade(0.5f));
    const auto pick = layout.localPick();
    const bool pick_focus = state.local_row == artwork_ui::State::local_pick_row;
    const auto pick_ink = drawButton(box(pick), pick_focus ? 1.0f : 0.0f, 1, false);
    textLine(tr(L"Wskaż plik…"), pick.left, center(pick), pick.right - pick.left, button_font_.Get(), pick_ink);
    if (lfading) target_->PopLayer();
    target_->SetTransform(lbase);
}
