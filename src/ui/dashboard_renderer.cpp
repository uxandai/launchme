// Drawer dashboard: clock header and the Steam friends / Discord / CPU / GPU tiles.
#include "renderer.hpp"
#include "friends_layout.hpp"
#include "power_menu.hpp"

#include <d2d1helper.h>

#include <algorithm>
#include <cmath>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace dashboard = friends_layout::dashboard;

namespace {
using palette::gray;
bool online(const FriendInfo& person) { return person.status > 0 || !person.game.empty(); }
constexpr float tile_padding = 20.0f;
constexpr int hot_celsius = 85; // Shown in the soft warning red used for destructive actions.
std::wstring fpsNumber(double value) { return value > 0 ? std::to_wstring(static_cast<int>(std::lround(value))) : L"-"; }
std::wstring frametimeNumber(double ms) {
    if (!(ms > 0)) return L"-";
    wchar_t buf[32]{};
    swprintf_s(buf, L"%.1f", std::clamp(ms, 0.0, 999.9));
    return buf;
}
const wchar_t* fpsStatus(game_fps::Status value) {
    switch (value) {
    case game_fps::Status::denied: return tr(L"Brak uprawnień ETW");
    case game_fps::Status::failed: return tr(L"Pomiar FPS niedostępny");
#ifdef _WIN32
    case game_fps::Status::waiting: return tr(L"Brak gry");
#else // Not started by Launchme, or before the reading was on.
    case game_fps::Status::waiting: return tr(L"Brak pomiaru gry");
#endif
    default: return tr(L"Oczekiwanie na klatki gry");
    }
}
}

