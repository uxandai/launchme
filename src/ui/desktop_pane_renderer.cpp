// Desktop mode's pane beside the grid: the bulk actions for marked games and the selected game's
// banner, buttons, stats, chips, ratings and description.
#include "renderer.hpp"
#include "desktop_render_internal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace desktop_ui;
using namespace desktop_draw;

// ---- Pane ------------------------------------------------------------------------------------

void Renderer::drawDesktopBulk(const Layout& layout, const View& view) {
    const auto p = layout.pane();
    textLine(std::wstring(tr(L"Zaznaczone: ")) + std::to_wstring(view.pane.marked), p.left + 20, title_h + 44, p.right - p.left - 40,
             desktop_title_font_.Get(), palette::text());
    textLine(tr(L"Akcje dla wszystkich zaznaczonych gier"), p.left + 20, title_h + 72, p.right - p.left - 40, desktop_font_.Get(), palette::muted());
    // In the order of Layout::Bulk: the harmless first, the one that takes games out red, and the way out apart.
    const wchar_t glyphs[] = {glyph::folder, glyph::star, glyph::refresh, view.pane.unhide ? glyph::view : glyph::hide, glyph::link, glyph::exclude, glyph::close};
    const wchar_t* labels[] = {trKey(L"Dodaj do kolekcji…"), trKey(L"Dodaj do ulubionych"), trKey(L"Pobierz grafiki ponownie"), view.pane.unhide ? trKey(L"Usuń z ukrytych") : trKey(L"Ukryj zaznaczone"),
                               trKey(L"Połącz zaznaczone gry"), trKey(L"Wyklucz zaznaczone…"), trKey(L"Wyczyść zaznaczenie")};
    for (int i = 0; i < Layout::bulk_count; ++i) {
        const auto r = layout.paneBulk(i);
        const float hover = view.hover == Hit{Target::bulk, i} ? 1.0f : 0.0f;
        desktopButton(r, i == Layout::bulk_collection ? 2 : i == Layout::bulk_exclude ? 4 : i == Layout::bulk_clear ? 0 : 1, hover, view.pressed == Hit{Target::bulk, i}, true, glyphs[i], tr(labels[i]));
        if (view.keyboard && view.zone == 2 && view.pane_focus == i) desktopFocusRing(r, 8);
    }
}

