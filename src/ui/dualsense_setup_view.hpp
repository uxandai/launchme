#pragma once
// Obsługa DualSense przez Bluetooth: the one-time setup's dialog (Tryb TV and the desktop window). Its steps
// come from dualsense_bridge::plan / install; drawing (dualsense_setup_renderer.cpp, desktop_dialogs_renderer.cpp)
// and hit-testing share this layout.
#include "settings_view.hpp"
#include "../platform/game_controllers.hpp"
#include "../dualsense_bridge/dualsense_effects.hpp"
#include "../dualsense_bridge/test_effect.hpp"
#include "../platform/dualsense_bridge.hpp"

namespace dualsense_setup_ui {
enum class PadMode { none, bt_plus, usb_plus, bt, monitor };
struct State {
    bool open = false;
    bool checking = true; // The status is read on a worker; Zainstaluj waits for it.
    bool started = false, cancelling = false;
    int focus = 0;
    PadMode pad_mode = PadMode::none;
    PadMode return_mode = PadMode::none;
    PadReading reading;
    uint64_t back_since = 0;
    int saved_focus = 0;
    std::string test_mac;      // Bridge MAC for BT+ tests.
    std::string pad_color_key; // Normalized MAC or fallback ID for settings_.dualsense_colors.
    std::wstring pad_hid_path; // Direct HID path for USB+ / plain BT output.
    std::wstring disconnect_id; // Bluetooth ID for "Rozłącz pad" (BT+ / BT).
    int player_index = 1;
    uint32_t selected_color = dualsense_effects::color_auto;
    uint64_t direct_test_until = 0;
    int serial = 0, effect = 0, level = 0, remaining = 0, left = 0, right = 0;
    bool testing() const { return open && pad_mode != PadMode::none; }
    int testCount() const { return pad_mode == PadMode::bt_plus ? 6 : 4; }
    int footerCount() const { return pad_mode == PadMode::usb_plus ? 1 : 2; }
    static constexpr int swatchCount() { return static_cast<int>(dualsense_effects::color_presets.size()); }
    dualsense_bridge::Progress progress;
    // Buttons, primary first: before the start Zainstaluj / Anuluj; while it runs Anuluj; after a restart-asking
    // driver Uruchom ponownie / Później; after a failure Spróbuj ponownie / Zamknij; done: Gotowe.
    int buttons() const {
        using dualsense_bridge::Outcome;
        if (pad_mode == PadMode::monitor) return 1;
        if (testing()) return swatchCount() + testCount() + footerCount() + 1;
        if (!started) return 2;
        switch (progress.outcome) {
        case Outcome::running: return 1;
        case Outcome::reboot: case Outcome::failed: return 2;
        default: return 1;
        }
    }
    bool primaryEnabled() const { return started || (!checking && progress.outcome == dualsense_bridge::Outcome::running); }
};

inline const wchar_t* title() { return tr(L"Obsługa DualSense przez Bluetooth"); }
inline const wchar_t* subtitle(bool windows) {
    return windows ? tr(L"usbip-win2 i HidHide · jednorazowo, z potwierdzeniem administratora")
                   : tr(L"vhci_hcd i pomocnik systemowy · jednorazowo, z hasłem administratora");
}
inline const wchar_t* stepLabel(dualsense_bridge::StepKind kind) {
    using dualsense_bridge::StepKind;
    switch (kind) {
    case StepKind::usbip: return tr(L"Wirtualny port USB (usbip-win2)");
    case StepKind::hidhide: return tr(L"Ukrywanie pada Bluetooth przed grami (HidHide)");
    case StepKind::system: return tr(L"Moduł jądra vhci_hcd");
    case StepKind::helper: return tr(L"Pomocnik systemowy, reguły udev i WirePlumber");
    default: return tr(L"Uruchomienie mostka DualSense");
    }
}
inline const wchar_t* stepState(dualsense_bridge::StepState state) {
    using dualsense_bridge::StepState;
    switch (state) {
    case StepState::running: return tr(L"W toku…");
    case StepState::done: return tr(L"Gotowe");
    case StepState::failed: return tr(L"Błąd");
    case StepState::skipped: return tr(L"Po restarcie");
    default: return tr(L"Czeka");
    }
}
// The line over the buttons.
inline std::wstring status(const State& s) {
    using dualsense_bridge::Outcome;
    if (!s.started) return s.checking ? std::wstring(tr(L"Sprawdzanie…")) : std::wstring(tr(L"Urządzenia USB mogą na chwilę mignąć podczas instalacji sterownika."));
    if (s.cancelling && !s.progress.terminal()) return tr(L"Anulowanie…");
    switch (s.progress.outcome) {
    case Outcome::finished: return tr(L"Gotowe: pady DualSense po Bluetooth działają teraz jak po kablu.");
    case Outcome::reboot: return tr(L"Wymagany restart komputera, aby dokończyć instalację sterowników.");
    case Outcome::failed: return s.progress.error.empty() ? std::wstring(tr(L"Instalacja się nie powiodła.")) : tr(s.progress.error);
    case Outcome::cancelled: return tr(L"Anulowano");
    default: return tr(L"Instalowanie…");
    }
}
inline const wchar_t* label(const State& s, int button) {
    using dualsense_bridge::Outcome;
    if (!s.started) return button ? tr(L"Anuluj") : tr(L"Zainstaluj");
    switch (s.progress.outcome) {
    case Outcome::running: return tr(L"Anuluj");
    case Outcome::reboot: return button ? tr(L"Później") : tr(L"Uruchom ponownie");
    case Outcome::failed: return button ? tr(L"Zamknij") : tr(L"Spróbuj ponownie");
    case Outcome::finished: return tr(L"Gotowe");
    default: return tr(L"Zamknij");
    }
}
// A step's second line: its detail, or the download's megabytes.
inline std::wstring stepDetail(const dualsense_bridge::Step& step) {
    if (step.total && step.state == dualsense_bridge::StepState::running)
        return std::to_wstring(step.done / (1024 * 1024)) + L" / " + std::to_wstring(step.total / (1024 * 1024)) + L" MiB";
    return step.detail.empty() ? std::wstring{} : tr(step.detail);
}

struct TestLayout {
    float width, height;
    bool desktop = false;
    PadMode mode = PadMode::bt_plus;
    static constexpr int swatches = static_cast<int>(dualsense_effects::color_presets.size());
    int testCount() const { return mode == PadMode::bt_plus ? 6 : 4; }
    int footerCount() const { return mode == PadMode::usb_plus ? 1 : 2; }
    int totalCount() const { return mode == PadMode::monitor ? 1 : swatches + testCount() + footerCount() + 1; }

