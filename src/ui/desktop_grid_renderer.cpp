// Desktop mode's poster grid: the header line, the empty library and each poster (artwork, badges,
// marks, progress and its caption).
#include "renderer.hpp"
#include "desktop_render_internal.hpp"
#include "brand_icons.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace desktop_ui;
using namespace desktop_draw;

// ---- Grid ------------------------------------------------------------------------------------

void Renderer::drawDesktopHeader(const Layout& layout, const View& view) {
    const float ty = layout.headerTitleY();
    const float title_room = layout.titleRight() - layout.gridLeft() - 70;
    float title_width = 0;
    if (!view.title_mark.empty() && hasPlatformMark(view.title_mark)) // A studio: its logo is the title.
        title_width = drawPlatformMark(view.title_mark, layout.gridLeft(), ty, 36, std::min(title_room, 360.0f), 1.0f / 0.9f, desktop_heading_font_.Get());
    else {
        title_width = std::min(textAdvance(view.title, desktop_heading_font_.Get()), title_room);
        textLine(view.title, layout.gridLeft(), ty, title_width + 2, desktop_heading_font_.Get(), palette::text());
    }
    if (!view.scanning) {
        const auto count = view.total ? std::to_wstring(view.count) + L"/" + std::to_wstring(view.total) : std::to_wstring(view.count);
        const float w = textAdvance(count, desktop_small_font_.Get()) + 16;
        const Rect pill{layout.gridLeft() + title_width + 12, ty - 11, layout.gridLeft() + title_width + 12 + w, ty + 11};
        desktopFill(pill, 11, gray(1, 0.07f));
        textLine(count, pill.left, ty, w, desktop_small_font_.Get(), gray(0.78f), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    // Sort, the installed filter and the poster size.
    const auto sort = layout.sortButton();
    const float sort_hover = smoothHover(0xD101, view.hover.target == Target::sort || (view.menu && view.menu->kind == Menu::Kind::sort));
    desktopFill(sort, 8, gray(1, 0.045f + 0.045f * sort_hover));
    desktopSpecularRim(sort, 8, 0.58f + 0.40f * sort_hover);
    const float sy = (sort.top + sort.bottom) * 0.5f;
    desktopGlyph(glyph::sort, sort.left + 16, sy, 13, gray(0.72f + 0.16f * sort_hover));
    textLine(view.sort_label, sort.left + 32, sy, sort.right - sort.left - 56, desktop_font_.Get(), gray(0.9f + 0.07f * sort_hover));
    desktopGlyph(glyph::chevron_down, sort.right - 15, sy + 1, 9, gray(0.65f + 0.15f * sort_hover));
    {
        // The cells' shape: posters, squares or landscape (a menu).
        const auto shape = layout.viewButton();
        const float vh = smoothHover(0xD102, view.hover.target == Target::view_mode || (view.menu && view.menu->kind == Menu::Kind::view));
        desktopFill(shape, 8, gray(1, 0.045f + 0.045f * vh));
        desktopSpecularRim(shape, 8, 0.58f + 0.40f * vh);
        const float vy = (shape.top + shape.bottom) * 0.5f, vx = shape.left + 16;
        if (view.cell_view == 3) { // The list: three lines, each with its dot.
            for (int line = -1; line <= 1; ++line) {
                const float ly = vy + static_cast<float>(line) * 4.5f;
                desktopFill({vx - 7, ly - 1, vx - 5, ly + 1}, 1, gray(0.78f + 0.14f * vh));
                desktopFill({vx - 3, ly - 0.8f, vx + 7, ly + 0.8f}, 0.8f, gray(0.78f + 0.14f * vh));
            }
        } else {
            const float w = view.cell_view == 2 ? 14.0f : view.cell_view == 1 ? 11.0f : 9.0f, h = view.cell_view == 2 ? 8.0f : view.cell_view == 1 ? 11.0f : 13.0f;
            desktopStroke({vx - w * 0.5f, vy - h * 0.5f, vx + w * 0.5f, vy + h * 0.5f}, 2, gray(0.78f + 0.14f * vh), 1.6f); // The cell itself, drawn to its proportions.
        }
        if (layout.viewLabel()) {
            constexpr const wchar_t* names[] = {trKey(L"Plakaty"), trKey(L"Kwadraty"), trKey(L"Poziome"), trKey(L"Lista")};
            const auto label = std::wstring(tr(L"Widok:")) + L" " + tr(names[std::clamp(view.cell_view, 0, 3)]);
            textLine(label, shape.left + 32, vy, shape.right - shape.left - 56, desktop_font_.Get(), gray(0.9f + 0.07f * vh));
        }
        desktopGlyph(glyph::chevron_down, shape.right - 15, vy + 1, 9, gray(0.65f + 0.15f * vh));
    }
    // Filtry: accent while any is in force, with their number on a badge before its chevron.
    const auto chip = layout.installedChip();
    const float chip_hover = smoothHover(0xD103, view.hover.target == Target::filters || (view.menu && view.menu->kind == Menu::Kind::filters));
    if (view.filter_count) { desktopFill(chip, 8, uiAccent(0.16f + 0.06f * chip_hover)); desktopStroke(chip, 8, uiAccent(0.75f + 0.18f * chip_hover)); }
    else { desktopFill(chip, 8, gray(1, 0.045f + 0.045f * chip_hover)); desktopSpecularRim(chip, 8, 0.58f + 0.40f * chip_hover); }
    const float cy = (chip.top + chip.bottom) * 0.5f;
    desktopGlyph(glyph::filter, chip.left + 16, cy, 12, view.filter_count ? uiAccent() : gray(0.72f + 0.16f * chip_hover));
    float label_right = chip.right - 24;
    if (view.filter_count) {
        const float bx = chip.right - 34;
        brush(uiAccent());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, cy), 9, 9), solid_.Get());
        textLine(std::to_wstring(view.filter_count), bx - 9, cy, 18, desktop_font_.Get(),
                 darkInkOnColor(uiAccent()) ? gray(0.05f) : gray(0.98f), DWRITE_TEXT_ALIGNMENT_CENTER);
        label_right = bx - 13;
    }
    textLine(tr(L"Filtry"), chip.left + 30, cy, label_right - chip.left - 30, desktop_font_.Get(), gray(0.9f + 0.07f * chip_hover));
    desktopGlyph(glyph::chevron_down, chip.right - 15, cy + 1, 9, gray(0.65f + 0.15f * chip_hover));
    if (!layout.list) {
        const auto slider = layout.sizeSlider();
        const float y = (slider.top + slider.bottom) * 0.5f, left = slider.left + 7, right = slider.right - 7;
        const float level = levelFromPoster(view.poster), knob = left + (right - left) * level;
        const float slider_hover = smoothHover(0xD104, view.hover.target == Target::size_slider);
        desktopFill({left, y - 2, right, y + 2}, 2, gray(1, 0.13f));
        desktopFill({left, y - 2, knob, y + 2}, 2, uiAccent(0.9f));
        brush(gray(0.97f));
        const float knob_r = 6.5f + 1.5f * slider_hover;
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knob, y), knob_r, knob_r), solid_.Get());
    }
    if (layout.pad_tip != PadTip::none) {
        const auto bar = layout.padTip();
        const float cy = (bar.top + bar.bottom) * .5f;
        const float span = bar.right - bar.left;
        const bool steam = layout.pad_tip == PadTip::steam;
        const auto title = steam ? tr(L"Steam Controller bez Steam") : tr(L"DualSense przez Bluetooth");
        const auto over = smoothHover(0xD415, view.hover.target == Target::pad_tip);
        desktopFill(bar, 12, uiAccent(.09f + .07f * over));
        desktopStroke(bar, 12, uiAccent(.22f + .18f * over));
        desktopGlyph(0xE7FC, bar.left + 23, cy, 18, uiAccent());
        const float dx = span > 420 ? 154.f : 54.f;
        textLine(title, bar.left + 44, cy, span - dx - 46, desktop_strong_font_.Get(), palette::text());
        if (span > 420) textLine(tr(L"Ustawienia"), bar.right - 152, cy, 88, desktop_font_.Get(), uiAccent(), DWRITE_TEXT_ALIGNMENT_TRAILING);
        desktopGlyph(0xE76C, bar.right - 53, cy, 11, uiAccent());
        desktopGlyph(glyph::close, bar.right - 20, cy, 12, view.hover.target == Target::pad_dismiss ? palette::text() : palette::muted());
    }
    desktop_filter_chips_.clear();
    if (layout.filter_bar && !view.filter_chips.empty()) {
        float fx = layout.gridLeft();
        const float fy = layout.filterBarTop(), chip_h = 26.0f, max_right = layout.gridRight();
        for (int i = 0; i < static_cast<int>(view.filter_chips.size()); ++i) {
            const auto& fc = view.filter_chips[static_cast<size_t>(i)];
            const bool is_clear = fc.value == desktop_ui::filter_clear;
            const float label_w = textAdvance(fc.label, desktop_small_font_.Get());
            const float w = std::ceil(label_w) + (is_clear ? 22.0f : 34.0f);
            if (fx + w > max_right && fx > layout.gridLeft()) break;
            const Rect r{fx, fy, fx + w, fy + chip_h};
            const float hv = smoothHover(0xD820u + static_cast<uint64_t>(i), view.hover == Hit{Target::filter_chip, i});
            const float mid = (r.top + r.bottom) * 0.5f;
            if (is_clear) {
                desktopFill(r, chip_h * 0.5f, gray(1, 0.04f + 0.06f * hv));
                desktopStroke(r, chip_h * 0.5f, gray(1, 0.11f + 0.12f * hv));
                textLine(fc.label, r.left, mid, w, desktop_small_font_.Get(), gray(0.68f + 0.28f * hv), DWRITE_TEXT_ALIGNMENT_CENTER);
            } else {
                desktopFill(r, chip_h * 0.5f, uiAccent(0.14f + 0.09f * hv));
                desktopStroke(r, chip_h * 0.5f, uiAccent(0.42f + 0.34f * hv));
                textLine(fc.label, r.left + 11, mid, label_w + 2, desktop_small_font_.Get(), gray(0.92f + 0.06f * hv));
                desktopGlyph(glyph::close, r.right - 13, mid, 8.5f, gray(0.72f + 0.26f * hv));
            }
            desktop_filter_chips_.push_back(r);
            fx = r.right + 7.0f;
        }
    }
}