void Renderer::drawDashboard(float x) {
    const auto& board = context_->dashboard;
    std::erase_if(widget_icons_, [&](const auto& pair) {
        return std::none_of(context_->plugin_widgets.begin(), context_->plugin_widgets.end(), [&](const auto& w) { return w.plugin == pair.first && w.icon; });
    });
    const float left = x + dashboard::margin, inner = friends_layout::drawer_width - 2 * dashboard::margin;
    const auto& layout = board.layout;
    const bool panel = context_->side_panel.has_value();
    const float buttons_width = layout.full && !panel ? 216.0f : 106.0f;
    // With "PM" after it the large one does not fit beside the buttons.
    if (textAdvance(board.time, clock_font_.Get()) <= inner - buttons_width) text(board.time, left - 3, 30, inner - buttons_width, 84, clock_font_.Get(), gray(0.97f));
    else textLine(board.time, left - 2, 78, inner - buttons_width + 8, metro_tab_font_.Get(), gray(0.97f));
    text(board.date, left, 111, inner, 30, clock_date_font_.Get(), gray(0.66f));
    const auto organize = dashboard::organizeButton(x);
    const bool toolbar_focus = dashboard::toolbar(board.focus);
    // Zasilanie, Ustawienia, Powiadomienia: the same round glass buttons (dimmed while organizing: only the
    // check is reachable then).
    for (const int source : {dashboard::power, dashboard::settings, dashboard::notifications}) {
        if (panel && source != dashboard::notifications) continue; // On its rail.
        const auto r = layout.button(source, x);
        if (r.right <= r.left) continue;
        const auto ink = drawButton(D2D1::RectF(r.left, r.top, r.right, r.bottom), board.focus == source ? 1.0f : 0.0f, board.editing ? 0.35f : 1.0f, false);
        const wchar_t glyph = source == dashboard::power ? power_menu::icon(power_menu::Item::shutdown) :
                              source == dashboard::settings ? power_menu::icon(power_menu::Item::settings) : static_cast<wchar_t>(0xEA8F); // Bell.
        desktopGlyph(glyph, (r.left + r.right) / 2, (r.top + r.bottom) / 2, 19, ink);
        if (source == dashboard::notifications && context_->notifications_unread > 0) {
            const float bx = r.right - 7, by = r.top + 7;
            brush(uiAccent(1)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 8.5f, 8.5f), solid_.Get());
            const auto accent = uiAccent();
            const bool light = accent.r * 0.3f + accent.g * 0.59f + accent.b * 0.11f > 0.6f;
            rollCount(0x8E11u, context_->notifications_unread > 9 ? std::wstring(L"9+") : std::to_wstring(context_->notifications_unread), bx - 9, by, 18, 17,
                      friend_section_font_.Get(), light ? gray(0.05f) : gray(0.98f));
        }
    }
    // A round glass button (the drawer is frosted already), white with the focus; while
    // organizing, its check keeps the accent unless focused.
    const auto ink = drawButton(D2D1::RectF(organize.left, organize.top, organize.right, organize.bottom), board.focus == dashboard::reorganize ? 1.0f : 0.0f, 1, false);
    const auto glyph = board.editing && board.focus != dashboard::reorganize ? uiAccent(1) : ink;
    const float bx = organize.left + 10, by = organize.top + 10;
    brush(glyph);
    if (board.editing) {
        line(bx + 2, by + 12, bx + 9, by + 19, glyph, 2.4f);
        line(bx + 9, by + 19, bx + 23, by + 4, glyph, 2.4f);
    } else {
        for (const auto r : {D2D1::RectF(bx, by, bx + 9, by + 9), D2D1::RectF(bx + 14, by, bx + 23, by + 9), D2D1::RectF(bx, by + 14, bx + 23, by + 23)})
            target_->DrawRoundedRectangle(corners::rect(r, 2, 2), solid_.Get(), 1.7f);
    }
    // The side panel's shortcuts stand between the date and the widgets, which move down for them.
    D2D1_MATRIX_3X2_F unmoved{};
    target_->GetTransform(&unmoved);
    if (panel && !context_->side_panel->shortcuts.empty()) {
        const auto& shortcuts = context_->side_panel->shortcuts;
        for (size_t i = 0; i < shortcuts.size(); ++i) {
            const auto r = side_panel::shortcut(x, static_cast<int>(i), static_cast<int>(shortcuts.size()));
            drawPlaceShortcut(shortcuts[i], D2D1::RectF(r.left, r.top, r.right, r.bottom), context_->side_panel->shortcut_focus == static_cast<int>(i) ? 1.0f : 0.0f);
        }
        target_->SetTransform(D2D1::Matrix3x2F::Translation(0, side_panel::shortcuts_room) * unmoved);
    }
    target_->PushAxisAlignedClip(D2D1::RectF(x + 12, dashboard::grid_top - 8, x + friends_layout::drawer_width - 10, viewport_.height - 12), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // Tiles of every size share one corner (as Metro): the full squircle stretched over a
    // horizontal tile would round it into a pill.
    const float previous_corner = squircle_corner_, previous_reference = corner_reference_;
    squircle_corner_ = 0.4f;
    corner_reference_ = dashboard::tile_height;
    // Focus: one translucent frame gliding between tiles (ViewContext::drawer_glide, drawer-relative
    // x), under the tiles' content; no outline.
    ComPtr<ID2D1Geometry> frame;
    if (const auto& glide = context_->drawer_glide; glide && !toolbar_focus && !dashboard::quick(board.focus) && !board.editing) {
        // Over an icon the frame takes its full squircle (drawDashboardTile).
        if (glide->bottom - glide->top < dashboard::tile_height * 0.75f) squircle_corner_ = 0.5f;
        frame = tileShape(D2D1::RectF(x + glide->left, glide->top, x + glide->right, glide->bottom), widgetShape());
        squircle_corner_ = 0.4f;
    }
    if (frame) { brush(gray(1, 0.1f)); target_->FillGeometry(frame.Get(), solid_.Get()); }
    for (const auto& item : board.layout.items) drawDashboardTile(item.source, x, !frame);
    if (layout.inactive_top > 0) {
        // Organizing: the hidden widgets below, as icons (or a drop zone when none are hidden yet).
        const float y = layout.inactive_top - board.scroll;
        const bool has_hidden = std::any_of(board.layout.items.begin(), board.layout.items.end(), [](const auto& i) { return i.hidden; });
        brush(board.grabbed && !has_hidden ? uiAccent(0.55f) : gray(1, 0.12f));
        target_->FillRectangle(D2D1::RectF(left, y, left + inner, y + 1), solid_.Get());
        text(tr(L"Nieaktywne"), left, y + 8, inner, 26, friend_section_font_.Get(), board.grabbed && !has_hidden ? uiAccent(0.95f) : gray(0.62f));
        if (!has_hidden) {
            const auto drop = corners::rect(D2D1::RectF(left, y + dashboard::inactive_caption, left + inner, y + dashboard::inactive_caption + 52), 14, 14);
            brush(board.grabbed ? uiAccent(0.10f) : gray(1, 0.03f));
            target_->FillRoundedRectangle(drop, solid_.Get());
            brush(board.grabbed ? uiAccent(0.65f) : gray(1, 0.12f));
            target_->DrawRoundedRectangle(drop, solid_.Get(), board.grabbed ? 1.5f : 1.0f);
            textLine(tr(L"Przeciągnij tutaj, aby ukryć"), left + 12, y + dashboard::inactive_caption + 26, inner - 24,
                     friend_status_font_.Get(), board.grabbed ? gray(0.92f) : gray(0.55f), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    if (layout.quick_top > 0) {
        const float y = layout.quick_top - board.scroll;
        text(tr(L"Szybkie ustawienia"), left, y + 4, inner, 26, friend_section_font_.Get(), gray(0.62f));
        for (const auto& extra : layout.extras) {
            const auto r = layout.tile(extra.source, x, board.scroll);
            if (r.bottom < dashboard::grid_top - 8 || r.top > viewport_.height - 12) continue;
            const bool focused = board.focus == extra.source;
            const auto row = corners::rect(D2D1::RectF(r.left, r.top, r.right, r.bottom), 14, 14);
            brush(gray(1, focused ? 0.16f : 0.065f)); target_->FillRoundedRectangle(row, solid_.Get());
            brush(gray(1, 0.12f)); target_->DrawRoundedRectangle(row, solid_.Get(), 1.0f);
            const float cy = (r.top + r.bottom) / 2;
            const bool toggle = extra.source != dashboard::quick_customize;
            const std::wstring label = extra.source == dashboard::quick_installed ? tr(L"Pokaż niezainstalowane") :
                                       extra.source == dashboard::quick_hidden ? tr(L"Pokaż ukryte gry") : tr(L"Dostosuj wygląd");
            textLine(label, r.left + 18, cy, r.right - r.left - 100, friend_status_font_.Get(), gray(focused ? 0.99f : 0.9f));
            if (toggle) {
                // The settings' own switch: accent track with a dark knob when on, dark track with a light knob off.
                drawRowSwitch(r.right - 16, cy, extra.source == dashboard::quick_installed ? board.show_uninstalled : board.show_private, rowKey(label, 6));
            } else {
                line(r.right - 30, cy - 6, r.right - 24, cy, gray(0.85f), 2);
                line(r.right - 24, cy, r.right - 30, cy + 6, gray(0.85f), 2);
            }
        }
    }
    squircle_corner_ = previous_corner;
    corner_reference_ = previous_reference;
    target_->PopAxisAlignedClip();
    target_->SetTransform(unmoved);
    const float maximum = board.layout.maxScroll(viewport_.height - (panel && !context_->side_panel->shortcuts.empty() ? side_panel::shortcuts_room : 0.0f));
    draw(ui::Scrollbar{.x = x + friends_layout::drawer_width - 8, .top = static_cast<float>(dashboard::grid_top), .bottom = viewport_.height - 20, .offset = board.scroll, .range = maximum});
}

void Renderer::drawDashboardTile(int index, float drawer_left, bool focus_frame) {
    const auto& board = context_->dashboard;
    const auto r = board.layout.tile(index, drawer_left, board.scroll);
    if (r.bottom < dashboard::grid_top - 8 || r.top > viewport_.height - 12) return;
    const float width = r.right - r.left;
    const bool icon = r.bottom - r.top < dashboard::tile_height - 1;
    const bool focused = board.focus == index;
    // Icons are small squares: the full squircle, like an app icon (the larger tiles share one corner).
    const float shared_corner = squircle_corner_;
    if (icon) squircle_corner_ = 0.5f;
    const auto shape = tileShape(D2D1::RectF(r.left, r.top, r.right, r.bottom), widgetShape());
    squircle_corner_ = shared_corner;
    if (!shape) return;
    // Without the gliding frame the focused tile shows its focus as a lighter fill (no outline).
    brush(focused && board.grabbed ? uiAccent(0.22f) : focused && focus_frame ? gray(1, flipped() ? 0.10f : 0.15f) : flipped() ? cardFill() : gray(1, 0.065f));
    target_->FillGeometry(shape.Get(), solid_.Get());
    if (!board.editing) {
        brush(gray(1, 0.12f)); target_->DrawGeometry(shape.Get(), solid_.Get(), 1.0f);
    } else {
        const float pulse = 0.5f + 0.5f * std::sin(board.edit_seconds * 4.0f + index * 0.8f);
        brush(uiAccent(focused ? 0.8f + 0.2f * pulse : 0.22f + 0.22f * pulse));
        target_->DrawGeometry(shape.Get(), solid_.Get(), (focused && board.grabbed ? 3.0f : 1.2f) + pulse * 0.5f);
    }
    const float left = r.left + tile_padding, inner = width - 2 * tile_padding;
    const auto* placed = board.layout.find(index);
    const bool hidden = placed && placed->hidden;
    // A plugin widget following the game in play, with none: greyed out (Jak długo, without a game).
    const bool idle = index >= dashboard::tile_count && index - dashboard::tile_count < static_cast<int>(context_->plugin_widgets.size()) &&
                      context_->plugin_widgets[index - dashboard::tile_count].idle;
    const float glyph_alpha = hidden ? 0.45f : idle ? 0.38f : 1.0f;
    const auto editBadge = [&] {
        // Organizing: "−" takes a widget to Nieaktywne, "+" brings it back (also X / Delete).
        if (!board.editing) return;
        const auto badge = dashboard::Layout::hideBadge({r.left, r.top, r.right, r.bottom});
        const float cx = (badge.left + badge.right) / 2, cy = (badge.top + badge.bottom) / 2;
        brush(hidden ? uiAccent(0.9f) : gray(0.08f, 0.85f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 10, 10), solid_.Get());
        brush(gray(1, 0.5f)); target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 10, 10), solid_.Get(), 1);
        line(cx - 4.5f, cy, cx + 4.5f, cy, gray(0.98f), 2);
        if (hidden) line(cx, cy - 4.5f, cx, cy + 4.5f, gray(0.98f), 2);
    };
    if (index == static_cast<int>(dashboard::Tile::game) && !icon) { // The home's tile of a place, in the game's picture.
        drawPlace(board.game, D2D1::RectF(r.left, r.top, r.right, r.bottom), focused && !board.editing ? 1.0f : 0.0f, 152); // The gliding frame would lie under its picture.
        editBadge();
        return;
    }
    if (icon) {
        drawDashboardGlyph(index, (r.left + r.right) / 2 - 15, (r.top + r.bottom) / 2 - 15, gray(0.95f, glyph_alpha));
        editBadge();
        return;
    }
    drawDashboardGlyph(index, left, r.top + tile_padding, gray(0.95f, (focused ? 1.0f : 0.84f) * glyph_alpha));

    std::wstring title, value, caption;
    auto value_ink = gray(0.97f);
    const bool wide = width >= dashboard::tile_width * 1.5f;
    if (index == static_cast<int>(dashboard::Tile::cpu)) { drawPerformanceTile(r, wide, focused); editBadge(); return; }
    if (index == static_cast<int>(dashboard::Tile::media)) { drawMediaTile(r, wide, focused); editBadge(); return; }
    if (context_->fps_widget && index == dashboard::tile_count + static_cast<int>(context_->plugin_widgets.size())) {
        title = tr(L"FPS gry");
        const auto& reading = context_->game_fps;
        if (reading.status == game_fps::Status::ready) {
            value = fpsNumber(reading.fps) + L" FPS";
            const double ms = reading.frametime_ms > 0 ? reading.frametime_ms : (reading.fps > 0 ? 1000.0 / reading.fps : 0.0);
            if (context_->fps_frametime && ms > 0) {
                caption = frametimeNumber(ms) + L" ms";
                if (context_->fps_frametime_spike && reading.frametime_max_ms > 0)
                    caption += L" (max " + frametimeNumber(reading.frametime_max_ms) + L")";
            }
            if (context_->fps_low) {
                if (!caption.empty()) caption += L"  ·  ";
                caption += L"1% LOW  " + fpsNumber(reading.low);
            }
        } else value = fpsStatus(reading.status);
    } else if (index >= dashboard::tile_count) {
        const auto& widget = context_->plugin_widgets[index - dashboard::tile_count];
        title = widget.title; value = widget.text; caption = widget.caption;
    } else switch (static_cast<dashboard::Tile>(index)) {
    case dashboard::Tile::steam:
        title = context_->friends_tabs.empty() ? tr(L"Znajomi Steam") : tr(L"Znajomi");
        if (context_->friends_loading) value = tr(L"Wczytywanie…");
        else if (!context_->friends || !context_->friends->error.empty()) {
            value = !context_->friends ? std::wstring(tr(L"Brak danych Steam")) :
                    context_->friends->no_presence ? std::wstring(tr(L"Brak statusów od Aurelii")) : context_->friends->error;
        } else {
            const auto& people = context_->friends->friends;
            const auto count = std::count_if(people.begin(), people.end(), online);
            const auto playing = std::count_if(people.begin(), people.end(), [](const FriendInfo& person) { return !person.game.empty(); });
            value = std::to_wstring(count) + tr(L" online");
            if (playing) caption = std::to_wstring(playing) + tr(L" w grze");
            drawTileAvatars(r.right - tile_padding + 4, r.top + tile_padding + 15);
        }
        break;
    case dashboard::Tile::discord:
        title = L"Discord";
        value = board.discord_running ? tr(L"Uruchomiony") : tr(L"Otwórz");
        break;
    case dashboard::Tile::gpu: {
        const bool cpu = static_cast<dashboard::Tile>(index) == dashboard::Tile::cpu;
        title = cpu ? tr(L"Procesor") : tr(L"Karta graficzna");
        const auto celsius = cpu ? board.sensors.cpu : board.sensors.gpu;
        value = sensors::format(celsius);
        if (board.sensors.sampled && !celsius) caption = tr(L"Brak czujnika");
        if (celsius && *celsius >= hot_celsius) value_ink = palette::danger();
        break;
    }
    case dashboard::Tile::media: break; // drawMediaTile.
    case dashboard::Tile::downloads: {
        title = tr(L"Pobierania");
        if (board.downloads_moving) value = std::to_wstring(board.downloads_moving) + tr(L" w toku");
        else if (board.downloads) value = std::to_wstring(board.downloads) + tr(L" w kolejce");
        else value = tr(L"Brak pobierań");
        if (!board.download_title.empty()) {
            caption = board.download_title;
            if (board.download_fraction) caption = std::to_wstring(static_cast<int>(std::lround(*board.download_fraction * 100))) + L"%  \u00b7  " + caption;
        }
        if (board.download_fraction) {
            const float bar_top = r.top + tile_padding + 40, bar_left = left + 44, bar_right = r.right - tile_padding;
            draw(ui::Bar{.left = bar_left, .right = bar_right, .y = bar_top - 9, .value = std::max(0.0f, *board.download_fraction), .height = 6});
        }
        break;
    }
    case dashboard::Tile::controllers: {
        title = tr(L"Kontrolery");
        const auto& pads = board.controllers;
        if (pads.empty()) value = tr(L"Brak kontrolerów");
        else {
            value = pads.size() == 1 ? devices::shortName(pads.front().name) : std::to_wstring(pads.size()) + tr(L" podłączone");
            if (pads.front().battery) caption = (pads.size() == 1 ? std::wstring{} : devices::shortName(pads.front().name) + L"  \u00b7  ") + tr(L"Bateria ") + std::to_wstring(*pads.front().battery) + L"%";
            // The pads' pictures beside the glyph: one on a tile, up to three on a long one.
            const size_t shown = std::min(pads.size(), wide ? size_t{3} : size_t{1});
            const float area_left = left + 48, area_right = r.right - tile_padding, top = r.top + 10, bottom = r.top + (wide ? 74.0f : 66.0f);
            const float each = (area_right - area_left) / static_cast<float>(shown);
            for (size_t i = 0; i < shown; ++i)
                drawControllerPicture(pads[i].picture, D2D1::RectF(area_left + each * static_cast<float>(i) + 4, top, area_left + each * static_cast<float>(i + 1) - 4, bottom));
        }
        break;
    }
    case dashboard::Tile::audio: {
        title = tr(L"Dźwięk");
        if (board.volume < 0) value = L"—";
        else if (board.muted) value = tr(L"Wyciszony");
        else value = std::to_wstring(static_cast<int>(std::lround(board.volume * 100))) + L"%";
        if (board.volume >= 0) {
            const float bar_top = r.top + tile_padding + 13, bar_left = left + 44, bar_right = r.right - tile_padding;
            draw(ui::Bar{.left = bar_left, .right = bar_right, .y = bar_top + 3, .value = board.volume, .height = 6, .ink = board.muted ? gray(1, 0.35f) : uiAccent()});
        }
        break;
    }
    case dashboard::Tile::battery:
        title = tr(L"Zasilanie");
        value = board.power_value; caption = board.power_caption;
        if (board.battery) {
            const float bar_top = r.top + tile_padding + 13, bar_left = left + 44, bar_right = r.right - tile_padding;
            const int percent = board.battery->percent;
            draw(ui::Bar{.left = bar_left, .right = bar_right, .y = bar_top + 3, .value = static_cast<float>(percent) / 100.0f, .height = 6,
                         .ink = percent <= 15 && !board.battery->charging ? palette::danger() : board.battery->charging ? palette::good(1) : uiAccent()});
        }
        break;
    case dashboard::Tile::network:
        title = tr(L"Sieć");
        value = board.network_value; caption = board.network_caption;
        break;
    case dashboard::Tile::game: break; // drawPlace.
    case dashboard::Tile::capture:
        title = tr(L"Zrzut ekranu");
        value = tr(L"Zrób teraz");
        break;
    case dashboard::Tile::clip:
        title = tr(L"Klip");
        value = board.clip_saving ? tr(L"Zapisywanie…") : tr(L"Ostatnie 30 s");
        break;
    case dashboard::Tile::profile: {
        title = board.profile_name.empty() ? std::wstring(tr(L"Profil")) : board.profile_name;
        value = board.profile_value;
        caption = board.profile_caption;
        // A wide tile: this week's seven days as small bars in its top right corner.
        if (width >= dashboard::tile_width * 1.5f) {
            const float bar = 9, gap = 6, chart_h = 46, right = r.right - tile_padding, bottom = r.top + tile_padding + chart_h;
            for (size_t i = 0; i < 7; ++i) {
                const float x = right - (7 - static_cast<float>(i)) * (bar + gap) + gap;
                const float h = std::max(3.0f, chart_h * board.profile_week[i]);
                brush(i == 6 ? uiAccent(0.95f) : gray(1, board.profile_week[i] > 0 ? 0.42f : 0.16f));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, bottom - h, x + bar, bottom), 3, 3), solid_.Get());
            }
        }
        break;
    }
    }
    // One typography/geometry contract for built-ins, plugins and FPS. Main status
    // never changes colour, font size or vertical origin according to its source. The glyph
    // stays at the top; the text stands on the tile's foot (square tiles are taller than its block).
    const float foot = r.bottom - 160;
    text(title, left, foot + 64, inner, 24, friend_status_font_.Get(), gray(0.70f));
    // A sentence (why there is nothing to show) is too long for the big letters.
    const bool sentence = caption.empty() && textAdvance(value, tile_value_font_.Get()) > inner * 1.8f;
    if (sentence) paragraph(value, left, foot + 90, inner, toast_sub_font_.Get(), value_ink, 3);
    else text(value, left, foot + 89, inner, caption.empty() ? 62.0f : 32.0f, tile_value_font_.Get(), value_ink);
    if (!caption.empty()) text(caption, left, foot + 126, inner, 22, toast_sub_font_.Get(), gray(0.58f));
    editBadge();
}

