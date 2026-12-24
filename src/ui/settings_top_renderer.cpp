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
    for (int i = 0; i < static_cast<int>(categories.size()); ++i) {
        if (!categoryOpen(i)) continue;
        const auto r = layout.categoryRail(i);
        if (r.right < 0 || r.left > viewport_.width) continue;
        const bool open = state.category == i, focused = open && !state.backFocused();
        constexpr float radius = 18;
        if (!open) draw(ui::Card{.r = r, .radius = radius});
        else fill(r, gray(std::lerp(1.0f, 0.93f, focused ? solid : 0.0f), std::lerp(0.17f, 1.0f, focused ? solid : 0.0f)), radius);
        const auto label = open ? gray(std::lerp(0.98f, 0.08f, focused ? solid : 0.0f)) : gray(0.66f);
        const float cx = (r.left + r.right) * 0.5f, cy = r.top + 37;
        D2D1_MATRIX_3X2_F upright{};
        target_->GetTransform(&upright);
        target_->SetTransform(D2D1::Matrix3x2F::Scale(1.3f, 1.3f, D2D1::Point2F(cx, cy)) * upright);
        drawSettingsIcon(i, cx, cy, label);
        target_->SetTransform(upright);
        labelLine(tr(categories[i].title), r.left + 7, r.bottom - 21, r.right - r.left - 14, toast_sub_font_.Get(), label, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    target_->PopAxisAlignedClip();
}

// Pasek i widżety: what the home looks like with the bottom bar and the drawer (0), and with everything in the side
// panel (1). Scene space is 240 x 135.
void Renderer::drawPanelScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    const OwnColours own(*this);
    const float scale = (picture.right - picture.left) / 240.0f;
    const auto at = [&](float x, float y, float w, float h) { return D2D1::RectF(picture.left + x * scale, picture.top + y * scale, picture.left + (x + w) * scale, picture.top + (y + h) * scale); };
    const auto rect = [&](float x, float y, float w, float h, D2D1_COLOR_F ink, float radius = 2.5f) { brush(ink); target_->FillRoundedRectangle(corners::rect(at(x, y, w, h), radius * scale, radius * scale), solid_.Get()); };
    const auto ease = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); };
    // At rest everything stands open; with the focus it slides in again, the bar first.
    const float loop = std::fmod(time, 5.0f), bar_in = emphasis > 0.5f && time > 0 ? ease(loop / 0.5f) : 1.0f, panel_in = emphasis > 0.5f && time > 0 ? ease((loop - (option ? 0.0f : 0.7f)) / 0.5f) : 1.0f;
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> rounded;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(picture, 14, 14), rounded.GetAddressOf()))) return;
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), rounded.Get()), nullptr);
    rect(0, 0, 240, 135, D2D1::ColorF(0.045f, 0.055f, 0.07f), 0);
    // The home behind: a wide card and posters, tiles under them.
    const auto quiet = [](float v) { return D2D1::ColorF(v * 0.95f, v, v * 1.08f); };
    rect(10, 16, 66, 42, quiet(0.25f), 4);
    for (int i = 0; i < 5; ++i) rect(80 + static_cast<float>(i) * 32, 16, 28, 42, quiet(0.17f), 4);
    for (int row = 0; row < 2; ++row) for (int i = 0; i < 5; ++i) rect(10 + static_cast<float>(i) * 45, 64 + static_cast<float>(row) * 25, 41, 21, quiet(0.13f), 3.5f);
    rect(0, 0, 240, 135, D2D1::ColorF(0, 0, 0, 0.32f * panel_in), 0);
    const auto accent = uiAccent();
    const float w = option ? 82.0f : 68.0f, x = 240 - w * panel_in;
    rect(x, -2, w + 6, 139, D2D1::ColorF(0.10f, 0.112f, 0.135f), 0);
    rect(x + 7, 10, 24, 8, gray(0.9f), 1.5f); // The clock.
    if (option) for (int i = 0; i < 4; ++i) rect(x + 7 + static_cast<float>(i) * 13.6f, 23, 11.6f, 10, i ? gray(0.27f) : gray(0.52f), 2.5f);
    const float top = option ? 38.0f : 25.0f;
    for (int row = 0; row < 4; ++row) for (int column = 0; column < 2; ++column) {
        if (row == 2 && column) continue;
        const float tile_w = row == 2 ? 53.0f : 25.5f;
        rect(x + 7 + static_cast<float>(column) * 27.5f, top + static_cast<float>(row) * 26, tile_w, 23, gray(0.24f), 3.5f);
    }
    if (option) { // Its rail: the lit section steps down.
        rect(x + 67, -2, 1, 139, gray(1, 0.14f), 0);
        const int lit = emphasis > 0.5f && time > 0 ? static_cast<int>(loop / 0.9f) % 5 : 0;
        for (int i = 0; i < 6; ++i) rect(x + 70.5f, 11 + static_cast<float>(i) * 13, 8, 8, i == lit ? accent : gray(0.42f), 2.2f);
        rect(x + 70.5f, 105, 8, 8, gray(0.42f), 2.2f); rect(x + 70.5f, 118, 8, 8, gray(0.42f), 2.2f);
    } else { // The bottom bar: round buttons in a pill.
        const float y = 135 - 22 * bar_in;
        rect(28, y, 116, 17, D2D1::ColorF(0.14f, 0.155f, 0.185f), 8.5f);
        for (int i = 0; i < 7; ++i) { brush(i == 3 ? accent : gray(0.45f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(picture.left + (39 + static_cast<float>(i) * 15.7f) * scale, picture.top + (y + 8.5f) * scale), 4.6f * scale, 4.6f * scale), solid_.Get()); }
    }
    target_->PopLayer();
}

