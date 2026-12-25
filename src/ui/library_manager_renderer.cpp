#include "renderer.hpp"
#include "library_manager_icons.hpp"
#include "../library/versions.hpp"

void Renderer::drawLibraryManager() {
    if (!context_->library_manager) return;
    if (context_->library_manager->page == library_manager_ui::Page::sets) { drawLaunchSets(); return; }
    if (desktopDialogs()) { drawDesktopCollectionsDialog(); return; } // Desktop mode: desktop_dialogs_renderer.cpp.
    const auto& ui = *context_->library_manager;
    const auto layout = library_manager_ui::Layout::of(viewport_.width, viewport_.height, ui);
    const auto rect = [](settings_ui::Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    const D2D1_COLOR_F white = palette::text(), muted = palette::muted();
    const auto p = layout.panel();
    const float ease = modalEntrance(7, 0.17f);
    brush(D2D1::ColorF(0, 0.72f * ease)); target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float sc = 0.96f + 0.04f * ease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((p.left + p.right) * 0.5f, (p.top + p.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 18.0f * (1.0f - ease)) * base);
    tvModalShadow(rect(p), 22, ease);
    const auto glass = glassPanel(corners::rect(rect(p), 22, 22));
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.035f, 0.038f, 0.044f, 0.94f));
    if (panel_borders_) { brush(D2D1::ColorF(1, 1, 1, 0.16f)); target_->DrawRoundedRectangle(corners::rect(rect(p), 22, 22), solid_.Get(), 1.0f); }
    const bool versions = ui.page == library_manager_ui::Page::versions;
    const auto glide = [&](settings_ui::Rect target) {
        if (const auto& g = context_->manager_glide) return D2D1::RectF(g->left, g->top, g->right, g->bottom);
        return rect(target);
    };
    // Back: a glass circle with a back arrow (the panel is frosted already), white while focused.
    const auto back = layout.back();
    const auto back_button = backCircle(back.left, back.top, back.right, back.bottom);
    drawButtonGlass(back_button, 1, false);
    if (ui.focus == -1) {
        auto r = back_button;
        if (context_->manager_glide) { const auto& g = *context_->manager_glide; r = D2D1::RectF(g.left, g.top, g.right, g.bottom); }
        drawButtonFocus(r);
    }
    drawBackArrow(back_button, buttonInk(ui.focus == -1 ? 1.0f : 0.0f));
    if (versions && ui.focus >= ui.scroll && ui.focus < ui.scroll + layout.versionCapacity()) {
        brush(palette::gray(1, 0.10f));
        target_->FillRoundedRectangle(corners::rect(glide(layout.version(ui.focus - ui.scroll)), 16, 16), solid_.Get());
    }
    textLine(ui.title, back.right + 18, p.top + 46, p.right - back.right - 46, category_font_.Get(), white);
    if (ui.page == library_manager_ui::Page::versions) {
        for (int i = ui.scroll; i < std::min(static_cast<int>(ui.versions.size()), ui.scroll + layout.versionCapacity()); ++i) {
            const auto& game = ui.versions[i]; const auto r = layout.version(i - ui.scroll);
            // Its card; the focus is the gliding fill drawn above.
            brush(cardLift(0.035f));
            target_->FillRoundedRectangle(corners::rect(rect(r), 16, 16), solid_.Get());
            // The copy's store or, for a ROM, its console: the logo when there is one, else the name.
            const auto platform = versions::emulatedCopy(game) ? effectiveConsolePlatform(game) :
                                  hasDisplayPlatform(game) ? game.display_platform.get() : sourceName(game.source);
            // Its logo (DRM-free: the Windows mark), centred; else its name.
            if (hasPlatformMark(platform)) {
                const float max_w = r.right - r.left - 48, h = 44, w = platformMarkWidth(platform, h, max_w);
                const float y = ui.launch_version ? r.top + 20 + h * 0.5f : (r.top + r.bottom) * 0.5f; // Alone on the card: its middle.
                drawPlatformMark(platform, (r.left + r.right - w) * 0.5f, y, h, max_w, 1.0f, category_font_.Get());
            } else textLine(platform, r.left + 24, ui.launch_version ? r.top + 42 : (r.top + r.bottom) / 2, r.right - r.left - 48, category_font_.Get(), white,
                            DWRITE_TEXT_ALIGNMENT_CENTER);
            // Graj / Zainstaluj only when the pick starts the game; Zmień wersję only switches the tile.
            if (ui.launch_version)
                textLine(game.installed ? tr(L"Graj") : primaryActionLabel(game), r.left + 24, r.bottom - 28, r.right - r.left - 48,
                    settings_body_font_.Get(), muted, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        // Its outline over the card: a fill alone is hard to tell from the couch.
        if (ui.focus >= ui.scroll && ui.focus < ui.scroll + layout.versionCapacity()) {
            brush(uiAccent(0.85f));
            target_->DrawRoundedRectangle(corners::rect(glide(layout.version(ui.focus - ui.scroll)), 16, 16), solid_.Get(), 1.8f);
        }
        return;
    }
    if (ui.textField()) {
        // A pill field; the accent outline only while it takes typing.
        const auto r = layout.input(); brush(D2D1::ColorF(0.02f, 0.03f, 0.04f)); target_->FillRoundedRectangle(pill(rect(r)), solid_.Get());
        if (ui.focus == -2) { brush(uiAccent()); target_->DrawRoundedRectangle(pill(rect(r)), solid_.Get(), 1.5f); }
        if (ui.selected && ui.focus == -2) { brush(uiAccent(0.20f)); target_->FillRoundedRectangle(pill(rect(r)), solid_.Get()); }
        const auto placeholder = ui.placeholder();
        textLine(ui.input.empty() ? std::wstring(placeholder) : ui.input + (ui.focus == -2 && !ui.selected ? L"│" : L""), r.left + 16,
            (r.top + r.bottom) / 2, r.right - r.left - 32, settings_body_font_.Get(), ui.input.empty() ? muted : white);
    }
    const int count = static_cast<int>(ui.rows.size()), capacity = layout.capacity(ui);
    const int end = std::min(count, ui.scroll + capacity);
    for (int i = ui.scroll; i < end; ++i) {
        const auto box = rect(layout.row(ui, i));
        brush(cardLift(0.048f));
        target_->FillRoundedRectangle(pill(box), solid_.Get());
    }
    const bool selected = ui.focus >= ui.scroll && ui.focus < end;
    const auto focus = selected ? glide(layout.row(ui, ui.focus)) : D2D1::RectF();
    if (selected) drawButtonFocus(focus);
    for (int i = ui.scroll; i < end; ++i) {
        const auto r = layout.row(ui, i);
        const auto& row = ui.rows[i];
        const float y = (r.top + r.bottom) * 0.5f;
        const float hot = selected ? std::clamp(1.0f - std::abs(y - (focus.top + focus.bottom) * 0.5f) / layout.step, 0.0f, 1.0f) : 0;
        const auto ink = row.key == "@delete" ? (hot > 0.5f ? D2D1::ColorF(0.65f, 0.09f, 0.09f) : palette::danger()) : buttonInk(hot);
        const auto secondary = palette::gray(std::lerp(0.65f, 0.32f, hot));
        float left = r.left + 26;
        if (const auto glyph = library_manager_ui::rowIcon(ui.page, row)) {
            const float cx = r.left + 38;
            brush(palette::gray(hot > 0.5f ? 0.0f : 1.0f, 0.08f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, y), 22, 22), solid_.Get());
            desktopGlyph(glyph, cx, y, 19, ink);
            left = cx + 40;
        }
        const float x = r.right - 40;
        if (row.toggle) {
            brush(row.checked ? ink : secondary);
            const auto circle = D2D1::Ellipse(D2D1::Point2F(x, y), 13, 13);
            if (row.checked) {
                target_->FillEllipse(circle, solid_.Get());
                const auto mark = palette::gray(hot > 0.5f ? 1 : 0.06f);
                if (row.radio) { brush(mark); target_->FillEllipse(D2D1::Ellipse(circle.point, 6, 6), solid_.Get()); }
                else desktopGlyph(desktop_ui::glyph::check, x, y, 14, mark);
            } else target_->DrawEllipse(circle, solid_.Get(), 1.6f);
        } else if (ui.page == library_manager_ui::Page::collections && row.key != "@new")
            desktopGlyph(desktop_ui::glyph::chevron_right, x, y, 16, secondary);
        float room = r.right - left - 72;
        if (!row.tag.empty()) {
            const float wide = std::ceil(textAdvance(row.tag, toast_sub_font_.Get())) + 2;
            textLine(row.tag, r.right - 28 - wide, y, wide, toast_sub_font_.Get(), secondary);
            room -= wide;
        }
        if (row.subtitle.empty()) textLine(row.title, left, y, room, category_font_.Get(), ink);
        else {
            textLine(row.title, left, y - 11, room, menu_font_.Get(), ink);
            textLine(row.subtitle, left, y + 14, room, toast_sub_font_.Get(), secondary);
        }
    }
    if (count > capacity) {
        draw(ui::Scrollbar{.x = p.right - 15, .top = layout.listTop(ui), .bottom = layout.listTop(ui) + capacity * layout.step - 8, .offset = static_cast<float>(ui.scroll), .range = static_cast<float>(count - capacity), .page = static_cast<float>(capacity)});
    }
    if (ui.page == library_manager_ui::Page::merge && ui.rows.empty())
        textLine(ui.input.empty() ? tr(L"Brak gier o podobnym tytule: wpisz nazwę") : tr(L"Brak wyników"), p.left + 44, layout.listTop(ui) + 30,
                 p.right - p.left - 88, settings_body_font_.Get(), muted);
    if (ui.page == library_manager_ui::Page::excluded && ui.rows.empty())
        textLine(ui.input.empty() ? tr(L"Brak wykluczonych gier") : tr(L"Brak wyników"), p.left + 44, layout.listTop(ui) + 30,
                 p.right - p.left - 88, settings_body_font_.Get(), muted);
    if (!ui.error.empty()) textLine(ui.error, p.left + 28, p.bottom - 32, p.right - p.left - 56, settings_body_font_.Get(), palette::danger());
}