// Wydajność: the processor's and graphics card's temperatures and the game's FPS in one widget. An icon
// shows only its glyph; a tile three lines; a long tile three columns and the frame-time curve.
void Renderer::drawPerformanceTile(const friends_layout::Rect& r, bool wide, bool focused) {
    const auto& board = context_->dashboard;
    const float left = r.left + tile_padding, inner = r.right - r.left - 2 * tile_padding;
    const auto& reading = context_->game_fps;
    const bool fps_ready = context_->fps_widget && reading.status == game_fps::Status::ready;
    struct Cell { const wchar_t* label; std::wstring value; bool hot; };
    const auto temperature = [&](const auto& celsius) {
        return Cell{nullptr, board.sensors.sampled && !celsius ? std::wstring(L"—") : sensors::format(celsius), celsius && *celsius >= hot_celsius};
    };
    auto cpu = temperature(board.sensors.cpu); cpu.label = L"CPU";
    auto gpu = temperature(board.sensors.gpu); gpu.label = L"GPU";
    Cell fps{L"FPS", fps_ready ? fpsNumber(reading.fps) : std::wstring(L"—"), false};
    const Cell cells[] = {cpu, gpu, fps};
    if (wide && fps_ready && context_->fps_graph)
        drawFrameGraph(left + 44, r.top + tile_padding, std::max(40.0f, inner - 44 - 22), 30, reading.graph);
    const float foot = r.bottom - 160;
    // A square tile holds three lines: its title stands higher, so FPS keeps clear of the foot.
    text(tr(L"Wydajność"), left, foot + (wide ? 64.0f : 46.0f), inner, 24, friend_status_font_.Get(), gray(0.70f));
    if (wide) {
        const float column = inner / 3;
        for (int i = 0; i < 3; ++i) {
            const float x = left + column * static_cast<float>(i);
            text(cells[i].label, x, foot + 92, column, 20, toast_sub_font_.Get(), gray(0.58f));
            text(cells[i].value, x, foot + 112, column, 32, tile_value_font_.Get(), cells[i].hot ? palette::danger() : gray(0.97f));
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            const float y = foot + 72 + 24.0f * static_cast<float>(i);
            textLine(cells[i].label, left, y + 9, 44, toast_sub_font_.Get(), gray(0.58f));
            textLine(cells[i].value, left + 44, y + 9, inner - 44, friend_status_font_.Get(), cells[i].hot ? palette::danger() : gray(0.97f));
        }
    }
    // A dot while any of its readings is kept on the game's screen (Wydajność's options pin them).
    const bool pinned = std::any_of(context_->hud_pins.begin(), context_->hud_pins.end(), [](const std::string& pin) { return pin == "cpu" || pin == "gpu" || pin == "fps"; });
    if (pinned) {
        brush(uiAccent(0.95f));
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.right - tile_padding - 5, r.top + tile_padding + 5), 5, 5), solid_.Get());
    }
    (void)focused;
}