void Renderer::drawDesktopEmpty(const Layout& layout, const View& view) {
    const auto m = layout.main();
    const float cx = (m.left + m.right) * 0.5f;
    if (view.scanning) {
        // Loading: the grid's shape with a live sweeping shimmer.
        const int columns = layout.columns();
        const int rows = std::max(1, static_cast<int>(layout.viewHeight() / layout.rowStep()) + 1);
        for (int i = 0; i < columns * rows; ++i) {
            const auto p = layout.poster(static_cast<size_t>(i), 0);
            drawSkeletonRect(box(p), 10, 1.0f);
            drawSkeletonRect(D2D1::RectF(p.left, p.bottom + 10, p.left + (p.right - p.left) * 0.8f, p.bottom + 20), 4, 0.9f);
            drawSkeletonRect(D2D1::RectF(p.left, p.bottom + 26, p.left + (p.right - p.left) * 0.45f, p.bottom + 34), 4, 0.7f);
        }
        return;
    }
    const auto& empty = view.empty;
    if (empty.title.empty()) return;
    const float cy = layout.emptyMessageY(!empty.primary.empty(), !empty.body.empty());
    brush(gray(1, 0.05f));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 40), 32, 32), solid_.Get());
    if (empty.icon) desktopGlyph(empty.icon, cx, cy - 40, 24, gray(0.7f));
    const float width = std::min(460.0f, m.right - m.left - 80);
    textLine(empty.title, cx - width * 0.5f, cy + 14, width, desktop_title_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
    desktopCenteredText(empty.body, cx, cy + 32, width, desktop_font_.Get(), palette::muted(), 3);
    const bool two = !empty.secondary.empty();
    if (!empty.primary.empty())
        desktopButton(layout.emptyButton(0, two), 2, smoothHover(0xD800, view.hover.target == Target::empty_primary), view.pressed.target == Target::empty_primary,
                      true, 0, empty.primary);
    if (two)
        desktopButton(layout.emptyButton(1, true), 1, smoothHover(0xD801, view.hover.target == Target::empty_secondary), view.pressed.target == Target::empty_secondary,
                      true, 0, empty.secondary);
}

