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
    const auto glass = glassPanel(D2D1::RoundedRect(box(p), 22, 22));
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f));
    if (panel_borders_) {
        brush(gray(1, 0.16f));
        target_->DrawRoundedRectangle(D2D1::RoundedRect(box(p), 22, 22), solid_.Get(), 1.0f);
    }
    // Standard modal heading matching the other TV dialogs.
    const std::wstring title = state.title.empty() ? std::wstring(tr(L"Co nowego w Launchme ")) + state.version : state.title;
    const std::wstring subtitle = state.title.empty() ? std::wstring(tr(L"Zaktualizowano. Zmiany w tej wersji:")) : state.subtitle;
    textLine(title, p.left + 44, p.top + 56, p.right - p.left - 88, settings_heading_font_.Get(), palette::text());
    textLine(subtitle, p.left + 44, p.top + 96, p.right - p.left - 88, settings_body_font_.Get(), palette::muted());
    // The changes: wrapped, clipped to their area, scrolled.
    const auto area = layout.text();
    const float width = area.right - area.left;
    ComPtr<IDWriteTextLayout> text;
    const auto& body = state.text.empty() ? std::wstring(tr(L"Brak opisu zmian.")) : state.text;
    settings_body_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    if (SUCCEEDED(dwrite_->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()), settings_body_font_.Get(), width, 100000, text.GetAddressOf()))) {
        DWRITE_TEXT_METRICS metrics{};
        text->GetMetrics(&metrics);
        state.content = metrics.height;
        state.scroll = std::clamp(state.scroll, 0.0f, layout.maxScroll(state.content));
        target_->PushAxisAlignedClip(box(area), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        brush(gray(0.86f));
        target_->DrawTextLayout(D2D1::Point2F(area.left, area.top - state.scroll), text.Get(), solid_.Get());
        target_->PopAxisAlignedClip();
    }
    settings_body_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    // A thin scrollbar when it does not fit.
    const float maximum = layout.maxScroll(state.content);
    if (maximum > 0) {
        const float length = area.bottom - area.top;
        const float thumb = std::max(30.0f, length * length / (length + maximum));
        const float y = area.top + (length - thumb) * std::min(1.0f, state.scroll / maximum);
        brush(gray(1, 0.3f));
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(area.right + 18, y, area.right + 21, y + thumb), 1.5f, 1.5f), solid_.Get());
    }
    // OK: the only button, so it has the focus.
    const auto ok = layout.ok();
    textLine(state.button.empty() ? std::wstring(L"OK") : state.button, ok.left, (ok.top + ok.bottom) * 0.5f, ok.right - ok.left, action_font_.Get(),
             drawButton(box(ok), 1.0f, 1, false), DWRITE_TEXT_ALIGNMENT_CENTER);
}