// Bars like Glassy's visualizer: the launcher's own music when it plays, otherwise a lively stand-in while
// the system's session plays (Windows gives no level per session), flat while paused.
void Renderer::drawMediaWave(float x, float center_y, float height, bool playing, float alpha) {
    constexpr int bars = 8;
    constexpr float bar_w = 2.6f, bar_gap = 2.8f;
    for (int b = 0; b < bars; ++b) {
        float level = 0;
        if (playing) {
            const float t = elapsed_, fb = static_cast<float>(b);
            const float w1 = 0.5f + 0.5f * std::sin(t * 4.2f + fb * 0.85f);
            const float w2 = 0.5f + 0.5f * std::sin(t * 7.1f - fb * 1.35f + 1.1f);
            const float w3 = 0.5f + 0.5f * std::cos(t * 2.6f + fb * 0.45f);
            level = std::clamp(0.18f + 0.48f * w1 * w2 + 0.28f * w3, 0.12f, 0.96f);
        }
        const float h = playing ? 3.0f + level * (height - 3.0f) : 3.2f;
        const float bx = x + static_cast<float>(b) * (bar_w + bar_gap);
        const auto accent = uiAccent();
        brush(D2D1::ColorF(std::lerp(1.0f, accent.r, 0.35f), std::lerp(1.0f, accent.g, 0.35f), std::lerp(1.0f, accent.b, 0.35f),
                           alpha * (playing ? 0.55f + 0.45f * level : 0.4f)));
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(bx, center_y - h * 0.5f, bx + bar_w, center_y + h * 0.5f), bar_w * 0.5f, bar_w * 0.5f), solid_.Get());
    }
}