// Szczegóły gry: the whole page (0), or a card over the home (1). Scene space is 240 x 135.
void Renderer::drawDetailsScene(int option, D2D1_RECT_F picture) {
    const OwnColours own(*this);
    const float scale = (picture.right - picture.left) / 240.0f;
    const auto rect = [&](float x, float y, float w, float h, D2D1_COLOR_F ink, float radius = 2.5f) {
        brush(ink);
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(picture.left + x * scale, picture.top + y * scale, picture.left + (x + w) * scale, picture.top + (y + h) * scale), radius * scale, radius * scale), solid_.Get());
    };
    const auto quiet = [](float v) { return D2D1::ColorF(v * 0.95f, v, v * 1.08f); };
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> rounded;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(picture, 14, 14), rounded.GetAddressOf()))) return;
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), rounded.Get()), nullptr);
    rect(0, 0, 240, 135, D2D1::ColorF(0.045f, 0.055f, 0.07f), 0);
    float x = 0, y = 0, k = 1;
    if (option) { // The home behind, dimmed.
        rect(10, 16, 66, 42, quiet(0.15f), 4);
        for (int i = 0; i < 5; ++i) rect(80 + static_cast<float>(i) * 32, 16, 28, 42, quiet(0.11f), 4);
        for (int row = 0; row < 2; ++row) for (int i = 0; i < 5; ++i) rect(10 + static_cast<float>(i) * 45, 64 + static_cast<float>(row) * 25, 41, 21, quiet(0.09f), 3.5f);
        x = 31; y = 12; k = 0.74f;
        rect(x - 3, y - 2, 240 * k + 6, 135 * k + 7, D2D1::ColorF(0, 0, 0, 0.35f), 9);
    }
    const auto page = [&](float px, float py, float w, float h, D2D1_COLOR_F ink, float radius = 2.5f) { rect(x + px * k, y + py * k, w * k, h * k, ink, radius * k); };
    // The page: the game's picture with the title, the buttons and the cards over its foot.
    page(0, 0, 240, 135, D2D1::ColorF(0.13f, 0.20f, 0.27f), option ? 9.0f : 0.0f);
    page(120, 0, 120, 78, D2D1::ColorF(0.19f, 0.30f, 0.38f), option ? 9.0f : 0.0f);
    page(0, 78, 240, 57, D2D1::ColorF(0.06f, 0.075f, 0.095f), option ? 9.0f : 0.0f);
    page(14, 32, 78, 15, gray(0.95f), 2);
    page(14, 53, 52, 5, gray(0.62f), 1.5f);
    page(14, 66, 40, 14, uiAccent(), 7);
    page(58, 66, 14, 14, gray(0.42f), 7);
    page(76, 66, 14, 14, gray(0.42f), 7);
    page(14, 90, 124, 34, gray(0.20f), 4);
    page(144, 90, 82, 34, gray(0.20f), 4);
    target_->PopLayer();
}

