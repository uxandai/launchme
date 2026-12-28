// Settings 2.0: tiled rows (sound sources, controller gallery) and the category icons of the rail.
// Geometry: settings_ui::Layout::tile (shared with clicks and the focus).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "controller_picture.hpp"
#include "desktop_sheet.hpp"
#include "phosphor_icons.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
using palette::gray;
using render_detail::box;
}

void Renderer::drawControllerPicture(devices::Picture picture, D2D1_RECT_F area) {
    const float w = area.right - area.left, h = area.bottom - area.top;
    if (w < 4 || h < 4) return;
    if (picture == devices::Picture::none) picture = devices::Picture::generic;
    const auto fallback = [&] {
        // Every family has drawn art (a neutral pad for unknown devices); keep its 440 x 300 proportions.
        const float aspect = 440.0f / 300.0f;
        const float dw = std::min(w, h * aspect), dh = dw / aspect;
        const float x = area.left + (w - dw) * 0.5f, y = area.top + (h - dh) * 0.5f;
        drawControllerArt(picture, D2D1::RectF(x, y, x + dw, y + dh));
    };
    const auto found = platform_badges_.find(L"controller:" + std::to_wstring(static_cast<int>(picture)));
    if (found != platform_badges_.end() && found->second.bitmap) {
        // The downloaded photo, trimmed to the pad itself.
        const auto size = found->second.bitmap->GetSize();
        const auto source = controllerPictureSource(picture, size,
            found->second.has_ink_bounds ? found->second.ink_bounds : D2D1::RectF(0, 0, size.width, size.height));
        const float sw = source.right - source.left, sh = source.bottom - source.top;
        if (sw <= 0 || sh <= 0) return;
        const float scale = std::min(w / sw, h / sh), iw = sw * scale, ih = sh * scale;
        const float x = area.left + (w - iw) * 0.5f, y = area.top + (h - ih) * 0.5f;
        auto& photo = found->second;
        if (photo.revealed == std::chrono::steady_clock::time_point{}) photo.revealed = std::chrono::steady_clock::now();
        const float amount = moves() ? reveal(photo) : 1.f;
        if (amount < 1.f) {
            ui_animating_ = true;
            const Moved out(*this, D2D1::IdentityMatrix(), 1.f - amount);
            fallback();
        }
        target_->DrawBitmap(photo.bitmap.Get(), D2D1::RectF(x, y, x + iw, y + ih), amount, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, source);
        return;
    }
    fallback();
}