    settings_ui::Rect panel() const {
        const bool tall = mode == PadMode::bt_plus;
        if (mode == PadMode::monitor) {
            const float w = std::min(desktop ? 648.f : 820.f, width - 48);
            const float h = std::min(desktop ? 428.f : 542.f, height - 48);
            return {(width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2};
        }
        const float w = std::min(desktop ? 580.f : 760.f, width - 48);
        const float h = std::min(desktop ? (tall ? 462.f : 408.f) : (tall ? 586.f : 522.f), height - 48);
        return {(width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2};
    }
    float inset() const { return desktop ? 22.f : 32.f; }
    float colorLabelY() const { return panel().top + (desktop ? 68.f : 86.f); }
    settings_ui::Rect swatch(int i) const {
        const auto p = panel();
        const float pad = inset();
        const float inner_w = p.right - p.left - pad * 2;
        const float size = desktop ? 34.f : 44.f;
        const float step = (inner_w - size) / float(swatches - 1);
        const float x = p.left + pad + float(i) * step;
        const float y = p.top + (desktop ? 84.f : 106.f);
        return {x, y, x + size, y + size};
    }
    settings_ui::Rect button(int idx) const {
        const auto p = panel();
        if (mode == PadMode::monitor) {
            const float y = p.bottom - inset();
            return {p.right - inset() - (desktop ? 128.f : 164.f), y - (desktop ? 36.f : 48.f), p.right - inset(), y};
        }
        if (idx < swatches) return swatch(idx);
        const float pad = inset(), gap = desktop ? 10.f : 14.f;
        const float w = (p.right - p.left - pad * 2 - gap) / 2;
        const float start = swatch(0).bottom + (desktop ? 18.f : 24.f);
        const int tc = testCount();
        const int test_rows = tc / 2;
        const float footer_h = desktop ? 38.f : 50.f;
        const float status_h = desktop ? 54.f : 68.f;
        const float footer_y = p.bottom - pad - footer_h;
        const float avail = std::max(80.f, footer_y - status_h - start);
        const float row_step = avail / float(test_rows);
        const float btn_h = std::max(34.f, row_step - gap);
        const int b = idx - swatches;
        if (b < tc) {
            const float x = p.left + pad + float(b % 2) * (w + gap);
            const float y = start + float(b / 2) * row_step;
            return {x, y, x + w, y + btn_h};
        }
        const int f = b - tc;
        const float fw = (p.right - p.left - pad * 2 - gap * footerCount()) / float(footerCount() + 1);
        const float x = p.left + pad + float(f) * (fw + gap);
        return {x, footer_y, x + fw, footer_y + footer_h};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < totalCount(); ++i) if (button(i).contains(x, y)) return i;
        return -1;
    }
};

struct Layout {
    float width, height;
    int steps = 3, buttons = 2;
    static constexpr float step_height = 64, top = 108;
    settings_ui::Rect panel() const {
        const float w = std::min(760.0f, width - 48);
        const float h = std::min(top + steps * step_height + 150.0f, height - 48);
        return {(width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2};
    }
    settings_ui::Rect step(int i) const {
        const auto p = panel();
        const float y = p.top + top + static_cast<float>(i) * step_height;
        return {p.left + 32, y, p.right - 32, y + step_height - 8};
    }
    settings_ui::Rect button(int i) const {
        if (i < 0 || i >= buttons) return {};
        const auto p = panel();
        const float w = (p.right - p.left - 80) / 2;
        // The standard order: the secondary (i = 1) left, the primary (i = 0) right; one button centred.
        const int slot = buttons == 1 ? 0 : (1 - i);
        const float x = buttons == 1 ? (p.left + p.right - w) / 2 : p.left + 32 + static_cast<float>(slot) * (w + 16);
        return {x, p.bottom - 78, x + w, p.bottom - 26};
    }
    int hit(float x, float y) const { for (int i = 0; i < buttons; ++i) if (button(i).contains(x, y)) return i; return -1; }
};
}