void Renderer::drawDesktopGrid(const Layout& layout, const View& view) {
    const auto m = layout.main();
    drawDesktopHeader(layout, view);
    target_->PushAxisAlignedClip(D2D1::RectF(m.left, layout.gridTop(), m.right, m.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (!cards_ || cards_->empty()) drawDesktopEmpty(layout, view);
    else if (layout.list) {
        if (layout.continue_count > 0) drawDesktopContinue(layout, view);
        const auto [first, end] = layout.visibleRange(cards_->size(), view.scroll, 1);
        for (size_t i = first; i < end; ++i) {
            if (layout.continueCard(i)) drawDesktopPoster(layout, view, i); // Kontynuuj grę: tiles above the rows too.
            else drawDesktopListRow(layout, view, i);
        }
    } else {
        if (layout.continue_count > 0) drawDesktopContinue(layout, view);
        const auto [first, end] = layout.visibleRange(cards_->size(), view.scroll, 1);
        // The hovered poster lifts above its neighbours: drawn last.
        size_t lifted = SIZE_MAX;
        for (size_t i = first; i < end; ++i) {
            if (i < view.card_hover.size() && view.card_hover[i] > 0.01f && lifted == SIZE_MAX) { lifted = i; continue; }
            drawDesktopPoster(layout, view, i);
        }
        if (lifted != SIZE_MAX) drawDesktopPoster(layout, view, lifted);
    }
    target_->PopAxisAlignedClip();
    // Scrolled: a soft edge under the header.
    if (view.scroll > 2)
        if (auto* shade = desktopGradient(desktop_shade_, gray(0, 0.32f), gray(0, 0), layout.gridTop(), layout.gridTop() + 16))
            target_->FillRectangle(D2D1::RectF(m.left, layout.gridTop(), m.right, layout.gridTop() + 16), shade);
    if (cards_ && view.scrollbar > 0.01f) {
        const auto thumb = layout.scrollThumb(cards_->size(), view.scroll);
        if (thumb.bottom > thumb.top) {
            const bool hover = view.hover.target == Target::scrollbar;
            const Rect bar{hover ? thumb.left : thumb.left + 2, thumb.top, thumb.right, thumb.bottom};
            desktopFill(bar, 4, gray(1, (hover ? 0.42f : 0.26f) * view.scrollbar));
        }
    }
}

// ---- Kontynuuj grę -----------------------------------------------------------------------------

void Renderer::setDesktopRecent(size_t slot, ImageBytes pixels, CropFocus focus) {
    if (slot >= desktop_recent_.size() || !pixels || pixels->empty()) return;
    auto& image = desktop_recent_[slot];
    if (image.pixels == pixels) { image.focus = focus; return; } // A crop saved meanwhile.
    image = {};
    image.focus = focus;
    image.short_edge = slot < 3 ? 160 : 420; // Sidebar thumbnails; the tiles' pictures.
    image.pixels = std::move(pixels);
    createBitmap(image);
}

bool Renderer::drawDesktopRecentImage(int slot, D2D1_RECT_F target, float radius, float opacity) {
    if (slot < 0 || slot >= static_cast<int>(desktop_recent_.size())) return false;
    auto& image = desktop_recent_[static_cast<size_t>(slot)];
    if (!image.bitmap) return false;
    fillImage(image, target, radius, opacity * reveal(image));
    return true;
}

// A Kontynuuj grę tile's words over its picture: the name and where and when, over a dark fade at
// the bottom; under the pointer Graj grows in from the corner.
void Renderer::drawDesktopContinueText(const View& view, size_t index, Rect card, float hover, float alpha) {
    if (index >= view.continue_tiles.size()) return;
    const auto& tile = view.continue_tiles[index];
    const float eased = smoothFade(hover);
    if (auto* fade = desktopGradient(desktop_continue_fade_, gray(0, 0), gray(0, 0.78f * alpha), card.bottom - 74, card.bottom - 4)) {
        target_->PushAxisAlignedClip(D2D1::RectF(card.left, card.bottom - 74, card.right, card.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target_->FillRoundedRectangle(D2D1::RoundedRect(box(card), 12, 12), fade);
        target_->PopAxisAlignedClip();
    }
    const auto play = Layout::playButton(card);
    const float text_right = card.right - 14 - (play.right - play.left + 10) * eased;
    textLine(tile.name, card.left + 14, card.bottom - 34, std::max(1.0f, text_right - card.left - 14), desktop_strong_font_.Get(), gray(0.98f, alpha));
    textLine(tile.detail, card.left + 14, card.bottom - 15, std::max(1.0f, text_right - card.left - 14), desktop_small_font_.Get(), gray(0.8f, alpha));
    if (eased <= 0.01f) return;
    const bool on_play = view.hover == Hit{Target::card_play, static_cast<int>(index)};
    const float cx = (play.left + play.right) * 0.5f, cy = (play.top + play.bottom) * 0.5f, radius = (play.right - play.left) * 0.5f * (0.6f + 0.4f * eased);
    if (on_play) {
        brush(uiAccent(0.28f * eased * alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 4.0f, radius + 4.0f), solid_.Get());
    }
    brush(on_play ? uiAccent(eased * alpha) : gray(0.05f, 0.64f * eased * alpha));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get());
    brush(gray(1, (on_play ? 0.34f : 0.24f) * eased * alpha));
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius - 0.5f, radius - 0.5f), solid_.Get(), 1.0f);
    const auto accent = uiAccent();
    const bool light = 0.2126f * accent.r + 0.7152f * accent.g + 0.0722f * accent.b > 0.6f;
    desktopGlyph(tile.installed ? glyph::play : glyph::download, cx + (tile.installed ? 1.0f : 0.0f), cy, 15 * (0.6f + 0.4f * eased),
                 on_play && light ? gray(0.06f, eased * alpha) : gray(0.98f, eased * alpha));
}

// Kontynuuj grę's heading; its tiles are the first cards (drawDesktopPoster draws them wide).
void Renderer::drawDesktopContinue(const Layout& layout, const View& view) {
    const float label_y = layout.continueLabelY(view.scroll);
    if (label_y > layout.gridTop() - 20)
        textLine(upper(tr(L"Kontynuuj grę")), layout.gridLeft() + 2, label_y, 400, desktop_label_font_.Get(), gray(0.6f));
}

// ---- The list ----------------------------------------------------------------------------------

// One game per row: its small cover, its name with its state, then its platform, when it was last
// played and its play time in columns (the narrower window drops them from the left).
void Renderer::drawDesktopListRow(const Layout& layout, const View& view, size_t index) {
    const auto& card = (*cards_)[index];
    const auto& game = card.game;
    const auto row = layout.poster(index, view.scroll);
    if (row.bottom < layout.gridTop() || row.top > layout.height || card.opacity < 0.01f) return;
    const float hover = index < view.card_hover.size() ? view.card_hover[index] : 0.0f;
    const bool selected = index == selected_;
    const bool marked = index < view.marked.size() && view.marked[index];
    const float alpha = card.opacity;
    if (selected) desktopFill(row, 8, gray(1, 0.075f * alpha));
    else if (marked) desktopFill(row, 8, uiAccent(0.12f * alpha));
    else if (hover > 0.01f) desktopFill(row, 8, gray(1, 0.045f * hover * alpha));
    if (selected) {
        const bool keyboard_here = view.keyboard && view.zone == 1;
        if (keyboard_here) desktopStroke(row, 8, uiAccent(alpha), 2);
        else desktopFill({row.left, row.top + 12, row.left + 3, row.bottom - 12}, 1.5f, uiAccent(0.95f * alpha));
    }
    // The cover.
    const auto thumb = Layout::listThumb(row);
    const auto session = sessionOf(game);
    const bool frozen = session == SessionState::frozen;
    const bool installing = game.installation.active();
    const bool colourless = frozen || (view.gray_uninstalled && !game.installed && !installing && game.kind != GameKind::catalog);
    Cover* art = index < posters_.size() && posters_[index].bitmap ? &posters_[index] : index < covers_.size() && covers_[index].bitmap ? &covers_[index] : nullptr;
    desktopFill(thumb, 6, gray(1, 0.06f * alpha));
    if (art) fillImage(*art, box(thumb), 6, alpha * card.cover_opacity * reveal(*art), colourless);
    else desktopGlyph(glyph::game, (thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f, 14, gray(0.5f, alpha));
    if (marked || hover > 0.5f) { // Marked for a group action: its check over the cover.
        const auto check = Layout::checkBox(thumb);
        const float cx = (check.left + check.right) * 0.5f - 4, cy = (check.top + check.bottom) * 0.5f - 4;
        brush(marked ? uiAccent(alpha) : gray(0, 0.55f * alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 8, 8), solid_.Get());
        if (marked) desktopGlyph(glyph::check, cx, cy, 9, gray(0.98f, alpha));
        else { brush(gray(1, 0.8f * alpha)); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 7, 7), solid_.Get(), 1.2f); }
    }
    // The columns from the right: play time, last played, platform.
    const float cy = (row.top + row.bottom) * 0.5f, width = row.right - row.left;
    float right = row.right - 16;
    const auto column = [&](const std::wstring& value, float w) {
        textLine(value, right - w, cy, w, desktop_font_.Get(), gray(0.72f, alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
        right -= w + 20;
    };
    if (view.list_playtime && index < view.list_playtime->size()) column((*view.list_playtime)[index], 90);
    if (width > 520 && view.list_played && index < view.list_played->size()) column((*view.list_played)[index], 120);
    if (width > 680) {
        std::wstring platform = activePlatformName(game);
        if (platform.empty() && !game.version_group.empty()) platform = tr(L"Kilka wersji");
        const auto mark = brand_icons::gameKey(game);
        const float w = 150;
        const float left = right - w;
        float text_left = left;
        if (!mark.empty() && desktopBrand(mark, left + 8, cy, 14, gray(0.7f, alpha))) text_left = left + 22;
        textLine(platform, text_left, cy, right - text_left, desktop_font_.Get(), gray(0.72f, alpha));
        right = left - 20;
    }
    // The name and its state.
    const bool spinning = identifyingGame(game); // Room after the name for its spinner.
    const float name_left = thumb.right + 14, name_width = std::max(1.0f, right - name_left - (spinning ? 18.0f : 0.0f));
    auto* const name_font = selected ? desktop_strong_font_.Get() : desktop_font_.Get();
    textLine(game.name, name_left, cy - 9, name_width, name_font, palette::text(alpha));
    if (spinning) identifyingMark(game, name_left + std::min(name_width, textAdvance(game.name, name_font)) + 7, cy - 9, 5, palette::text(alpha));
    std::wstring state = session == SessionState::running ? std::wstring(tr(L"W grze")) : frozen ? std::wstring(tr(L"Wstrzymana")) :
                         installing ? installationText(game.installation) :
                         game.installed || game.kind == GameKind::catalog ? std::wstring(tr(L"Zainstalowana")) :
                         localFileGame(game.source) ? missingFileLabel(game) : std::wstring(tr(L"Do instalacji"));
    const auto state_ink = session == SessionState::running ? rgb(0.36f, 0.86f, 0.52f, alpha) : installing ? uiAccent(alpha) : palette::muted(alpha);
    float state_x = name_left;
    if (session == SessionState::running) {
        drawRunningDot(state_x + 4, cy + 10, 3.0f, alpha);
        state_x += 12;
    }
    textLine(state, state_x, cy + 10, std::max(1.0f, right - state_x), desktop_small_font_.Get(), state_ink);
    if (installing) {
        const auto percent = game.installation.percent();
        const float bar_left = name_left + std::min(name_width, textAdvance(state, desktop_small_font_.Get()) + 12), bar_right = std::min(right, bar_left + 140);
        if (percent && bar_right > bar_left + 20) {
            desktopFill({bar_left, cy + 9, bar_right, cy + 12}, 1.5f, gray(1, 0.15f * alpha));
            desktopFill({bar_left, cy + 9, bar_left + (bar_right - bar_left) * std::clamp(*percent / 100.0f, 0.0f, 1.0f), cy + 12}, 1.5f, uiAccent(alpha));
        }
    }
}

void Renderer::drawDesktopPoster(const Layout& layout, const View& view, size_t index) {
    const auto& card = (*cards_)[index];
    const auto& game = card.game;
    const auto cell = layout.poster(index, view.scroll);
    if (cell.bottom + caption_h < layout.gridTop() || cell.top > layout.height || card.opacity < 0.01f) return;
    const float hover = index < view.card_hover.size() ? view.card_hover[index] : 0.0f;
    const bool selected = index == selected_;
    // The ring and its glow fade in on the chosen card and out on the one left (GameCard::emphasis).
    const float picked = smoothFade(std::clamp(card.emphasis, 0.0f, 1.0f));
    const bool ringed = picked > 0.01f;
    const bool wide = layout.continueCard(index); // Kontynuuj grę: a wide tile, its text over the picture.
    const bool marked = index < view.marked.size() && view.marked[index];
    const float alpha = card.opacity;
    const float lift = 4 * smoothFade(hover);
    const auto rect = D2D1::RectF(cell.left, cell.top - lift, cell.right, cell.bottom - lift);
    const Rect poster{rect.left, rect.top, rect.right, rect.bottom};
    const float previous_corner = squircle_corner_, previous_reference = corner_reference_;
    squircle_corner_ = 0.4f; corner_reference_ = 64;
    const auto ring_shape = ringed ? tileShape(box(inflate(poster, 3.5f + (focus_gap_ != AppSettings::FocusGap::none ? 2.5f : 0.0f))), tile_shape_) : ComPtr<ID2D1Geometry>{};
    // The poster's own shape, shadow and outline: tessellated once for this size, drawn at its place.
    const auto* shaped = posterShape(rect.right - rect.left, rect.bottom - rect.top);
    squircle_corner_ = previous_corner; corner_reference_ = previous_reference;
    if (!shaped) return;
    // Kolorowy obrys i poświata: the selected poster's outline in the cover's colour (as in Tryb TV:
    // the chosen accent, else the art's own), and its art blurred and spread softly behind it.
    Cover* glow_art = index < posters_.size() && posters_[index].bitmap ? &posters_[index] :
                      index < covers_.size() && covers_[index].bitmap ? &covers_[index] : nullptr;
    const auto ring_tint = [&] {
        if (!view.poster_glow) return uiAccent();
        if (sessionOf(game) == SessionState::frozen) return rgb(0.80f, 0.82f, 0.84f);
        if (cover_accent_) return rgb(((cover_accent_ >> 16) & 255) / 255.0f, ((cover_accent_ >> 8) & 255) / 255.0f, (cover_accent_ & 255) / 255.0f);
        if (!glow_art) return uiAccent();
        const float shown = reveal(*glow_art);
        return rgb(std::lerp(0.94f, glow_art->accent.r, shown), std::lerp(0.96f, glow_art->accent.g, shown), std::lerp(0.97f, glow_art->accent.b, shown));
    }();
    if (ringed && view.poster_glow && alpha > 0.01f) {
        if (glow_art) drawArtGlow(*glow_art, rect, alpha * picked * 0.90f);
    }
    const float shadow = alpha * (0.35f + 0.65f * std::max(hover, 0.5f * picked));
    D2D1_MATRIX_3X2_F base{};
    target_->GetTransform(&base);
    target_->SetTransform(D2D1::Matrix3x2F::Translation(rect.left, rect.top) * base);
    const auto local = D2D1::RectF(0, 0, rect.right - rect.left, rect.bottom - rect.top);
    auto* shape = shaped->geometry.Get();
    const auto fill = [&](D2D1_COLOR_F ink) {
        brush(ink);
        if (shaped->fill) realizer_->DrawGeometryRealization(shaped->fill.Get(), solid_.Get());
        else target_->FillGeometry(shape, solid_.Get());
    };
    if (shadow > 0.003f) {
        if (drawSoftShadow(D2D1::RectF(0, 0, local.right, local.bottom), 12, 9, 7, std::min(1.0f, 0.5f * shadow))) {} // Efekty wysokiej jakości.
        else if (shaped->shadow) target_->DrawBitmap(shaped->shadow.Get(), shaped->shadow_box, std::min(1.0f, shadow), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        else desktopShadow({0, 0, local.right, local.bottom}, 12, shadow);
    }
    constexpr float tones[4][3] = {{0.13f, 0.21f, 0.24f}, {0.20f, 0.20f, 0.30f}, {0.28f, 0.20f, 0.17f}, {0.15f, 0.24f, 0.20f}};
    const int tone = static_cast<int>(game.app_id % 4);
    fill(rgb(tones[tone][0] * 0.7f, tones[tone][1] * 0.7f, tones[tone][2] * 0.7f, alpha));
    const auto session = sessionOf(game);
    const float status_fade = game.installation.active() ? 1.0f : statusFade(game);
    const bool frozen = session == SessionState::frozen;
    // Black and white: a suspended game, and (when chosen) one that is not on the disk.
    const bool colourless = frozen || (view.gray_uninstalled && !game.installed && !game.installation.active() && game.kind != GameKind::catalog);
    Cover* art = index < posters_.size() && posters_[index].bitmap ? &posters_[index] : nullptr;
    Cover* cover = index < covers_.size() && covers_[index].bitmap ? &covers_[index] : nullptr;
    auto* realized = shaped->fill.Get();
    if (art || cover) {
        const float shown = art ? reveal(*art) : 0.0f;
        if (cover && shown < 1) {
            // A square cover in a poster's frame: whole, over a dimmed fill of itself.
            const float opacity = alpha * card.cover_opacity * reveal(*cover);
            fillImage(*cover, local, 10, opacity, colourless, shape, false, realized);
            fill(rgb(0.008f, 0.011f, 0.015f, 0.62f * opacity));
            fillImage(*cover, local, 10, opacity, colourless, shape, true, realized);
        }
        if (art) fillImage(*art, local, 10, alpha * shown, colourless, shape, false, realized);
    } else if (!wide && !(index < posters_.size() && posters_[index].decoding) && !(index < covers_.size() && covers_[index].decoding)) {
        desktopCenteredText(game.name, local.right * 0.5f, local.bottom * 0.38f, local.right - 24, desktop_title_font_.Get(), gray(0.92f, alpha), 4);
    }
    const bool installing = game.installation.active();
    if (!game.installed && !installing && game.kind != GameKind::catalog) fill(gray(0, 0.42f * (1 - 0.6f * hover) * alpha));
    if (frozen) fill(rgb(0.015f, 0.018f, 0.022f, 0.34f * alpha));
    if (installing || session != SessionState::none) drawCardStatusShade(0, 0, local.right, local.bottom, installing ? alpha : alpha * status_fade, shape);
    if (selected && view.launch > 0.01f) fill(gray(1, 0.18f * std::sin(smoothFade(view.launch) * std::numbers::pi_v<float>) * alpha));
    // Marked for a group action: a tint over the poster and its check (top left), not the
    // selection's ring, so marked, selected and keyboard focus stay three different things.
    if (marked && !selected) { const auto tint = uiAccent(); fill(rgb(tint.r, tint.g, tint.b, 0.16f * alpha)); }
    if (hover > 0.01f) {
        // Subtle top-left glass sheen on hover so lifted posters feel dimensional.
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> sheen;
        const D2D1_GRADIENT_STOP grad[] = {
            {0.0f, gray(1, 0.14f * hover * alpha)},
            {0.45f, gray(1, 0.0f)},
        };
        if (SUCCEEDED(target_->CreateGradientStopCollection(grad, 2, stops.GetAddressOf())) &&
            SUCCEEDED(target_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(local.right * 0.4f, local.bottom * 0.55f)),
                stops.Get(), sheen.GetAddressOf())))
            target_->FillGeometry(shape, sheen.Get());
    }
    {
        brush(gray(1, (0.07f + 0.16f * hover) * alpha));
        if (shaped->outline) realizer_->DrawGeometryRealization(shaped->outline.Get(), solid_.Get());
        else target_->DrawGeometry(shape, solid_.Get(), 1);
    }
    target_->SetTransform(base);
    if (ring_shape && ringed) {
        // The selection: a thin ring while the keyboard works elsewhere (sidebar, pane, search), a
        // thick one when the grid has the keyboard's focus.
        const bool keyboard_here = view.keyboard && view.zone == 1;
        const bool keyboard_away = view.keyboard && view.zone != 1;
        const float strength = (keyboard_here ? 1.0f : keyboard_away ? 0.55f : 0.92f) * alpha * picked;
        brush(rgb(ring_tint.r, ring_tint.g, ring_tint.b, ring_tint.a * strength));
        target_->DrawGeometry(ring_shape.Get(), solid_.Get(), view.poster_glow ? (keyboard_away ? 2.0f : 3.0f) : keyboard_here ? 3.0f : keyboard_away ? 1.5f : 2.0f);
    }
    // Badges: in play, suspended, downloading, to install.
    if (session != SessionState::none) {
        const auto label = frozen ? std::wstring(tr(L"Wstrzymana")) : std::wstring(tr(L"W grze"));
        const float w = textAdvance(label, desktop_label_font_.Get()) + 28;
        const Rect pill{rect.left + 8, rect.top + 8, rect.left + 8 + w, rect.top + 30};
        const float shown = alpha * status_fade;
        desktopFill(pill, 11, gray(0, 0.72f * shown));
        if (frozen) {
            brush(gray(0.8f, shown));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pill.left + 11, (pill.top + pill.bottom) * 0.5f), 3.5f, 3.5f), solid_.Get());
        } else {
            drawRunningDot(pill.left + 11, (pill.top + pill.bottom) * 0.5f, 3.5f, shown);
        }
        textLine(label, pill.left + 20, (pill.top + pill.bottom) * 0.5f, w - 22, desktop_label_font_.Get(), gray(0.96f, shown));
    }
    if (installing) {
        const auto percent = game.installation.percent();
        const float left = rect.left + 10, right = rect.right - 10, y = rect.bottom - 12;
        desktopFill({left, y - 2, right, y + 2}, 2, gray(1, 0.2f * alpha));
        if (percent) desktopFill({left, y - 2, left + (right - left) * std::clamp(*percent / 100.0f, 0.0f, 1.0f), y + 2}, 2, uiAccent(alpha));
        else {
            const float span = (right - left) * 0.3f, phase = std::fmod(elapsed_ * 0.6f, 1.0f);
            const float x0 = left + (right - left + span) * phase - span;
            desktopFill({std::max(left, x0), y - 2, std::min(right, x0 + span), y + 2}, 2, uiAccent(alpha));
        }
        textLine(installationText(game.installation), left, y - 16, right - left, desktop_label_font_.Get(), gray(0.96f, alpha));
    } else if (!view.platform_badges && !game.installed && game.kind != GameKind::catalog && hover < 0.5f) {
        const float cx = rect.right - 20, cy = rect.top + 20;
        brush(gray(0, 0.6f * alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 12, 12), solid_.Get());
        desktopGlyph(fileNotChosen(game) ? glyph::folder_open : localFileGame(game.source) ? glyph::remove : glyph::download, cx, cy, 11, gray(0.92f, alpha));
    }
    // The store's or console's mark, top right (Ustawienia → Okno desktopowe); the check box is top left.
    if (view.platform_badges && isGame(game) && rect.right - rect.left > 80) {
        const auto mark = brand_icons::gameKey(game);
        if (!mark.empty()) {
            const Rect chip{rect.right - 34, rect.top + 9, rect.right - 9, rect.top + 34};
            desktopFill({chip.left, chip.top + 1.5f, chip.right, chip.bottom + 1.5f}, 8, gray(0, 0.28f * alpha));
            desktopFill(chip, 8, rgb(0.05f, 0.06f, 0.08f, 0.58f * alpha));
            ComPtr<ID2D1GradientStopCollection> stops;
            ComPtr<ID2D1LinearGradientBrush> sheen;
            const D2D1_GRADIENT_STOP grad[] = {{0.0f, gray(1, 0.20f * alpha)}, {0.55f, gray(1, 0.04f * alpha)}, {1.0f, gray(1, 0.0f)}};
            if (SUCCEEDED(target_->CreateGradientStopCollection(grad, 3, stops.GetAddressOf())) &&
                SUCCEEDED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, chip.top), D2D1::Point2F(0, chip.bottom)),
                                                             stops.Get(), sheen.GetAddressOf()))) {
                target_->FillRoundedRectangle(D2D1::RoundedRect(box(chip), 8, 8), sheen.Get());
            }
            desktopStroke(chip, 8, gray(1, 0.22f * alpha));
            desktopBrand(mark, (chip.left + chip.right) * 0.5f, (chip.top + chip.bottom) * 0.5f, 14, gray(0.97f, alpha));
        } else if (const auto console = effectiveConsolePlatform(game); !console.empty()) {
            std::wstring label = console == L"Game Boy Advance" ? L"GBA" :
                                 console == L"Game Boy Color" ? L"GBC" :
                                 console == L"Game Boy" ? L"GB" :
                                 console == L"Master System" ? L"SMS" :
                                 console == L"Mega Drive" ? L"MD" : console;
            const float chip_w = std::clamp(textAdvance(label, desktop_label_font_.Get()) + 14.0f, 28.0f, std::min(76.0f, (rect.right - rect.left) * 0.55f));
            const Rect chip{rect.right - 9 - chip_w, rect.top + 9, rect.right - 9, rect.top + 32};
            desktopFill({chip.left, chip.top + 1.5f, chip.right, chip.bottom + 1.5f}, 8, gray(0, 0.28f * alpha));
            desktopFill(chip, 8, rgb(0.05f, 0.06f, 0.08f, 0.62f * alpha));
            desktopStroke(chip, 8, gray(1, 0.22f * alpha));
            textLine(label, chip.left + 6, (chip.top + chip.bottom) * 0.5f, chip_w - 12, desktop_label_font_.Get(), gray(0.96f, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    // On hover: the check box for marking several (playing is the pane's button or a double click).
    const float check_alpha = marked ? 1.0f : std::max(hover, view.marked_count ? 0.55f : 0.0f);
    if (check_alpha > 0.01f && isGame(game)) {
        const auto check = Layout::checkBox(poster);
        const float cx = (check.left + check.right) * 0.5f, cy = (check.top + check.bottom) * 0.5f;
        const bool over = view.hover == Hit{Target::card_check, static_cast<int>(index)};
        const float mark_pulse = index < view.card_mark.size() ? view.card_mark[index] : 0.0f;
        const float pop = std::sin(mark_pulse * std::numbers::pi_v<float>);
        if (marked) {
            const float scale = 1.0f + 0.25f * pop;
            brush(uiAccent(alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 11 * scale, 11 * scale), solid_.Get());
            const auto accent = uiAccent();
            const float luminance = 0.2126f * accent.r + 0.7152f * accent.g + 0.0722f * accent.b;
            desktopGlyph(glyph::check, cx, cy, 11 * scale, luminance > 0.6f ? gray(0.06f, alpha) : gray(0.98f, alpha));
        } else {
            const float scale = (0.76f + 0.24f * smoothFade(check_alpha)) * (1.0f - 0.16f * pop);
            brush(gray(0, (over ? 0.62f : 0.45f) * check_alpha * alpha));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 11 * scale, 11 * scale), solid_.Get());
            brush(gray(1, (over ? 1.0f : 0.8f) * check_alpha * alpha));
            target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 10 * scale, 10 * scale), solid_.Get(), 1.5f);
        }
    }
    if (wide) { drawDesktopContinueText(view, index, poster, hover, alpha); return; }
    // Caption: the name, then where it comes from and what state it is in.
    const float name_y = cell.bottom + 15, meta_y = cell.bottom + 33;
    const bool spinning = identifyingGame(game);
    const float name_width = cell.right - cell.left - 4 - (spinning ? 16.0f : 0.0f);
    textLine(game.name, cell.left + 2, name_y, name_width, desktop_strong_font_.Get(), palette::text((selected ? 1.0f : 0.88f) * alpha));
    if (spinning)
        identifyingMark(game, cell.left + 2 + std::min(name_width, textAdvance(game.name, desktop_strong_font_.Get())) + 6, name_y, 5, palette::text(alpha));
    std::wstring meta = activePlatformName(game);
    if (meta.empty() && !game.version_group.empty()) meta = tr(L"Kilka wersji");
    if (!game.installed && !installing && game.kind != GameKind::catalog)
        meta += (meta.empty() ? L"" : L" · ") + std::wstring(localFileGame(game.source) ? missingFileLabel(game) : tr(L"Do instalacji"));
    textLine(meta, cell.left + 2, meta_y, cell.right - cell.left - 4, desktop_small_font_.Get(), palette::muted(alpha));
}