void Renderer::drawSettingsTiles(const settings_ui::Layout& layout, const settings_ui::Row& row, int index, float scroll, bool focused) {
    using namespace settings_ui;
    const auto& state = context_->settings_state;
    const int count = static_cast<int>(row.tiles.size());
    if (!count) return;
    const int focus = std::clamp(state.tile, 0, count - 1);
    const auto fill = [&](Rect r, D2D1_COLOR_F ink, float radius) {
        brush(ink); target_->FillRoundedRectangle(corners::rect(box(r), radius, radius), solid_.Get());
    };
    const auto chevron = [&](float x, float y, int direction, D2D1_COLOR_F ink) {
        line(x - 4 * direction, y - 6, x + 2 * direction, y, ink, 1.8f);
        line(x + 2 * direction, y, x - 4 * direction, y + 6, ink, 1.8f);
    };
    const auto accent = uiAccent();
    const auto body = settings_body_font_.Get();
    std::optional<Moved> gallery;
    if (row.control == Control::pads && moves()) {
        const float appear = smoothHover(0x706164735f726f77ull, count > 1);
        if (count > 1 && appear < 1.f)
            gallery.emplace(*this, D2D1::Matrix3x2F::Translation(0, 6 * (1 - appear)), .12f + .88f * appear);
    }
    const int first = layout.firstTile(row.control, count, focus), end = std::min(count, first + layout.visibleTiles(row.control, count));
    for (int which = first; which < end; ++which) {
        const auto& tile = row.tiles[which];
        const auto t = layout.tile(index, scroll, row.control, which, count, focus);
        const bool lit = focused && which == focus;
        if (row.control == Control::sources) {
            // A card: the focused one lighter (accent-tinted while editing), without a focus outline.
            draw(ui::Card{.r = t, .lit = lit ? 1.0f : 0.0f});
            if (lit && state.editing) fill(t, uiAccent(0.10f), 16);
            // Left: the direction's icon in a disc; the caption over the default device; its volume below.
            const float cx = t.left + 60, cy = t.top + 66;
            brush(gray(1, 0.07f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 32, 32), solid_.Get());
            D2D1_MATRIX_3X2_F previous{}; target_->GetTransform(&previous);
            target_->SetTransform(D2D1::Matrix3x2F::Scale(1.5f, 1.5f, D2D1::Point2F(cx, cy)) * previous);
            drawAudioIcon(cx, cy, tile.input, tile.muted, tile.muted ? accent : gray(0.9f));
            target_->SetTransform(previous);
            const float text_left = t.left + 116, text_right = t.right - (tile.action.empty() ? 24 : 128);
            textLine(tile.caption, text_left, t.top + 38, text_right - text_left, body, gray(0.55f));
            textGroup(tile.title, tile.value, text_left, t.top + 56, text_right - text_left,
                      category_font_.Get(), gray(0.96f), toast_sub_font_.Get(), gray(0.52f), 1, true);
            if (!tile.action.empty()) {
                const Rect change{t.right - 116, t.top + 22, t.right - 20, t.top + 62};
                // A glass pill (Settings is frosted already), white while its tile has the focus.
                const auto ink = drawButton(box(change), lit && !state.editing ? 1.0f : 0.0f, 1, false);
                fadingLine(tile.action, change.left + 12, (change.top + change.bottom) * 0.5f, change.right - change.left - 36, menu_font_.Get(), ink, lit);
                chevron(change.right - 18, (change.top + change.bottom) * 0.5f, 1, ink);
            }
            const float y = t.bottom - 34, bar_left = t.left + 26, bar_right = t.right - 128;
            draw(ui::Slider{.left = bar_left, .right = bar_right, .y = y, .level = tile.level, .available = tile.level >= 0, .muted = tile.muted});
            const std::wstring level = tile.level < 0 ? L"-" : tile.muted ? std::wstring(tr(L"Wyciszone")) :
                                       std::to_wstring(static_cast<int>(std::lround(tile.level * 100))) + L"%";
            labelLine(level, bar_right + 12, y, t.right - bar_right - 32, body, gray(0.8f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            continue;
        }
        drawPadTile(tile, t, lit);
    }
    if (row.control == Control::pads && focused) drawPadFocus(layout.tile(index, scroll, row.control, focus, count, focus));
    if (row.control == Control::pads) {
        // More pads than fit: chevrons at the gallery's edges.
        const auto r = layout.row(index, scroll);
        const float y = (r.top + r.bottom) * 0.5f;
        if (first > 0) chevron(r.left - 18, y, -1, gray(0.75f));
        if (end < count) chevron(r.right + 12, y, 1, gray(0.75f));
    }
}

// One controller tile (Settings → Kontrolery and the Kontrolery screen): a card as the sound
// sources' (a faint grey fill, lighter with the focus, and a faint edge) in the interface's tile
// shape, a dot in the pad's state colour in the corner (green connected, red not); the picture
// (photo or drawn family; a "+" for pairing), battery, name and status, then its action button.
// `lit` marks the focused tile; its frame glides between the tiles (drawPadFocus), as the
// companions' cards in Settings.
void Renderer::drawPadTile(const settings_ui::Tile& tile, settings_ui::Rect t, bool lit) {
    using namespace settings_ui;
    const auto accent = uiAccent();
    {
        const auto green = D2D1::ColorF(0.30f, 0.82f, 0.42f), red = D2D1::ColorF(0.93f, 0.33f, 0.30f);
        const auto state = tile.connected ? green : red;
        if (const auto shape = companionCardShape(box(t))) {
            brush(gray(1, lit ? 0.14f : 0.042f)); target_->FillGeometry(shape.Get(), solid_.Get());
            if (!lit) { brush(gray(1, 0.08f)); target_->DrawGeometry(shape.Get(), solid_.Get(), 1.0f); }
        }
        if (!tile.pair) {
            const float dx = t.left + 22, dy = t.top + 22;
            brush(D2D1::ColorF(state.r, state.g, state.b, 0.25f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 9, 9), solid_.Get());
            brush(state); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, dy), 5, 5), solid_.Get());
        }
    }
    // Larger tiles give the picture the extra height; the texts and the button keep their place below it.
    const float picture_bottom = t.top + std::max(106.0f, (t.bottom - t.top) - 130);
    const D2D1_RECT_F picture = D2D1::RectF(t.left + 18, t.top + 16, t.right - 18, picture_bottom);
    if (tile.pair) {
        const float cx = (picture.left + picture.right) * 0.5f, cy = (picture.top + picture.bottom) * 0.5f;
        const float radius = std::min(56.0f, (picture.bottom - picture.top) * 0.4f);
        brush(gray(1, 0.06f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get());
        brush(gray(1, lit ? 0.7f : 0.3f)); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get(), 1.4f);
        const float arm = radius * 0.32f;
        line(cx - arm, cy, cx + arm, cy, gray(0.92f), 2.6f);
        line(cx, cy - arm, cx, cy + arm, gray(0.92f), 2.6f);
    } else {
        // Disconnected or not, the pad is shown as it is: the border and the dot tell its state.
        drawControllerPicture(tile.picture, picture);
        if (tile.connected && tile.player_index > 0) {
            // Player badge (P1..P4) cleanly under the connection dot, clear of the controller picture.
            const std::wstring badge = L"P" + std::to_wstring(tile.player_index);
            const D2D1_RECT_F pr = D2D1::RectF(t.left + 10, t.top + 36, t.left + 35, t.top + 52);
            if (tile.led_color) {
                const uint32_t c = *tile.led_color;
                brush(D2D1::ColorF(((c >> 16) & 0xff) / 255.f, ((c >> 8) & 0xff) / 255.f, (c & 0xff) / 255.f, 0.30f));
            } else {
                brush(gray(1, 0.10f));
            }
            target_->FillRoundedRectangle(corners::rect(pr, 8, 8), solid_.Get());
            textLine(badge, pr.left, (pr.top + pr.bottom) * 0.5f, pr.right - pr.left, desktop_label_font_.Get(),
                     gray(0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        if (tile.connected && tile.led_color) {
            // Subtle DualSense lightbar accent centred under the controller picture.
            const uint32_t c = *tile.led_color;
            const auto led = D2D1::ColorF(((c >> 16) & 0xff) / 255.f, ((c >> 8) & 0xff) / 255.f, (c & 0xff) / 255.f, 1.0f);
            const float cx = (t.left + t.right) * 0.5f, ly = picture_bottom + 4.f;
            brush(D2D1::ColorF(led.r, led.g, led.b, 0.28f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx - 24, ly - 3.5f, cx + 24, ly + 3.5f), 3.5f, 3.5f), solid_.Get());
            brush(led);
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx - 18, ly - 2.0f, cx + 18, ly + 2.0f), 2.0f, 2.0f), solid_.Get());
        }
        if (tile.battery) {
            // Battery outline with its level, top-right over the picture.
            const float bx = t.right - 50, by = t.top + 16;
            brush(gray(0.85f)); target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(bx, by, bx + 26, by + 13), 3, 3), solid_.Get(), 1.3f);
            target_->FillRectangle(D2D1::RectF(bx + 26.5f, by + 4, bx + 29, by + 9), solid_.Get());
            const float level = std::clamp(*tile.battery / 100.0f, 0.0f, 1.0f);
            brush(*tile.battery <= 15 ? D2D1::ColorF(0.95f, 0.42f, 0.36f) : tile.charging ? accent : gray(0.9f));
            if (level > 0) target_->FillRectangle(D2D1::RectF(bx + 2.5f, by + 2.5f, bx + 2.5f + 21 * level, by + 10.5f), solid_.Get());
        }
    }
    const float text_left = t.left + 18, text_width = t.right - t.left - 36;
    labelLine(tile.title, text_left, picture_bottom + 22, text_width, menu_font_.Get(), gray(0.96f));
    drawPadStatus(tile, text_left, picture_bottom + 48, text_width, false);
    if (!tile.action.empty()) {
        const Rect action{t.left + 16, t.bottom - 58, t.right - 16, t.bottom - 16};
        // A glass pill (its panel is frosted already), white on the focused tile.
        const auto ink = drawButton(box(action), lit ? 1.0f : 0.0f, 1, false);
        const float inset = (action.bottom - action.top) * 0.5f; // Clear of the rounded ends.
        fadingLine(tile.action, action.left + inset, (action.top + action.bottom) * 0.5f, action.right - action.left - 2 * inset,
                   menu_font_.Get(), ink, lit, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void Renderer::drawPadStatus(const settings_ui::Tile& tile, float x, float y, float width, bool desktop) {
    auto* font = desktop ? desktop_small_font_.Get() : toast_sub_font_.Get();
    const auto align = desktop ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING;
    if (tile.pair || !tile.connected || tile.caption.empty()) {
        textLine(tile.value, x, y, width, font, gray(0.68f), align);
        return;
    }
    const bool live = tile.timing.bars > 0;
    const float pill = tile.caption.size() <= 3 ? 41.0f : tile.caption.size() <= 4 ? 49.0f : tile.caption.size() <= 7 ? 59.0f : live ? 80.0f : 111.0f;
    const bool plus = tile.caption == L"BT+" || tile.caption == L"USB+";
    brush(plus ? uiAccent(0.23f) : gray(1, 0.11f));
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y - 10, x + pill, y + 10), 10, 10), solid_.Get());
    textLine(tile.caption, x + 3, y, pill - 6, desktop_label_font_.Get(), gray(0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
    const float right = x + width;
    x += pill + 7;
    if (live) {
        const D2D1_COLOR_F color = tile.timing.bars >= 3 ? D2D1::ColorF(0.38f, 0.85f, 0.56f) :
            tile.timing.bars == 2 ? D2D1::ColorF(1.0f, 0.73f, 0.30f) : D2D1::ColorF(1.0f, 0.42f, 0.35f);
        for (int i = 0; i < 4; ++i) {
            const float bx = right - 79 + 5 * i;
            brush(i < tile.timing.bars ? color : gray(1, 0.2f));
            target_->FillRoundedRectangle(corners::rect(D2D1::RectF(bx, y + 2 - 3 * i, bx + 3, y + 6), 1, 1), solid_.Get());
        }
        textLine(std::wstring(tr(L"co ")) + std::to_wstring(tile.timing.interval_ms) + L" ms",
                 right - 57, y, 57, font, gray(0.82f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    const float available = right - x - (live ? 82 : 0);
    const auto battery = tile.battery ? std::to_wstring(*tile.battery) + L"%" + (tile.charging && available >= 46 ? L" ⚡" : L"") :
                         available >= 105 ? tile.value : std::wstring{};
    if (!battery.empty() && available >= 28) textLine(battery, x, y, available, font, gray(0.82f), align);
}

// The focused controller tile's frame: the companions' gliding frame (surface 4), only on the focus.
void Renderer::drawPadFocus(settings_ui::Rect t) { drawCompanionCardFocus(box(t), 4); }

void Renderer::drawSettingsIcon(int category, float cx, float cy, D2D1_COLOR_F ink) {
    using settings_ui::Category;
    // The same line icon as the desktop window's Ustawienia (Phosphor); Emulacja keeps its cartridge, which both
    // draw, and a category without one (Zgodność) its own drawing below.
    if (const wchar_t glyph = desktop_ui::settings_sheet::categoryGlyph(category);
        static_cast<Category>(category) != Category::emulation && phosphor_icons::find(glyph)) {
        desktopGlyph(glyph, cx, cy, 22, ink);
        return;
    }
    brush(ink);
    const auto rounded = [&](float l, float t, float r, float b, float radius, float width = 1.8f) {
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(cx + l, cy + t, cx + r, cy + b), radius, radius), solid_.Get(), width);
    };
    switch (static_cast<Category>(category)) {
    case Category::emulation: // A cartridge: its label and contacts.
        rounded(-9, -11, 9, 10, 2.5f);
        rounded(-5, -7, 5, 1, 1.2f, 1.5f);
        for (const float x : {-4.5f, -1.5f, 1.5f, 4.5f}) line(cx + x, cy + 5, cx + x, cy + 8, ink, 1.4f);
        break;
#ifndef _WIN32
    case Category::compat: // A program window over another: Windows programs on Linux.
        rounded(-11, -4, 5, 10, 2.5f);
        line(cx - 11, cy, cx + 5, cy, ink, 1.6f);
        line(cx - 5, cy - 4, cx - 5, cy - 9, ink, 1.7f); line(cx - 5, cy - 9, cx + 11, cy - 9, ink, 1.7f);
        line(cx + 11, cy - 9, cx + 11, cy + 5, ink, 1.7f); line(cx + 11, cy + 5, cx + 5, cy + 5, ink, 1.7f);
        break;
#endif
    default: break;
    }
}
