// On-screen keyboard: a small panel sliding up at the bottom, its field's text above the keys.
// Geometry: src/ui/onscreen_keyboard.hpp (shared with clicks and tests).
#include "renderer.hpp"

#include <cmath>

using Microsoft::WRL::ComPtr;

void Renderer::drawKeyboard() {
    const auto* state = context_->keyboard;
    const float progress = context_->keyboard_progress;
    if (!state || progress <= 0.001f) return;
    const int suggestions = static_cast<int>(context_->keyboard_suggestions.size());
    const osk::Layout layout{viewport_.width, viewport_.height, suggestions};
    const auto shape = [](settings_ui::Rect r, float radius) { return corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), radius, radius); };
    const float fade = std::clamp(progress, 0.0f, 1.0f);
    const auto panel = layout.panel(progress);
    const auto panel_rect = D2D1::RectF(panel.left, panel.top, panel.right, panel.bottom);
    tvModalShadow(panel_rect, 20, fade);
    brush(D2D1::ColorF(0.045f, 0.048f, 0.056f, 0.96f * fade));
    target_->FillRoundedRectangle(shape(panel, 20), solid_.Get());
    if (panel_borders_) {
        brush(D2D1::ColorF(1, 1, 1, 0.16f * fade));
        target_->DrawRoundedRectangle(shape(panel, 20), solid_.Get(), 1.0f);
    }
    const auto rect = [](settings_ui::Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    // The field's text with a caret, its end kept in view; the field a pill.
    const auto preview = layout.previewRect(progress);
    brush(palette::gray(1, 0.06f * fade));
    target_->FillRoundedRectangle(pill(rect(preview)), solid_.Get());
    // A long text shows the part around the insertion point.
    const auto& value = context_->keyboard_text;
    const size_t caret = std::min(context_->keyboard_caret, value.size()), window = 60;
    const size_t start = value.size() <= window ? 0 : std::min(caret > 40 ? caret - 40 : 0, value.size() - window);
    const std::wstring shown = (start ? L"…" : L"") + value.substr(start, window);
    const size_t shown_caret = caret - start + (start ? 1 : 0);
    const float line = typeMetrics(menu_font_.Get()).line;
    fieldText(shown, shown_caret, std::fmod(elapsed_, 1.0f) < 0.6f, preview.left + 14, (preview.top + preview.bottom - line) * 0.5f,
              preview.right - preview.left - 28, line + 4, menu_font_.Get(), D2D1::ColorF(0.95f, 0.96f, 0.97f, fade));
    // Optional autocomplete suggestion pills between preview and keys (Launch Options / DLL overrides).
    for (int i = 0; i < suggestions; ++i) {
        const auto r = layout.suggestionRect(i, progress);
        const bool focused = state->row == -1 && state->key == i;
        brush(focused ? uiAccent(0.32f * fade) : palette::gray(1, 0.11f * fade));
        target_->FillRoundedRectangle(shape(r, 10.0f), solid_.Get());
        brush(focused ? uiAccent(0.70f * fade) : palette::gray(1, 0.14f * fade));
        target_->DrawRoundedRectangle(shape(r, 10.0f), solid_.Get(), 1.0f);
        textLine(context_->keyboard_suggestions[static_cast<size_t>(i)], r.left + 10.0f, (r.top + r.bottom) * 0.5f,
                 r.right - r.left - 20.0f, settings_body_font_.Get(), palette::gray(focused ? 1.0f : 0.90f, fade), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    constexpr float key_radius = 11;
    for (int row = 0; row < osk::rows; ++row) {
        const auto keys = osk::row(*state, row);
        for (int i = 0; i < static_cast<int>(keys.size()); ++i) {
            const auto& key = keys[static_cast<size_t>(i)];
            const auto r = layout.key(*state, row, i, progress);
            const bool focused = row == state->row && i == state->key;
            const bool active = key.kind == osk::Kind::shift && state->shift;
            const bool special = key.kind != osk::Kind::character && key.kind != osk::Kind::space;
            // Rounded caps. The focused one is lit and ringed as on the Switch: a small gap, then an outline in the
            // interface's accent that breathes with a soft halo (the covers' own outline).
            brush(palette::gray(1, (active ? 0.3f : focused ? 0.2f : special ? 0.12f : 0.075f) * fade));
            target_->FillRoundedRectangle(shape(r, key_radius), solid_.Get());
            std::wstring label;
            switch (key.kind) {
            case osk::Kind::character: label = std::wstring(1, osk::typed(*state, key.character)); break;
            case osk::Kind::shift: label = L"⇧"; break;
            case osk::Kind::layer: label = state->symbols ? L"abc" : L"?123"; break;
            case osk::Kind::space: label = tr(L"Spacja"); break;
            case osk::Kind::backspace: label = L"⌫"; break;
            case osk::Kind::done: label = tr(L"Gotowe"); break;
            }
            const auto ink = palette::gray(focused ? 1.0f : 0.92f, fade);
            const float cy = (r.top + r.bottom) * 0.5f;
            const HintButton* button = nullptr;
            if (context_->keyboard_pad) {
                static constexpr HintButton erase = HintButton::search, blank = HintButton::menu, done = HintButton::drawer;
                button = key.kind == osk::Kind::backspace ? &erase : key.kind == osk::Kind::space ? &blank : key.kind == osk::Kind::done ? &done : nullptr;
            }
            if (!button) { textLine(label, r.left, cy, r.right - r.left, action_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER); continue; }
            // The label and its pad button, centred together.
            const InputHint hint{*button, {}};
            const float text_width = std::ceil(textAdvance(label, action_font_.Get())), glyph = hintGlyphWidth(hint);
            const float between = key.kind == osk::Kind::backspace ? 4.0f : 10.0f;
            const float x = (r.left + r.right - text_width - between - glyph) * 0.5f;
            textLine(label, x, cy, text_width + 4, action_font_.Get(), ink);
            drawHintGlyph(hint, x + text_width + between, cy, fade);
        }
    }
    // Above every key, so that a neighbour never covers the halo.
    const bool on_strip = state->row < 0 && suggestions > 0;
    const auto r = on_strip ? layout.suggestionRect(std::clamp(state->key, 0, suggestions - 1), progress) :
                   layout.key(*state, state->row, std::clamp(state->key, 0, static_cast<int>(osk::row(*state, state->row).size()) - 1), progress);
    constexpr float out = 3.6f;
    ComPtr<ID2D1RoundedRectangleGeometry> ring;
    if (SUCCEEDED(factory_->CreateRoundedRectangleGeometry(shape({r.left - out, r.top - out, r.right + out, r.bottom + out}, (on_strip ? 10.0f : key_radius) + out), ring.GetAddressOf())))
        drawCoverOutline(ring.Get(), uiAccent(), fade, true);
}