// Multimedia: what the system plays (SMTC on Windows, MPRIS on Linux). A plays or pauses, X skips; a long
// tile has its previous / play / next buttons (dashboard::Layout::mediaButton) for the mouse.
void Renderer::drawMediaTile(const friends_layout::Rect& r, bool wide, bool focused) {
    const auto& media = context_->dashboard.media;
    const float left = r.left + tile_padding, inner = r.right - r.left - 2 * tile_padding;
    const bool has_cover = media.active && context_->media_cover_slot >= 0;
    const bool playing = media.active && media.playing;
    if (has_cover) {
        const float side = 46.0f;
        drawMusicCoverRounded(context_->media_cover_slot, D2D1::RectF(left, r.top + tile_padding - 2.0f, left + side, r.top + tile_padding - 2.0f + side), 9.0f);
        if (playing) drawMediaWave(left + side + 18.0f, r.top + tile_padding + 21.0f, 18.0f, true, focused ? 1.0f : 0.85f);
    } else if (playing) {
        drawMediaWave(left + 44.0f, r.top + tile_padding + 15.0f, 20.0f, true, focused ? 1.0f : 0.85f);
    }
    if (wide && media.active) {
        for (int i = 0; i < 3; ++i) {
            const auto b = friends_layout::dashboard::Layout::mediaButton({r.left, r.top, r.right, r.bottom}, i);
            const float cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2;
            const bool enabled = i == 1 ? media.can_play_pause : i == 0 ? media.can_previous : media.can_next;
            brush(gray(1, i == 1 ? 0.16f : 0.08f));
            target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 17, 17), solid_.Get());
            const auto ink = gray(0.97f, enabled ? 1.0f : 0.35f);
            const wchar_t glyph = i == 0 ? 0xE892 : i == 2 ? 0xE893 : media.playing ? 0xE769 : 0xE768; // Previous, next, pause, play.
            desktopGlyph(glyph, cx, cy, 14, ink);
        }
    }
    const std::wstring title = media.active && !media.app_name.empty() ? media.app_name : std::wstring(tr(L"Multimedia"));
    const std::wstring value = !media.active ? std::wstring(tr(L"Nic nie gra")) : media.title.empty() ? std::wstring(media.playing ? tr(L"Odtwarzanie") : tr(L"Wstrzymano")) : media.title;
    const float foot = r.bottom - 160;
    text(title, left, foot + 64, inner, 24, friend_status_font_.Get(), gray(0.70f));
    text(value, left, foot + 89, inner, media.artist.empty() ? 56.0f : 32.0f, tile_value_font_.Get(), gray(0.97f));
    if (!media.artist.empty()) text(media.artist, left, foot + 126, inner, 22, toast_sub_font_.Get(), gray(0.58f));
}

void Renderer::drawFrameGraph(float x, float y, float width, float height, const std::vector<float>& frame_ms) {
    if (frame_ms.size() < 2) return;
    // A fixed scale from the typical frame (2.5x its median, in steps of 5 ms): a spike runs to the top and is
    // clipped there, instead of the whole curve shrinking each time one comes.
    std::vector<float> sorted;
    for (const float value : frame_ms) if (value > 0) sorted.push_back(value);
    if (sorted.empty()) return;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    const float median = sorted[sorted.size() / 2];
    const float top = std::clamp(std::ceil(median * 2.5f / 5.0f) * 5.0f, 20.0f, 100.0f);
    brush(gray(1, 0.06f));
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + width, y + height), 4, 4), solid_.Get());
    const float step = width / static_cast<float>(frame_ms.size() - 1);
    const auto point = [&](size_t i) {
        return D2D1::Point2F(x + step * static_cast<float>(i), y + height - height * std::min(frame_ms[i], top) / top);
    };
    for (size_t i = 1; i < frame_ms.size(); ++i) {
        if (frame_ms[i] <= 0 || frame_ms[i - 1] <= 0) continue;
        brush(std::max(frame_ms[i], frame_ms[i - 1]) > 33.3f ? palette::danger() : uiAccent(0.95f));
        target_->DrawLine(point(i - 1), point(i), solid_.Get(), 1.6f);
    }
}

