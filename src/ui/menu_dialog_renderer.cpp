// Okna i podpowiedzi → Duże menu gry: the game menu of the home screen (every layout) as a large
// dialog in the middle of the screen, the game's cover and name in its header and an icon beside
// each option; a long menu scrolls with the selection. Rows and actions are the menu's own
// (context_menu.hpp); geometry context_menu::Dialog, shared with pointer.cpp.
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "context_menu.hpp"
#include "tour_view.hpp"
#include "desktop_view.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>

using namespace render_detail;

namespace {
// The desktop window's game menu icons (desktop_menus.cpp), Segoe Fluent / MDL2 code points.
wchar_t icon(context_menu::Item item, bool hidden, bool priv, bool sunshine_added) {
    namespace glyph = desktop_ui::glyph;
    switch (item) {
    case context_menu::Item::primary: return glyph::play;
    case context_menu::Item::suspend: return glyph::pause;
    case context_menu::Item::plugin: return glyph::open;
    case context_menu::Item::details: return glyph::info;
    case context_menu::Item::crop_cover: return glyph::edit;
    case context_menu::Item::find_covers: return glyph::search;
    case context_menu::Item::artwork: return glyph::picture;
    case context_menu::Item::retry: return glyph::refresh;
    case context_menu::Item::close: return glyph::stop;
    case context_menu::Item::folder: return glyph::folder_open;
    case context_menu::Item::hide: return hidden ? glyph::view : glyph::hide;
    case context_menu::Item::steam_private: return priv ? glyph::unlock : glyph::lock;
    case context_menu::Item::exclude: return glyph::exclude;
    case context_menu::Item::uninstall: return glyph::remove;
    case context_menu::Item::update: return glyph::sync;
    case context_menu::Item::launch: return glyph::settings;
    case context_menu::Item::merge: return glyph::link;
    case context_menu::Item::aurelia: return glyph::edit;
    case context_menu::Item::steam_account: return glyph::people;
    case context_menu::Item::remove: return glyph::remove;
    case context_menu::Item::compat: return glyph::settings;
    case context_menu::Item::shortcuts: return glyph::open;
    case context_menu::Item::sunshine: return sunshine_added ? glyph::remove : glyph::tv;
    case context_menu::Item::identify: return glyph::search;
    case context_menu::Item::forget_recent: return glyph::history;
    case context_menu::Item::collections: return glyph::folder;
    case context_menu::Item::favorite: return glyph::star;
    case context_menu::Item::versions: return glyph::swap;
    case context_menu::Item::saves: return glyph::history;
    case context_menu::Item::extras: return glyph::add;
    case context_menu::Item::manual: return glyph::manual;
    case context_menu::Item::studio_earlier: return L'\uE70E'; // Chevron up.
    case context_menu::Item::studio_later: return glyph::chevron_down;
    case context_menu::Item::studio_hide: return glyph::hide;
    case context_menu::Item::more: return glyph::more;
    case context_menu::Item::group_more: return glyph::hide;
    case context_menu::Item::group_data: return glyph::picture;
    case context_menu::Item::group_options: return glyph::game;
    }
    return glyph::more;
}
}

context_menu::Rows Renderer::dialogMenuRows() const {
    auto rows = context_->menu_rows; // As Launcher::menuRows built them (identify, the studio's rows...).
    rows.uninstall = context_->menu_uninstall;
    rows.remove = context_->menu_remove;
    rows.launch = context_->menu_launch;
    rows.compat = context_->menu_compat;
    rows.shortcuts = context_->menu_shortcuts;
    rows.extras = context_->menu_extras;
    rows.metadata = context_->menu_metadata;
    rows.aurelia = context_->menu_aurelia;
    rows.steam_account = !context_->menu_steam_account.empty();
    return rows;
}
// The walkthrough's card keeps the top of the screen; without it the panel is in the middle.
context_menu::Dialog Renderer::menuDialogPanel(const context_menu::Rows& rows) const {
    return {viewport_.width, viewport_.height, context_menu::rows(rows), rows, context_->tour ? tour::Layout::reserved : 0.0f, context_->menu_side};
}

