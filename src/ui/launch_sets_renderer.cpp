// Wersje: a game's own ways to start, named by the player: their list at the left, the chosen one's name, options and
// program at the right (library_manager_ui::Page::sets, src/app/launch_sets.cpp). The same card in Tryb TV and the window.
#include "desktop_theme.hpp"
#include "desktop_view.hpp"
#include "library_manager_view.hpp"
#include "palette.hpp"
#include "renderer.hpp"
#include "renderer_internal.hpp"

using render_detail::box;

void Renderer::drawLaunchSets() {
    using namespace library_manager_ui;
    const auto& ui = *context_->library_manager;
    const SetsLayout layout{viewport_.width, viewport_.height};
    const float ease = modalEntrance(7, 0.17f);
    const bool desk = desktopDialogs();
    const auto panel = box(layout.panel());
    brush(D2D1::ColorF(0, (desk ? 0.55f : 0.72f) * ease)); target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    if (desk) {
        desktopShadow(layout.panel(), 14, 1.4f * ease);
        desktopGlassPanel(layout.panel(), 14, desktop_theme::current().panel, 22, 1, ease);
    } else {
        const auto shape = corners::rect(panel, 22, 22);
        tvModalShadow(panel, 22, ease);
        glassFill(glassPanel(shape), D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f), ease);
        if (panel_borders_) { brush(D2D1::ColorF(1, 1, 1, 0.16f * ease)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1); }
    }
    const auto white = palette::text(ease), muted = palette::muted(ease);
    const auto back = box(layout.back());
    desktopGlyph(desktop_ui::glyph::close, (back.left + back.right) * 0.5f, (back.top + back.bottom) * 0.5f, 14, drawButton(back, ui.focus == -1 ? 1.0f : 0.0f, ease, false, false));
    textLine(tr(L"Wersje"), panel.left + 40, panel.top + 48, back.left - panel.left - 56, settings_heading_font_.Get(), white);
    fadingLine(ui.game.name + L"  ·  " + tr(L"od dwóch wersji Graj pyta, którą włączyć"), panel.left + 42, panel.top + 88, back.left - panel.left - 58, settings_body_font_.Get(), muted, false);

    // The list: the original, the player's own, one more.
    for (int i = 0; i < ui.setRows(); ++i) {
        const auto r = box(layout.row(i));
        const bool open = i == ui.set, focused = ui.focus == i, add = i > static_cast<int>(ui.sets.sets.size());
        auto ink = open ? white : palette::text(0.66f * ease), under = muted;
        if (focused) {
            drawButtonFocus(r, ease);
            ink = buttonInk(1.0f, true, ease);
            under = D2D1::ColorF(ink.r, ink.g, ink.b, ink.a * 0.6f);
        } else if (open) { brush(palette::gray(1, 0.11f * ease)); target_->FillRoundedRectangle(corners::rect(r, desk ? 10.0f : 20.0f, desk ? 10.0f : 20.0f), solid_.Get()); }
        const float x = r.left + 24, width = r.right - x - 20, cy = (r.top + r.bottom) * 0.5f;
        if (add) {
            desktopGlyph(desktop_ui::glyph::add, x + 7, cy, 15, ink);
            textLine(tr(L"Dodaj wersję"), x + 28, cy, width - 28, menu_font_.Get(), ink);
            continue;
        }
        fadingLine(ui.setName(i), x, cy - 12, width, menu_font_.Get(), ink, focused);
        fadingLine(ui.setText(i), x, cy + 14, width, toast_sub_font_.Get(), under, focused);
    }

    // The chosen one.
    const auto field = [&](int index, const wchar_t* label, const std::wstring& value, const std::wstring& empty, bool typing) {
        const auto r = box(layout.field(index));
        const float corner = desk ? 9.0f : 18.0f, cy = (r.top + r.bottom) * 0.5f;
        textLine(label, r.left + 2, r.top - 14, r.right - r.left, toast_sub_font_.Get(), muted);
        const auto shape = corners::rect(r, corner, corner);
        brush(palette::gray(1, (typing ? 0.10f : 0.06f) * ease)); target_->FillRoundedRectangle(shape, solid_.Get());
        if (typing || ui.focus == focus_name + index) { brush(uiAccent(0.9f * ease)); target_->DrawRoundedRectangle(shape, solid_.Get(), typing ? 1.6f : 2.0f); }
        const float left = r.left + 20, right = r.right - (index == 2 ? 64.0f : 20.0f);
        if (typing && ui.selected && !value.empty()) {
            const float w = std::min(textAdvance(value, details_body_font_.Get()), right - left);
            brush(uiAccent(0.35f * ease)); target_->FillRectangle(D2D1::RectF(left - 2, cy - 14, left + w + 2, cy + 14), solid_.Get());
        }
        if (typing) { // Its end is what is being typed.
            const auto text = value + (ui.selected ? L"" : L"│");
            const float over = std::max(0.0f, std::ceil(textAdvance(text, details_body_font_.Get())) - (right - left));
            target_->PushAxisAlignedClip(D2D1::RectF(left - 2, r.top, right, r.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            textLine(text, left - over, cy, right - left + over + 2, details_body_font_.Get(), white);
            target_->PopAxisAlignedClip();
        } else fadingLine(value.empty() ? empty : value, left, cy, right - left, details_body_font_.Get(), value.empty() ? muted : white, false);
    };
    const bool typing = ui.focus == -2;
    if (!ui.set) {
        field(0, tr(L"Nazwa"), typing ? ui.input : ui.sets.original, tr(L"Oryginał"), typing);
        const auto r = layout.field(1);
        paragraph(tr(L"Uruchamia się tak jak dotąd: z programem i opcjami ustawionymi we właściwościach gry."), r.left + 2, r.top - 20, r.right - r.left, settings_body_font_.Get(), muted, 3);
    } else {
        const auto& set = ui.sets.sets[static_cast<size_t>(ui.set - 1)];
        field(0, tr(L"Nazwa"), set.name, tr(L"Np. Mody"), typing && ui.set_field == 0);
        field(1, tr(L"Opcje uruchamiania"), set.options, ui.set_no_options && set.program.empty() ? tr(L"Aurelia nie przekaże opcji: wskaż program") : tr(L"Bez dodatkowych opcji"), typing && ui.set_field == 1);
        // A long path keeps its end, the program's name.
        const auto path_box = layout.field(2);
        auto path = set.program;
        for (size_t cut = 1; cut < set.program.size() && textAdvance(path, details_body_font_.Get()) > path_box.right - path_box.left - 88; ++cut) path = L"…" + set.program.substr(cut);
        field(2, tr(L"Program"), path, tr(L"Ten sam co w oryginale"), false);
        const auto clear = box(layout.clear());
        const bool own = !set.program.empty(), on = own && ui.focus == focus_clear;
        if (on) drawButtonFocus(clear, ease);
        desktopGlyph(own ? desktop_ui::glyph::close : desktop_ui::glyph::folder, (clear.left + clear.right) * 0.5f, (clear.top + clear.bottom) * 0.5f, own ? 13.0f : 18.0f, on ? buttonInk(1.0f, true, ease) : muted);
    }
    const auto button = [&](int focus, const std::wstring& label, bool primary) {
        const auto r = box(layout.button(focus));
        if (desk) { desktopButton(layout.button(focus), primary ? 2 : 1, 0, false, true, 0, label); if (ui.focus == focus) desktopFocusRing(layout.button(focus), 8); return; }
        const auto ink = primary ? drawPrimary(r, ui.focus == focus ? 1.0f : 0.0f, ease, false, true) : drawButton(r, ui.focus == focus ? 1.0f : 0.0f, ease, false, false);
        textLine(label, r.left + 14, (r.top + r.bottom) * 0.5f, r.right - r.left - 28, action_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    button(focus_save, tr(L"Zapisz"), true);
    if (ui.set) button(focus_delete, tr(L"Usuń wersję"), false);
    if (!ui.error.empty()) fadingLine(ui.error, layout.field(0).left + 2, layout.button(focus_save).top - 24, layout.field(0).right - layout.field(0).left, settings_body_font_.Get(), palette::danger(ease), false);
    if (typing && !ui.selected) ui_animating_ = true;
}