bool Renderer::paintHud(const ViewContext& context) {
    PAINTSTRUCT ps{}; BeginPaint(hwnd_, &ps);
    bool painted = false;
    if (createTarget()) {
        updateViewport();
        context_ = &context;
        target_->BeginDraw();
        const float scale = std::clamp(context.hud_scale, 0.5f, 1.0f); // AppSettings::hud_size; 1 is the largest.
        target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale * scale, viewport_.scale * scale));
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target_->Clear(D2D1::ColorF(0, 0, 0, 0));
        struct Line { std::wstring label, value; bool hot = false; bool graph = false; std::string id;
                    bool graph_ready = false; std::wstring reserve; }; // graph: the slot is kept; reserve: the widest value, so nothing moves.
        std::vector<Line> lines;
        // A fixed order, whatever order they were switched on in.
        for (const char* id_text : {"fps", "cpu", "gpu", "ram", "vram"}) {
            const std::string id = id_text;
            if (std::find(context.hud_pins.begin(), context.hud_pins.end(), id) == context.hud_pins.end()) continue;
            if (id == "ram") {
                lines.push_back({L"RAM", sensors::formatMemory(context.dashboard.sensors.ram_used, context.dashboard.sensors.ram_total), false, false, id, false, L"88 / 88 GB"});
            } else if (id == "vram") {
                lines.push_back({L"VRAM", sensors::formatMemory(context.dashboard.sensors.vram_used, context.dashboard.sensors.vram_total), false, false, id, false, L"88 / 88 GB"});
            } else if (id == "fps" && context.fps_widget) {
                const auto& reading = context.game_fps;
                const bool ready = reading.status == game_fps::Status::ready;
                Line line{L"FPS", ready ? fpsNumber(reading.fps) : std::wstring(L"-")};
                if (ready && context.fps_low && reading.low > 0) line.value += L"   1% " + fpsNumber(reading.low);
                const bool graph_here = context.fps_graph && !context.fps_frametime;
                line.graph = graph_here; // The curve appears a few seconds into the game: its place is there from the start.
                line.graph_ready = graph_here && ready;
                line.reserve = context.fps_low ? L"888   1% 888" : L"888";
                line.id = id;
                lines.push_back(std::move(line));
                if (context.fps_frametime) {
                    const double ms = reading.frametime_ms > 0 ? reading.frametime_ms : (reading.fps > 0 ? 1000.0 / reading.fps : 0.0);
                    std::wstring ft_val = ready && ms > 0 ? frametimeNumber(ms) + L" ms" : std::wstring(L"-");
                    if (ready && context.fps_frametime_spike && reading.frametime_max_ms > 0)
                        ft_val += L"   max " + frametimeNumber(reading.frametime_max_ms);
                    const bool hitch = ready && std::max(ms, context.fps_frametime_spike ? reading.frametime_max_ms : 0.0) > 33.3;
                    lines.push_back({L"FT", std::move(ft_val), hitch, context.fps_graph, "ft",
                                     context.fps_graph && ready,
                                     context.fps_frametime_spike ? L"88.8 ms   max 88.8" : L"88.8 ms"});
                }
            } else if (id == "cpu" || id == "gpu") {
                const auto celsius = id == "cpu" ? context.dashboard.sensors.cpu : context.dashboard.sensors.gpu;
                lines.push_back({id == "cpu" ? L"CPU" : L"GPU", sensors::format(celsius), celsius && *celsius >= hot_celsius, false, id, false, L"888 °C"});
            }
        }
        if (!lines.empty() || !context.hud_badges.empty()) {
            const float x = 24 / scale, y = 24 / scale;
            // Chips like the button prompts: a light pill with the label (LIMIT 60, SMOOTH).
            const auto chipWidth = [&](const std::wstring& badge) { return textAdvance(badge, friend_section_font_.Get()) + 18; };
            const auto drawChip = [&](const std::wstring& badge, float left, float center, float width) {
                drawKeyCap(D2D1::RectF(left, center - 11.5f, left + width, center + 11.5f), 1.0f);
                textLine(badge, left, center, width, friend_section_font_.Get(), keyCapInk(1.0f), DWRITE_TEXT_ALIGNMENT_CENTER);
            };
            const auto labelInk = [&](const Line& line) -> D2D1_COLOR_F {
                if (!context.hud_label_colors) return gray(0.70f);
                if (line.id == "fps") return D2D1::ColorF(0.46f, 0.88f, 0.56f);
                if (line.id == "ft") return D2D1::ColorF(0.38f, 0.86f, 0.88f);
                if (line.id == "cpu") return D2D1::ColorF(0.46f, 0.71f, 1.0f);
                if (line.id == "gpu") return D2D1::ColorF(0.74f, 0.58f, 1.0f);
                if (line.id == "ram") return D2D1::ColorF(1.0f, 0.75f, 0.38f);
                return D2D1::ColorF(1.0f, 0.56f, 0.76f);
            };
            if (context.hud_layout == 1) {
                // A strip: one line, the items apart by a wide gap, the chips last.
                constexpr float pad = 14, row = 30, gap = 24, label_gap = 8, graph_width = 120, graph_height = 24, chip_gap = 8;
                struct Cell { float label, value; };
                std::vector<Cell> cells;
                float width = 2 * pad;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const auto& line = lines[i];
                    cells.push_back({textAdvance(line.label, friend_status_font_.Get()) + 6, std::max(textAdvance(line.value, friend_status_font_.Get()), textAdvance(line.reserve, friend_status_font_.Get())) + 6});
                    width += cells.back().label + label_gap + cells.back().value + (line.graph ? 10 + graph_width : 0) + (i ? gap : 0);
                }
                for (size_t i = 0; i < context.hud_badges.size(); ++i)
                    width += chipWidth(context.hud_badges[i]) + (i || !lines.empty() ? (i ? chip_gap : gap) : 0);
                brush(D2D1::ColorF(0.04f, 0.045f, 0.05f, 0.62f));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + width, y + row + 14), 12, 12), solid_.Get());
                const float center = y + (row + 14) * 0.5f;
                float left = x + pad;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const auto& line = lines[i];
                    if (i) left += gap;
                    textLine(line.label, left, center, cells[i].label, friend_status_font_.Get(), labelInk(line)); // Cap-centred on the strip's line, like the chips.
                    left += cells[i].label + label_gap;
                    textLine(line.value, left, center, cells[i].value, friend_status_font_.Get(), line.hot ? palette::danger() : gray(0.97f));
                    left += cells[i].value;
                    if (line.graph) { left += 10; if (line.graph_ready) drawFrameGraph(left, center - graph_height * 0.5f, graph_width, graph_height, context.game_fps.graph); left += graph_width; }
                }
                for (size_t i = 0; i < context.hud_badges.size(); ++i) {
                    if (i || !lines.empty()) left += i ? chip_gap : gap;
                    const float chip = chipWidth(context.hud_badges[i]);
                    drawChip(context.hud_badges[i], left, center, chip);
                    left += chip;
                }
            } else {
                constexpr float row = 34, pad = 12;
                float width = 250;
                for (const auto& line : lines) {
                    const float needed = 2 * pad + 66 + std::max(textAdvance(line.value, friend_status_font_.Get()),
                                                                 textAdvance(line.reserve, friend_status_font_.Get())) + 8;
                    width = std::max(width, needed);
                }
                constexpr float graph_height = 44, chip_row = 34;
                float height = static_cast<float>(lines.size()) * row + 2 * pad;
                for (const auto& line : lines) if (line.graph) height += graph_height + 6;
                if (!context.hud_badges.empty()) height += chip_row - (lines.empty() ? 0.0f : 4.0f);
                brush(D2D1::ColorF(0.04f, 0.045f, 0.05f, 0.62f));
                target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x, y, x + width, y + height), 12, 12), solid_.Get());
                float top = y + pad;
                for (const auto& line : lines) {
                    text(line.label, x + pad + 2, top, 64, row, friend_status_font_.Get(), labelInk(line));
                    text(line.value, x + pad + 66, top, width - 2 * pad - 66, row, friend_status_font_.Get(),
                         line.hot ? palette::danger() : gray(0.97f));
                    top += row;
                    if (line.graph) { if (line.graph_ready) drawFrameGraph(x + pad, top + 2, width - 2 * pad, graph_height, context.game_fps.graph); top += graph_height + 6; }
                }
                float chip_x = x + pad;
                const float chip_cy = top + (lines.empty() ? 0.0f : -4.0f) + chip_row * 0.5f;
                for (const auto& badge : context.hud_badges) {
                    const float chip_width = chipWidth(badge);
                    if (chip_x + chip_width > x + width - pad) break;
                    drawChip(badge, chip_x, chip_cy, chip_width);
                    chip_x += chip_width + 8;
                }
            }
        }
        const auto result = target_->EndDraw();
        context_ = nullptr;
        if (SUCCEEDED(result)) painted = layered_surface_.present(hwnd_);
        else discardTarget();
    }
    EndPaint(hwnd_, &ps);
    return painted;
}

