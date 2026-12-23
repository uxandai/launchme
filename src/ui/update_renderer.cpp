// Co nowego after an update (src/app/updates.cpp): a panel over the dimmed screen with the new
// version, its changes as wrapped text that scrolls, and OK. Geometry: ui/update_view.hpp.
#include "renderer.hpp"
#include "renderer_internal.hpp"

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace {
using palette::gray;
using render_detail::box;
}

void Renderer::drawWhatsNew() {
    if (!context_ || !context_->whats_new) return;
    if (desktopDialogs()) { drawDesktopWhatsNew(); return; }
    auto& state = *context_->whats_new;
    const update_ui::WhatsNewLayout layout{viewport_.width, viewport_.height};
    const float ease = modalEntrance(10, 0.17f);
    brush(D2D1::ColorF(0, 0, 0, 0.72f * ease));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    const auto p = layout.panel();
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float sc = 0.96f + 0.04f * ease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((p.left + p.right) * 0.5f, (p.top + p.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 18.0f * (1.0f - ease)) * base);
    tvModalShadow(box(p), 22, ease);
    const auto glass = glassPanel(corners::rect(box(p), 22, 22));
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f));
    if (panel_borders_) {
        brush(gray(1, 0.16f));
        target_->DrawRoundedRectangle(corners::rect(box(p), 22, 22), solid_.Get(), 1.0f);
    }
    // Standard modal heading matching the other TV dialogs.
    const std::wstring title = state.title.empty() ? std::wstring(tr(L"Co nowego w Launchme ")) + state.version + (state.notes.name.empty() ? L"" : L" \u00B7 " + state.notes.name) : state.title;
    const std::wstring subtitle = state.title.empty() ? std::wstring(tr(L"Zaktualizowano. Zmiany w tej wersji:")) : state.subtitle;
    textLine(title, p.left + 44, p.top + 56, p.right - p.left - 88, settings_heading_font_.Get(), palette::text());
    textLine(subtitle, p.left + 44, p.top + 96, p.right - p.left - 88, settings_body_font_.Get(), palette::muted());
    // The changes: wrapped, clipped to their area, scrolled.
    const auto area = layout.text();
    const float width = area.right - area.left;
    state.shown = area.bottom - area.top;
    ComPtr<IDWriteTextLayout> text;
    const auto& body = state.text.empty() ? std::wstring(tr(L"Brak opisu zmian.")) : state.text;
    settings_body_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    if (!state.notes.empty()) drawReleaseNotes(state, area, settings_body_font_.Get());
    else if (SUCCEEDED(dwrite_->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()), settings_body_font_.Get(), width, 100000, text.GetAddressOf()))) {
        DWRITE_TEXT_METRICS metrics{};
        text->GetMetrics(&metrics);
        state.content = metrics.height;
        state.scroll = std::clamp(state.scroll, 0.0f, state.range());
        target_->PushAxisAlignedClip(box(area), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        brush(gray(0.86f));
        target_->DrawTextLayout(D2D1::Point2F(area.left, area.top - state.scroll), text.Get(), solid_.Get());
        target_->PopAxisAlignedClip();
    }
    settings_body_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    // A thin scrollbar when it does not fit.
    draw(ui::Scrollbar{.x = area.right + 18, .top = area.top, .bottom = area.bottom, .offset = state.scroll, .range = state.range()});
    const auto ok = layout.ok();
    textLine(state.button.empty() ? std::wstring(L"OK") : state.button, ok.left, (ok.top + ok.bottom) * 0.5f, ok.right - ok.left, action_font_.Get(),
             drawButton(box(ok), state.focus == 0 ? 1.0f : 0.0f, 1, false), DWRITE_TEXT_ALIGNMENT_CENTER);
    if (state.second.empty()) return;
    const auto later = layout.second();
    textLine(state.second, later.left, (later.top + later.bottom) * 0.5f, later.right - later.left, action_font_.Get(),
             drawButton(box(later), state.focus == 1 ? 1.0f : 0.0f, 1, false), DWRITE_TEXT_ALIGNMENT_CENTER);
}

// The changes under a pill for each kind, their names brighter than the rest; records the height and holds the scroll.
void Renderer::drawReleaseNotes(update_ui::WhatsNew& state, settings_ui::Rect area, IDWriteTextFormat* font) {
    using Kind = release_notes::Section::Kind;
    const float width = area.right - area.left, chip_height = desktop_style_ ? 24.0f : 32.0f, gap = desktop_style_ ? 10.0f : 14.0f;
    ComPtr<ID2D1SolidColorBrush> lead;
    target_->CreateSolidColorBrush(shown(palette::text()), lead.GetAddressOf());
    target_->PushAxisAlignedClip(box(area), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float y = 0;
    for (const auto& section : state.notes.sections) {
        if (y > 0) y += gap;
        if (!section.title.empty()) {
            const auto title = section.kind == Kind::added ? std::wstring(tr(L"Nowe")) : section.kind == Kind::changed ? std::wstring(tr(L"Zmienione")) :
                               section.kind == Kind::fixed ? std::wstring(tr(L"Poprawione")) : section.title;
            ui::Chip chip{.text = title, .left = area.left, .y = area.top - state.scroll + y + chip_height * 0.5f, .height = chip_height, .font = font};
            if (section.kind == Kind::added) chip.dot = uiAccent();
            else if (section.kind == Kind::changed) chip.dot = D2D1::ColorF(0.95f, 0.78f, 0.25f);
            else if (section.kind == Kind::fixed) chip.dot = D2D1::ColorF(0.36f, 0.82f, 0.45f);
            draw(chip);
            y += chip_height + gap;
        }
        for (const auto& item : section.items) {
            ComPtr<IDWriteTextLayout> words;
            if (FAILED(dwrite_->CreateTextLayout(item.text.c_str(), static_cast<UINT32>(item.text.size()), font, width, 100000, words.GetAddressOf()))) continue;
            if (item.lead) {
                words->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, {0, static_cast<UINT32>(item.lead)});
                if (lead) words->SetDrawingEffect(lead.Get(), {0, static_cast<UINT32>(item.lead)});
            }
            DWRITE_TEXT_METRICS metrics{};
            words->GetMetrics(&metrics);
            const float top = area.top - state.scroll + y;
            if (top < area.bottom && top + metrics.height > area.top) {
                brush(item.lead ? palette::muted() : palette::text());
                target_->DrawTextLayout(D2D1::Point2F(area.left, top), words.Get(), solid_.Get());
            }
            y += metrics.height + gap;
        }
    }
    target_->PopAxisAlignedClip();
    state.content = std::max(0.0f, y - gap);
    state.scroll = std::clamp(state.scroll, 0.0f, state.range());
}
