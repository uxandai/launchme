// Renderer: the grid screens (libraries, Search, the Store) and the quick-scroll letter.
#include "renderer.hpp"
#include "plugin_page.hpp"
#include "renderer_internal.hpp"
#include "desktop_view.hpp"
#include "grid_layout.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

void Renderer::drawGrid() {
    const float width = viewport_.width;
    const bool bookshelf = context_->library_mode == library_view::View::bookshelf;
    const bool store = context_->screen == ScreenMode::store;
    const bool search_screen = context_->screen == ScreenMode::search;
    if (store || search_screen) {
        target_->Clear(shown(D2D1::ColorF(0.022f, 0.024f, 0.030f)));
        drawBackground();
        drawFrostedBackdrop(1);
    } else {
        brush(bookshelf ? color(0.008f, 0.009f, 0.012f) : color(0.012f, 0.016f, 0.021f, 0.92f));
        target_->FillRectangle(D2D1::RectF(0, 0, width, viewport_.height), solid_.Get());
    }
    if (context_->library_mode == library_view::View::cinematic) {
        drawBackground();
        // Let the artwork show behind the spotlight, then fade to black under the capsules.
        if (column_shade_ && library_view::cinematicColumn(context_->library_options)) {
            // One column: the picture stays clear behind the capsules and darkens under the synopsis.
            column_shade_->SetStartPoint(D2D1::Point2F(width * 0.78f, 0));
            column_shade_->SetEndPoint(D2D1::Point2F(width * 0.12f, 0));
            column_shade_->SetOpacity(0.96f);
            target_->FillRectangle(D2D1::RectF(0, 0, width, viewport_.height), column_shade_.Get());
            column_shade_->SetStartPoint(D2D1::Point2F(0, viewport_.height * 0.45f));
            column_shade_->SetEndPoint(D2D1::Point2F(0, viewport_.height));
            column_shade_->SetOpacity(0.7f);
            target_->FillRectangle(D2D1::RectF(0, 0, width, viewport_.height), column_shade_.Get());
        } else if (column_shade_) {
            column_shade_->SetStartPoint(D2D1::Point2F(0, 120));
            column_shade_->SetEndPoint(D2D1::Point2F(0, cinematic_layout::list_top + 220));
            column_shade_->SetOpacity(1);
            target_->FillRectangle(D2D1::RectF(0, 0, width, viewport_.height), column_shade_.Get());
        }
    }
    // List view: the focused game's background, faint, behind the header, rows and panel. Półka:
    // only a hint of it above the black stage (its floor reflects the covers).
    if (context_->hide_game_background && context_->library_mode != library_view::View::cinematic) {
        // Stage supplies its own shade. Keep the text and the smaller grid cards legible elsewhere.
        drawWallpaperBackdrop(context_->library_mode == library_view::View::stage ? 1.0f : 0.48f);
    } else if (library_view::preview(context_->library_mode) && context_->library_mode != library_view::View::cinematic && context_->library_mode != library_view::View::album)
        drawLibraryAmbient(context_->library_mode == library_view::View::stage ? 0.96f : context_->library_mode == library_view::View::detailed ? 0.12f :
            context_->library_mode == library_view::View::big_box ? 0.20f : context_->library_mode == library_view::View::wall ? 0.14f : context_->library_mode == library_view::View::list ? 0.18f : context_->library_mode == library_view::View::list_plus ? 0.08f :
            bookshelf ? 0.14f : 0.32f);
    if (context_->library_mode == library_view::View::stage) drawLibraryStageShade();
    if (context_->library_mode == library_view::View::album) drawLibraryAlbumPage();
    // Siatka (the library, global search, and Store): the focused game's background, faint, under the covers.
    if (!context_->desktop && !context_->hide_game_background &&
        (context_->screen == ScreenMode::store ||
         (context_->library_mode == library_view::View::grid &&
          (context_->screen == ScreenMode::library || context_->screen == ScreenMode::search)))) drawLibraryAmbient(0.14f);
    beginScreenForeground();
    // Back: a glass circle with the white dot (white with a dark dot while it has the focus; in
    // the library the bar's white pill glides onto it: drawLibraryControls).
    if (store) { // Two-band store header matching plugin_page_renderer.cpp 1:1!
        const auto box = plugin_ui::Layout::backBox(viewport_.width);
        const auto r = D2D1::RectF(box.left, box.top, box.right, box.bottom);
        drawBackArrow(r, drawButton(r, context_->grid_back ? 1.0f : 0.0f, 1, false));

        // Band 2: Big bold white Store Title on left + native Settings gear on right
        const float col_l = plugin_ui::Layout::columnLeft(viewport_.width);
        const float title_cy = plugin_ui::Layout::header_top + plugin_ui::Layout::header_height * 0.5f;
        std::wstring store_name = !context_->store_title.empty() ? context_->store_title : std::wstring(tr(L"Sklep"));
        if (context_->store_title.empty() && context_->store_tab >= 0 && static_cast<size_t>(context_->store_tab) < context_->store_tabs.size())
            store_name = context_->store_tabs[static_cast<size_t>(context_->store_tab)].title;
        textLine(store_name, col_l, title_cy, viewport_.width - 2 * col_l - 72.0f, settings_heading_font_.Get(), color(0.97f, 0.97f, 0.97f));

        const auto gb = plugin_ui::Layout::storeSettingsBox(viewport_.width);
        const auto gear = D2D1::RectF(gb.left, gb.top, gb.right, gb.bottom);
        desktopGlyph(desktop_ui::glyph::settings, (gear.left + gear.right) * 0.5f, (gear.top + gear.bottom) * 0.5f, 19.0f, drawButton(gear, 0.0f, 1, false));
    } else {
        const auto r = D2D1::RectF(16, 35, 52, 71);
        D2D1_COLOR_F back_ink;
        if (context_->library_controls) {
            drawButtonGlass(r, 1, false);
            back_ink = buttonInk(0);
        } else back_ink = drawButton(r, context_->grid_back ? 1.0f : 0.0f, 1, false);
        drawBackArrow(r, back_ink, 6.0f);
    }
    const bool searching = context_->screen == ScreenMode::search || store;
    // The library's own search field: the header stays put while it is open, like the search screen.
    const auto* library = context_->screen == ScreenMode::library ? context_->library_controls : nullptr;
    const bool filtering = library && library->search;
    const float unfold = smoothFade(context_->library_search_progress);
    const bool pinned = searching || filtering || library_view::pinnedHeader(context_->library_mode);
    const float header_alpha = pinned ? 1.0f :
        smoothFade(1.0f - context_->grid_scroll / 165.0f);
    const float lift = pinned ? 0.0f : context_->grid_scroll * 0.24f;
    // The title, unless the category tabs take its place in the top bar.
    if (header_alpha > 0.004f && context_->library_tabs.empty() && context_->main_tabs.empty() && !store)
        text(store ? std::wstring(tr(L"Sklep")) : searching ? std::wstring(tr(L"Szukaj gier")) : context_->library_title, 68,
             37 - lift, context_->library_controls ? library_ui::Layout{width}.filters().left - 92 : width - 136, 45,
             category_font_.Get(), color(0.78f, 0.78f, 0.78f, header_alpha));
    if (store) {
        const plugin_ui::Layout frame{viewport_.width, viewport_.height, false, false, 1.0f};
        const auto box = frame.field();
        drawStoreField(box.left, box.top, box.right, box.bottom, context_->search_query, tr(L"Szukaj tytułu lub AppID…"), !context_->grid_back, context_->search_caret);
    } else if (searching) {
        const auto& query = context_->search_query;
        drawStoreField(64, 98, width - 64, 156, query, tr(L"Wpisz tytuł gry…"), !context_->grid_back, context_->search_caret);
    } else {
        if (library && unfold > 0.004f) {
            const auto& query = library->query;
            const bool typing = library->typing();
            const float field_right = library_ui::Layout{width}.field().right;
            const float fy = 98.0f + (1.0f - unfold) * 14.0f;
            drawStoreField(64, fy, field_right, fy + 56.0f, query, tr(L"Tytuł, gatunek albo tag…"), typing, library->caret(), unfold);
            if (!query.empty() && cards_ && cards_->empty())
                text(tr(L"Brak wyników. Spróbuj innego tytułu."), 68, 200, width - 136, 34, menu_font_.Get(), color(0.62f, 0.62f, 0.62f, unfold));
        }
    }
    if (store) {
        const float col_l = plugin_ui::Layout::columnLeft(width);
        if (cards_ && !cards_->empty()) {
            // Bold white section heading with right-aligned count — never overlapped by tiles!
            const std::wstring count_text = std::to_wstring(cards_->size());
            const float cw = std::ceil(textAdvance(count_text, action_font_.Get())) + 16.0f;
            textLine(tr(L"Wyniki"), col_l + 2.0f, 250.0f, width - 2 * col_l - cw - 8.0f, category_font_.Get(), color(0.97f, 0.97f, 0.97f));
            textLine(count_text, width - col_l - cw, 250.0f, cw - 2.0f, action_font_.Get(), color(0.62f, 0.66f, 0.72f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        } else if (!context_->store_status.empty()) {
            textLine(context_->store_status, col_l, 290.0f, width - 2 * col_l, menu_font_.Get(), color(0.76f, 0.80f, 0.84f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    drawLibraryTabs();
    if (!context_->library_note.empty() && header_alpha > 0.004f)
        text(context_->library_note, 68, 104 - lift, width - 136, 30, menu_font_.Get(), color(0.62f, 0.62f, 0.62f, header_alpha));
    if (!cards_ || cards_->empty()) {
        // An empty result says so instead of leaving only the header. The Store reports its own
        // state in store_status; the library's typed query has its line under the field above.
        if (searching && !store && context_->search_query.empty() && !context_->recent_searches.empty()) {
            // Ostatnie wyszukiwania: a short list under the empty field; the pad's row a white pill.
            textLine(tr(L"Ostatnie wyszukiwania"), 68, 214, width - 136, toast_sub_font_.Get(), palette::muted());
            const grid_layout::RecentSearchLayout history{width, viewport_.height, static_cast<int>(context_->recent_searches.size())};
            for (int i = 0; i <= history.count; ++i) {
                const auto row = history.row(i);
                const auto box = D2D1::RectF(row.left, row.top, row.right, row.bottom);
                const float cy = (row.top + row.bottom) * 0.5f;
                const bool focused = context_->recent_search_focus == i, clear = i == history.count;
                if (focused || clear) {
                    brush(palette::gray(1, focused ? 0.96f : 0.065f));
                    target_->FillRoundedRectangle(pill(box), solid_.Get());
                }
                const auto ink = focused ? palette::gray(0.06f) : palette::gray(0.86f);
                const auto icon = focused ? ink : palette::muted();
                desktopGlyph(clear ? desktop_ui::glyph::remove : desktop_ui::glyph::history, 82, cy, 19, icon);
                if (clear) {
                    textLine(context_->clear_history_confirm ? tr(L"Potwierdź wyczyszczenie historii") : tr(L"Wyczyść historię wyszukiwania"),
                             108, cy, row.right - 130, menu_font_.Get(), context_->clear_history_confirm ? palette::dangerStrong() : ink);
                } else {
                    textLine(context_->recent_searches[i], 108, cy, row.right - 168, menu_font_.Get(), ink);
                    desktopGlyph(desktop_ui::glyph::close, row.right - 27, cy, 14, icon);
                }
            }
            return;
        }
        if (scanning_ || store) return;
        const bool library_query = library && !library->query.empty();
        if (searching && !context_->search_query.empty())
            text(tr(L"Brak wyników. Spróbuj innego tytułu."), 68, 200, width - 136, 34, menu_font_.Get(), palette::stateLabel());
        else if (library_query && unfold <= 0.004f)
            text(tr(L"Brak wyników. Spróbuj innego tytułu."), 68, 200, width - 136, 34, menu_font_.Get(), palette::stateLabel());
        else if (library && !library_query) {
            // An empty view (a tab or filters with no games): in the middle of the screen, both ways.
            const float middle = viewport_.height * 0.5f;
            textLine(tr(L"Brak gier w tym widoku"), 68, middle - 20, width - 136, menu_font_.Get(), palette::gray(0.82f),
                     DWRITE_TEXT_ALIGNMENT_CENTER);
            textLine(context_->library_filtered ? tr(L"Włączone filtry mogą je ukrywać.") : tr(L"Zmień zakładkę lub filtry."), 68, middle + 22, width - 136, settings_body_font_.Get(), palette::muted(),
                     DWRITE_TEXT_ALIGNMENT_CENTER);
            if (context_->library_filtered) {
                const auto r = library_ui::clearButton(viewport_.width, viewport_.height);
                const auto ink = drawButton(box(r), library->focus < 0 && !library->open() ? 1.0f : 0.0f, 1, false);
                textLine(tr(L"Wyczyść filtry"), r.left + 12, (r.top + r.bottom) * 0.5f, r.right - r.left - 24, action_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
        return;
    }
    // The Widok drawer covers the left of the screen, where most views keep their focused game: the
    // view makes way beside it (scaled into the remaining width, centred vertically), so the options
    // it changes live stay in sight. Coverflow and Półka keep their size (the case, its shadow and the
    // title as they are): they only move right by half the drawer. The header above stays put;
    // pointer input goes to the drawer.
    const float drawer = context_->library_panel == library_ui::Panel::views && context_->library_controls ?
        std::max(0.0f, library_ui::views::offset(context_->library_views_progress) + library_ui::views::width) : 0.0f;
    D2D1_MATRIX_3X2_F frame{};
    target_->GetTransform(&frame);
    if (drawer > 0.5f && library_view::carousel(context_->library_mode)) {
        target_->SetTransform(D2D1::Matrix3x2F::Translation(drawer * 0.5f, 0) * frame);
    } else if (drawer > 0.5f && width > drawer + 200) {
        const float scale = (width - drawer - 16 * drawer / library_ui::views::width) / width;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
            D2D1::Matrix3x2F::Translation(width - width * scale, viewport_.height * (1 - scale) * 0.5f) * frame);
    }
    const bool carousel = library_view::carousel(context_->library_mode);
    if (context_->library_mode == library_view::View::cinematic) drawLibraryCinematic();
    else if (context_->library_mode == library_view::View::overview) drawLibraryOverview();
    else if (context_->library_mode == library_view::View::wall) drawLibraryWall();
    else if (carousel) drawLibraryCoverflow();
    else if (context_->library_list) drawLibraryList();
    else {
        // Under the pinned header (from the search field's foot): unfocused scrolled tiles clip cleanly,
        // while a focused tile sitting below the header draws unclipped so its cover glow never cuts off.
        const float grid_clip_top = store ? 260.0f : 160.0f;
        if (pinned)
            target_->PushAxisAlignedClip(D2D1::RectF(0, grid_clip_top, width, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        drawCollectionBand(); // Siatka's collection tiles above the rows.
        for (size_t i = 0; i < cards_->size(); ++i) {
            if (i == selected_) continue;
            drawCard((*cards_)[i], i);
        }
        const bool release_focused_clip = pinned && selected_ < cards_->size() && (*cards_)[selected_].y >= grid_clip_top - 4.0f;
        if (release_focused_clip) target_->PopAxisAlignedClip();
        drawCard((*cards_)[selected_], selected_);
        if (release_focused_clip)
            target_->PushAxisAlignedClip(D2D1::RectF(0, grid_clip_top, width, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        // Captions (17 px, readable from the sofa): a square fallback tile that already prints its
        // name does not repeat it under itself.
        const bool squares = context_->library_options.grid_art == library_view::GridArt::squares;
        for (size_t i = 0; i < cards_->size(); ++i) {
            const auto& card = (*cards_)[i];
            if (card.y < -180 || card.y > viewport_.height - 30) continue;
            if (squares && i < covers_.size() && !covers_[i].bitmap && !covers_[i].decoding && isGame(card.game)) continue;
            // A name longer than its tile fades out on the right; the focused one glides to its end and back.
            fadingLine(card.game.name, card.x, card.y + card.size + 20, card.width(), toast_font_.Get(),
                       color(0.92f, 0.92f, 0.92f, (i == selected_ ? 1.0f : 0.74f) * card.opacity), i == selected_, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        if (pinned) target_->PopAxisAlignedClip();
        // The rows fade out before the screen's foot, so the button hints never sit on a cover.
        if (column_shade_ && context_->screen == ScreenMode::library) {
            column_shade_->SetStartPoint(D2D1::Point2F(0, viewport_.height - 150));
            column_shade_->SetEndPoint(D2D1::Point2F(0, viewport_.height - 40));
            column_shade_->SetOpacity(1);
            target_->FillRectangle(D2D1::RectF(0, viewport_.height - 150, width, viewport_.height), column_shade_.Get());
        }
    }
    target_->SetTransform(frame);
    if (!carousel) drawScrollLetter();
}

// Quick scrolling & A-Z jump: frosted-glass letter badge centered over a subtle dim.
void Renderer::drawScrollLetter() {
    const float alpha = smoothFade(context_->scroll_letter_alpha);
    if (alpha < 0.004f || context_->scroll_letter.empty()) return;
    brush(color(0.005f, 0.008f, 0.012f, 0.34f * alpha));
    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    const float cx = viewport_.width * 0.5f, cy = viewport_.height * 0.5f;
    const float half = 96.0f;
    const auto box = D2D1::RectF(cx - half, cy - half, cx + half, cy + half);
    const auto shape = corners::rect(box, 28.0f, 28.0f);
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    if (alpha < 0.999f) {
        const float sc = 0.90f + 0.10f * alpha;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F(cx, cy)) * base);
    }
    tvModalShadow(box, 28.0f, alpha);
    glassFill(glassPanel(shape), color(0.04f, 0.045f, 0.055f, 0.90f), alpha);
    brush(uiAccent(0.45f * alpha));
    target_->DrawRoundedRectangle(shape, solid_.Get(), 1.6f);
    text(context_->scroll_letter, cx - half, cy - half - 4, half * 2, half * 2, index_font_.Get(), color(0.98f, 0.98f, 0.98f, alpha));
    target_->SetTransform(base);
}
