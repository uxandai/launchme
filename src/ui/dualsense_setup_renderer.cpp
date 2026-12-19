// Obsługa DualSense przez Bluetooth: the one-time setup's dialog (src/ui/dualsense_setup_view.hpp), as a Tryb TV
// panel and as a desktop-window dialog (desktopDialogFrame's look, its buttons recorded as hotspots).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "desktop_theme.hpp"
#ifdef _WIN32
#include <xinput.h>
#endif

namespace {
using dualsense_bridge::StepState;
#ifdef _WIN32
constexpr bool windows_steps = true;
#else
constexpr bool windows_steps = false;
#endif
wchar_t stepGlyph(StepState state) {
    switch (state) {
    case StepState::done: return 0xE73E;    // CheckMark.
    case StepState::failed: return 0xE711;  // Cancel.
    case StepState::running: return 0xE895; // Sync.
    case StepState::skipped: return 0xE777; // UpdateRestore.
    default: return 0xEA3A;                 // CircleRing: waiting.
    }
}
}

void Renderer::drawDualSenseSetup() {
    if (!context_->dualsense_setup || !context_->dualsense_setup->open) return;
    if (context_->dualsense_setup->testing()) { drawDualSenseTests(); return; }
    if (desktopDialogs()) { drawDesktopDualSenseSetup(); return; }
    const auto& ui = *context_->dualsense_setup;
    const auto& steps = ui.progress.steps;
    const dualsense_setup_ui::Layout layout{viewport_.width, viewport_.height, static_cast<int>(steps.size()), ui.buttons()};
    const auto p = layout.panel();
    const auto rect = [](settings_ui::Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    const float ease = modalEntrance(0xD5E7u, 0.17f);
    brush(D2D1::ColorF(0, 0.72f * ease)); target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float sc = 0.96f + 0.04f * ease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((p.left + p.right) * 0.5f, (p.top + p.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 18.0f * (1.0f - ease)) * base);
    tvModalShadow(rect(p), 22, ease);
    const auto glass = glassPanel(D2D1::RoundedRect(rect(p), 22, 22));
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f));
    if (panel_borders_) { brush(D2D1::ColorF(1, 1, 1, 0.16f)); target_->DrawRoundedRectangle(D2D1::RoundedRect(rect(p), 22, 22), solid_.Get(), 1.0f); }
    const float x = p.left + 32, w = p.right - p.left - 64;
    textLine(dualsense_setup_ui::title(), x, p.top + 40, w, category_font_.Get(), palette::text());
    textLine(dualsense_setup_ui::subtitle(windows_steps), x, p.top + 74, w, settings_body_font_.Get(), palette::muted());
    for (size_t i = 0; i < steps.size(); ++i) {
        const auto& step = steps[i];
        const auto r = layout.step(static_cast<int>(i));
        const bool active = step.state == StepState::running;
        if (active) { brush(D2D1::ColorF(1, 1, 1, 0.06f)); target_->FillRoundedRectangle(D2D1::RoundedRect(rect(r), 12, 12), solid_.Get()); }
        const auto ink = step.state == StepState::done ? uiAccent() : step.state == StepState::failed ? D2D1::ColorF(0.95f, 0.36f, 0.32f)
                       : active ? palette::text() : palette::muted();
        const float angle = active ? static_cast<float>(GetTickCount64() % 1200) * 0.3f : 0.0f;
        desktopGlyph(stepGlyph(step.state), r.left + 22, (r.top + r.bottom) * 0.5f, 20, ink, angle);
        const auto detail = dualsense_setup_ui::stepDetail(step);
        const float text_x = r.left + 52, text_w = r.right - r.left - 52 - 150;
        textLine(dualsense_setup_ui::stepLabel(step.kind), text_x, detail.empty() ? (r.top + r.bottom) * 0.5f : r.top + 17, text_w, menu_font_.Get(), palette::text());
        if (!detail.empty()) textLine(detail, text_x, r.top + 39, text_w, settings_body_font_.Get(), palette::muted());
        textLine(dualsense_setup_ui::stepState(step.state), r.right - 150, (r.top + r.bottom) * 0.5f, 136, settings_body_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (active && step.total) {
            const float ratio = std::min(1.0f, static_cast<float>(static_cast<double>(step.done) / static_cast<double>(step.total)));
            brush(D2D1::ColorF(1, 1, 1, 0.12f)); target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(text_x, r.bottom - 4, r.right - 14, r.bottom - 1), 2, 2), solid_.Get());
            brush(uiAccent()); target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(text_x, r.bottom - 4, text_x + (r.right - 14 - text_x) * ratio, r.bottom - 1), 2, 2), solid_.Get());
        }
    }
    const float status_y = layout.button(0).top - 30;
    const bool failed = ui.progress.outcome == dualsense_bridge::Outcome::failed;
    textLine(dualsense_setup_ui::status(ui), x, status_y, w, settings_body_font_.Get(), failed ? D2D1::ColorF(0.95f, 0.45f, 0.4f) : palette::muted());
    for (int i = 0; i < ui.buttons(); ++i) {
        const auto b = layout.button(i);
        const bool enabled = i != 0 || ui.primaryEnabled();
        const auto ink = drawButton(rect(b), ui.focus == i && enabled ? 1.0f : 0.0f, 1, false, false, enabled);
        textLine(dualsense_setup_ui::label(ui, i), b.left, (b.top + b.bottom) / 2, b.right - b.left, menu_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

void Renderer::drawDesktopDualSenseSetup() {
    using desktop_ui::SheetHit;
    using Kind = desktop_ui::SheetHit::Kind;
    const auto& ui = *context_->dualsense_setup;
    const auto& steps = ui.progress.steps;
    const auto& hover = context_->desktop_dialog_hover;
    const bool kb = (context_->desktop && context_->desktop->keyboard) || (context_->desktop_sheet && context_->desktop_sheet->keyboard);
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    constexpr float row_h = 48;
    const float height = desktop_ui::sheet_header + 40 + static_cast<float>(steps.size()) * row_h + 110;
    const auto p = desktopDialogFrame(view, 600, height, dualsense_setup_ui::title(), false);
    const float x = p.left + 22, w = p.right - p.left - 44;
    textLine(dualsense_setup_ui::subtitle(windows_steps), x, p.top + desktop_ui::sheet_header + 18, w, desktop_small_font_.Get(), palette::muted());
    float y = p.top + desktop_ui::sheet_header + 40;
    for (const auto& step : steps) {
        const bool active = step.state == StepState::running;
        const auto ink = step.state == StepState::done ? uiAccent() : step.state == StepState::failed ? D2D1::ColorF(0.9f, 0.3f, 0.28f)
                       : active ? palette::text() : palette::muted();
        const float angle = active ? static_cast<float>(GetTickCount64() % 1200) * 0.3f : 0.0f;
        desktopGlyph(stepGlyph(step.state), x + 10, y + row_h * 0.5f, 15, ink, angle);
        const auto detail = dualsense_setup_ui::stepDetail(step);
        const float text_x = x + 34, text_w = w - 34 - 110;
        textLine(dualsense_setup_ui::stepLabel(step.kind), text_x, detail.empty() ? y + row_h * 0.5f : y + 15, text_w, desktop_strong_font_.Get(), palette::text());
        if (!detail.empty()) textLine(detail, text_x, y + 33, text_w, desktop_small_font_.Get(), palette::muted());
        textLine(dualsense_setup_ui::stepState(step.state), x + w - 110, y + row_h * 0.5f, 110, desktop_small_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (active && step.total) {
            const float ratio = std::min(1.0f, static_cast<float>(static_cast<double>(step.done) / static_cast<double>(step.total)));
            desktopFill({text_x, y + row_h - 4, x + w, y + row_h - 1}, 1.5f, palette::gray(1, 0.1f));
            desktopFill({text_x, y + row_h - 4, text_x + (x + w - text_x) * ratio, y + row_h - 1}, 1.5f, uiAccent());
        }
        y += row_h;
    }
    const bool failed = ui.progress.outcome == dualsense_bridge::Outcome::failed;
    textLine(dualsense_setup_ui::status(ui), x, y + 18, w, desktop_font_.Get(), failed ? D2D1::ColorF(0.9f, 0.32f, 0.3f) : palette::muted());
    const float by = p.bottom - 20 - 38;
    const settings_ui::Rect primary{p.right - 22 - 170, by, p.right - 22, by + 38};
    desktopButton(primary, 2, smoothHover(0xD770, hover == SheetHit{Kind::row, 0}), false, ui.primaryEnabled(), 0, dualsense_setup_ui::label(ui, 0));
    if (kb && ui.focus == 0) desktopFocusRing(primary, 8);
    desktopModalHot({Kind::row, 0}, primary);
    if (ui.buttons() > 1) {
        const settings_ui::Rect second{primary.left - 10 - 150, by, primary.left - 10, by + 38};
        desktopButton(second, 1, smoothHover(0xD771, hover == SheetHit{Kind::row, 1}), false, true, 0, dualsense_setup_ui::label(ui, 1));
        if (kb && ui.focus == 1) desktopFocusRing(second, 8);
        desktopModalHot({Kind::row, 1}, second);
    }
    desktop_modal_ = desktop_ui::DialogKind::dualsense_setup;
    target_->SetTransform(saved);
}

void Renderer::drawDualSenseTests() {
    using desktop_ui::SheetHit;
    using Kind = SheetHit::Kind;
    using PadMode = dualsense_setup_ui::PadMode;
    const auto& ui = *context_->dualsense_setup;
    const bool desk = desktopDialogs();
    const auto view = desk ? desktopViewport() : viewport_;
    const dualsense_setup_ui::TestLayout layout{view.width, view.height, desk, ui.pad_mode};
    const auto p = layout.panel();
    const auto rect = [](settings_ui::Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    const auto rgbColor = [](uint32_t rgb, float a = 1.f) {
        return D2D1::ColorF(((rgb >> 16) & 0xff) / 255.f, ((rgb >> 8) & 0xff) / 255.f, (rgb & 0xff) / 255.f, a);
    };
    const float x = p.left + layout.inset(), w = p.right - p.left - layout.inset() * 2;
    const bool monitor = ui.pad_mode == PadMode::monitor;
    std::wstring title = monitor ? tr(L"Tester kontrolera") : L"DualSense";
    if (!monitor) {
        title += ui.pad_mode == PadMode::bt_plus ? L"   ·   BT+" : ui.pad_mode == PadMode::usb_plus ? L"   ·   USB" : L"   ·   Bluetooth";
        if (ui.player_index > 0) title += L"   ·   " + std::wstring(tr(L"Gracz ")) + std::to_wstring(ui.player_index);
    }
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    if (desk) {
        target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
        desktopDialogFrame(view, p.right - p.left, p.bottom - p.top, title, false);
        desktop_modal_ = desktop_ui::DialogKind::dualsense_setup;
    } else {
        brush(D2D1::ColorF(0, 0.72f));
        target_->FillRectangle(D2D1::RectF(0, 0, view.width, view.height), solid_.Get());
        tvModalShadow(rect(p), 22, 1);
        const auto glass = glassPanel(D2D1::RoundedRect(rect(p), 22, 22));
        glassFill(glass, D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f));
        if (panel_borders_) {
            brush(D2D1::ColorF(1, 1, 1, 0.16f));
            target_->DrawRoundedRectangle(D2D1::RoundedRect(rect(p), 22, 22), solid_.Get(), 1.0f);
        }
        textLine(title, x, p.top + 42, w, category_font_.Get(), palette::text());
    }

    // Lightbar colour selector row (indices 0..9).
    auto* small_font = desk ? desktop_small_font_.Get() : settings_body_font_.Get();
    if (monitor) {
        const auto& pad = ui.reading;
        const bool sony = pad.name.find(L"DualSense") != pad.name.npos || pad.name.find(L"DualShock") != pad.name.npos ||
                          (pad.name.empty() && ui.return_mode != PadMode::none);
        const D2D1_COLOR_F accent = D2D1::ColorF(0x71D8CB);
        const D2D1_COLOR_F blue = D2D1::ColorF(0x80B9FF);
        const auto footer = layout.button(0);
        const float u = std::min(w / 600.f, (footer.top - p.top - (desk ? 58.f : 80.f)) / 294.f);
        const float y = p.top + (desk ? 60.f : 80.f);
        auto* label = desk ? desktop_strong_font_.Get() : menu_font_.Get();
        const auto center = (p.left + p.right) * .5f;
        const auto btn = [&](float cx, float cy, float width, const wchar_t* name, unsigned mask) {
            const bool down = (pad.buttons & mask) != 0;
            const float hw = width * u * .5f, hh = 15 * u;
            const settings_ui::Rect r{cx - hw, cy - hh, cx + hw, cy + hh};
            desktopFill(r, hh, down ? accent : palette::gray(1, .07f));
            desktopStroke(r, hh, down ? accent : palette::gray(1, .13f));
            textLine(name, r.left, cy, hw * 2, small_font, down ? D2D1::ColorF(0x101419) : palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
        };
        const auto side = [&](bool right) {
            const float cx = center + (right ? 147 : -147) * u;
            const auto ink = right ? blue : accent;
            const float l = cx - 130 * u;
            const int trigger = right ? (pad.r2 ? pad.r2 : (pad.buttons & pad_right_trigger ? 255 : 0)) :
                                        (pad.l2 ? pad.l2 : (pad.left_trigger ? 255 : 0));
            const float t = trigger / 255.f;
            const float ty = y + 20 * u;
            textLine(sony ? (right ? L"R2" : L"L2") : (right ? L"RT" : L"LT"), l, ty, 34 * u, label, palette::text());
            textLine(std::to_wstring((trigger * 100 + 127) / 255) + L"%", l + 192 * u, ty, 68 * u, small_font, palette::text(), DWRITE_TEXT_ALIGNMENT_TRAILING);
            const float sx = l + 34 * u;
            desktopFill({sx, ty - 4 * u, sx + 166 * u, ty + 4 * u}, 4 * u, palette::gray(1, .12f));
            if (trigger) desktopFill({sx, ty - 4 * u, sx + 166 * u * t, ty + 4 * u}, 4 * u, ink);
            const float ax = cx + (right ? -58 : 58) * u, ay = y + 135 * u, radius = 62 * u;
            const float dx = (right ? pad.rx : pad.x) / 32768.f, dy = (right ? pad.ry : pad.y) / 32768.f;
            const auto ring = D2D1::Ellipse(D2D1::Point2F(ax, ay), radius, radius);
            brush(palette::gray(1, .035f)); target_->FillEllipse(ring, solid_.Get());
            brush(palette::gray(1, .22f)); target_->DrawEllipse(ring, solid_.Get(), 1.3f);
            const auto faint = palette::gray(1, .13f);
            line(ax - radius, ay, ax + radius, ay, faint, 1);
            line(ax, ay - radius, ax, ay + radius, faint, 1);
            const float tx = ax + dx * radius, ty2 = ay - dy * radius;
            line(ax, ay, tx, ty2, ink, 2.5f);
            brush(D2D1::ColorF(ink.r, ink.g, ink.b, .18f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(tx, ty2), 14 * u, 14 * u), solid_.Get());
            brush(ink); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(tx, ty2), 7 * u, 7 * u), solid_.Get());
            const auto axis = [](float v) { return std::to_wstring(static_cast<int>(std::round(v * 100))); };
            textLine(L"X " + axis(dx) + L"    Y " + axis(dy), ax - 75 * u, y + 219 * u, 150 * u, small_font, palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
            const float bx = cx + (right ? 86 : -86) * u;
            btn(bx, y + 59 * u, 78, sony ? (right ? L"R1" : L"L1") : (right ? L"RB" : L"LB"), right ? XINPUT_GAMEPAD_RIGHT_SHOULDER : XINPUT_GAMEPAD_LEFT_SHOULDER);
            btn(bx, ay - 32 * u, 30, right ? (sony ? L"△" : L"Y") : L"↑", right ? XINPUT_GAMEPAD_Y : XINPUT_GAMEPAD_DPAD_UP);
            btn(bx, ay + 32 * u, 30, right ? (sony ? L"×" : L"A") : L"↓", right ? XINPUT_GAMEPAD_A : XINPUT_GAMEPAD_DPAD_DOWN);
            btn(bx - 32 * u, ay, 30, right ? (sony ? L"□" : L"X") : L"←", right ? XINPUT_GAMEPAD_X : XINPUT_GAMEPAD_DPAD_LEFT);
            btn(bx + 32 * u, ay, 30, right ? (sony ? L"○" : L"B") : L"→", right ? XINPUT_GAMEPAD_B : XINPUT_GAMEPAD_DPAD_RIGHT);
            btn(bx, y + 219 * u, 58, right ? L"R3" : L"L3", right ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB);
        };
        side(false); side(true);
        btn(center - 88 * u, y + 262 * u, 78, sony ? L"Create" : L"View", XINPUT_GAMEPAD_BACK);
        btn(center, y + 262 * u, 78, sony ? L"PS" : L"Guide", pad_guide);
        btn(center + 88 * u, y + 262 * u, 78, sony ? L"Options" : L"Menu", XINPUT_GAMEPAD_START);
        const float cy = (footer.top + footer.bottom) / 2;
        const auto status = !pad.connected ? std::wstring(tr(L"Naciśnij przycisk na padzie")) :
            (pad.name.empty() ? std::wstring{} : pad.name + L"   ·   ") + (sony ? tr(L"Przytrzymaj ○, aby wrócić") : tr(L"Przytrzymaj B, aby wrócić"));
        textLine(status, x, cy, footer.left - x - 12, small_font, palette::muted());
        if (ui.back_since) desktopFill({x, footer.bottom - 3, x + (footer.left - x - 12) *
            std::min(1.f, (GetTickCount64() - ui.back_since) / 1000.f), footer.bottom}, 2, uiAccent());
        if (desk) {
            const SheetHit hit{Kind::row, 0};
            desktopButton(footer, 1, smoothHover(0xD799, context_->desktop_dialog_hover == hit), false, true, 0, tr(L"Wróć"));
            desktopModalHot(hit, footer);
        } else {
            const auto ink = drawButton(rect(footer), 1, 1, false);
            textLine(tr(L"Wróć"), footer.left, cy, footer.right - footer.left, label, ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        target_->SetTransform(saved);
        return;
    }
    std::wstring color_name = tr(L"Własny");
    for (const auto& preset : dualsense_effects::color_presets) {
        if (preset.value == ui.selected_color) {
            color_name = tr(preset.name);
            if (preset.value == dualsense_effects::color_auto && ui.player_index > 0)
                color_name += L" (" + std::wstring(tr(L"Gracz ")) + std::to_wstring(ui.player_index) + L")";
            break;
        }
    }
    textLine(tr(L"Kolor paska LED"), x, layout.colorLabelY(), w * 0.55f, small_font, palette::muted());
    textLine(color_name, x + w * 0.45f, layout.colorLabelY(), w * 0.55f, small_font, palette::text(), DWRITE_TEXT_ALIGNMENT_TRAILING);

    for (int i = 0; i < dualsense_setup_ui::TestLayout::swatches; ++i) {
        const auto b = layout.swatch(i);
        const auto& preset = dualsense_effects::color_presets[static_cast<size_t>(i)];
        const bool selected = ui.selected_color == preset.value;
        const bool focused = ui.focus == i;
        const float cx = (b.left + b.right) * 0.5f, cy = (b.top + b.bottom) * 0.5f;
        const float r = (b.right - b.left) * 0.5f - 2.f;
        const bool is_off = preset.value == dualsense_effects::color_off;
        const bool is_auto = preset.value == dualsense_effects::color_auto;
        const uint32_t display_rgb = is_auto ? dualsense_effects::defaultPlayerColor(ui.player_index) : preset.value;
        if (desk) {
            const SheetHit hit{Kind::row, i};
            const float hv = smoothHover(0xD790 + i, context_->desktop_dialog_hover == hit);
            if (hv > 0.01f) {
                brush(D2D1::ColorF(1, 1, 1, 0.14f * hv));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r + 3.f, r + 3.f), solid_.Get());
            }
            desktopModalHot(hit, b);
        }
        if (is_off) {
            brush(D2D1::ColorF(0.14f, 0.15f, 0.17f, 0.95f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
            brush(D2D1::ColorF(1, 1, 1, 0.25f));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get(), 1.2f);
            line(cx - r * 0.45f, cy + r * 0.45f, cx + r * 0.45f, cy - r * 0.45f, D2D1::ColorF(0.85f, 0.35f, 0.32f), 2.f);
        } else {
            if (selected) {
                brush(rgbColor(display_rgb, 0.30f));
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r + 4.f, r + 4.f), solid_.Get());
            }
            brush(rgbColor(display_rgb, 1.f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get());
            brush(D2D1::ColorF(1, 1, 1, selected ? 0.85f : 0.22f));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), solid_.Get(), selected ? 2.f : 1.f);
            if (is_auto && !selected) {
                textLine(L"A", b.left, cy, b.right - b.left, desktop_label_font_.Get(),
                         D2D1::ColorF(1, 1, 1, 0.92f), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
        if (selected) {
            const auto check_ink = (!is_off && display_rgb == 0xF0F4F8u) ? D2D1::ColorF(0.1f, 0.1f, 0.12f) : D2D1::ColorF(1, 1, 1);
            desktopGlyph(0xE73E, cx, cy, desk ? 13.f : 16.f, check_ink);
        }
        if (focused) {
            brush(D2D1::ColorF(1, 1, 1, 0.95f));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r + 4.5f, r + 4.5f), solid_.Get(), 2.2f);
        }
    }

    // Test & footer buttons.
    const int tc = layout.testCount();
    const int fc = layout.footerCount();
    const int base = dualsense_setup_ui::TestLayout::swatches;
    const wchar_t* bt_labels[] = {
        tr(L"Testuj mikrofon"), tr(L"Testuj głośnik"), tr(L"Wibracje od lewej do prawej"),
        tr(L"L2 / R2 · Rosnący opór"), tr(L"L2 / R2 · Przełamanie"), tr(L"L2 / R2 · Pulsowanie")
    };
    const wchar_t* direct_labels[] = {
        tr(L"Testuj wibracje"), tr(L"L2 / R2 · Rosnący opór"), tr(L"L2 / R2 · Przełamanie"), tr(L"L2 / R2 · Pulsowanie")
    };
    const int direct_effects[] = {pad_test::sweep, pad_test::resistance, pad_test::breakaway, pad_test::vibration};

    for (int i = 0; i <= tc + fc; ++i) {
        const int idx = base + i;
        const auto b = layout.button(idx);
        bool active = false;
        const wchar_t* label = L"";
        if (i < tc) {
            const int eff = ui.pad_mode == PadMode::bt_plus ? (i + 1) : direct_effects[i];
            active = ui.effect == eff;
            label = active ? tr(L"Zatrzymaj") : (ui.pad_mode == PadMode::bt_plus ? bt_labels[i] : direct_labels[i]);
        } else {
            const int f = i - tc;
            label = f == fc ? tr(L"Tester pada") : (fc == 2 && f == 0) ? tr(L"Rozłącz pad") : tr(L"Zamknij");
        }
        if (desk) {
            const SheetHit hit{Kind::row, idx};
            desktopButton(b, active ? 2 : 1, smoothHover(0xD780 + i, context_->desktop_dialog_hover == hit),
                          false, true, 0, label);
            if (ui.focus == idx) desktopFocusRing(b, 8);
            desktopModalHot(hit, b);
        } else {
            const auto ink = drawButton(rect(b), ui.focus == idx ? 1.f : 0.f, 1, false);
            textLine(label, b.left + 10, (b.top + b.bottom) / 2, b.right - b.left - 20,
                     menu_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    const float top = layout.button(base + tc - 1).bottom;
    const float space = layout.button(base + tc).top - top;
    auto* font = desk ? desktop_font_.Get() : settings_body_font_.Get();
    const auto meter = [&](float left, float width, float level) {
        const float y = top + space * .72f;
        const float h = desk ? 3.f : 5.f;
        desktopFill({left, y - h, left + width, y + h}, h, palette::gray(1, .14f));
        if (level > 0) desktopFill({left, y - h, left + width * std::clamp(level, 0.f, 1.f), y + h}, h, uiAccent());
    };
    if (!ui.effect) {
        textLine(tr(L"Testy spustów trwają 6 s. Wciśnij powoli L2 i R2."),
                 x, top + .43f * space, w, small_font, palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        std::wstring hint;
        if (ui.effect == pad_test::microphone)
            hint = std::wstring(tr(L"Mów do mikrofonu")) + L"   " + std::to_wstring(ui.level) + L"%";
        else if (ui.effect == pad_test::speaker)
            hint = tr(L"Testuj głośnik");
        else if (ui.effect == pad_test::sweep)
            hint = ui.pad_mode == PadMode::bt_plus ? tr(L"Wibracje od lewej do prawej") : tr(L"Testuj wibracje");
        else if (ui.effect >= pad_test::resistance)
            hint = L"L2   " + std::to_wstring(ui.left * 100 / 255) + L"%      R2   " + std::to_wstring(ui.right * 100 / 255) + L"%";
        const float y = top + .35f * space;
        textLine(hint, x, y, w - 80, font, palette::text());
        textLine(std::to_wstring((ui.remaining + 999) / 1000) + L" s", x + w - 80, y, 80, font, palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (ui.effect >= pad_test::resistance) {
            meter(x, (w - 16) / 2, ui.left / 255.f);
            meter(x + (w + 16) / 2, (w - 16) / 2, ui.right / 255.f);
        } else meter(x, w, ui.effect == pad_test::microphone ? ui.level / 100.f : 1.f - ui.remaining / 4000.f);
    }
    target_->SetTransform(saved);
}
