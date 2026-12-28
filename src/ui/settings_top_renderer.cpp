// Ustawienia with the categories along the top (Interfejs → Ikony ustawień na górze): a row of tiles that slides
// sideways, the open category in the middle. And the pictured choice of the side panel (Control::pictures).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "side_panel.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;
using palette::gray;

void Renderer::drawSettingsTopRail(const settings_ui::Layout& layout, float solid) {
    using namespace settings_ui;
    const auto& state = context_->settings_state;
    const auto fill = [&](Rect r, D2D1_COLOR_F ink, float radius) { brush(ink); target_->FillRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get()); };
    const auto back = layout.backButton();
    const auto ink = drawButton(box(back), state.backFocused() ? solid : 0.0f, 1, false);
    drawBackArrow(box(back), ink, 6.0f);
    textLine(tr(L"Ustawienia"), back.right + 16, (back.top + back.bottom) * 0.5f, 420, category_active_font_.Get(), gray(0.96f));
    target_->PushAxisAlignedClip(D2D1::RectF(0, layout.categoryRail(0).top - 14, viewport_.width, layout.categoryRail(0).bottom + 16), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float shift = context_->settings_motion ? layout.topScroll() - context_->settings_motion->top_scroll : 0;
    for (int i = 0; i < static_cast<int>(categories.size()); ++i) {
        if (!categoryOpen(i)) continue;
        auto r = layout.categoryRail(i);
        r.left += shift; r.right += shift;
        if (r.right < 0 || r.left > viewport_.width) continue;
        const bool open = state.category == i, focused = open && !state.backFocused();
        constexpr float radius = 18;
        if (!open) draw(ui::Card{.r = r, .radius = radius});
        else fill(r, gray(std::lerp(1.0f, 0.93f, focused ? solid : 0.0f), std::lerp(0.17f, 1.0f, focused ? solid : 0.0f)), radius);
        const auto label = open ? gray(std::lerp(0.98f, 0.08f, focused ? solid : 0.0f)) : gray(0.78f);
        const float cx = (r.left + r.right) * 0.5f, cy = r.top + 42;
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(1.65f, 1.65f, D2D1::Point2F(cx, cy)) * upright);
        drawSettingsIcon(i, cx, cy, label);
        target_->SetTransform(upright);
        fadingLine(tr(categories[i].title), r.left + 7, r.bottom - 25, r.right - r.left - 14, menu_font_.Get(), label, open, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    target_->PopAxisAlignedClip();
}

// A row of pictures to choose from (Control::pictures): its words at the top, a picture with a title and a line for
// each value under them.
void Renderer::drawSettingsPictures(const settings_ui::Layout& layout, int row, float scroll, bool focused) {
    const auto& item = (*context_->settings_rows)[static_cast<size_t>(row)];
    const int count = static_cast<int>(item.choices.size());
    for (int i = 0; i < count; ++i) {
        const auto r = layout.picture(row, scroll, i, count);
        const bool chosen = item.choice == i;
        const float picture_h = (r.right - r.left) * 9.0f / 16.0f;
        const auto picture = D2D1::RectF(r.left, r.top, r.right, r.top + picture_h);
        if (item.id == settings_ui::Id::launch_tv_mode) drawFaceScene(i, picture, chosen ? 1.0f : 0.0f);
        else if (item.id == settings_ui::Id::details_mode) drawDetailsScene(i, picture, chosen ? 1.0f : 0.0f);
        else if (item.id == settings_ui::Id::menu_dialog) drawMenuScene(i, picture, chosen && focused ? elapsed_ : 0.0f, chosen ? 1.0f : 0.0f);
        else if (item.id == settings_ui::Id::panel_mode) drawPanelScene(i, picture, chosen && focused ? elapsed_ : 0.0f, chosen ? 1.0f : 0.0f);
        const auto shape = corners::rect(picture, 14, 14);
        brush(gray(1, 0.14f)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1);
        if (chosen) {
            const float out = focusOutset(3.0f);
            Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> ring;
            if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(corners::rect(D2D1::RectF(picture.left - out, picture.top - out, picture.right + out, picture.bottom + out), 14 + out, 14 + out), ring.GetAddressOf())))
                drawCoverOutline(ring.Get(), uiAccent(), focused ? 1.0f : 0.6f, false);
        }
        const float text_y = r.top + picture_h + 14;
        textGroup(item.choices[static_cast<size_t>(i)].label, item.choices[static_cast<size_t>(i)].detail, r.left + (chosen ? 34.0f : 4.0f), text_y, r.right - r.left - 38, menu_font_.Get(), gray(chosen ? 0.98f : 0.8f),
                  toast_sub_font_.Get(), gray(0.6f), 1, true);
        if (chosen) draw(ui::Check{.x = r.left + 13, .y = text_y + 12});
    }
}
