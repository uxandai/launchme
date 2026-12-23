#include "renderer.hpp"

void Renderer::drawBulkCovers() {
    if (!context_->bulk_covers || !context_->bulk_covers->open) return;
    if (desktopDialogs()) { drawDesktopBulkCovers(); return; }
    const auto& ui = *context_->bulk_covers; const auto& state = ui.progress;
    const bulk_covers_ui::Layout layout{viewport_.width, viewport_.height, ui.buttons()}; const auto p = layout.panel();
    const auto rect = [](settings_ui::Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    const float ease = modalEntrance(8, 0.17f);
    brush(D2D1::ColorF(0, 0.72f * ease)); target_->FillRectangle(D2D1::RectF(0,0,viewport_.width,viewport_.height),solid_.Get());
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float sc = 0.96f + 0.04f * ease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((p.left + p.right) * 0.5f, (p.top + p.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 18.0f * (1.0f - ease)) * base);
    tvModalShadow(rect(p), 22, ease);
    const auto glass = glassPanel(corners::rect(rect(p), 22, 22));
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f));
    if (panel_borders_) { brush(D2D1::ColorF(1,1,1,0.16f)); target_->DrawRoundedRectangle(corners::rect(rect(p),22,22),solid_.Get(),1.0f); }
    const float x = p.left+32, w = p.right-p.left-64;
    textLine(tr(L"Pobierz brakujące okładki"),x,p.top+40,w,category_font_.Get(),palette::text());
    textLine(tr(L"Kwadratowe · pionowe · poziome"),x,p.top+74,w,settings_body_font_.Get(),palette::muted());
    const bool running = state.phase == bulk_covers::Phase::running && !ui.paused && !ui.cancelling;
    textLine(running && !state.current.empty() ? state.current : bulk_covers_ui::status(ui),x,p.top+116,w,menu_font_.Get(),palette::text());
    textLine(bulk_covers_ui::summary(ui),x,p.top+150,w,settings_body_font_.Get(),palette::muted());
    const float ratio = state.total ? std::min(1.0f,static_cast<float>(state.completed())/static_cast<float>(state.total)) : 0;
    brush(D2D1::ColorF(1,1,1,0.12f)); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x,p.top+181,x+w,p.top+189),4,4),solid_.Get());
    brush(uiAccent()); target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x,p.top+181,x+w*ratio,p.top+189),4,4),solid_.Get());
    auto progress = std::to_wstring(state.completed()) + L" / " + std::to_wstring(state.total);
    if (!state.terminal() && !ui.paused) {
        if (state.wait_seconds) progress += std::wstring(L" · ") + tr(L"Ponowienie za: ") + bulk_covers_ui::duration(state.wait_seconds);
        else if (state.eta_seconds) progress += std::wstring(L" · ") + tr(L"Pozostało: ") + bulk_covers_ui::duration(*state.eta_seconds);
    }
    textLine(progress,x,p.top+214,w,settings_body_font_.Get(),palette::muted());
    for (int i=0;i<ui.buttons();++i) {
        const auto b=layout.button(i);
        const bool enabled = i == 1 || (!ui.cancelling && state.phase != bulk_covers::Phase::scanning);
        const float focus = ui.focus == i && enabled ? 1.0f : 0.0f;
        const auto ink = i == 0 ? drawPrimary(rect(b), focus, 1, false, enabled) : drawButton(rect(b), focus, 1, false, false, enabled);
        textLine(i ? tr(L"Anuluj") : bulk_covers_ui::primary(ui),b.left,(b.top+b.bottom)/2,b.right-b.left,menu_font_.Get(),ink,DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}