// Menu gry: beside the cover (0), a large window (1), a column from the right (2). Scene space is 240 x 135.
void Renderer::drawMenuScene(int option, D2D1_RECT_F picture, float time, float emphasis) {
    const OwnColours own(*this);
    const float scale = (picture.right - picture.left) / 240.0f;
    const auto rect = [&](float x, float y, float w, float h, D2D1_COLOR_F ink, float radius = 2.5f) {
        brush(ink);
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(picture.left + x * scale, picture.top + y * scale, picture.left + (x + w) * scale, picture.top + (y + h) * scale), radius * scale, radius * scale), solid_.Get());
    };
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> rounded;
    if (FAILED(factory_->CreateRoundedRectangleGeometry(corners::rect(picture, 14, 14), rounded.GetAddressOf()))) return;
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), rounded.Get()), nullptr);
    // At rest the menu stands open; with the focus it comes in again and its choice steps down.
    const bool moving = emphasis > 0.5f && time > 0;
    const float loop = std::fmod(time, 5.0f), t = std::clamp(loop / 0.45f, 0.0f, 1.0f), in = moving ? t * t * (3 - 2 * t) : 1.0f;
    const int lit = moving ? static_cast<int>(loop / 1.0f) % 4 : 0;
    const auto quiet = [](float v) { return D2D1::ColorF(v * 0.95f, v, v * 1.08f); };
    rect(0, 0, 240, 135, D2D1::ColorF(0.045f, 0.055f, 0.07f), 0);
    for (int i = 0; i < 5; ++i) rect(12 + static_cast<float>(i) * 45, 34, 40, 56, quiet(i == 1 ? 0.34f : 0.17f), 4);
    rect(12, 98, 70, 6, quiet(0.3f), 2); rect(12, 109, 46, 4, quiet(0.2f), 2);
    if (option) rect(0, 0, 240, 135, D2D1::ColorF(0, 0, 0, (option == 1 ? 0.55f : 0.34f) * in), 0);
    const auto plate = D2D1::ColorF(0.13f, 0.143f, 0.17f, in);
    const auto rows = [&](float x, float y, float w, float h, float step, bool icons) {
        for (int i = 0; i < 4; ++i) {
            const float top = y + static_cast<float>(i) * step;
            const bool here = i == lit;
            rect(x, top, w, h, here ? gray(0.92f, in) : gray(1, 0.06f * in), h * 0.5f);
            const auto ink = here ? D2D1::ColorF(0.1f, 0.11f, 0.13f, in) : gray(0.6f, in);
            if (icons) rect(x + 5, top + h * 0.5f - 2.5f, 5, 5, ink, 2.5f);
            rect(x + (icons ? 15.0f : 6.0f), top + h * 0.5f - 1.3f, w * (i % 2 ? 0.34f : 0.46f), 2.6f, ink, 1.3f);
        }
    };
    if (option == 0) {
        const float y = 30 + (1 - in) * 5;
        rect(100, y, 62, 58, plate, 5);
        rows(104, y + 5, 54, 10, 12.6f, false);
    } else if (option == 1) {
        const float y = 14 + (1 - in) * 6;
        rect(62, y, 116, 107, plate, 7);
        rect(70, y + 8, 17, 17, quiet(0.42f), 3); rect(92, y + 11, 46, 5, gray(0.9f, in), 1.5f); rect(92, y + 19, 26, 3, gray(0.55f, in), 1.5f);
        rows(70, y + 32, 100, 14, 17, true);
    } else {
        const float x = 240 - 84 * in;
        rect(x, -4, 90, 143, D2D1::ColorF(0.10f, 0.112f, 0.135f), 0);
        rect(x + 8, 10, 17, 17, quiet(0.42f), 3); rect(x + 30, 13, 40, 5, gray(0.9f), 1.5f); rect(x + 30, 21, 24, 3, gray(0.55f), 1.5f);
        rows(x + 8, 36, 68, 14, 18, true);
    }
    target_->PopLayer();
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
        if (item.id == settings_ui::Id::details_mode) drawDetailsScene(i, picture);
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