// Up to five online friends as overlapping circles, right-aligned; the first sits on top.
void Renderer::drawTileAvatars(float right, float center_y) {
    if (!context_->friends) return;
    std::vector<const FriendInfo*> shown;
    for (const auto& person : context_->friends->friends)
        if (online(person) && shown.size() < 5) shown.push_back(&person);
    if (shown.empty()) return;
    constexpr float diameter = 28, step = 20, radius = diameter / 2;
    const float first = right - diameter - step * static_cast<float>(shown.size() - 1) + radius;
    for (size_t i = shown.size(); i-- > 0;) {
        const auto center = D2D1::Point2F(first + step * static_cast<float>(i), center_y);
        brush(D2D1::ColorF(0.075f, 0.08f, 0.09f)); // Cut-out ring between overlapping faces.
        target_->FillEllipse(D2D1::Ellipse(center, radius + 2.2f, radius + 2.2f), solid_.Get());
        const auto found = avatars_.find(shown[i]->id);
        if (found != avatars_.end() && found->second.bitmap && found->second.brush) {
            const auto size = found->second.bitmap->GetSize();
            auto* face = found->second.brush.Get();
            face->SetTransform(D2D1::Matrix3x2F::Scale(diameter / size.width, diameter / size.height) *
                               D2D1::Matrix3x2F::Translation(center.x - radius, center.y - radius));
            face->SetOpacity(reveal(found->second));
            target_->FillEllipse(D2D1::Ellipse(center, radius, radius), face);
        } else {
            brush(gray(0.2f));
            target_->FillEllipse(D2D1::Ellipse(center, radius, radius), solid_.Get());
        }
    }
}