void Renderer::drawDesktopPane(const Layout& layout, const View& view) {
    const auto p = layout.pane();
    if (!desktopSeamless()) { // Szkło: the window's own background and light show through (desktopWindowGlow).
        brush(side_bg);
        target_->FillRectangle(box(p), solid_.Get());
        desktopCornerGlow(p, 0, 0.90f);
        const auto& border = desktop_theme::current().border;
        brush(rgb(border.r, border.g, border.b, 0.09f));
        target_->FillRectangle(D2D1::RectF(p.left, p.top, p.left + 1, p.bottom), solid_.Get());
    }
    // Its edge under the pointer or dragged: the accent, as wide as the grip.
    if (view.hover.target == Target::pane_resize || view.pressed.target == Target::pane_resize) {
        brush(uiAccent(view.pressed.target == Target::pane_resize ? 0.95f : 0.6f));
        target_->FillRectangle(D2D1::RectF(p.left - 1, p.top, p.left + 2, p.bottom), solid_.Get());
    }
    target_->PushAxisAlignedClip(D2D1::RectF(p.left + 1, p.top, p.right, p.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto& pane = view.pane;
    const float left = p.left + 20, width = p.right - p.left - 40;
    if (pane.marked > 1) { drawDesktopBulk(layout, view); target_->PopAxisAlignedClip(); desktop_pane_height_ = 0; return; }
    if (!pane.game || !cards_ || selected_ >= cards_->size()) {
        const float cx = (p.left + p.right) * 0.5f, cy = (p.top + p.bottom) * 0.42f;
        brush(gray(1, 0.045f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 30, 30), solid_.Get());
        desktopGlyph(glyph::game, cx, cy, 22, gray(0.6f));
        textLine(view.scanning ? tr(L"Wczytywanie biblioteki…") : view.library_empty ? tr(L"Biblioteka jest pusta") : tr(L"Wybierz grę"),
                 p.left + 20, cy + 52, width, desktop_strong_font_.Get(), gray(0.8f),
                 DWRITE_TEXT_ALIGNMENT_CENTER);
        target_->PopAxisAlignedClip();
        desktop_pane_height_ = 0;
        return;
    }
    const float s = view.pane_scroll;
    // The picture: the game's background (cross-faded on a new selection), else its blurred cover.
    const auto banner = box(layout.banner(s));
    ID2D1Bitmap* hero = selected_ < heroes_.size() ? heroes_[selected_].bitmap.Get() : nullptr;
    // Opening (after no game, or a hidden pane): no cross-fade from the picture of a game shown long ago.
    if (std::exchange(desktop_pane_frame_, frame_seq_) + 1 != frame_seq_) {
        desktop_hero_previous_.Reset();
        desktop_hero_ = hero;
        desktop_hero_changed_ = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    }
    if (hero != desktop_hero_.Get()) {
        desktop_hero_previous_ = desktop_hero_;
        desktop_hero_ = hero;
        desktop_hero_changed_ = std::chrono::steady_clock::now();
    }
    const float fade = smoothFade(std::chrono::duration<float>(std::chrono::steady_clock::now() - desktop_hero_changed_).count() / 0.28f);
    if (!hero && selected_ < covers_.size() && covers_[selected_].bitmap)
        if (auto* tint = blurredArt(covers_[selected_])) target_->DrawBitmap(tint, banner, 0.85f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    if (desktop_hero_previous_ && fade < 1) desktopBitmapFill(desktop_hero_previous_.Get(), banner, 1 - fade);
    if (hero) desktopBitmapFill(hero, banner, fade);
    // After the delay on one game (Filmy w tle), its video plays in the picture's place.
    drawVideoIn(banner, nullptr, 1);
    {
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> shade;
        const auto& under = desktopSeamless() ? app_bg : side_bg; // The picture fades into what is around it.
        const D2D1_GRADIENT_STOP shade_stops[] = {{0, rgb(under.r, under.g, under.b, 0.15f)}, {0.45f, rgb(under.r, under.g, under.b, 0.05f)},
                                                  {1, under}};
        if (SUCCEEDED(createStops(shade_stops, 3, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, banner.top), D2D1::Point2F(0, banner.bottom)),
                                                        stops.Get(), shade.GetAddressOf())))
            target_->FillRectangle(banner, shade.Get());
    }
    // Its logo over the picture's foot.
    if (selected_ < logos_.size() && logos_[selected_].bitmap) {
        const auto& logo = logos_[selected_];
        const auto pixels = logo.bitmap->GetPixelSize();
        const auto source = logo.has_ink_bounds ? logo.ink_bounds : D2D1::RectF(0, 0, static_cast<float>(pixels.width), static_cast<float>(pixels.height));
        const float w = source.right - source.left, h = source.bottom - source.top;
        if (w > 0 && h > 0) {
            const float max_w = std::min(width * 0.72f, 260.0f), max_h = std::min(76.0f, (banner.bottom - banner.top) * 0.4f);
            const float k = std::min(max_w / w, max_h / h);
            const auto r = D2D1::RectF(left, banner.bottom - 16 - h * k, left + w * k, banner.bottom - 16);
            drawLogo(logo, r, reveal(logo), source);
        }
    }
    // Name, origin and state.
    textLine(pane.name, left, layout.paneY(22, s), width, desktop_title_font_.Get(), palette::text());
    float x = left;
    const float meta_y = layout.paneY(50, s);
    if (!pane.platform.empty()) {
        x += draw(ui::Chip{.text = pane.platform, .left = x, .y = meta_y, .outline = true, .height = 22, .max_width = width * 0.6f}) + 8;
    }
    if (!pane.origin_platform.empty() && x + 48 < left + width) {
        x += draw(ui::Chip{.text = pane.origin_platform, .left = x, .y = meta_y, .outline = true, .alpha = 0.8f, .height = 22,
                           .max_width = std::max(44.0f, (left + width - x) * 0.45f)}) + 10;
    } else if (!pane.platform.empty()) {
        x += 2;
    }
    const auto state_ink = pane.running ? palette::good() : pane.progress || pane.launching ? uiAccent() : palette::muted();
    if (pane.running) {
        drawRunningDot(x + 4, meta_y, 3.5f);
        x += 13;
    } else if (pane.frozen) {
        brush(state_ink);
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 4, meta_y), 3.5f, 3.5f), solid_.Get());
        x += 13;
    }
    textLine(pane.launching ? std::wstring(tr(L"Uruchamianie…")) : pane.status, x, meta_y, left + width - x, desktop_small_font_.Get(), state_ink);
    // Buttons.
    const auto primary = layout.panePrimary(s);
    const float primary_hover = smoothHover(0xD201, view.hover.target == Target::pane_primary);
    const bool pressed = view.pressed.target == Target::pane_primary;
    if (pane.progress) {
        desktopInstallButton(primary, *pane.progress, pane.primary);
    } else {
        const wchar_t g = !pane.installed && !pane.running && !pane.frozen ? glyph::download : pane.frozen ? glyph::play : pane.running ? glyph::open : glyph::play;
        desktopButton(primary, 2, primary_hover, pressed, pane.primary_enabled, g, pane.primary);
    }
    const auto stream_btn = layout.paneStream(s);
    if (layout.stream) {
        const float sh = smoothHover(0xD209, view.hover.target == Target::pane_stream);
        const bool sp = view.pressed.target == Target::pane_stream;
        const auto stream_accent = uiAccent();
        desktopButton(stream_btn, 2, sh, sp, true, 0, {});
        desktopBrand("app:moonlight", (stream_btn.left + stream_btn.right) * 0.5f, (stream_btn.top + stream_btn.bottom) * 0.5f, 18.0f, inkOn(stream_accent));
        // Crisp seam separating primary from Moonlight segment.
        line(primary.right, primary.top + 8, primary.right, primary.bottom - 8, darkInkOnColor(stream_accent) ? gray(0, 0.22f) : gray(1, 0.28f), 1.0f);
    }
    const auto versions = layout.paneVersions(s);
    if (layout.versions) // Zmień wersję: the copies of this game (stores, consoles).
        desktopButton(versions, 1, smoothHover(0xD202, view.hover.target == Target::pane_versions), view.pressed.target == Target::pane_versions, true, glyph::swap, {});
    const auto favorite = layout.paneFavorite(s);
    if (layout.favorite) { // Ulubione switched off: no star.
        desktopButton(favorite, 1, smoothHover(0xD203, view.hover.target == Target::pane_favorite), view.pressed.target == Target::pane_favorite, true, 0, {});
        const float fav_scale = 1.0f + (pane.favorite ? 0.32f : -0.18f) * std::sin(pane.favorite_pulse * std::numbers::pi_v<float>);
        desktopGlyph(pane.favorite ? glyph::star_fill : glyph::star, (favorite.left + favorite.right) * 0.5f, (favorite.top + favorite.bottom) * 0.5f,
                     16 * fav_scale, pane.favorite ? rgb(1.0f, 0.78f, 0.28f) : gray(0.85f));
    }
    const auto more = layout.paneMore(s);
    const bool more_open = view.menu && view.menu->align_right && view.menu->kind == Menu::Kind::game;
    desktopButton(more, 1, smoothHover(0xD204, view.hover.target == Target::pane_more || more_open), view.pressed.target == Target::pane_more, true, glyph::more, {});
    if (view.keyboard && view.zone == 2) {
        if (view.pane_focus == 0) desktopFocusRing(primary, 8);
        else if (view.pane_focus == 1) desktopFocusRing(favorite, 8);
        else if (view.pane_focus == 2) desktopFocusRing(more, 8);
        else if (view.pane_focus == Layout::pane_versions_focus && layout.versions) desktopFocusRing(versions, 8);
        else if (view.pane_focus == Layout::pane_stream_focus && layout.stream) desktopFocusRing(stream_btn, 8);
    }
    // Numbers.
    const auto stats = layout.paneStats(s);
    // The same material as the quick actions under it (one family of controls, one colour).
    draw(ui::Plate{.r = stats, .radius = 10, .rim = true});
    const float column = (stats.right - stats.left) / 3;
    const auto stat = [&](int i, const wchar_t* label, const std::wstring& value, float share, bool link = false) {
        const float cx = stats.left + column * static_cast<float>(i) + 14;
        if (link) { // The number opens its list: smooth hover, press and a chevron.
            const Rect cell{cx - 10, stats.top + 4, stats.left + column * static_cast<float>(i + 1) - 4, stats.bottom - 4};
            const float hover = smoothHover(0xD205, view.hover.target == Target::pane_achievements);
            if (hover > 0.005f) desktopFill(cell, 7, gray(1, (view.pressed.target == Target::pane_achievements ? 0.04f : 0.075f) * hover));
            desktopGlyph(glyph::chevron_right, cell.right - 12, stats.top + 43, 9, gray(0.55f + 0.40f * hover));
            desktop_achievements_ = cell;
        }
        labelLine(tr(label), cx, stats.top + 20, column - 20, desktop_label_font_.Get(), palette::muted());
        textLine(value.empty() ? L"-" : value, cx, stats.top + 43, column - (link ? 36 : 20), desktop_strong_font_.Get(), palette::text());
        if (share >= 0) {
            draw(ui::Bar{.left = cx, .right = cx + column - 28, .y = stats.bottom - 7.5f, .value = share, .height = 3, .ink = share >= 0.999f ? palette::gold() : uiAccent()});
        }
        if (i) { brush(gray(1, 0.06f)); target_->FillRectangle(D2D1::RectF(cx - 14, stats.top + 12, cx - 13, stats.bottom - 12), solid_.Get()); }
    };
    stat(0, trKey(L"Czas gry"), pane.playtime, -1);
    stat(1, trKey(L"Ostatnio"), pane.last_played, -1);
    stat(2, trKey(L"Osiągnięcia"), pane.achievements, pane.achievements_share, pane.achievements_link);
    // Quick actions: Szczegóły, Grafika, Folder, Opcje (Ukryj lives cleanly in the "…" menu).
    const wchar_t quick_glyphs[] = {glyph::info, glyph::picture, glyph::folder_open, glyph::settings};
    const std::wstring quick_labels[] = {tr(L"Szczegóły"), tr(L"Grafika"), tr(L"Folder"), tr(L"Opcje")};
    for (int i = 0; i < Layout::quick_count; ++i) {
        const auto r = layout.paneQuick(i, s);
        const bool enabled = i == 2 ? pane.folder : i == 0 || pane.editable;
        const float hover = smoothHover(0xD210u + static_cast<uint64_t>(i), enabled && view.hover == Hit{Target::pane_quick, i});
        draw(ui::Plate{.r = r, .radius = 9, .hover = hover, .rim = true, .available = enabled});
        if (hover > 0.5f && view.pressed == Hit{Target::pane_quick, i}) desktopFill(r, 9, gray(1, 0.04f));
        const auto ink = enabled ? gray(0.82f + 0.16f * hover) : gray(0.38f);
        desktopGlyph(quick_glyphs[i], (r.left + r.right) * 0.5f, r.top + 20, 15, ink);
        textLine(quick_labels[i], r.left + 4, r.top + 40, r.right - r.left - 8, desktop_small_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (view.keyboard && view.zone == 2 && view.pane_focus == 3 + i) desktopFocusRing(r, 9);
    }
    // The sections under the actions, each under its heading and apart from the next (Kolekcje, Zapisy, Wydajność,
    // Opis, Informacje); Opis and Informacje fold under their headings (remembered for every game).
    float y = layout.paneContentTop(s);
    constexpr float section_gap = 30, heading_gap = 18;
    const auto heading = [&](const wchar_t* label) {
        textLine(tr(label), left, y, width, desktop_label_font_.Get(), palette::muted());
        y += heading_gap;
    };
    // A folding heading: the whole line answers the pointer; the chevron turns as it folds.
    const auto fold = [&](const wchar_t* label, int index, bool folded) {
        const Rect line{left - 8, y - 13, left + width + 8, y + 13};
        const float hover = smoothHover(0xD420u + static_cast<uint64_t>(index), view.hover == Hit{Target::pane_section, index});
        draw(ui::Entry{.r = line, .hover = hover});
        textLine(tr(label), left, y, width - 24, desktop_label_font_.Get(), hover > 0.5f ? gray(0.86f) : palette::muted());
        const float ax = left + width - 6, ink_level = 0.55f + 0.35f * hover;
        if (folded) desktopGlyph(glyph::chevron_right, ax, y, 9, gray(ink_level));
        else desktopGlyph(glyph::chevron_down, ax, y, 9, gray(ink_level));
        desktop_sections_[static_cast<size_t>(index)] = line;
        y += folded ? 26 : heading_gap;
    };
    heading(trKey(L"Kolekcje"));
    float cx = left;
    const float chip_h = 26;
    y -= 4;
    for (int i = 0; i < static_cast<int>(pane.collections.size()); ++i) {
        const auto& name = pane.collections[static_cast<size_t>(i)].first;
        const float w = std::min(textAdvance(name, desktop_small_font_.Get()) + 22, width);
        if (cx + w > left + width && cx > left) { cx = left; y += chip_h + 6; }
        const Rect chip{cx, y, cx + w, y + chip_h};
        const float hover = smoothHover(0xD410u + static_cast<uint64_t>(i), view.hover == Hit{Target::pane_chip, i});
        desktopFill(chip, chip_h * 0.5f, cardLift(0.06f, 1, hover, 0.055f));
        desktopStroke(chip, chip_h * 0.5f, gray(1, 0.09f + 0.06f * hover));
        textLine(name, chip.left + 11, (chip.top + chip.bottom) * 0.5f, w - 20, desktop_small_font_.Get(), gray(0.9f + 0.08f * hover));
        desktop_chips_.push_back(chip);
        cx = chip.right + 6;
    }
    desktop_chip_add_ = {};
    desktop_plugin_chips_.clear();
    if (pane.editable) {
        const auto label = pane.collections.empty() ? std::wstring(tr(L"Dodaj do kolekcji")) : std::wstring(tr(L"Dodaj"));
        const float w = textAdvance(label, desktop_small_font_.Get()) + 36;
        if (cx + w > left + width && cx > left) { cx = left; y += chip_h + 6; }
        const Rect chip{cx, y, cx + w, y + chip_h};
        const float hover = smoothHover(0xD40A, view.hover.target == Target::pane_chip_add); // Its own: 0xD401 is the save backup line below.
        if (hover > 0.005f) desktopFill(chip, chip_h * 0.5f, uiAccent(0.16f * hover));
        const auto accent = uiAccent();
        desktopStroke(chip, chip_h * 0.5f, rgb(std::lerp(1.0f, accent.r, hover), std::lerp(1.0f, accent.g, hover), std::lerp(1.0f, accent.b, hover), std::lerp(0.16f, 0.8f, hover)));
        desktopGlyph(glyph::add, chip.left + 14, (chip.top + chip.bottom) * 0.5f, 10,
                     rgb(std::lerp(0.8f, accent.r, hover), std::lerp(0.8f, accent.g, hover), std::lerp(0.8f, accent.b, hover), 1.0f));
        textLine(label, chip.left + 25, (chip.top + chip.bottom) * 0.5f, w - 30, desktop_small_font_.Get(), gray(0.85f + 0.13f * hover));
        desktop_chip_add_ = chip;
        y += chip_h;
    }
    if (!pane.mod_badges.empty()) { // The game's mods and runtime badges (Aurelia, HDR, NFC…), with the collections.
        y += 12;
        float bx = left;
        for (const auto& badge : pane.mod_badges) { // A line each when narrow.
            const float w = chipWidth(badgeChip(badge, desktop_small_font_.Get(), 24, false));
            if (bx + w > left + width && bx > left) { bx = left; y += 30; }
            if (badge.mark == GameBadge::Mark::plugin) { // A click opens the plugin's choice.
                const int index = static_cast<int>(desktop_plugin_chips_.size());
                auto chip = badgeChip(badge, desktop_small_font_.Get(), 24, false);
                chip.left = bx; chip.y = y + 12; chip.max_width = width;
                chip.hover = smoothHover(0xD4C0u + static_cast<uint32_t>(index), view.hover.target == Target::pane_plugin && view.hover.index == index);
                draw(chip);
                desktop_plugin_chips_.push_back({bx, y, bx + std::min(w, width), y + 24});
            } else drawModBadges({badge}, bx, y + 12, left + width + 2.0f, desktop_small_font_.Get(), 24);
            bx += w + 8;
        }
        y += 24;
    }
    y += section_gap;
    // Zapisy: where the game's saves are kept - Steam Cloud for the signed-in account, Aurelia's cloud state -
    // and Ludusavi's backup, a click away.
    const bool aurelia_cloud = !context_->aurelia_cloud.empty();
    if (aurelia_cloud || !pane.steam_cloud.empty() || !pane.ludusavi.empty()) {
        heading(trKey(L"Zapisy"));
        const auto saveLine = [&](const std::wstring& label, wchar_t icon, Target target, uint32_t hover_id, Rect* record) {
            const Rect chip{left - 8, y - 4, left + width + 8, y + 22};
            const float mid = (chip.top + chip.bottom) * 0.5f;
            const bool link = record != nullptr;
            const float hover = link ? smoothHover(hover_id, view.hover.target == target) : 0.0f;
            if (hover > 0.005f) desktopFill(chip, 8, gray(1, (view.pressed.target == target ? 0.04f : 0.07f) * hover));
            desktopGlyph(icon, left + 8, mid, 14, gray(0.78f + 0.20f * hover));
            textLine(label, left + 26, mid, width - 26 - (link ? 18 : 0), desktop_small_font_.Get(), gray(0.84f + 0.14f * hover));
            if (link) { desktopGlyph(glyph::chevron_right, left + width - 6, mid, 9, gray(0.5f + 0.4f * hover)); *record = chip; }
            y += 30;
        };
        if (!pane.steam_cloud.empty()) saveLine(pane.steam_cloud, glyph::cloud, Target::none, 0, nullptr);
        if (aurelia_cloud) saveLine(context_->aurelia_cloud, glyph::cloud, Target::pane_cloud, 0xD400, &desktop_cloud_);
        if (!pane.ludusavi.empty()) saveLine(pane.ludusavi, glyph::copy, Target::pane_backup, 0xD401, &desktop_backup_);
        if (pane.auto_backup >= 0) { // A backup by itself each time this game closes.
            const Rect chip{left - 8, y - 4, left + width + 8, y + 22};
            const float mid = (chip.top + chip.bottom) * 0.5f;
            const float hover = smoothHover(0xD405, view.hover.target == Target::pane_auto_backup);
            if (hover > 0.005f) desktopFill(chip, 8, gray(1, (view.pressed.target == Target::pane_auto_backup ? 0.04f : 0.07f) * hover));
            desktopGlyph(glyph::sync, left + 8, mid, 14, gray(0.78f + 0.20f * hover));
            textLine(tr(L"Kopia po zamknięciu gry"), left + 26, mid, width - 26 - 42, desktop_small_font_.Get(), gray(0.84f + 0.14f * hover));
            desktopSwitch({left + width - 34, mid - 9, left + width, mid + 9}, pane.auto_backup ? 1.0f : 0.0f, false, hover, 0xD4051u);
            desktop_auto_backup_ = chip;
            y += 30;
        }
        y += section_gap - 8;
    }
    // Wydajność: how it runs here (the hardware check) and, on Linux, through Proton.
    if (pane.hardware.shown || !pane.protondb.empty()) {
        heading(trKey(L"Wydajność"));
        y += 4;
        if (!pane.protondb.empty()) { // Linux: how it runs through Proton, and on the Steam Deck (a line each when narrow).
            std::vector<std::wstring> lines{pane.protondb + L"  \u2197"};
            if (const auto dot = pane.protondb.find(L" \u00B7 "); dot != std::wstring::npos && textAdvance(lines[0], desktop_font_.Get()) + 4 > width)
                lines = {pane.protondb.substr(0, dot), pane.protondb.substr(dot + 3) + L"  \u2197"};
            const float hover = smoothHover(0xD403, view.hover.target == Target::pane_protondb);
            float widest = 0;
            for (size_t i = 0; i < lines.size(); ++i) {
                const float w = std::min(textAdvance(lines[i], desktop_font_.Get()) + 4, width);
                const float line_y = y + static_cast<float>(i) * 22;
                textLine(lines[i], left, line_y, w, desktop_font_.Get(), uiAccent(0.85f + 0.15f * hover));
                if (hover > 0.01f) { brush(uiAccent(0.6f * hover)); target_->FillRectangle(D2D1::RectF(left, line_y + 9, left + w, line_y + 10), solid_.Get()); }
                widest = std::max(widest, w);
            }
            desktop_protondb_ = {left, y - 10, left + widest, y + 12 + static_cast<float>(lines.size() - 1) * 22};
            y += 30 + static_cast<float>(lines.size() - 1) * 22;
        }
        if (pane.hardware.shown) {
            // Czy to u mnie zadziała: a line with the verdict's dot, unfolding into what each part of this PC has against the game's table.
            const auto& hw = pane.hardware;
            const auto ink = [](int level) { return level == 1 ? rgb(0.36f, 0.80f, 0.46f) : level == 2 ? rgb(0.96f, 0.76f, 0.25f) : level == 3 ? rgb(0.92f, 0.34f, 0.30f) : gray(0.52f); };
            const float hover = smoothHover(0xD404, !hw.loading && view.hover.target == Target::pane_hardware);
            const Rect chip{left, y - 12, left + width, y + 16}; // Aligned with the cards and buttons above.
            const float mid = (chip.top + chip.bottom) * 0.5f;
            desktopFill(chip, 9, cardLift(0.038f, 1, hover, 0.045f));
            desktopSpecularRim(chip, 9, 0.50f + 0.40f * hover);
            brush(ink(hw.level));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(chip.left + 17, mid), 5.0f, 5.0f), solid_.Get());
            textLine(hw.summary, chip.left + 32, mid, chip.right - chip.left - 32 - 30, desktop_small_font_.Get(), hw.loading ? palette::muted() : gray(0.9f));
            if (!hw.loading) {
                const float arrow = chip.right - 17;
                if (hw.open) { line(arrow - 5, mid + 2, arrow, mid - 3, gray(0.7f + 0.25f * hover), 1.6f); line(arrow, mid - 3, arrow + 5, mid + 2, gray(0.7f + 0.25f * hover), 1.6f); }
                else desktopGlyph(glyph::chevron_down, arrow, mid, 9, gray(0.65f + 0.30f * hover));
                desktop_hardware_ = chip;
            }
            y = chip.bottom + 12;
            if (hw.open && !hw.loading) {
                const float indent = 18, key_width = 14 + std::max({textAdvance(tr(L"Masz"), desktop_small_font_.Get()), textAdvance(tr(L"Minimum"), desktop_small_font_.Get()), textAdvance(tr(L"Zalecane"), desktop_small_font_.Get())});
                for (const auto& row : hw.rows) {
                    brush(ink(row.level));
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + 5, y + 8), 3.5f, 3.5f), solid_.Get());
                    textLine(row.label, left + indent, y + 8, width - indent, desktop_small_font_.Get(), gray(0.95f));
                    y += 24;
                    const std::pair<const wchar_t*, const std::wstring*> cells[] = {{trKey(L"Masz"), &row.yours}, {trKey(L"Minimum"), &row.minimum}, {trKey(L"Zalecane"), &row.recommended}};
                    for (const auto& [label, value] : cells) {
                        if (value->empty()) continue;
                        textLine(tr(label), left + indent, y + 8, key_width, desktop_small_font_.Get(), palette::muted());
                        const auto m = typeMetrics(desktop_small_font_.Get());
                        const float h = paragraph(*value, left + indent + key_width, y + 8 - m.baseline + m.cap * 0.5f, width - indent - key_width, desktop_small_font_.Get(), gray(0.82f), 3);
                        y += std::max(20.0f, h + 6);
                    }
                    y += 8;
                }
            }
        }
        y += section_gap - 12;
    }
    const auto& details = pane.details;
    if (context_->save_resume && !context_->save_resume->empty()) {
        y += drawDesktopSaveResume(*context_->save_resume, left, y - 4, width, true) + section_gap;
    } else {
        fold(trKey(L"Opis"), 0, pane.description_folded);
        if (!pane.description_folded) {
            if (!details.description.empty()) y += paragraph(details.description, left, y - 4, width, desktop_font_.Get(), gray(0.80f), 60);
            else if (pane.details_loading) { drawSkeleton(D2D1::RectF(left, y - 4, left + width, y + 62), 3, 22); y += 62; }
            else { textLine(tr(L"Opis gry nie jest dostępny."), left, y + 5, width, desktop_font_.Get(), palette::muted()); y += 20; }
            y += section_gap;
        }
    }
    std::vector<std::pair<const wchar_t*, const std::wstring*>> facts;
    const auto released = render_detail::releaseText(details.release_date);
    const std::pair<const wchar_t*, const std::wstring*> all_facts[] = {
        {trKey(L"Developer"), &details.developer}, {trKey(L"Wydawca"), &details.publisher}, {trKey(L"Premiera"), &released},
        {trKey(L"Gatunek"), &details.genres}, {trKey(L"Gracze"), &details.players}};
    for (const auto& row : all_facts) if (!row.second->empty()) facts.push_back(row);
    if (!facts.empty()) {
        fold(trKey(L"Informacje"), 1, pane.info_folded);
        y -= 4;
        const float label_width = std::min(96.0f, width * 0.34f);
        if (!pane.info_folded) for (const auto& [label, value] : facts) {
            labelLine(tr(label), left, y + 12, label_width, desktop_font_.Get(), palette::muted());
            // Developer and Wydawca: links to the studio's games (its section, or the search for it).
            const int studio = value == &details.developer ? 0 : value == &details.publisher ? 1 : -1;
            const float hover = studio >= 0 ? smoothHover(0xD406u + static_cast<uint64_t>(studio), view.hover == Hit{Target::pane_studio, studio}) : 0.0f;
            const auto ink = studio < 0 ? gray(0.88f) : uiAccent(0.85f + 0.15f * hover);
            const float value_left = left + label_width + 10, value_top = y + 12 - typeMetrics(desktop_font_.Get()).baseline + typeMetrics(desktop_font_.Get()).cap * 0.5f;
            const float h = paragraph(*value, value_left, value_top, width - label_width - 10, desktop_font_.Get(), ink, 3);
            if (studio >= 0) {
                const float w = std::min(textAdvance(*value, desktop_font_.Get()) + 2, width - label_width - 10);
                desktop_studios_[static_cast<size_t>(studio)] = {value_left - 2, y, value_left + w + 2, y + std::max(24.0f, h + 4)};
                if (h < 30) { // Underlined: it opens the studio's games (stronger under the pointer).
                    const auto accent = uiAccent();
                    brush(rgb(std::lerp(1.0f, accent.r, hover), std::lerp(1.0f, accent.g, hover), std::lerp(1.0f, accent.b, hover), std::lerp(0.22f, 0.72f, hover)));
                    target_->FillRectangle(D2D1::RectF(value_left, y + 21, value_left + w, y + 22), solid_.Get());
                }
            }
            y += std::max(26.0f, h + 6);
        }
    }
    desktop_pane_height_ = y + s - title_h + 28;
    target_->PopAxisAlignedClip();
    // A long page shows how far it has scrolled.
    const float page = layout.height - title_h;
    draw(ui::Scrollbar{.x = p.right - 7, .top = title_h + 6, .bottom = layout.height - 6, .offset = s, .range = desktop_pane_height_ - page, .page = page, .alpha = 0.65f});
}
