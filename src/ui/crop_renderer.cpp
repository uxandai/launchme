#include "renderer.hpp"

#include <algorithm>

void Renderer::drawCropEditor() {
    if (!context_->crop_editor) return;
    const auto& state = *context_->crop_editor;
    // In a desktop sheet its title and ✕ stand for the heading and Back.
    const bool desktop = context_->desktop_embed != nullptr;
    const crop_ui::Layout layout{viewport_.width, viewport_.height, desktop, state.background ? state.aspect : 1.0f};
    const auto white = palette::text(), muted = palette::muted();
    const auto btnHover = [&](uint32_t id, D2D1_RECT_F r, bool hovered) {
        const float hv = smoothHover(id, hovered);
        if (hv <= 0.003f) return;
        const float rad = (r.bottom - r.top) * 0.5f;
        const auto shape = corners::rect(r, rad, rad);
        brush(palette::gray(1, 0.09f * hv));
        target_->FillRoundedRectangle(shape, solid_.Get());
        brush(palette::gray(1, 0.28f * hv));
        target_->DrawRoundedRectangle(shape, solid_.Get(), 1.25f);
    };
    const auto drawGrid = [&](D2D1_RECT_F r, float alpha) {
        if (!state.adjustable() || alpha <= 0.003f) return;
        const float w = r.right - r.left, h = r.bottom - r.top;
        for (int k = 1; k <= 2; ++k) {
            const float x = r.left + w * (static_cast<float>(k) / 3.0f);
            const float y = r.top + h * (static_cast<float>(k) / 3.0f);
            line(x, r.top + 6, x, r.bottom - 6, palette::gray(1, alpha), 1.0f);
            line(r.left + 6, y, r.right - 6, y, palette::gray(1, alpha), 1.0f);
        }
    };
    const auto drawPreviewOutline = [&](D2D1_RECT_F r, float radius) {
        Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> shape;
        if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(r, radius, radius), shape.GetAddressOf())))
            drawCoverOutline(shape.Get(), D2D1::ColorF(0.95f, 0.96f, 0.98f), 1.0f, true);
    };
    if (!desktop) {
        const auto back = layout.back();
        // Back: a glass circle with a back arrow, white while it has the focus (Up from "Automatyczny").
        const auto circle = backCircle(back.left, back.top, back.right, back.bottom);
        const bool back_focused = state.control == crop_ui::State::back;
        const auto back_ink = drawButton(circle, back_focused ? 1.0f : 0.0f, 1, false);
        btnHover(0x7200u, circle, context_->crop_hover == -1 && !back_focused);
        const float back_y = (back.top + back.bottom) * 0.5f;
        drawBackArrow(circle, back_ink);
        // The heading sits on the back button's centre line (as in the device panels).
        textLine(state.background ? tr(L"Kadr tła") : tr(L"Kadr"), back.right + 28, back_y, 800, settings_heading_font_.Get(), white);
    }
    const auto preview = layout.preview();
    const float grid_alpha = state.dragging ? 0.30f : state.control == -1 ? 0.22f : 0.11f;
    ID2D1Bitmap* background = state.background && !heroes_.empty() ? heroes_[0].bitmap.Get() : nullptr;
    if (!state.loading && state.error.empty() && state.background && background) {
        // What a screen shows of the background: the window at the focus, cover-fit into the preview.
        const auto pixels = background->GetSize();
        const float pw = preview.right - preview.left, ph = preview.bottom - preview.top;
        const float scale = std::max(pw / pixels.width, ph / pixels.height);
        const float w = pixels.width * scale, h = pixels.height * scale;
        const float x = preview.left + std::clamp(pw * 0.5f - state.focus.x * w, pw - w, 0.0f);
        const float y = preview.top + std::clamp(ph * 0.5f - state.focus.y * h, ph - h, 0.0f);
        const auto pr = D2D1::RectF(preview.left, preview.top, preview.right, preview.bottom);
        target_->PushAxisAlignedClip(pr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target_->DrawBitmap(background, D2D1::RectF(x, y, x + w, y + h), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        drawGrid(pr, grid_alpha);
        target_->PopAxisAlignedClip();
        brush(palette::gray(1, 0.18f));
        target_->DrawRectangle(pr, solid_.Get(), 1);
        if (state.control == -1 && !context_->desktop_window)
            drawPreviewOutline(D2D1::RectF(preview.left - 4, preview.top - 4, preview.right + 4, preview.bottom + 4), 10.0f);
    } else if (!state.background && cards_ && !cards_->empty() && !state.loading && state.error.empty()) {
        auto card = (*cards_)[0]; card.x = preview.left; card.y = preview.top; card.size = layout.size(); card.opacity = card.cover_opacity = 1;
        drawCard(card, 0);
        const auto pr = D2D1::RectF(preview.left, preview.top, preview.right, preview.bottom);
        drawGrid(pr, grid_alpha);
        if (state.control == -1 && !context_->desktop_window) // Unified cover outline on the preview.
            drawPreviewOutline(D2D1::RectF(preview.left - 4, preview.top - 4, preview.right + 4, preview.bottom + 4), 16.0f);
    } else if (state.loading || state.error.empty()) drawSkeletonRect(D2D1::RectF(preview.left, preview.top, preview.right, preview.bottom), 16);
    else text(state.error, preview.left, preview.top + layout.size() * 0.4f,
                preview.right - preview.left, 110, menu_font_.Get(), muted);
    const auto title = layout.title();
    settings_heading_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    text(state.game.name, title.left, title.top, title.right - title.left, title.bottom - title.top, settings_heading_font_.Get(), white);
    settings_heading_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    // Glass pills, the focused one white; dimmed while the image is loading or failed.
    const bool enabled = !state.loading && state.error.empty();
    for (int i = 0; i < 2; ++i) {
        const auto r = layout.button(i);
        const auto br = D2D1::RectF(r.left, r.top, r.right, r.bottom);
        const bool focused = state.control == i;
        const auto ink = i == 1 ? drawPrimary(br, focused ? 1.0f : 0.0f, 1, false, enabled) : drawButton(br, focused ? 1.0f : 0.0f, 1, false, false, enabled);
        btnHover(0x7201u + static_cast<uint32_t>(i), br, enabled && context_->crop_hover == i && !focused);
        const float inset = (r.bottom - r.top) * 0.5f; // Content keeps clear of the rounded ends.
        text(i == 0 ? (state.background ? tr(L"Wyśrodkuj") : tr(L"Automatyczny")) : tr(L"Zapisz kadr"), r.left + inset, r.top, r.right - r.left - 2 * inset,
             r.bottom - r.top, action_font_.Get(), ink);
    }
    if (!state.loading && state.error.empty() && !state.adjustable())
        text(state.background ? tr(L"Tło ma już kształt ekranu.") : tr(L"Okładka jest kwadratowa."), title.left, layout.button(1).bottom + 24,
             title.right - title.left, 30, settings_body_font_.Get(), muted);
}