// 30x30 line glyphs in the quick bar's style: friends, chat bubble, processor, graphics card.
void Renderer::drawDashboardGlyph(int tile, float x, float y, D2D1_COLOR_F ink) {
    if (context_->fps_widget && tile == dashboard::tile_count + static_cast<int>(context_->plugin_widgets.size())) {
        // A frame-time graph in the same 30x30 line-glyph box as the other built-ins.
        line(x + 2, y + 26, x + 28, y + 26, ink, 2);
        line(x + 2, y + 26, x + 2, y + 3, ink, 2);
        line(x + 5, y + 20, x + 11, y + 13, ink, 2.2f);
        line(x + 11, y + 13, x + 17, y + 18, ink, 2.2f);
        line(x + 17, y + 18, x + 27, y + 6, ink, 2.2f);
        return;
    }
    if (tile >= dashboard::tile_count) {
        const auto& widget = context_->plugin_widgets[tile - dashboard::tile_count];
        if (widget.icon) {
            auto& image = widget_icons_[widget.plugin];
            if (image.pixels != widget.icon) {
                image = {}; image.hero = true; image.short_edge = 128; image.pixels = widget.icon;
                createBitmap(image);
            }
            if (image.bitmap && image.brush) {
                const auto size = image.bitmap->GetSize();
                const float scale = 36 / std::min(size.width, size.height);
                image.brush->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                    D2D1::Matrix3x2F::Translation(x + 15 - size.width * scale / 2, y + 15 - size.height * scale / 2));
                image.brush->SetOpacity(ink.a);
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 15, y + 15), 18, 18), image.brush.Get());
                return;
            }
        }
        const auto monogram = widget.icon_text.empty() ? widget.title.substr(0, 1) : widget.icon_text;
        brush(gray(1, 0.08f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 15, y + 15), 19, 19), solid_.Get());
        textLine(monogram, x - 4, y + 15, 38, friend_status_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    constexpr float stroke = 2.2f;
    const auto path = [&](auto&& build) {
        ComPtr<ID2D1PathGeometry> geometry;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory_->CreatePathGeometry(geometry.GetAddressOf())) || FAILED(geometry->Open(sink.GetAddressOf()))) return;
        build(sink.Get());
        if (SUCCEEDED(sink->Close())) { brush(ink); target_->DrawGeometry(geometry.Get(), solid_.Get(), stroke); }
    };
    const auto arc = [](ID2D1GeometrySink* sink, D2D1_POINT_2F to, float rx, float ry) {
        sink->AddArc(D2D1::ArcSegment(to, D2D1::SizeF(rx, ry), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    };
    brush(ink);
    switch (static_cast<dashboard::Tile>(tile)) {
    case dashboard::Tile::game: desktopGlyph(0xE768, x + 15, y + 15, 28, ink); break;
    case dashboard::Tile::capture: desktopGlyph(0xE722, x + 15, y + 15, 28, ink); break;
    case dashboard::Tile::clip: desktopGlyph(0xE7C8, x + 15, y + 15, 28, ink); break;
    case dashboard::Tile::steam:
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 11, y + 10), 5, 5), solid_.Get(), stroke);
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 22.5f, y + 8.5f), 4, 4), solid_.Get(), stroke);
        path([&](ID2D1GeometrySink* sink) { // Front shoulders.
            sink->BeginFigure(D2D1::Point2F(x + 1.5f, y + 28), D2D1_FIGURE_BEGIN_HOLLOW);
            arc(sink, D2D1::Point2F(x + 20.5f, y + 28), 9.5f, 9);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        });
        path([&](ID2D1GeometrySink* sink) { // The friend behind, peeking out on the right.
            sink->BeginFigure(D2D1::Point2F(x + 22.5f, y + 16.5f), D2D1_FIGURE_BEGIN_HOLLOW);
            arc(sink, D2D1::Point2F(x + 30, y + 24), 7.5f, 7.5f);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        });
        break;
    case dashboard::Tile::discord: {
        // Discord's own mark (Clyde), from its 127 x 96 logo drawn in a 30 px box: the eyes are holes.
        const float s = 30.0f / 127.14f, ox = x, oy = y + (30.0f - 96.36f * s) / 2;
        const auto p = [&](float px, float py) { return D2D1::Point2F(ox + px * s, oy + py * s); };
        ComPtr<ID2D1PathGeometry> geometry;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory_->CreatePathGeometry(geometry.GetAddressOf())) || FAILED(geometry->Open(sink.GetAddressOf()))) break;
        sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
        const auto curve = [&](float x1, float y1, float x2, float y2, float x3, float y3) { sink->AddBezier(D2D1::BezierSegment(p(x1, y1), p(x2, y2), p(x3, y3))); };
        sink->BeginFigure(p(19.4f, 8.1f), D2D1_FIGURE_BEGIN_FILLED);
        curve(27.0f, 4.5f, 36.0f, 1.5f, 45.6f, 0.0f);
        sink->AddLine(p(49.0f, 6.8f));
        curve(58.5f, 5.4f, 68.6f, 5.4f, 78.1f, 6.8f);
        sink->AddLine(p(81.5f, 0.0f));
        curve(91.0f, 1.5f, 100.0f, 4.5f, 107.7f, 8.1f);
        curve(122.0f, 29.0f, 129.0f, 53.0f, 126.6f, 80.2f);
        curve(117.0f, 87.3f, 106.0f, 92.7f, 94.4f, 96.4f);
        sink->AddLine(p(87.5f, 85.3f));
        curve(91.3f, 83.9f, 94.9f, 82.1f, 98.4f, 80.1f);
        sink->AddLine(p(95.7f, 78.1f));
        curve(75.5f, 87.6f, 51.6f, 87.6f, 31.4f, 78.1f);
        sink->AddLine(p(28.8f, 80.1f));
        curve(32.2f, 82.1f, 35.9f, 83.9f, 39.6f, 85.3f);
        sink->AddLine(p(32.7f, 96.4f));
        curve(21.1f, 92.7f, 10.1f, 87.3f, 0.5f, 80.2f);
        curve(-1.7f, 56.6f, 2.8f, 32.7f, 19.4f, 8.1f);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        for (const float eye : {42.4f, 84.7f}) { // Each eye: an ellipse of four quarter curves.
            constexpr float rx = 11.4f, ry = 12.7f, k = 0.5523f, cy = 53.0f;
            sink->BeginFigure(p(eye + rx, cy), D2D1_FIGURE_BEGIN_FILLED);
            curve(eye + rx, cy + ry * k, eye + rx * k, cy + ry, eye, cy + ry);
            curve(eye - rx * k, cy + ry, eye - rx, cy + ry * k, eye - rx, cy);
            curve(eye - rx, cy - ry * k, eye - rx * k, cy - ry, eye, cy - ry);
            curve(eye + rx * k, cy - ry, eye + rx, cy - ry * k, eye + rx, cy);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        if (SUCCEEDED(sink->Close())) {
            brush(ink); // White, as the other glyphs.
            target_->FillGeometry(geometry.Get(), solid_.Get());
        }
        break;
    }
    case dashboard::Tile::media: { // A pair of quavers.
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 8, y + 23), 4.6f, 3.8f), solid_.Get());
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 23, y + 20), 4.6f, 3.8f), solid_.Get());
        line(x + 12.3f, y + 23, x + 12.3f, y + 5, ink, stroke);
        line(x + 27.3f, y + 20, x + 27.3f, y + 2, ink, stroke);
        line(x + 12.3f, y + 5.5f, x + 27.3f, y + 2.5f, ink, 3.2f);
        if (context_->dashboard.media.playing) { brush(uiAccent(ink.a)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 29, y + 29), 3.5f, 3.5f), solid_.Get()); }
        break;
    }
    case dashboard::Tile::downloads: {
        line(x + 15, y + 3, x + 15, y + 19, ink, stroke);
        line(x + 8, y + 12, x + 15, y + 19, ink, stroke);
        line(x + 22, y + 12, x + 15, y + 19, ink, stroke);
        line(x + 4, y + 21, x + 4, y + 27, ink, stroke);
        line(x + 4, y + 27, x + 26, y + 27, ink, stroke);
        line(x + 26, y + 27, x + 26, y + 21, ink, stroke);
        if (const int moving = context_->dashboard.downloads_moving) {
            brush(uiAccent(ink.a)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 29, y + 3), 7.5f, 7.5f), solid_.Get());
            textLine(std::to_wstring(std::min(moving, 9)), x + 22, y + 3, 14, friend_section_font_.Get(), gray(0.05f, ink.a), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        break;
    }
    case dashboard::Tile::controllers:
        drawControllerIcon(x - 1, y + 2, 32, ink);
        if (const size_t count = context_->dashboard.controllers.size(); count > 1) {
            brush(uiAccent(ink.a)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 29, y + 3), 7.5f, 7.5f), solid_.Get());
            textLine(std::to_wstring(std::min<size_t>(count, 9)), x + 22, y + 3, 14, friend_section_font_.Get(), gray(0.05f, ink.a), DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        break;
    case dashboard::Tile::audio: {
        path([&](ID2D1GeometrySink* sink) { // The speaker.
            sink->BeginFigure(D2D1::Point2F(x + 3, y + 11), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(x + 9, y + 11));
            sink->AddLine(D2D1::Point2F(x + 16, y + 4));
            sink->AddLine(D2D1::Point2F(x + 16, y + 26));
            sink->AddLine(D2D1::Point2F(x + 9, y + 19));
            sink->AddLine(D2D1::Point2F(x + 3, y + 19));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        if (context_->dashboard.muted) {
            line(x + 20, y + 10, x + 28, y + 20, ink, stroke);
            line(x + 28, y + 10, x + 20, y + 20, ink, stroke);
        } else {
            path([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(D2D1::Point2F(x + 20, y + 10), D2D1_FIGURE_BEGIN_HOLLOW);
                arc(sink, D2D1::Point2F(x + 20, y + 20), 6, 5.5f);
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
            path([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(D2D1::Point2F(x + 23, y + 5), D2D1_FIGURE_BEGIN_HOLLOW);
                arc(sink, D2D1::Point2F(x + 23, y + 25), 11, 10.5f);
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
        }
        break;
    }
    case dashboard::Tile::battery: { // The battery as full as it is; without one, a plug.
        const auto& battery = context_->dashboard.battery;
        if (battery) { drawBatteryGlyph(x, y + 15, 28, *battery, ink); break; }
        line(x + 11, y + 2, x + 11, y + 9, ink, stroke);
        line(x + 19, y + 2, x + 19, y + 9, ink, stroke);
        path([&](ID2D1GeometrySink* sink) {
            sink->BeginFigure(D2D1::Point2F(x + 6, y + 9), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(x + 24, y + 9));
            sink->AddLine(D2D1::Point2F(x + 24, y + 13));
            arc(sink, D2D1::Point2F(x + 6, y + 13), 9, 9);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        line(x + 15, y + 22, x + 15, y + 28, ink, stroke);
        break;
    }
    case dashboard::Tile::network: {
        const auto& board = context_->dashboard;
        drawSignalGlyph(x + 15, y + 26, 24, board.wifi_on ? board.wifi_signal.value_or(0) : -1, ink);
        break;
    }
    case dashboard::Tile::cpu:
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x + 7, y + 7, x + 23, y + 23), 3, 3), solid_.Get(), stroke);
        target_->FillRoundedRectangle(corners::rect(D2D1::RectF(x + 11.5f, y + 11.5f, x + 18.5f, y + 18.5f), 1.5f, 1.5f), solid_.Get());
        for (const float pin : {11.0f, 15.0f, 19.0f}) {
            line(x + pin, y + 2, x + pin, y + 7, ink, 2);
            line(x + pin, y + 23, x + pin, y + 28, ink, 2);
            line(x + 2, y + pin, x + 7, y + pin, ink, 2);
            line(x + 23, y + pin, x + 28, y + pin, ink, 2);
        }
        break;
    case dashboard::Tile::profile: {
        // The player: a round badge with their initials (cached text layout, no per-frame allocation).
        const auto& board = context_->dashboard;
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 15, y + 15), 14, 14), solid_.Get(), stroke);
        const auto initials = board.profile_initials.empty() ? std::wstring(L"?") : board.profile_initials;
        textLine(initials, x, y + 15, 30, friend_status_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        break;
    }
    case dashboard::Tile::gpu:
        target_->DrawRoundedRectangle(corners::rect(D2D1::RectF(x + 1, y + 6, x + 29, y + 22), 3, 3), solid_.Get(), stroke);
        target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 10, y + 14), 4.5f, 4.5f), solid_.Get(), 1.9f);
        target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 10, y + 14), 1.4f, 1.4f), solid_.Get());
        for (const float vent : {10.5f, 14.0f, 17.5f}) line(x + 18, y + vent, x + 25, y + vent, ink, 1.9f);
        line(x + 6, y + 22, x + 6, y + 27, ink, 2); // Edge connector.
        line(x + 6, y + 27, x + 19, y + 27, ink, 2);
        line(x + 19, y + 27, x + 19, y + 22, ink, 2);
        break;
    }
}