void Renderer::drawContextMenuDialog() {
    const auto& active = (*cards_)[selected_];
    const float alpha = smoothFade(context_->menu_progress);
    const auto rows = dialogMenuRows();
    const int count = context_menu::rows(rows);
    const auto dialog = menuDialogPanel(rows);
    // The home dims under it, as under the other dialogs; the panel from the right brings its own fade.
    if (!context_->menu_side || context_->moving_tile) {
        brush(color(0, 0, 0, 0.72f * alpha));
        target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    }
    if (context_->moving_tile && context_->tile_menu) {
        const float cx = viewport_.width * 0.5f, cy = viewport_.height * 0.5f;
        const float step = context_menu::TileStrip{viewport_.width, viewport_.height}.step();
        const int focus = context_->menu_selected;
        const float glide = context_->menu_glide.value_or(static_cast<float>(focus));
        const auto center = DWRITE_TEXT_ALIGNMENT_CENTER;
        textLine(tr(L"Przesuń") + std::wstring(L"   ·   ") + std::to_wstring(focus + 1) + L" / " + std::to_wstring(count),
                 0, cy - 148, viewport_.width, category_font_.Get(), color(1, 1, 1), center);
        const auto tile = [&](int index) {
            const bool here = index == focus;
            const auto& option = (*context_->tile_menu)[index];
            const float x = cx + (here ? 0 : (index - glide) * step);
            const float y = cy - (here ? 14 : 0);
            const float w = step * (here ? 0.49f : 0.45f);
            const float opacity = here ? 1 : std::clamp(1.1f - 0.34f * std::abs(index - glide), 0.08f, 0.85f);
            const auto box = D2D1::RectF(x - w, y - 78, x + w, y + 78);
            if (here) tvModalShadow(box, 22, 1);
            const auto shape = tileShape(box, tile_shape_);
            if (shape) {
                brush(color(0.030f, 0.034f, 0.043f, 1.0f));
                target_->FillGeometry(shape.Get(), solid_.Get());
                brush(color(1, 1, 1, 0.13f * opacity));
                target_->DrawGeometry(shape.Get(), solid_.Get(), 1);
            }
            const auto ink = color(1, 1, 1, opacity);
            const auto slot = static_cast<size_t>(option.value);
            if (here) {
                D2D1_COLOR_F tint = color(0.94f, 0.96f, 0.97f);
                if (cover_accent_) tint = D2D1::ColorF(cover_accent_);
                else if (slot < cards_->size() && (*cards_)[slot].game.kind == GameKind::platform)
                    tint = platformColor((*cards_)[slot].game.platform);
                else if (slot < covers_.size() && covers_[slot].bitmap) tint = covers_[slot].accent;
                const float gap = focusOutset(3.2f);
                const auto ring = tileShape(D2D1::RectF(box.left - gap, box.top - gap, box.right + gap, box.bottom + gap), tile_shape_);
                drawCoverOutline(ring.Get(), tint, 1, true);
            }
            if (slot < covers_.size() && covers_[slot].bitmap && covers_[slot].logo) {
                const auto& logo = covers_[slot];
                const auto size = logo.bitmap->GetSize();
                const auto source = logo.has_ink_bounds ? logo.ink_bounds : D2D1::RectF(0, 0, size.width, size.height);
                const float iw = std::max(1.0f, source.right - source.left), ih = std::max(1.0f, source.bottom - source.top);
                const float scale = std::min((w - 24) / iw, 34.0f / ih);
                const auto dst = D2D1::RectF(x - iw * scale, y - 20 - ih * scale, x + iw * scale, y - 20 + ih * scale);
                drawLogo(logo, dst, opacity, source);
            } else if (option.shortcut.empty() || !desktopBrand(text_encoding::utf8(option.shortcut), x, y - 20, 44, ink)) {
                if (!drawCollectionLogo(text_encoding::wide(option.key), D2D1::RectF(x - w + 26, y - 56, x + w - 26, y + 12), opacity))
                    desktopGlyph(option.key.starts_with("collection:") ? desktop_ui::glyph::folder : desktop_ui::glyph::game, x, y - 20, 40, ink);
            }
            textLine(option.label, x - w + 12, y + 42, w * 2 - 24, menu_font_.Get(), ink, center);
        };
        for (int i = std::max(0, focus - 4); i < std::min(count, focus + 5); ++i) if (i != focus) tile(i);
        tile(focus);
        return;
    }
    const bool side = context_->menu_side;
    const float rise = side ? 0.0f : (1.0f - alpha) * 20.0f, slide = side ? (dialog.panel.right - dialog.panel.left) * (1.0f - alpha) : 0.0f;
    const auto panel = D2D1::RectF(dialog.panel.left + slide, dialog.panel.top + rise, dialog.panel.right + slide, dialog.panel.bottom + rise);
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    if (alpha < 0.999f && !side) {
        const float sc = 0.96f + 0.04f * alpha;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((panel.left + panel.right) * 0.5f, (panel.top + panel.bottom) * 0.5f)) * base);
    }
    struct RestoreTransform { ID2D1RenderTarget* t; D2D1_MATRIX_3X2_F m; ~RestoreTransform() { t->SetTransform(m); } } restore_t{target_.Get(), base};
    if (side) drawDrawerGround(panel.left, panel.right - panel.left, alpha); // Z prawej: the widgets' own ground.
    else {
        tvModalShadow(panel, 22, alpha);
        glassFill(glassPanel(corners::rect(panel, 22, 22)), color(0.035f, 0.038f, 0.044f, 0.94f), alpha);
        if (panel_borders_) {
            brush(color(1.0f, 1.0f, 1.0f, 0.16f * alpha));
            target_->DrawRoundedRectangle(corners::rect(panel, 22, 22), solid_.Get(), 1.0f);
        }
    }
    // Header: the cover (when decoded) and the game's name.
    const float header_left = panel.left + context_menu::Dialog::padding;
    float title_left = header_left;
    if (!context_->tile_menu && selected_ < covers_.size() && covers_[selected_].bitmap) {
        const auto& cover = covers_[selected_];
        const auto box = D2D1::RectF(header_left, panel.top + 26, header_left + 96, panel.top + 122);
        const auto size = cover.bitmap->GetSize();
        const float side = std::min(size.width, size.height);
        const auto source = D2D1::RectF((size.width - side) * 0.5f, (size.height - side) * 0.5f, (size.width + side) * 0.5f, (size.height + side) * 0.5f);
        if (const auto shape = tileShape(box, tile_shape_)) {
            target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), nullptr);
            target_->DrawBitmap(cover.bitmap.Get(), box, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &source);
            target_->PopLayer();
        }
        title_left = box.right + 24;
    }
    textLine(context_->tile_menu ? context_->tile_title : active.game.name.get(), title_left, panel.top + 64, panel.right - title_left - 30, psfive_name_font_.Get(), color(0.97f, 0.97f, 0.97f, alpha));
    textLine(context_->tile_menu ? tr(L"Opcje") : rows.open == 0 ? tr(L"Dane i grafika") : rows.open == 1 ? tr(L"Dodatki i narzędzia") : rows.open == 2 ? tr(L"Widoczność gry") : tr(L"Menu gry"), title_left, panel.top + 93, panel.right - title_left - 30, settings_body_font_.Get(), color(0.6f, 0.6f, 0.6f, alpha));
    const std::wstring account_label = tr(L"Konto Steam: ") + context_->menu_steam_account;
    const auto label = [&](context_menu::Item item, int row) -> std::wstring {
        switch (item) {
        case context_menu::Item::primary: return context_->primary_action;
        case context_menu::Item::suspend: return tr(L"Wstrzymaj");
        case context_menu::Item::plugin: {
            const int index = row - context_menu::row(context_menu::Item::plugin, rows);
            return index >= 0 && index < static_cast<int>(context_->menu_plugins.size()) ? context_->menu_plugins[static_cast<size_t>(index)] : std::wstring{};
        }
        case context_menu::Item::details: return tr(L"Szczegóły");
        case context_menu::Item::crop_cover: return tr(L"Kadruj okładkę");
        case context_menu::Item::find_covers: return tr(L"Szukaj okładek");
        case context_menu::Item::artwork: return tr(L"Zmień grafikę");
        case context_menu::Item::retry: return tr(L"Pobierz grafiki ponownie");
        case context_menu::Item::close: return tr(L"Zamknij grę");
        case context_menu::Item::folder: return tr(L"Otwórz folder");
        case context_menu::Item::hide: return context_->menu_hidden ? tr(L"Pokaż") : tr(L"Ukryj");
        case context_menu::Item::steam_private: return context_->menu_private ? tr(L"Usuń z prywatnych") : tr(L"Jako prywatna");
        case context_menu::Item::exclude: return tr(L"Wyklucz");
        case context_menu::Item::uninstall: return tr(L"Odinstaluj");
        case context_menu::Item::update: return tr(L"Aktualizuj");
        case context_menu::Item::launch: return tr(L"Właściwości gry");
        case context_menu::Item::remove: return tr(L"Usuń z biblioteki");
        case context_menu::Item::merge: return tr(L"Połącz z inną grą");
        case context_menu::Item::aurelia: return tr(L"Zarządzaj · Aurelia");
        case context_menu::Item::steam_account: return account_label;
        case context_menu::Item::compat: return tr(L"Proton / Wine");
        case context_menu::Item::shortcuts: return tr(L"Skróty");
        case context_menu::Item::sunshine: return rows.sunshine_added ? tr(L"Usuń z Sunshine / Apollo") : tr(L"Dodaj do Sunshine / Apollo");
        case context_menu::Item::identify: return rows.identified ? tr(L"Zidentyfikuj ponownie…") : tr(L"Zidentyfikuj grę…");
        case context_menu::Item::more: return tr(L"Więcej opcji");
        case context_menu::Item::group_data: return tr(L"Dane i grafika");
        case context_menu::Item::group_options: return tr(L"Dodatki i narzędzia");
        case context_menu::Item::group_more: return tr(L"Widoczność gry");
        case context_menu::Item::forget_recent: return tr(L"Usuń z ostatnio granych");
        case context_menu::Item::collections: return tr(L"Kolekcje");
        case context_menu::Item::favorite: return rows.favorited ? tr(L"Usuń z ulubionych") : tr(L"Dodaj do ulubionych");
        case context_menu::Item::versions: return tr(L"Zmień wersję");
        case context_menu::Item::saves: return tr(L"Zapisy i kopie…");
        case context_menu::Item::extras: return tr(L"Dodatki gry…");
        case context_menu::Item::manual: return tr(L"Instrukcja");
        case context_menu::Item::studio_earlier: return tr(L"Przesuń wcześniej");
        case context_menu::Item::studio_later: return tr(L"Przesuń dalej");
        case context_menu::Item::studio_hide: return tr(L"Ukryj");
        }
        return {};
    };
    // The white button glides between rows (ViewContext::menu_glide, a fractional row) and a long list
    // slides under it, as the other menus do; the text darkens as the button reaches its row.
    const float glide = std::clamp(context_->menu_glide.value_or(static_cast<float>(context_->menu_selected)), 0.0f, static_cast<float>(std::max(0, count - 1)));
    const float first = count <= dialog.visible ? 0.0f :
        std::clamp(glide - static_cast<float>(dialog.visible / 2), 0.0f, static_cast<float>(count - dialog.visible));
    const auto rowBox = [&](float index) {
        const float y = panel.top + context_menu::Dialog::header + dialog.rowOffset(index) - dialog.rowOffset(first);
        return D2D1::RectF(panel.left + context_menu::Dialog::padding, y, panel.right - context_menu::Dialog::padding, y + context_menu::Dialog::row_height);
    };
    const float list_top = panel.top + context_menu::Dialog::header - 6;
    const float list_bottom = panel.bottom - context_menu::Dialog::padding + 4;
    target_->PushAxisAlignedClip(D2D1::RectF(panel.left, list_top, panel.right, list_bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto dark = drawButton(rowBox(glide), 1.0f, alpha, false);
    const int from = std::max(0, static_cast<int>(std::floor(first))), to = std::min(count, static_cast<int>(std::ceil(first)) + dialog.visible + 1);
    for (int row = from; row < to; ++row) {
        const auto box = rowBox(static_cast<float>(row));
        const auto entry = context_menu::item(row, rows);
        const float focus = std::clamp(1.0f - std::abs(static_cast<float>(row) - glide), 0.0f, 1.0f);
        const bool destructive = entry == context_menu::Item::close || entry == context_menu::Item::exclude || entry == context_menu::Item::uninstall || entry == context_menu::Item::remove ||
                                 (entry == context_menu::Item::sunshine && rows.sunshine_added);
        const bool enabled = entry != context_menu::Item::primary || context_->primary_enabled;
        // The others: a faint glass row, fading where the button passes.
        if (focus < 0.999f) {
            brush(color(1, 1, 1, 0.045f * alpha * (1.0f - focus)));
            target_->FillRoundedRectangle(pill(box), solid_.Get());
        }
        const auto mix = [&](D2D1_COLOR_F light, D2D1_COLOR_F lit) {
            return color(std::lerp(light.r, lit.r, focus), std::lerp(light.g, lit.g, focus), std::lerp(light.b, lit.b, focus), std::lerp(light.a, lit.a, focus));
        };
        const auto tone = !enabled ? color(0.53f, 0.53f, 0.53f, 0.75f * alpha) :
                          destructive ? mix(palette::danger(alpha), palette::dangerStrong(alpha)) : mix(color(0.95f, 0.95f, 0.95f, alpha), dark);
        // The icon in a small disc on the left.
        const float cx = box.left + 44, cy = (box.top + box.bottom) * 0.5f;
        brush(focus > 0.5f ? color(0, 0, 0, 0.08f * alpha) : color(1, 1, 1, 0.07f * alpha));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 23, 23), solid_.Get());
        const auto* option = context_->tile_menu ? &context_->tile_menu->at(static_cast<size_t>(row)) : nullptr;
        desktopGlyph(option ? option->icon : icon(entry, context_->menu_hidden, context_->menu_private, rows.sunshine_added), cx, cy, 20, tone);
        textLine(option ? option->label : label(entry, row), box.left + 88, cy, box.right - box.left - 110, category_font_.Get(), tone);
        if (!option && context_menu::opens(entry) >= 0) desktopGlyph(desktop_ui::glyph::chevron_right, box.right - 34, cy, 18, tone);
    }
    target_->PopAxisAlignedClip();
    // A scroll bar when not every row fits.
    if (count > dialog.visible) {
        const float top = panel.top + context_menu::Dialog::header;
        draw(ui::Scrollbar{.x = panel.right - 12, .top = top, .bottom = top + dialog.visible * context_menu::Dialog::row_step - 8, .offset = static_cast<float>(first), .range = static_cast<float>(count - dialog.visible), .page = static_cast<float>(dialog.visible), .alpha = alpha});
    }
}
