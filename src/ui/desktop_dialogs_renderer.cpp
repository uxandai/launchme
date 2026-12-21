// Desktop mode's dialogs over its pages (src/ui/desktop_sheet.hpp): Kolekcje (and Wersje), Dodaj /
// Edytuj grę and Zidentyfikuj grę as compact desktop dialogs. Their state and keys are Tryb TV's
// (library_manager_view.hpp, custom_game_view.hpp, identify_view.hpp); drawn in desktop DIPs, every
// control recording the area that answers for it (Renderer::desktopModalHotspots).
#include "renderer.hpp"
#include "library_manager_icons.hpp"
#include "../library/versions.hpp"
#include "renderer_internal.hpp"
#include "desktop_theme.hpp"
#include "exit_prompt.hpp"
#include "bulk_covers_view.hpp"
#include "update_view.hpp"
#include "../store/epic_account.hpp"
#include "../store/amazon.hpp"
#include "../store/xbox_account.hpp"

#include <algorithm>
#include <array>
#include <cmath>

using namespace desktop_ui;
using Kind = desktop_ui::SheetHit::Kind;

namespace {
using palette::gray;
D2D1_COLOR_F rgb(float r, float g, float b, float a = 1) { return D2D1::ColorF(r, g, b, a); }
float middle(Rect r) { return (r.top + r.bottom) * 0.5f; }
Rect inflate(Rect r, float by) { return {r.left - by, r.top - by, r.right + by, r.bottom + by}; }
const D2D1_COLOR_F& dialog_bg = desktop_theme::current().card;
bool caretOn() { return (GetTickCount64() / 530) % 2 == 0; }
}

bool Renderer::desktopDialogs() const {
    return context_ && context_->desktop_window && (context_->desktop || context_->desktop_sheet || context_->desktop_embed);
}

// The dim, the panel centred in the window, its title and close button (and Back on inner pages).
Rect Renderer::desktopDialogFrame(const Viewport& view, float width, float height, const std::wstring& title, bool back,
                                  std::optional<DialogMotion>* motion) {
    desktop_modal_hotspots_.clear(); // Only the topmost dialog answers the pointer.
    // Dimmed clearly, as the window's sheets and Tryb TV's dialogs: the window behind stays recognisable,
    // the lighter panel stands out (desktop_theme::dialog_dim, Edytuj metadane's too).
    const float dim = motion ? std::clamp(dialog_motion_, 0.0f, 1.0f) : 1.0f; // With a motion the dim fades with it.
    brush(rgb(0.01f, 0.012f, 0.016f, desktop_theme::dialog_dim * dim));
    target_->FillRectangle(D2D1::RectF(0, 0, view.width, view.height), solid_.Get());
    width = std::min(width, view.width - 48);
    height = std::min(height, view.height - 48);
    const float left = std::round((view.width - width) * 0.5f), top = std::round((view.height - height) * 0.5f);
    const Rect p{left, top, left + width, top + height};
    if (motion) motion->emplace(*this, p); // Its entrance and exit, from the sheet on (the dim fades above).
    desktopShadow(p, 14, 1.4f);
    desktopGlassPanel(p, 14, dialog_bg, 22.0f, 1.0f);
    desktopModalHot({Kind::dialog}, p);
    const auto& hover = context_->desktop_dialog_hover;
    float title_left = p.left + 22;
    if (back) {
        const Rect b{p.left + 12, p.top + 10, p.left + 48, p.top + 46};
        const float bhv = smoothHover(0xD700, hover.kind == Kind::back);
        if (bhv > 0.005f) desktopFill(b, 8, gray(1, 0.085f * bhv));
        desktopGlyph(0xE72B, (b.left + b.right) * 0.5f, middle(b), 14, gray(0.80f + 0.18f * bhv));
        desktopModalHot({Kind::back}, b);
        title_left = b.right + 8;
    }
    textLine(title, title_left, p.top + 28, p.right - title_left - 60, desktop_title_font_.Get(), palette::text());
    const Rect c{p.right - 48, p.top + 10, p.right - 12, p.top + 46};
    const float chv = smoothHover(0xD701, hover.kind == Kind::close);
    if (chv > 0.005f) desktopFill(c, 8, gray(1, 0.085f * chv));
    desktopGlyph(glyph::close, (c.left + c.right) * 0.5f, middle(c), 12, gray(0.72f + 0.26f * chv));
    desktopModalHot({Kind::close}, c);
    brush(gray(1, 0.06f));
    target_->FillRectangle(D2D1::RectF(p.left + 1, p.top + sheet_header - 1, p.right - 1, p.top + sheet_header), solid_.Get());
    return p;
}

// A one-line text field: its text (or placeholder), the selection and the caret.
size_t Renderer::desktopCaretAt(const std::wstring& value, float x, bool title_font) {
    auto* format = title_font ? desktop_title_font_.Get() : desktop_font_.Get();
    if (x <= 0 || value.empty()) return 0;
    float previous = 0;
    for (size_t i = 1; i <= value.size(); ++i) {
        const float at = textAdvance(value.substr(0, i), format);
        if (x < (previous + at) * 0.5f) return i - 1;
        previous = at;
    }
    return value.size();
}

void Renderer::desktopSelection(const std::wstring& value, float left, float cy, float width, IDWriteTextFormat* format) {
    const size_t begin = context_ ? context_->desktop_text_begin : 0, end = context_ ? context_->desktop_text_end : 0;
    if (begin >= end || end > value.size()) return;
    const float from = textAdvance(value.substr(0, begin), format), to = textAdvance(value.substr(0, end), format);
    const float x0 = left + std::min(from, width), x1 = left + std::min(to, width);
    if (x1 > x0) desktopFill({x0 - 1, cy - 11, x1 + 1, cy + 11}, 3, uiAccent(0.35f));
}

void Renderer::desktopTextField(Rect f, const std::wstring& value, const std::wstring& placeholder, size_t caret, bool focused, bool selected, float hover) {
    desktopFill(f, 8, gray(0, 0.22f));
    if (focused) desktopStroke(inflate(f, 1), 9, uiAccent(0.9f), 1.5f);
    else desktopStroke(f, 8, gray(1, 0.1f + 0.08f * hover));
    const auto m = typeMetrics(desktop_font_.Get());
    const float left = f.left + 12, width = f.right - f.left - 24;
    if (value.empty()) {
        textLine(placeholder, left, middle(f), width, desktop_font_.Get(), palette::muted(0.8f));
        if (focused && caretOn()) text(L"│", left - 1, middle(f) - m.line * 0.5f, 8, m.line, desktop_font_.Get(), palette::text());
        return;
    }
    if (focused && selected) {
        const float w = std::min(textAdvance(value, desktop_font_.Get()), width);
        desktopFill({left - 2, middle(f) - 11, left + w + 2, middle(f) + 11}, 3, uiAccent(0.35f));
    } else if (focused) desktopSelection(value, left, middle(f), width, desktop_font_.Get());
    fieldText(value, std::min(caret, value.size()), focused && !selected && caretOn(), left, middle(f) - m.line * 0.5f, width, m.line,
              desktop_font_.Get(), palette::text());
}

// ---- Kolekcje / Wersje ---------------------------------------------------------------------------

void Renderer::drawDesktopCollectionsDialog() {
    using library_manager_ui::Page;
    const auto& ui = *context_->library_manager;
    const auto& hover = context_->desktop_dialog_hover;
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    const bool versions = ui.page == Page::versions, field = ui.textField();
    const int count = versions ? static_cast<int>(ui.versions.size()) : static_cast<int>(ui.rows.size());
    const float line_h = versions ? 50.0f : 58.0f, card_h = ui.launch_version ? 92.0f : 74.0f; // Graj / Zainstaluj: its own line.
    const float chrome = sheet_header + 24 + (field ? 52.0f : 0.0f) + (ui.error.empty() ? 0.0f : 28.0f);
    const float most = std::min(660.0f, view.height - 80);
    const int capacity = std::max(2, static_cast<int>((most - chrome) / (versions ? card_h + 10 : line_h)));
    const int needed = versions ? (count + 1) / 2 : count;
    const int shown = std::clamp(needed, 1, capacity);
    const float height = chrome + static_cast<float>(shown) * (versions ? card_h + 10 : line_h);
    const auto p = desktopDialogFrame(view, versions ? 640.0f : 600.0f, height, ui.title, ui.page != Page::collections);
    float y = p.top + sheet_header + 14;
    if (field) {
        const Rect f{p.left + 20, y, p.right - 20, y + 40};
        desktopTextField(f, ui.input, ui.placeholder(), ui.input.size(), ui.focus == -2, ui.selected,
                         hover.kind == Kind::field ? 1.0f : 0.0f);
        desktopModalHot({Kind::field, -2}, f);
        y += 52;
    }
    if (versions) {
        // The game's copies as cards, two per row (the pick is always remembered).
        int first = std::clamp(ui.scroll, 0, std::max(0, count - capacity * 2));
        if (ui.focus >= 0 && ui.focus < count) {
            if (ui.focus < first) first = ui.focus - ui.focus % 2;
            if (ui.focus >= first + capacity * 2) first = ui.focus - ui.focus % 2 - (capacity - 1) * 2;
        }
        const float w = (p.right - p.left - 40 - 12) * 0.5f;
        for (int i = first; i < std::min(count, first + capacity * 2); ++i) {
            const auto& game = ui.versions[static_cast<size_t>(i)];
            const float x = p.left + 20 + static_cast<float>((i - first) % 2) * (w + 12);
            const float top = y + static_cast<float>((i - first) / 2) * (card_h + 10);
            const Rect r{x, top, x + w, top + card_h};
            const bool focused = ui.focus == i, over = hover == SheetHit{Kind::row, i};
            desktopFill(r, 10, gray(1, focused ? 0.085f : over ? 0.06f : 0.035f));
            desktopStroke(r, 10, focused ? uiAccent(0.8f) : gray(1, 0.07f), focused ? 1.5f : 1.0f);
            const auto platform = versions::emulatedCopy(game) ? effectiveConsolePlatform(game) :
                                  hasDisplayPlatform(game) ? game.display_platform : sourceName(game.source);
            if (hasPlatformMark(platform)) { // Its logo, as Tryb TV's picker shows it.
                drawPlatformMark(platform, r.left + 16, r.top + 28, 22, std::min(160.0f, r.right - r.left - 32), 1.0f, desktop_strong_font_.Get());
            } else {
                std::wstring name = platform;
                if (!game.platform.empty() && game.platform != name) name += L"  ·  " + game.platform;
                textLine(name, r.left + 16, r.top + 30, r.right - r.left - 32, desktop_strong_font_.Get(), palette::text());
            }
            textLine(game.name, r.left + 16, r.top + 52, r.right - r.left - 32, desktop_small_font_.Get(), palette::muted());
            if (ui.launch_version) // Graj / Zainstaluj only when the pick starts the game; Zmień wersję only switches the tile.
                textLine(game.installed ? std::wstring(tr(L"Graj")) : primaryActionLabel(game), r.left + 16, r.bottom - 18, r.right - r.left - 32,
                         desktop_small_font_.Get(), uiAccent(0.9f));
            desktopModalHot({Kind::row, i}, r);
        }
    } else {
        // Rows; the focused one (keys, pad or the last click) keeps its fill.
        int first = std::clamp(ui.scroll, 0, std::max(0, count - capacity));
        if (ui.focus >= 0 && ui.focus < count) {
            if (ui.focus < first) first = ui.focus;
            if (ui.focus >= first + capacity) first = ui.focus - capacity + 1;
        }
        for (int i = first; i < std::min(count, first + capacity); ++i) {
            const auto& row = ui.rows[static_cast<size_t>(i)];
            const float top = y + static_cast<float>(i - first) * line_h;
            const Rect r{p.left + 12, top, p.right - 12, top + line_h - 4};
            const bool focused = ui.focus == i, over = hover == SheetHit{Kind::row, i};
            const bool confirming = focused && ui.confirm;
            if (confirming) desktopFill(r, 8, rgb(0.86f, 0.26f, 0.22f, 0.16f));
            else if (focused || over) desktopFill(r, 8, gray(1, focused ? 0.075f : 0.045f));
            float right = r.right - 12, left = r.left + 14;
            if (const auto icon = library_manager_ui::rowIcon(ui.page, row)) {
                desktopGlyph(icon, left + 10, middle(r), 16, row.key == "@delete" ? palette::danger() : gray(0.85f));
                left += 36;
            }
            if (ui.page == Page::collections && row.key != "@new") {
                desktopGlyph(glyph::chevron_right, right - 12, middle(r), 12, palette::muted());
                right -= 32;
            }
            if (row.toggle) {
                const float cx = r.right - 22, cy = middle(r);
                if (row.radio) {
                    brush(row.checked ? uiAccent() : gray(1, 0.35f));
                    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 9, 9), solid_.Get(), 1.5f);
                    if (row.checked) target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 5, 5), solid_.Get());
                } else {
                    const Rect box{cx - 9, cy - 9, cx + 9, cy + 9};
                    desktopFill(box, 4, row.checked ? uiAccent() : gray(1, 0.05f));
                    if (!row.checked) desktopStroke(box, 4, gray(1, 0.3f));
                    else {
                        const auto a = uiAccent();
                        desktopGlyph(glyph::check, cx, cy, 10, 0.2126f * a.r + 0.7152f * a.g + 0.0722f * a.b > 0.6f ? gray(0.06f) : gray(0.98f));
                    }
                }
                right = cx - 22;
            }
            const auto ink = confirming || row.key == "@delete" ? palette::danger() : palette::text();
            if (row.subtitle.empty()) textLine(row.title, left, middle(r), right - left, desktop_strong_font_.Get(), ink);
            else {
                textLine(row.title, left, r.top + 18, right - left, desktop_strong_font_.Get(), ink);
                textLine(row.subtitle, left, r.top + 39, right - left, desktop_font_.Get(), palette::muted());
            }
            desktopModalHot({Kind::row, i}, r);
        }
        if (count > capacity) {
            const float track = static_cast<float>(capacity) * line_h - 8, length = std::max(24.0f, track * static_cast<float>(capacity) / static_cast<float>(count));
            const float top = y + (track - length) * static_cast<float>(first) / static_cast<float>(count - capacity);
            desktopFill({p.right - 7, top, p.right - 4, top + length}, 1.5f, gray(1, 0.22f));
        }
        if (ui.page == Page::excluded && ui.rows.empty())
            textLine(ui.input.empty() ? tr(L"Brak wykluczonych gier") : tr(L"Brak wyników"), p.left + 24, y + 22, p.right - p.left - 48,
                     desktop_body_font_.Get(), palette::muted());
        if (ui.page == Page::merge && ui.rows.empty())
            textLine(ui.input.empty() ? tr(L"Brak gier o podobnym tytule: wpisz nazwę") : tr(L"Brak wyników"), p.left + 24, y + 22, p.right - p.left - 48,
                     desktop_body_font_.Get(), palette::muted());
    }
    if (!ui.error.empty()) textLine(ui.error, p.left + 22, p.bottom - 20, p.right - p.left - 44, desktop_small_font_.Get(), palette::danger());
    desktop_modal_ = DialogKind::collections;
    target_->SetTransform(saved);
}

// ---- Dodaj / Edytuj grę --------------------------------------------------------------------------

void Renderer::drawDesktopCustomEditor() {
    using custom_game_ui::Item;
    const auto& ui = *context_->custom_editor;
    const auto& hover = context_->desktop_dialog_hover;
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    const float field_step = 74;
    // The fields and switches of a tab; with tabs the taller one sizes the sheet, so switching keeps it.
    const float mod_step = 54, option_step = 48;
    // A list's control (a choice, a mod's method): its value, a chevron pointing down; the open list hangs under it.
    std::optional<Rect> drop_anchor;
    const auto picker = [&](Rect r, const std::wstring& value, float hv, bool enabled) {
        desktopFill(r, 8, gray(1, enabled ? 0.06f + 0.04f * hv : 0.03f));
        desktopStroke(r, 8, gray(1, 0.08f));
        textLine(value, r.left + 12, middle(r), r.right - r.left - 40, desktop_font_.Get(), enabled ? palette::text() : palette::muted());
        desktopGlyph(glyph::chevron_down, r.right - 16, middle(r), 10, enabled ? gray(0.75f) : palette::muted());
    };
    const auto body = [&](const custom_game_ui::State& state) {
        if (state.general()) return 5.0f * 68.0f + ((state.meta_identify_offered || state.meta_overridden) ? 50.0f : 0.0f);
        if (state.artwork()) return 378.0f;
        if (state.mods()) return 66.0f + static_cast<float>(state.modCount()) * mod_step;
        if (state.extras()) return static_cast<float>(state.extraCount()) * 58.0f + (state.nfc() ? 2.0f * 64.0f : 0.0f);
        if (state.music()) return 58.0f + field_step + static_cast<float>(custom_game_ui::music_results) * 54.0f;
        int fields = 0;
        for (int index = 0; index < custom_game_ui::field_count; ++index) fields += state.shows(index);
        return static_cast<float>(fields) * field_step + static_cast<float>(state.optionCount()) * option_step + (state.optionCount() ? 8.0f : 0.0f) +
               (state.pills() ? 52.0f : 0.0f);
    };
    float content = body(ui);
    if (ui.tabs()) {
        std::array<custom_game_ui::Tab, custom_game_ui::max_tabs> order{};
        const int count = ui.tabOrder(order);
        for (int i = 0; i < count; ++i) {
            auto other = ui;
            other.tab = order[static_cast<size_t>(i)];
            content = std::max(content, body(other));
        }
    }
    // When tabbed (Właściwości gry), the game title + small square cover sit in the header and tabs sit in a left rail.
    const bool tabbed = ui.tabs();
    constexpr float nav_w = 200.0f;
    const float subtitle = tabbed ? 0.0f : (ui.launchOptions() ? 24.0f : 0.0f) + (ui.managed.empty() ? 0.0f : 22.0f);
    // A user-added game: its poster (matched by the typed name) and "Zidentyfikuj grę" on the right.
    const bool poster = ui.posterVisible();
    constexpr float poster_w = 150, poster_column = poster_w + 22;
    // A new game: "Wskaż plik" / "Wskaż folder" above the fields.
    const float pills = ui.pills() ? 52.0f : 0.0f;
    const bool note = !ui.error.empty() || !ui.note.empty();
    const float min_body = tabbed ? 280.0f : 0.0f;
    const float height = sheet_header + 16 + subtitle + std::max(content, min_body) + (note ? 26.0f : 0.0f) + 64;
    // A Windows game on Linux: its Wine/Proton options are long; scripts too (the sheet keeps its width across the tabs).
    float width = (ui.compat ? 760.0f : 620.0f) + (ui.posterShown() ? poster_column : 0.0f);
    if (tabbed) width = std::max(width, 940.0f);
    std::optional<DialogMotion> motion;
    const auto p = desktopDialogFrame(view, width, height,
                                      tabbed ? std::wstring{} : std::wstring(ui.launchOptions() || ui.editing() ? tr(L"Właściwości gry") : tr(L"Dodaj grę")), false, &motion);
    const float content_left = tabbed ? p.left + nav_w + 22.0f : p.left + 22.0f;
    const float fields_right = p.right - 22 - (poster ? poster_column : 0.0f);
    const std::array<const wchar_t*, custom_game_ui::field_count> labels{
        trKey(L"Tytuł"), trKey(L"Plik"), trKey(L"Opcje uruchamiania"), trKey(L"Folder roboczy"),
        L"WINEDLLOVERRIDES", trKey(L"Opcje Protona i Wine (jak w Steamie)"), trKey(L"Platforma"),
        trKey(L"Przed uruchomieniem gry (Launchme czeka, aż skończy)"), trKey(L"Po uruchomieniu gry"), trKey(L"Po wyjściu z gry"),
        trKey(L"Tytuł"), trKey(L"Opis"), trKey(L"Developer"), trKey(L"Wydawca"), trKey(L"Premiera"), trKey(L"Gatunek"), trKey(L"Czas gry"),
        trKey(L"Szukaj na YouTube")};
    const int focused_field = custom_game_ui::field(ui.focus);
    float y = p.top + sheet_header + 14;
    if (tabbed) {
        // Header: small square cover beside the game title (or clean "Dodaj grę" when adding a new game).
        bindCustomPoster();
        const bool adding = ui.target == custom_game_ui::Target::custom && !ui.editing();
        const std::wstring head_title = adding ? std::wstring(tr(L"Dodaj grę")) : !ui.title.empty() ? ui.title : !ui.art_name.empty() ? ui.art_name : std::wstring(tr(L"Właściwości gry"));
        const std::wstring head_sub = adding ? std::wstring{} : ui.managed.empty() ? std::wstring(tr(L"Właściwości gry")) : (std::wstring(tr(L"Właściwości gry")) + L" · " + ui.managed);
        if (!adding) {
            const Rect cov{p.left + 16, p.top + 8, p.left + 56, p.top + 48};
            desktopFill(cov, 7, gray(1, 0.05f));
            if (props_art_[0].bitmap) fillImage(props_art_[0], D2D1::RectF(cov.left, cov.top, cov.right, cov.bottom), 7, 1.0f, false, nullptr, false);
            else if (custom_poster_.bitmap) fillImage(custom_poster_, D2D1::RectF(cov.left, cov.top, cov.right, cov.bottom), 7, 1.0f, false, nullptr, false);
            else desktopGlyph(glyph::game, (cov.left + cov.right) * 0.5f, middle(cov), 16, palette::muted());
            desktopStroke(cov, 7, gray(1, 0.14f));
            const float head_w = p.right - 60 - (cov.right + 12);
            textLine(head_title, cov.right + 12, p.top + 20, head_w, desktop_strong_font_.Get(), palette::text());
            textLine(head_sub, cov.right + 12, p.top + 38, head_w, desktop_small_font_.Get(), palette::muted());
        } else {
            textLine(head_title, p.left + 20, p.top + sheet_header * 0.5f, p.right - p.left - 80, desktop_strong_font_.Get(), palette::text());
        }
        // Left navigation rail, matching Desktop Settings.
        brush(gray(1, 0.06f));
        target_->FillRectangle(D2D1::RectF(p.left + nav_w, p.top + sheet_header, p.left + nav_w + 1, p.bottom - 1), solid_.Get());
        std::array<custom_game_ui::Tab, custom_game_ui::max_tabs> order{};
        const int count = ui.tabOrder(order);
        float ny = p.top + sheet_header + 12;
        for (int i = 0; i < count; ++i) {
            const auto tab = order[static_cast<size_t>(i)];
            const Item item = ui.tabItemOf(tab);
            const bool shown = tab == ui.tab;
            const Rect r{p.left + 10, ny, p.left + nav_w - 10, ny + 38};
            const SheetHit hit{Kind::action, static_cast<int>(item)};
            if (shown) {
                desktopFill(r, 8, gray(1, 0.085f));
                desktopFill({r.left, r.top + 9, r.left + 3, r.bottom - 9}, 1.5f, uiAccent(0.95f));
            } else if (hover == hit) {
                desktopFill(r, 8, gray(1, 0.045f));
            }
            const std::wstring label = tab == custom_game_ui::Tab::general ? std::wstring(tr(L"Ogólne")) :
                                       tab == custom_game_ui::Tab::artwork ? std::wstring(tr(L"Grafika")) :
                                       tab == custom_game_ui::Tab::extras ? std::wstring(tr(L"Zapisy i Skróty")) :
                                       tab == custom_game_ui::Tab::music ? std::wstring(tr(L"Muzyka")) :
                                       tab == custom_game_ui::Tab::mods ? std::wstring(tr(L"Mody")) :
                                       tab == custom_game_ui::Tab::scripts ? std::wstring(tr(L"Skrypty")) : std::wstring(tr(L"Uruchamianie"));
            const wchar_t icon = tab == custom_game_ui::Tab::general ? glyph::info :
                                 tab == custom_game_ui::Tab::artwork ? glyph::picture :
                                 tab == custom_game_ui::Tab::extras ? glyph::sync :
                                 tab == custom_game_ui::Tab::music ? glyph::play :
                                 tab == custom_game_ui::Tab::mods ? glyph::settings :
                                 tab == custom_game_ui::Tab::scripts ? glyph::edit : glyph::play;
            desktopGlyph(icon, r.left + 20, middle(r), 14, shown ? palette::text() : gray(0.62f));
            textLine(label, r.left + 40, middle(r), r.right - r.left - 48,
                     shown ? desktop_strong_font_.Get() : desktop_font_.Get(), shown ? palette::text() : gray(0.80f));
            if (ui.focus == item) desktopFocusRing(r, 8);
            desktopModalHot(hit, r);
            ny += 42;
        }
    }
    if (poster) {
        bindCustomPoster();
        const Rect box{p.right - 22 - poster_w, y + 20, p.right - 22, y + 20 + poster_w * 1.5f};
        const bool loading = ui.poster == custom_game_ui::Poster::loading;
        desktopFill(box, 10, gray(1, 0.045f));
        if (custom_poster_.bitmap) fillPoster(custom_poster_, D2D1::RectF(box.left, box.top, box.right, box.bottom), 10, loading ? 0.45f : 1.0f, false, nullptr);
        const wchar_t* caption = loading ? tr(L"Szukanie okładki…") : ui.poster == custom_game_ui::Poster::missing ? tr(L"Nie znaleziono okładki") :
                                 ui.poster == custom_game_ui::Poster::none ? tr(L"Okładka według nazwy") : nullptr;
        if (caption && (!custom_poster_.bitmap || loading)) {
            auto* font = desktop_small_font_.Get();
            const auto alignment = font->GetTextAlignment();
            font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            const float caption_width = box.right - box.left - 20, lines = paragraph(caption, box.left + 10, 0, caption_width, font, gray(0), 3, false);
            paragraph(caption, box.left + 10, middle(box) - lines * 0.5f, caption_width, font, custom_poster_.bitmap ? palette::text() : palette::muted(), 3);
            font->SetTextAlignment(alignment);
        }
        desktopStroke(box, 10, gray(1, hover == SheetHit{Kind::action, static_cast<int>(Item::identify)} ? 0.28f : 0.1f));
        desktopModalHot({Kind::action, static_cast<int>(Item::identify)}, box); // A click on it identifies the game too.
        const Rect b{box.left, box.bottom + 10, box.right, box.bottom + 46};
        desktopButton(b, 1, hover == SheetHit{Kind::action, static_cast<int>(Item::identify)} ? 1.0f : 0.0f, false, true, glyph::search, tr(L"Zidentyfikuj grę"));
        if (ui.focus == Item::identify) desktopFocusRing(b, 8);
        desktopModalHot({Kind::action, static_cast<int>(Item::identify)}, b);
    }
    if (!tabbed && ui.launchOptions()) { textLine(ui.title, content_left, y + 6, fields_right - content_left, desktop_strong_font_.Get(), palette::text()); y += 24; }
    if (!tabbed && !ui.managed.empty()) { textLine(ui.managed, content_left, y + 6, fields_right - content_left, desktop_small_font_.Get(), palette::muted()); y += 22; }
    if (ui.pills()) {
        const float w = (fields_right - content_left - 20) / 3.0f;
        const auto pill = [&](Item item, float left, wchar_t icon, const wchar_t* label) {
            const Rect r{left, y + 8, left + w, y + 44};
            desktopButton(r, 1, hover == SheetHit{Kind::action, static_cast<int>(item)} ? 1.0f : 0.0f, false, true, icon, label);
            if (ui.focus == item) desktopFocusRing(r, 8);
            desktopModalHot({Kind::action, static_cast<int>(item)}, r);
        };
        pill(Item::pick_file, content_left, glyph::folder_open, tr(L"Wskaż plik"));
        pill(Item::pick_folder, content_left + w + 10, glyph::folder_open, tr(L"Wskaż folder"));
        pill(Item::pick_installer, content_left + (w + 10) * 2.0f, glyph::download, tr(L"Uruchom instalator"));
        y += pills;
    }
    if (ui.general()) {
        // Compact 2-column layout for Ogólne so all 7 metadata fields + actions fit comfortably without scrolling.
        const float col_w = (fields_right - content_left - 14) * 0.5f;
        const auto drawMetaField = [&](int idx, float fx, float fw, const wchar_t* placeholder = L"") {
            textLine(tr(labels[static_cast<size_t>(idx)]), fx, y + 8, fw, desktop_label_font_.Get(), gray(0.62f));
            const Rect f{fx, y + 20, fx + fw, y + 58};
            desktopTextField(f, ui.fields[static_cast<size_t>(idx)], placeholder,
                             ui.caret, focused_field == idx, ui.selected, hover == SheetHit{Kind::field, idx} ? 1.0f : 0.0f);
            desktopModalHot({Kind::field, idx}, f);
        };
        const float full_w = fields_right - content_left;
        drawMetaField(custom_game_ui::meta_title_field, content_left, full_w); y += 68;
        drawMetaField(custom_game_ui::meta_desc_field, content_left, full_w, tr(L"Krótki opis gry…")); y += 68;
        drawMetaField(custom_game_ui::meta_dev_field, content_left, col_w);
        drawMetaField(custom_game_ui::meta_pub_field, content_left + col_w + 14, col_w); y += 68;
        drawMetaField(custom_game_ui::meta_release_field, content_left, col_w, L"RRRR-MM-DD");
        drawMetaField(custom_game_ui::meta_playtime_field, content_left + col_w + 14, col_w,
                      ui.meta_playtime_note.empty() ? tr(L"Np. 12,5 albo 12:30") : ui.meta_playtime_note.c_str()); y += 68;
        drawMetaField(custom_game_ui::meta_genres_field, content_left, full_w); y += 68;
        if (ui.meta_identify_offered || ui.meta_overridden) {
            float bx = content_left;
            if (ui.meta_identify_offered) {
                const auto lbl = std::wstring(ui.meta_identified ? tr(L"Zidentyfikuj ponownie…") : tr(L"Zidentyfikuj grę…"));
                const Rect r{bx, y + 8, bx + std::max(150.0f, textAdvance(lbl, desktop_button_font_.Get()) + 48), y + 44};
                desktopButton(r, 1, hover == SheetHit{Kind::action, static_cast<int>(Item::meta_identify)} ? 1.0f : 0.0f, false, true, glyph::search, lbl);
                if (ui.focus == Item::meta_identify) desktopFocusRing(r, 8);
                desktopModalHot({Kind::action, static_cast<int>(Item::meta_identify)}, r);
                bx = r.right + 10;
            }
            if (ui.meta_overridden) {
                const auto lbl = ui.meta_confirm_restore ? std::wstring(tr(L"Potwierdź przywrócenie")) : std::wstring(tr(L"Przywróć automatyczne"));
                const Rect r{bx, y + 8, bx + std::max(170.0f, textAdvance(lbl, desktop_button_font_.Get()) + 48), y + 44};
                desktopButton(r, 1, hover == SheetHit{Kind::action, static_cast<int>(Item::meta_restore)} ? 1.0f : 0.0f, false, true, glyph::refresh, lbl);
                if (ui.meta_confirm_restore) desktopStroke(r, 8, palette::danger(0.75f), 1.5f);
                if (ui.focus == Item::meta_restore) desktopFocusRing(r, 8);
                desktopModalHot({Kind::action, static_cast<int>(Item::meta_restore)}, r);
                bx = r.right + 12;
            }
            if (!ui.meta_identity.empty() && fields_right - bx > 80)
                textLine(ui.meta_identity, bx, y + 26, fields_right - bx, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
            y += 50;
        }
    } else if (ui.artwork()) {
        // Grafika: 6 preview slots in a 3×2 grid (Kwadrat, Plakat, Kafel poziomy / Tło, Logo, Płyta) + 3 action buttons.
        bindCustomPoster();
        const float total_w = fields_right - content_left;
        const float slot_gap = 12.0f, slot_w = (total_w - 2.0f * slot_gap) / 3.0f, slot_h = 148.0f;
        const std::array<const wchar_t*, 6> slot_names{tr(L"Kwadrat"), tr(L"Plakat"), tr(L"Kafel poziomy"), tr(L"Tło"), tr(L"Logo"), tr(L"Płyta")};
        constexpr Item slot_items[6] = {Item::art_cover, Item::art_poster, Item::art_landscape, Item::art_hero, Item::art_logo, Item::art_disc};
        for (int i = 0; i < 6; ++i) {
            const int col = i % 3, row = i / 3;
            const float sx = content_left + static_cast<float>(col) * (slot_w + slot_gap);
            const float sy = y + 8.0f + static_cast<float>(row) * (slot_h + slot_gap);
            const Rect card_r{sx, sy, sx + slot_w, sy + slot_h};
            const SheetHit hit{Kind::action, static_cast<int>(slot_items[i])};
            const float hv = smoothHover(0x6700u + static_cast<uint32_t>(i), hover == hit);
            desktopFill(card_r, 10, gray(1, 0.035f + 0.035f * hv));
            const Rect prev{card_r.left + 8, card_r.top + 8, card_r.right - 8, card_r.bottom - 36};
            desktopFill(prev, 8, gray(0.02f));
            auto& art = props_art_[static_cast<size_t>(i)];
            if (art.bitmap) fillImage(art, D2D1::RectF(prev.left, prev.top, prev.right, prev.bottom), 8, 1.0f, false, nullptr, i == 4 || i == 5);
            else textLine(tr(L"Brak"), prev.left + 6, middle(prev), prev.right - prev.left - 12, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
            desktopStroke(card_r, 10, hv > 0.01f ? uiAccent(0.65f * hv + 0.10f) : gray(1, 0.08f), 1.0f + 0.5f * hv);
            textLine(slot_names[static_cast<size_t>(i)], card_r.left + 8, card_r.bottom - 18, card_r.right - card_r.left - 16,
                     desktop_strong_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (ui.focus == slot_items[i]) desktopFocusRing(card_r, 10);
            desktopModalHot(hit, card_r);
        }
        y += 2.0f * slot_h + slot_gap + 22.0f;
        const float btn_w = (total_w - 2 * 12.0f) / 3.0f;
        const struct { Item item; wchar_t icon; const wchar_t* label; } art_btns[3] = {
            {Item::art_crop_cover, glyph::edit, tr(L"Kadruj okładkę")},
            {Item::art_crop_hero, glyph::edit, tr(L"Kadruj tło")},
            {Item::art_retry, glyph::refresh, tr(L"Pobierz grafiki ponownie")},
        };
        for (int i = 0; i < 3; ++i) {
            const float bx = content_left + static_cast<float>(i) * (btn_w + 12.0f);
            const Rect r{bx, y, bx + btn_w, y + 40};
            desktopButton(r, 1, hover == SheetHit{Kind::action, static_cast<int>(art_btns[i].item)} ? 1.0f : 0.0f, false, true, art_btns[i].icon, art_btns[i].label);
            if (ui.focus == art_btns[i].item) desktopFocusRing(r, 8);
            desktopModalHot({Kind::action, static_cast<int>(art_btns[i].item)}, r);
        }
        y += 50;
    } else if (ui.music()) {
        // Muzyka: the game's track (Odsłuchaj, Bez muzyki), the search with "Szukaj", then a row per result.
        const Rect current{content_left, y + 4, fields_right, y + 54};
        desktopFill(current, 8, gray(1, 0.035f));
        float right = current.right - 10;
        const auto rowButton = [&](Item item, const std::wstring& label, bool enabled, bool danger, int sub = -1) {
            const float bw = std::max(120.0f, textAdvance(label, desktop_button_font_.Get()) + 36);
            const Rect b{right - bw, current.top + 7, right, current.bottom - 7};
            const SheetHit hit{Kind::action, static_cast<int>(item), sub};
            desktopButton(b, 1, hover == hit ? 1.0f : 0.0f, false, enabled, 0, label);
            if (danger) desktopStroke(b, 8, palette::danger(0.5f), 1.0f);
            if (ui.focus == item) desktopFocusRing(b, 8);
            if (enabled) desktopModalHot(hit, b);
            right = b.left - 10;
        };
        if (ui.music_has || ui.music_silenced)
            rowButton(Item::music_forget, ui.music_silenced ? tr(L"Automatycznie") : ui.music_confirm_forget ? tr(L"Potwierdź") : tr(L"Bez muzyki"), true, !ui.music_silenced);
        if (ui.music_has)
            rowButton(Item::music_current, ui.music_loading == "@current" ? tr(L"Wczytywanie…") : ui.music_playing == "@current" ? tr(L"Zatrzymaj") : tr(L"Odsłuchaj"), true, false);
        textLine(ui.music_title, current.left + 12, current.top + 17, right - current.left - 12, desktop_strong_font_.Get(), ui.music_has ? palette::text() : palette::muted());
        textLine(ui.music_origin, current.left + 12, current.top + 36, right - current.left - 12, desktop_small_font_.Get(), ui.music_picked.empty() ? palette::muted() : uiAccent());
        y += 58;
        const int index = custom_game_ui::music_query_field;
        textLine(tr(labels[static_cast<size_t>(index)]), content_left, y + 8, fields_right - content_left, desktop_label_font_.Get(), gray(0.62f));
        const float field_right = fields_right - 130.0f;
        const Rect f{content_left, y + 20, field_right, y + 60};
        desktopTextField(f, ui.fields[static_cast<size_t>(index)], tr(L"Tytuł i „soundtrack” albo link z YouTube"),
                         ui.caret, focused_field == index, ui.selected, hover == SheetHit{Kind::field, index} ? 1.0f : 0.0f);
        desktopModalHot({Kind::field, index}, f);
        const Rect b{field_right + 10, f.top, fields_right, f.bottom};
        desktopButton(b, 2, hover == SheetHit{Kind::tile_action, index} ? 1.0f : 0.0f, false, !ui.music_searching, glyph::search,
                      ui.music_searching ? std::wstring(tr(L"Szukanie…")) : std::wstring(tr(L"Szukaj")));
        if (ui.focus == Item::music_search) desktopFocusRing(b, 8);
        desktopModalHot({Kind::tile_action, index}, b);
        y += field_step;
        for (int row = 0; row < ui.musicCount(); ++row) {
            const auto& item = ui.music_rows[static_cast<size_t>(row)];
            const Rect r{content_left, y + 2, fields_right, y + 50};
            const SheetHit row_hit{Kind::action, static_cast<int>(Item::music_row), row}, use_hit{Kind::action, static_cast<int>(Item::music_use), row};
            const bool playing = ui.music_playing == item.id, loading = ui.music_loading == item.id;
            const bool picked = !ui.music_picked.empty() && ui.music_picked == item.id, using_it = ui.music_loading == "@use:" + item.id;
            desktopFill(r, 8, gray(1, playing ? 0.075f : hover == row_hit ? 0.055f : 0.035f));
            const auto label = picked ? std::wstring(tr(L"Wybrana")) : using_it ? std::wstring(tr(L"Pobieranie…")) : std::wstring(tr(L"Użyj"));
            const float bw = std::max(110.0f, textAdvance(label, desktop_button_font_.Get()) + 36);
            const Rect use{r.right - 8 - bw, r.top + 7, r.right - 8, r.bottom - 7};
            desktopModalHot(row_hit, {r.left, r.top, use.left - 6, r.bottom});
            desktopGlyph(loading ? glyph::sync : playing ? glyph::stop : glyph::play, r.left + 20, middle(r), 13, playing ? uiAccent() : gray(0.75f));
            const float tw = use.left - 12 - (r.left + 40);
            textLine(item.title, r.left + 40, r.top + 16, tw, desktop_strong_font_.Get(), palette::text());
            textLine(item.detail, r.left + 40, r.top + 34, tw, desktop_small_font_.Get(), palette::muted());
            desktopButton(use, picked ? 1 : 2, hover == use_hit ? 1.0f : 0.0f, false, !picked && ui.music_loading.empty(), 0, label);
            if (ui.focus == Item::music_row && ui.music_row == row) desktopFocusRing(r, 8);
            if (ui.focus == Item::music_use && ui.music_row == row) desktopFocusRing(use, 8);
            if (!picked && ui.music_loading.empty()) desktopModalHot(use_hit, use);
            y += 54;
        }
        if (!ui.musicCount() && !ui.music_searching && ui.note.empty() && ui.error.empty())
            textLine(tr(L"Wyniki pojawią się tutaj: odsłuchaj je, zanim wybierzesz."), content_left + 4, y + 22, fields_right - content_left - 8,
                     desktop_small_font_.Get(), palette::muted());
    } else for (int index = 0; index < custom_game_ui::field_count; ++index) {
        if (!ui.shows(index)) continue;
        textLine(custom_game_ui::emulatedLabel(ui, index, tr(labels[static_cast<size_t>(index)])), content_left, y + 8, fields_right - content_left, desktop_label_font_.Get(), gray(0.62f));
        const bool browse = custom_game_ui::browseRow(index) && ui.browses(index);
        const bool page = index == custom_game_ui::wine_field; // "Proton / Wine…": the game's page.
        const bool test = custom_game_ui::scriptField(index);  // "Testuj": the script runs now.
        const float field_right = fields_right - (browse ? (page ? 170.0f : test ? 140.0f : 120.0f) : 0.0f);
        const Rect f{content_left, y + 20, field_right, y + 60};
        const wchar_t* placeholder = custom_game_ui::emulatedHint(ui, index) ? custom_game_ui::emulatedHint(ui, index) : index == custom_game_ui::directory_field ? tr(L"Domyślnie: folder pliku") :
            index == custom_game_ui::arguments_field && ui.launchOptions() ? tr(L"Np. -windowed -skipintro") :
            index == custom_game_ui::dll_field ? tr(L"Np. dinput8=n,b;winhttp=n,b") :
            page ? tr(L"Np. PROTON_USE_WINED3D=1 gamemoderun %command% -dx11") : test ? custom_game_ui::scriptHint(index) : L"";
        desktopTextField(f, ui.fields[static_cast<size_t>(index)], placeholder,
                         ui.caret, focused_field == index, ui.selected, hover == SheetHit{Kind::field, index} ? 1.0f : 0.0f);
        desktopModalHot({Kind::field, index}, f);
        if (browse) {
            const Rect b{field_right + 10, f.top, fields_right, f.bottom};
            const Item item = custom_game_ui::browseItem(index);
            desktopButton(b, 1, hover == SheetHit{Kind::tile_action, index} ? 1.0f : 0.0f, false, true,
                          page ? glyph::settings : test ? glyph::play : glyph::folder_open,
                          page ? std::wstring(L"Proton / Wine…") : test ? std::wstring(ui.testing ? tr(L"Testowanie…") : tr(L"Testuj")) : std::wstring(tr(L"Wybierz")));
            if (ui.focus == item) desktopFocusRing(b, 8);
            desktopModalHot({Kind::tile_action, index}, b);
        }
        y += field_step;
    }
    if (ui.mods()) {
        // Mody: the program's folder ("Zmień…"; an emulator's is fixed), then a row per mod: its name and
        // state, the method (‹ › halves step it), install/update, and "Usuń" for Launchme's own.
        const bool emulator = !ui.mod_target.empty();
        textLine(emulator ? ui.mod_target : std::wstring(tr(L"Folder programu gry")), content_left, y + 8, fields_right - content_left, desktop_label_font_.Get(), gray(0.62f));
        const float folder_right = fields_right - (emulator ? 162.f : 130.f);
        const Rect f{content_left, y + 20, folder_right, y + 56};
        desktopFill(f, 8, gray(1, 0.035f));
        textLine(elideStart(ui.mod_folder, f.right - f.left - 24, desktop_font_.Get()), f.left + 12, middle(f), f.right - f.left - 24, desktop_font_.Get(), palette::text());
        {
            const Rect b{folder_right + 10, f.top, fields_right, f.bottom};
            desktopButton(b, 1, hover == SheetHit{Kind::action, static_cast<int>(Item::mods_folder)} ? 1.0f : 0.0f, false, !ui.mod_busy, glyph::folder_open, emulator ? tr(L"Otwórz folder") : tr(L"Zmień…"));
            if (ui.focus == Item::mods_folder) desktopFocusRing(b, 8);
            desktopModalHot({Kind::action, static_cast<int>(Item::mods_folder)}, b);
        }
        y += 66;
        for (int row = 0; row < ui.modCount(); ++row) {
            const D2D1_COLOR_F featured = D2D1::ColorF(0xffcf82);
            const D2D1_COLOR_F detected = D2D1::ColorF(0x7fe0c3);
            const auto& mod = ui.mod_rows[static_cast<size_t>(row)];
            const bool current = row == ui.mod_row;
            if (row) { const Rect rule{content_left, y, fields_right, y + 1}; desktopFill(rule, 0, gray(1, 0.06f)); }
            // The method, "Usuń" for Launchme's own, install at the row's end.
            const float remove_w = 104, action_w = 140, method_w = 220;
            const Rect action{fields_right - action_w, y + 10, fields_right, y + 44};
            const Rect remove{action.left - 10 - remove_w, y + 10, action.left - 10, y + 44};
            const Rect method{remove.left - 10 - method_w, y + 10, remove.left - 10, y + 44};
            const bool header = mod.group != custom_game_ui::ModGroup::none;
            const float start = content_left + 36;
            if (header || mod.recommended) {
                desktopFill({content_left, y + 2, fields_right, y + 52}, 10, mod.recommended ? D2D1_COLOR_F{featured.r, featured.g, featured.b, .085f} : gray(1, .04f));
                const auto icon = mod.recommended ? 0xE734 : ui.mod_group == mod.group ? 0xE70D : 0xE76C;
                desktopGlyph(static_cast<wchar_t>(icon), content_left + 18, y + 27, 14, mod.recommended ? featured : palette::text());
            }
            const float text_w = (mod.methods ? method.left : (mod.removable ? remove.left : action.left) - (mod.method.empty() ? 0.f : 146.f)) - 12 - start;
            textLine(mod.name, start, y + 18, text_w, desktop_strong_font_.Get(), mod.recommended ? featured : mod.available || mod.installed ? palette::text() : palette::muted());
            textLine(mod.status, start, y + 37, text_w, desktop_small_font_.Get(), mod.installed ? detected : palette::muted());
            if (mod.methods) {
                const SheetHit hit{Kind::action, static_cast<int>(Item::mod_method), row};
                picker(method, mod.method, hover == hit ? 1.0f : 0.0f, !ui.mod_busy);
                if (current && ui.focus == Item::mod_method) desktopFocusRing(method, 8);
                desktopModalHot(hit, method);
                if (ui.dropdown.open && ui.dropdown.owner == Item::mod_method && ui.dropdown.index == row) drop_anchor = method;
            } else if (mod.profile_index >= 0) {
                const Rect badge{action.left - 134, y + 14, action.left - 18, y + 40};
                desktopFill(badge, 13, mod.installed ? D2D1_COLOR_F{detected.r, detected.g, detected.b, .12f} : gray(1, .05f));
                textLine(mod.method, badge.left, middle(method), 116, desktop_small_font_.Get(), mod.installed ? detected : palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
            } else if (!mod.method.empty()) {
                textLine(mod.method, (mod.removable ? remove.left : action.left) - 146, middle(method), 136, desktop_small_font_.Get(), mod.recommended ? featured : palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            desktopButton(action, 1, hover == SheetHit{Kind::action, static_cast<int>(Item::mod_action), row} ? 1.0f : 0.0f, false,
                          mod.available && !ui.mod_busy, 0, mod.action);
            if (current && ui.focus == Item::mod_action) desktopFocusRing(action, 8);
            desktopModalHot({Kind::action, static_cast<int>(Item::mod_action), row}, header ?
                Rect{content_left, y, fields_right, y + mod_step} : action);
            if (mod.removable) {
                const auto label = mod.confirm_remove ? std::wstring(tr(L"Potwierdź")) : std::wstring(tr(L"Usuń"));
                desktopButton(remove, 1, hover == SheetHit{Kind::action, static_cast<int>(Item::mod_remove), row} ? 1.0f : 0.0f, false, !ui.mod_busy, glyph::remove, label);
                desktopStroke(remove, 8, palette::danger(mod.confirm_remove ? 0.8f : 0.45f), mod.confirm_remove ? 1.5f : 1.0f);
                if (current && ui.focus == Item::mod_remove) desktopFocusRing(remove, 8);
                desktopModalHot({Kind::action, static_cast<int>(Item::mod_remove), row}, remove);
            }
            y += mod_step;
        }
    }
    if (ui.extras()) {
        // Zapisy i Skróty: Ludusavi, Aurelia Cloud, Shortcuts toggles, then compact NFC rows.
        for (int row = 0; row < ui.extraCount(); ++row) {
            const auto& ex = ui.extra_rows[static_cast<size_t>(row)];
            const Rect r{content_left, y + 4, fields_right, y + 54};
            const SheetHit hit{Kind::action, static_cast<int>(Item::extra_row), row};
            const float hv = hover == hit ? 1.0f : 0.0f;
            desktopFill(r, 8, gray(1, 0.035f + (ex.toggle ? 0.025f * hv : 0.0f)));
            if (ex.toggle) {
                desktopSwitch({r.right - 50, middle(r) - 11, r.right - 10, middle(r) + 11}, ex.on ? 1.0f : 0.0f, false, hv);
                const float tw = r.right - 64 - (r.left + 12);
                textLine(ex.label, r.left + 12, r.top + 17, tw, desktop_strong_font_.Get(), palette::text());
                textLine(ex.status, r.left + 12, r.top + 36, tw, desktop_small_font_.Get(), palette::muted());
                if (ui.focus == Item::extra_row && ui.extra_row == row) desktopFocusRing(r, 8);
                desktopModalHot(hit, r);
            } else {
                const float bw = std::max(148.0f, textAdvance(ex.action, desktop_button_font_.Get()) + 36);
                const Rect btn{r.right - 10 - bw, r.top + 7, r.right - 10, r.bottom - 7};
                const float tw = btn.left - 12 - (r.left + 12);
                textLine(ex.label, r.left + 12, r.top + 17, tw, desktop_strong_font_.Get(), ex.enabled ? palette::text() : palette::muted());
                textLine(ex.status, r.left + 12, r.top + 36, tw, desktop_small_font_.Get(), palette::muted());
                desktopButton(btn, 1, hv, false, ex.enabled, 0, ex.action);
                if (ui.focus == Item::extra_row && ui.extra_row == row) desktopFocusRing(btn, 8);
                if (ex.enabled) desktopModalHot(hit, btn);
            }
            y += 58;
        }
        if (ui.nfc()) {
            const float nfc_h = 54, row_step = 64;
            const Rect r_card{content_left, y + 4, fields_right, y + 4 + nfc_h};
            desktopFill(r_card, 8, gray(1, 0.035f));
            const bool bound = !ui.nfc_uid.empty();
            const float bind_w = 148, unbind_w = 110;
            const Rect b_bind{r_card.right - 10 - bind_w, r_card.top + 9, r_card.right - 10, r_card.bottom - 9};
            const Rect b_unbind{b_bind.left - 10 - unbind_w, r_card.top + 9, b_bind.left - 10, r_card.bottom - 9};
            const float text_w = (bound && !ui.nfc_pairing ? b_unbind.left : b_bind.left) - 12 - (r_card.left + 12);
            const std::wstring reader_info = ui.nfc_reader.empty() ? std::wstring(tr(L"Brak czytnika PC/SC")) : ui.nfc_reader;
            const std::wstring card_status = ui.nfc_pairing ? std::wstring(tr(L"Przyłóż kartę NFC do czytnika…")) :
                                             bound ? (L"UID: " + ui.nfc_uid + L" · " + reader_info) : reader_info;
            textLine(tr(L"Powiązana karta NFC"), r_card.left + 12, r_card.top + 18, text_w, desktop_strong_font_.Get(), palette::text());
            textLine(card_status, r_card.left + 12, r_card.top + 37, text_w, desktop_small_font_.Get(),
                     (ui.nfc_pairing || bound) ? uiAccent() : palette::muted());
            if (bound && !ui.nfc_pairing) {
                const SheetHit unbind_hit{Kind::action, static_cast<int>(Item::nfc_unbind)};
                desktopButton(b_unbind, 1, hover == unbind_hit ? 1.0f : 0.0f, false, true, glyph::remove, tr(L"Odepnij"));
                desktopStroke(b_unbind, 8, palette::danger(0.55f), 1.0f);
                if (ui.focus == Item::nfc_unbind) desktopFocusRing(b_unbind, 8);
                desktopModalHot(unbind_hit, b_unbind);
            }
            const SheetHit bind_hit{Kind::action, static_cast<int>(Item::nfc_bind)};
            desktopButton(b_bind, ui.nfc_pairing ? 2 : 1, hover == bind_hit ? 1.0f : 0.0f, false, true, glyph::tag,
                          ui.nfc_pairing ? tr(L"Anuluj") : bound ? tr(L"Zmień kartę") : tr(L"Powiąż kartę"));
            if (ui.focus == Item::nfc_bind) desktopFocusRing(b_bind, 8);
            desktopModalHot(bind_hit, b_bind);
            y += row_step;

            const Rect r_suspend{content_left, y + 4, fields_right, y + 4 + nfc_h};
            const SheetHit suspend_hit{Kind::action, static_cast<int>(Item::nfc_suspend)};
            const float hv = hover == suspend_hit ? 1.0f : 0.0f;
            desktopFill(r_suspend, 8, gray(1, 0.035f + 0.025f * hv));
            desktopSwitch({r_suspend.right - 50, middle(r_suspend) - 11, r_suspend.right - 10, middle(r_suspend) + 11}, ui.nfc_suspend ? 1.0f : 0.0f, false, hv);
            const float suspend_w = r_suspend.right - 64 - (r_suspend.left + 12);
            const std::wstring suspend_hint = ui.nfc_quick_resume
                ? tr(L"Szybkie wznawianie wstrzymuje grę po zdjęciu karty")
                : tr(L"Wymaga Szybkiego wznawiania (Ustawienia → Granie i Kontrolery)");
            textLine(tr(L"Wstrzymaj grę po zdjęciu karty"), r_suspend.left + 12, r_suspend.top + 18, suspend_w, desktop_strong_font_.Get(), palette::text());
            textLine(suspend_hint, r_suspend.left + 12, r_suspend.top + 37, suspend_w, desktop_small_font_.Get(), palette::muted());
            if (ui.focus == Item::nfc_suspend) desktopFocusRing(r_suspend, 8);
            desktopModalHot(suspend_hit, r_suspend);
            y += row_step;
        }
    }
    if (const int count = ui.optionCount()) {
        // The options, a row each over the width: a choice's list (a click opens it), a switch (a click
        // anywhere on the row flips it) and Aurelia's "…" (Zarządzaj · Aurelia).
        for (int index = 0; index < count; ++index) {
            const auto& option = ui.options[static_cast<size_t>(index)];
            const Rect r{content_left, y + 8 + static_cast<float>(index) * option_step, fields_right, y + 8 + static_cast<float>(index) * option_step + 40};
            const SheetHit hit{Kind::action, static_cast<int>(Item::option), index};
            const float hv = hover == hit ? 1.0f : 0.0f;
            const bool focused = ui.focus == Item::option && ui.option == index;
            desktopFill(r, 8, gray(1, 0.035f + 0.025f * hv));
            float right = r.right - 6;
            if (option.location()) {
                const Rect open{right - 150, r.top + 4, right, r.bottom - 4};
                desktopButton(open, 1, hv, false, true, glyph::folder_open, tr(L"Otwórz folder"));
                const float path_width = open.left - r.left - 24;
                auto* font = desktop_small_font_.Get();
                textLine(option.label, r.left + 12, middle(r) - 9, path_width, font, palette::muted());
                if (focused || hv > 0) fadingLine(option.value, r.left + 12, middle(r) + 8, path_width, font, palette::text(), true);
                else textLine(elideStart(option.value, path_width, font), r.left + 12, middle(r) + 8, path_width, font, palette::text());
            } else if (option.choice()) {
                const Rect value{r.right - 6 - 300, r.top + 4, r.right - 6, r.bottom - 4};
                picker(value, option.value, hv, true);
                if (ui.dropdown.open && ui.dropdown.owner == Item::option && ui.dropdown.index == index) drop_anchor = value;
                right = value.left - 12;
            } else {
                if (option.more) {
                    const SheetHit more_hit{Kind::action, static_cast<int>(Item::option_more), index};
                    const Rect more{r.right - 6 - 40, r.top + 4, r.right - 6, r.bottom - 4};
                    desktopModalHot(hit, r);
                    desktopButton(more, 1, hover == more_hit ? 1.0f : 0.0f, false, true, glyph::more, {});
                    if (ui.focus == Item::option_more && ui.option == index) desktopFocusRing(more, 8);
                    desktopModalHot(more_hit, more);
                    right = more.left - 10;
                }
                desktopSwitch({right - 42, middle(r) - 11, right - 2, middle(r) + 11}, option.on ? 1.0f : 0.0f, false, hv);
                right -= 54;
            }
            if (!option.location()) textLine(option.label, r.left + 12, middle(r), right - r.left - 12, desktop_font_.Get(), palette::text());
            if (focused) desktopFocusRing(r, 8);
            if (!option.more) desktopModalHot(hit, r);
        }
        y += static_cast<float>(count) * option_step + 8;
    }
    y = std::max(y, p.top + sheet_header + 14 + subtitle + std::max(content, min_body)); // The shorter tab: its note where the taller one's would be.
    if (note) {
        const bool danger = !ui.error.empty() || ui.note_failed;
        textLine(ui.error.empty() ? ui.note : ui.error, content_left, y + 6, p.right - 22 - content_left, desktop_small_font_.Get(), danger ? palette::danger() : palette::muted());
        y += 26;
    }
    const bool kb = (context_->desktop && context_->desktop->keyboard) || (context_->desktop_sheet && context_->desktop_sheet->keyboard);
    const float by = p.bottom - 20 - 36;
    if (tabbed) {
        brush(gray(1, 0.06f));
        target_->FillRectangle(D2D1::RectF(p.left + nav_w + 1, by - 14, p.right - 1, by - 13), solid_.Get());
    }
    const auto button = [&](Item item, Rect r, int style, wchar_t icon, const std::wstring& label) {
        desktopButton(r, style, hover == SheetHit{Kind::action, static_cast<int>(item)} ? 1.0f : 0.0f, false, true, icon, label);
        if (kb && ui.focus == item) desktopFocusRing(r, 8);
        desktopModalHot({Kind::action, static_cast<int>(item)}, r);
    };
    if (ui.folderButton()) { // A folder of games / ROM folder, plus a dedicated installer runner.
        const auto folder_label = std::wstring(tr(L"Dodaj folder jako bibliotekę"));
        const float folder_w = std::max(110.0f, textAdvance(folder_label, desktop_button_font_.Get()) + 52);
        button(Item::pick_folder, {content_left, by, content_left + folder_w, by + 36}, 1, glyph::folder_open, folder_label);
        const auto inst_label = std::wstring(tr(L"Uruchom instalator"));
        const float inst_left = content_left + folder_w + 10.0f;
        const float inst_w = std::max(110.0f, textAdvance(inst_label, desktop_button_font_.Get()) + 52);
        button(Item::pick_installer, {inst_left, by, inst_left + inst_w, by + 36}, 1, glyph::download, inst_label);
    }
    button(Item::save, {p.right - 22 - 120, by, p.right - 22, by + 36}, 2, 0, ui.instantTab() ? tr(L"Gotowe") : tr(L"Zapisz"));
    if (!ui.instantTab())
        button(Item::cancel, {p.right - 22 - 120 - 10 - 110, by, p.right - 22 - 130, by + 36}, 1, 0, tr(L"Anuluj"));
    if (ui.editing()) { // Only the entry goes; the game's file stays.
        const auto label = ui.confirm_remove ? std::wstring(tr(L"Potwierdź usunięcie")) : std::wstring(tr(L"Usuń z biblioteki"));
        const Rect r{content_left, by, content_left + std::max(110.0f, textAdvance(label, desktop_button_font_.Get()) + 52), by + 36};
        button(Item::remove, r, 1, glyph::remove, label);
        desktopStroke(r, 8, palette::danger(ui.confirm_remove ? 0.8f : 0.45f), ui.confirm_remove ? 1.5f : 1.0f);
    }
    if (drop_anchor && !ui.dropdown.items.empty()) {
        // The open list under its control (above when it would not fit), scrollable for long platform lists.
        constexpr int max_visible = 10;
        const int count = static_cast<int>(ui.dropdown.items.size());
        const int shown = std::min(max_visible, count);
        const int first = std::clamp(ui.dropdown.scroll, 0, std::max(0, count - shown));
        const float drop_h = 32, w = std::max(drop_anchor->right - drop_anchor->left, 260.0f);
        const float h = 8 + drop_h * static_cast<float>(shown);
        float top = drop_anchor->bottom + 4;
        if (top + h > view.height - 8) top = std::max(8.0f, drop_anchor->top - 4 - h);
        const Rect box{drop_anchor->right - w, top, drop_anchor->right, top + h};
        desktopShadow(box, 10, 1.0f);
        desktopFill(box, 10, dialog_bg);
        desktopStroke(box, 10, gray(1, 0.12f));
        desktopModalHot({Kind::dialog}, box); // Eats clicks that fall between rows.
        const float right_pad = count > shown ? 10.0f : 4.0f;
        for (int slot = 0; slot < shown; ++slot) {
            const int i = first + slot;
            const Rect row{box.left + 4, box.top + 4 + drop_h * static_cast<float>(slot), box.right - right_pad, box.top + 4 + drop_h * static_cast<float>(slot + 1)};
            if (ui.dropdown.isDivider(i)) {
                const float mid = std::round(middle(row));
                desktopFill({row.left + 10, mid, row.right - 10, mid + 1}, 0, gray(1, 0.14f));
                continue;
            }
            const SheetHit item{Kind::dropdown_item, i};
            if (hover == item || ui.dropdown.focus == i) desktopFill(row, 7, gray(1, 0.08f));
            textLine(ui.dropdown.items[static_cast<size_t>(i)], row.left + 12, middle(row), row.right - row.left - 44, desktop_font_.Get(), palette::text());
            if (i == ui.dropdown.chosen) desktopGlyph(glyph::check, row.right - 18, middle(row), 13, uiAccent());
            desktopModalHot(item, row);
        }
        if (count > shown) {
            const float track_top = box.top + 8, track_h = std::max(16.0f, h - 16);
            const float thumb_h = std::max(22.0f, track_h * (static_cast<float>(shown) / static_cast<float>(count)));
            const float ratio = static_cast<float>(first) / static_cast<float>(std::max(1, count - shown));
            const float thumb_top = track_top + (track_h - thumb_h) * ratio;
            desktopFill({box.right - 6, thumb_top, box.right - 3, thumb_top + thumb_h}, 1.5f, gray(1, 0.24f));
        }
    }
    desktop_modal_ = DialogKind::custom_editor;
    motion.reset(); // Its layer closes under the window's own transform.
    target_->SetTransform(saved);
}

// ---- Zidentyfikuj grę ----------------------------------------------------------------------------

void Renderer::drawDesktopIdentify() {
    const auto& state = *context_->identify;
    const auto& hover = context_->desktop_dialog_hover;
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    const auto p = desktopDialogFrame(view, 660, std::min(640.0f, view.height - 80), tr(L"Zidentyfikuj grę"), false);
    // The provider, in the manual view: Wszyscy dostawcy → RAWG → ScreenScraper (emulated games).
    if (state.manual) {
        using Source = identify_ui::State::Source;
        const auto* provider = identify_ui::sourceName(state.source);
        const std::wstring label = (provider ? std::wstring(provider) : std::wstring(tr(L"Wszyscy dostawcy"))) + L" ⇄";
        const float w = textAdvance(label, desktop_button_font_.Get()) + 28;
        const Rect r{p.right - 56 - w, p.top + 12, p.right - 56, p.top + 44};
        desktopButton(r, 1, hover.kind == Kind::toggle ? 1.0f : 0.0f, false, true, 0, label);
        desktopModalHot({Kind::toggle}, r);
    }
    float y = p.top + sheet_header + 14;
    if (!state.game.name.empty()) {
        textLine(state.game.name, p.left + 22, y + 8, p.right - p.left - 44, desktop_small_font_.Get(), palette::muted());
        y += 22;
    }
    if (const auto path = identify_ui::gamePath(state.game); !path.empty()) { // What it is on disk: its ROM, program or folder.
        textLine(elideStart(path, p.right - p.left - 44, desktop_small_font_.Get()), p.left + 22, y + 8, p.right - p.left - 44, desktop_small_font_.Get(), gray(0.5f));
        y += 22;
    }
    if (!state.manual) {
        // The lookup: a spinner, what is happening, and the way to choose by hand.
        const float cx = (p.left + p.right) * 0.5f, cy = (y + p.bottom) * 0.5f - 24;
        drawSpinner(cx, cy, 24, uiAccent());
        if (!state.status.empty()) textLine(state.status, p.left + 22, cy + 52, p.right - p.left - 44, desktop_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (!state.applying) {
            const Rect manual{cx - 100, p.bottom - 64, cx + 100, p.bottom - 24};
            desktopButton(manual, 2, hover.kind == Kind::action ? 1.0f : 0.0f, false, true, glyph::edit, tr(L"Dopasuj ręcznie"));
            desktopModalHot({Kind::action}, manual);
        }
        desktop_modal_ = DialogKind::identify;
        target_->SetTransform(saved);
        return;
    }
    const Rect search{p.left + 20, y, p.right - 20 - 104, y + 40};
    desktopTextField(search, state.query, tr(L"Szukaj"), state.query.size(), state.query_focus, state.select_all, hover.kind == Kind::field ? 1.0f : 0.0f);
    desktopModalHot({Kind::field}, search);
    const Rect submit{p.right - 20 - 94, y, p.right - 20, y + 40};
    desktopButton(submit, 2, hover.kind == Kind::action ? 1.0f : 0.0f, false, !state.busy, glyph::search, tr(L"Szukaj"));
    if (!state.busy) desktopModalHot({Kind::action}, submit);
    y += 54;
    const float item_h = 58, bottom = p.bottom - (state.status.empty() ? 16.0f : 44.0f);
    const int count = static_cast<int>(state.games.size());
    const int capacity = std::max(1, static_cast<int>((bottom - y) / item_h));
    const int first = std::clamp(state.selected - capacity + 1, 0, std::max(0, count - capacity));
    for (int i = first; i < std::min(count, first + capacity); ++i) {
        const auto& game = state.games[static_cast<size_t>(i)];
        const Rect r{p.left + 12, y, p.right - 12, y + item_h - 6};
        const bool focused = !state.query_focus && !state.back_focus && state.selected == i, over = hover == SheetHit{Kind::row, i};
        if (focused || over) desktopFill(r, 8, gray(1, focused ? 0.08f : 0.045f));
        auto subtitle = game.released;
        if (!subtitle.empty() && !game.platforms.empty()) subtitle += L"  ·  ";
        subtitle += game.platforms;
        textLine(game.name, r.left + 12, r.top + 17, r.right - r.left - 24, desktop_strong_font_.Get(), palette::text());
        textLine(subtitle, r.left + 12, r.top + 36, r.right - r.left - 24, desktop_small_font_.Get(), palette::muted());
        if (!state.busy && !state.applying) desktopModalHot({Kind::row, i}, r);
        y += item_h;
    }
    if (!state.status.empty()) textLine(state.status, p.left + 22, p.bottom - 22, p.right - p.left - 44, desktop_small_font_.Get(), palette::muted());
    if (state.menu) {
        // The provider dropdown under its button, over the list: the current one ticked.
        const auto list = identify_ui::providers(state.emulated);
        const auto* current = identify_ui::sourceName(state.source);
        const std::wstring label = (current ? std::wstring(current) : std::wstring(tr(L"Wszyscy dostawcy"))) + L" ⇄";
        const float button_w = std::max(textAdvance(label, desktop_button_font_.Get()) + 28, 220.0f);
        const Rect menu_box{p.right - 56 - button_w, p.top + 48, p.right - 56, p.top + 48 + 8 + 32.0f * static_cast<float>(list.size())};
        desktopShadow(menu_box, 10, 1.0f);
        desktopFill(menu_box, 10, dialog_bg);
        desktopStroke(menu_box, 10, gray(1, 0.12f));
        desktopModalHot({Kind::dialog}, menu_box); // Eats clicks that fall between rows.
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            const Rect row{menu_box.left + 4, menu_box.top + 4 + 32.0f * static_cast<float>(i), menu_box.right - 4, menu_box.top + 4 + 32.0f * static_cast<float>(i + 1)};
            const SheetHit item{Kind::dropdown_item, i};
            if (hover == item || state.menu_hover == i) desktopFill(row, 7, gray(1, 0.08f));
            const auto* name = identify_ui::sourceName(list[static_cast<size_t>(i)]);
            textLine(name ? std::wstring(name) : std::wstring(tr(L"Wszyscy dostawcy")), row.left + 12, (row.top + row.bottom) * 0.5f, row.right - row.left - 40, desktop_font_.Get(), palette::text());
            if (list[static_cast<size_t>(i)] == state.source) desktopGlyph(glyph::check, row.right - 20, (row.top + row.bottom) * 0.5f, 13, uiAccent());
            desktopModalHot(item, row);
        }
    }
    desktop_modal_ = DialogKind::identify;
    target_->SetTransform(saved);
}

// ---- Zasilanie and the question before closing ------------------------------------------------------

void Renderer::drawDesktopPrompts() {
    const auto& hover = context_->desktop_dialog_hover;
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    if (context_->power_menu >= 0) {
        // Zasilanie: one row per choice, the highlighted one (keys, pad) filled; the groups apart
        // (a hairline between them) and the PC's power actions in red.
        const auto& labels = context_->power_labels;
        const float item_h = 42, band = 13;
        const auto gap = [&](int i) { return i > 0 && i < static_cast<int>(context_->power_gaps.size()) && context_->power_gaps[static_cast<size_t>(i)]; };
        const auto danger = [&](int i) { return i >= 0 && i < static_cast<int>(context_->power_danger.size()) && context_->power_danger[static_cast<size_t>(i)]; };
        float bands = 0;
        for (int i = 0; i < static_cast<int>(labels.size()); ++i) if (gap(i)) bands += band;
        const auto p = desktopDialogFrame(view, context_->power_wide ? 500.0f : 360.0f, sheet_header + 20 + static_cast<float>(labels.size()) * item_h + bands,
            context_->power_title.empty() ? std::wstring(tr(L"Zasilanie")) : context_->power_title, false);
        float y = p.top + sheet_header + 10;
        for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
            if (gap(i)) {
                line(p.left + 24, y + band * 0.5f - 2, p.right - 24, y + band * 0.5f - 2, gray(1, 0.08f), 1);
                y += band;
            }
            const Rect r{p.left + 10, y, p.right - 10, y + item_h - 4};
            const bool focused = context_->power_menu == i;
            const float ohv = smoothHover(0xD710u + static_cast<uint64_t>(i), hover == SheetHit{Kind::row, i});
            if (focused || ohv > 0.005f) {
                const float strength = focused ? 1.0f : ohv;
                const auto red = palette::dangerStrong(focused ? 0.16f : 0.10f * ohv);
                desktopFill(r, 8, danger(i) ? red : gray(1, focused ? 0.08f : 0.055f * strength));
            }
            // The widget options: a switch on the right, or the value.
            float reserve = 0;
            if (i < static_cast<int>(context_->power_switches.size()) && context_->power_switches[static_cast<size_t>(i)] >= 0) {
                reserve = 56;
                desktopSwitch({r.right - 54, middle(r) - 11, r.right - 14, middle(r) + 11}, static_cast<float>(context_->power_switches[static_cast<size_t>(i)]), false, ohv);
            } else if (i < static_cast<int>(context_->power_values.size()) && !context_->power_values[static_cast<size_t>(i)].empty()) {
                const auto& value = context_->power_values[static_cast<size_t>(i)];
                reserve = textAdvance(value, desktop_font_.Get()) + 40;
                textLine(L"\u2039  " + value + L"  \u203A", r.right - 14 - reserve, middle(r), reserve, desktop_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            textLine(labels[static_cast<size_t>(i)], r.left + 14, middle(r), r.right - r.left - 28 - reserve, desktop_font_.Get(),
                     danger(i) ? palette::danger() : palette::text());
            desktopModalHot({Kind::row, i}, r);
            y += item_h;
        }
        desktop_modal_ = DialogKind::power_menu;
    } else if (context_->exit_prompt >= 0) {
        // The question, then its answers side by side; the first is the suggested one.
        const std::wstring question = context_->prompt_question.empty() ? std::wstring(tr(exit_prompt::question)) : context_->prompt_question;
        const bool body = !context_->prompt_body.empty();
        const bool multi = body && context_->prompt_body.find(L'\n') != std::wstring::npos;
        const auto p = desktopDialogFrame(view, 620, sheet_header + (multi ? 186.0f : body ? 150.0f : 110.0f), question, false);
        if (body) paragraph(context_->prompt_body, p.left + 22, p.top + sheet_header + 18, p.right - p.left - 44, desktop_font_.Get(), palette::muted(), multi ? 4 : 2);
        // Buttons right-aligned in standard Desktop order: Anuluj (2) left, Secondary (1) middle, Primary/Danger (0) far right.
        const bool kb = (context_->desktop && context_->desktop->keyboard) || (context_->desktop_sheet && context_->desktop_sheet->keyboard);
        const auto labelOf = [&](int i) {
            return context_->prompt_question.empty() ? std::wstring(tr(exit_prompt::labels[static_cast<size_t>(i)])) : context_->prompt_labels[static_cast<size_t>(i)];
        };
        static constexpr int order[exit_prompt::count] = {2, 1, 0};
        float widths[exit_prompt::count]{}, total = 10.0f * (exit_prompt::count - 1);
        for (int slot = 0; slot < exit_prompt::count; ++slot) {
            const int i = order[slot];
            total += widths[slot] = std::max(116.0f, textAdvance(labelOf(i), desktop_button_font_.Get()) + 44);
        }
        const float available = p.right - p.left - 40;
        if (total > available) for (auto& w : widths) w = (available - 10.0f * (exit_prompt::count - 1)) / exit_prompt::count;
        float bx = total > available ? p.left + 20 : p.right - 20 - total;
        const float by = p.bottom - 24 - 40;
        for (int slot = 0; slot < exit_prompt::count; ++slot) {
            const int i = order[slot];
            const Rect r{bx, by, bx + widths[slot], by + 40};
            bx += widths[slot] + 10;
            const auto label = labelOf(i);
            const bool is_danger = (context_->prompt_danger_mask & (1u << i)) != 0 || (context_->prompt_danger && i == 0);
            const float ohv = smoothHover(0xD740u + static_cast<uint64_t>(i), hover == SheetHit{Kind::row, i});
            if (is_danger) {
                desktopFill(r, 8, i == 0 ? palette::dangerStrong(0.86f + 0.10f * ohv) : palette::danger(0.14f + 0.09f * ohv));
                if (i != 0) desktopStroke(r, 8, palette::danger(0.50f + 0.18f * ohv));
                textLine(label, r.left + 10, (r.top + r.bottom) * 0.5f, r.right - r.left - 20, desktop_button_font_.Get(),
                         i == 0 ? gray(0.98f) : palette::danger(), DWRITE_TEXT_ALIGNMENT_CENTER);
            } else desktopButton(r, i == 0 ? 2 : 1, ohv, false, true, 0, label);
            if (kb && context_->exit_prompt == i) desktopFocusRing(r, 8);
            desktopModalHot({Kind::row, i}, r);
        }
        desktop_modal_ = DialogKind::exit_prompt;
    }
    target_->SetTransform(saved);
}
// ---- Instalacja GOG / Epic --------------------------------------------------------------------------

void Renderer::drawDesktopGogInstall() {
    const auto& ui = *context_->gog_install;
    const auto& state = ui.snapshot;
    const auto& hover = context_->desktop_dialog_hover;
    const bool epic = gog_install_ui::helperInstall(ui.game.source), steam = ui.steam;
    const bool xbox = ui.game.source == GameSource::xbox;
    const bool bnet = ui.game.source == GameSource::battlenet;
    const bool amazon = ui.game.source == GameSource::amazon || xbox || bnet; // Nile and the Xbox helper report bytes, Legendary percent.
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    const float item_h = 62;
    const int settings_rows = epic || steam ? 2 : 3;
    const bool downloading = state.state == gog::InstallState::downloading;
    const float height = sheet_header + 70 + static_cast<float>(settings_rows) * item_h + (downloading ? 44.0f : 0.0f) + 70;
    const auto p = desktopDialogFrame(view, 620, height, ui.game.name, false);
    float y = p.top + sheet_header + 14;
    // Its state, with a turning disc while the store works.
    const bool busy = state.busy() || (steam && ui.steam_busy);
    const auto status = bnet && !gog_install_ui::updateReady(ui) ? gog_install_ui::openBnetStatus(ui) : steam ? gog_install_ui::steamInstallStatus(ui) : gog_install_ui::updateReady(ui) ? gog_install_ui::updateStatus() : ui.game.source == GameSource::xbox ? xbox_account::installStatusText(state) : epic && !amazon ? epic::installStatusText(state) : gog::installStatusText(state);
    if (busy) desktopArc(p.left + 30, y + 14, 8, elapsed_ * 5.0f, 4.2f, uiAccent(), 2);
    paragraph(status, p.left + (busy ? 48.0f : 22.0f), y + 2, p.right - p.left - 70, desktop_font_.Get(), palette::muted(), 2);
    y += 56;
    // Language / version (Steam: its library), the game's folder (Steam: Steam's own install window)
    // and the download folder: a click changes each.
    std::wstring variant = tr(L"Brak dostępnych wariantów");
    if (ui.variant >= 0 && ui.variant < static_cast<int>(state.choices.size())) {
        const auto& choice = state.choices[static_cast<size_t>(ui.variant)];
        variant = choice.language + (choice.version.empty() ? L"" : L" · " + choice.version) + L" · " + std::to_wstring(choice.bytes / (1024 * 1024)) + L" MiB";
    }
    const std::array<std::wstring, 3> labels = steam ?
        std::array<std::wstring, 3>{tr(L"Biblioteka Steam"), tr(L"Okno instalacji Steam"), {}} :
        std::array<std::wstring, 3>{bnet ? std::wstring(L"Battle.net · Windows") : xbox ? std::wstring(L"Xbox · Windows (Xodus)") : amazon ? std::wstring(L"Amazon Games · Windows") : epic ? std::wstring(L"Epic Games · Windows") : std::wstring(tr(L"Język / wersja")), tr(L"Folder gry"), tr(L"Folder pobierania (tymczasowo)")};
    const std::array<std::wstring, 3> values = steam ?
        std::array<std::wstring, 3>{gog_install_ui::steamLibraryText(ui), tr(L"Wybór biblioteki i instalacja w samym Steamie"), {}} :
        std::array<std::wstring, 3>{bnet ? (ui.game.source_id == "WoWF" ?
            std::wstring(tr(L"OpenBNet · Gra wymaga abonamentu WoW lub czasu gry.")) : std::wstring(L"OpenBNet")) : xbox ? L"launchme-xbox " + std::wstring(xbox_account::helper_version) : amazon ? L"Nile " + std::wstring(amazon::helper_version) : epic ? std::wstring(L"Legendary 0.21.1") : variant, ui.request.install_directory.wstring(), ui.request.download_root.wstring()};
    for (int i = 0; i < 3; ++i) {
        if ((epic || steam) && i == 2) continue;
        const Rect r{p.left + 16, y, p.right - 16, y + item_h - 8};
        const bool focused = ui.row == i, over = hover == SheetHit{Kind::row, i};
        if (bnet && i == 0 && state.playable && !state.waiting_for_game) {
            desktopButton(r, 2, smoothHover(0xD752, over), false, true, glyph::play, tr(L"Graj"));
            if (focused && context_->desktop && context_->desktop->keyboard) desktopFocusRing(r, 8);
            desktopModalHot({Kind::row, i}, r);
            y += item_h;
            continue;
        }
        desktopFill(r, 10, gray(1, focused ? 0.075f : over ? 0.055f : 0.035f));
        textLine(labels[static_cast<size_t>(i)], r.left + 14, r.top + 18, r.right - r.left - 50, desktop_small_font_.Get(), palette::muted());
        textLine(values[static_cast<size_t>(i)], r.left + 14, r.top + 38, r.right - r.left - 50, desktop_font_.Get(), palette::text());
        if (!bnet || i != 0) desktopGlyph(i == 0 ? glyph::chevron_down : steam ? glyph::open : glyph::folder_open, r.right - 22, middle(r), i == 0 ? 9.0f : 13.0f, gray(0.65f));
        desktopModalHot({Kind::row, i}, r);
        y += item_h;
    }
    if (downloading) {
        const float ratio = state.total ? static_cast<float>(static_cast<double>(state.done) / static_cast<double>(state.total)) : 0.0f;
        desktopFill({p.left + 22, y + 8, p.right - 22, y + 12}, 2, gray(1, 0.1f));
        if (state.total) desktopFill({p.left + 22, y + 8, p.left + 22 + (p.right - p.left - 44) * std::clamp(ratio, 0.0f, 1.0f), y + 12}, 2, uiAccent());
        if (!epic || amazon || state.total)
            textLine(epic && !amazon ? std::to_wstring(state.done / 100) + L"%" : std::to_wstring(state.done / (1024 * 1024)) + L" / " + std::to_wstring(state.total / (1024 * 1024)) + L" MiB",
                     p.left + 22, y + 28, p.right - p.left - 44, desktop_small_font_.Get(), palette::muted());
        y += 44;
    }
    // The store's action (Zainstaluj, Przerwij, …) and Powrót.
    const bool kb = (context_->desktop && context_->desktop->keyboard) || (context_->desktop_sheet && context_->desktop_sheet->keyboard);
    const float by = p.bottom - 20 - 38;
    const Rect action{p.right - 22 - 170, by, p.right - 22, by + 38}, back{action.left - 10 - 120, by, action.left - 10, by + 38};
    desktopButton(action, 2, smoothHover(0xD750, hover == SheetHit{Kind::row, 3}), false, true, 0, gog_install_ui::action(ui));
    desktopButton(back, 1, smoothHover(0xD751, hover == SheetHit{Kind::row, 4}), false, true, 0, tr(L"Powrót"));
    if (kb && ui.row == 3) desktopFocusRing(action, 8);
    if (kb && ui.row == 4) desktopFocusRing(back, 8);
    desktopModalHot({Kind::row, 3}, action);
    desktopModalHot({Kind::row, 4}, back);
    desktop_modal_ = DialogKind::gog_install;
    target_->SetTransform(saved);
}

// ---- Pobierz brakujące okładki (Desktop) -------------------------------------------------------

void Renderer::drawDesktopBulkCovers() {
    const auto& ui = *context_->bulk_covers;
    const auto& state = ui.progress;
    const auto& hover = context_->desktop_dialog_hover;
    const bool kb = (context_->desktop && context_->desktop->keyboard) || (context_->desktop_sheet && context_->desktop_sheet->keyboard);
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    const auto p = desktopDialogFrame(view, 560, 290, tr(L"Pobierz brakujące okładki"), false);
    const float x = p.left + 22, w = p.right - p.left - 44;
    textLine(tr(L"Kwadratowe · pionowe · poziome"), x, p.top + sheet_header + 22, w, desktop_small_font_.Get(), palette::muted());
    const bool running = state.phase == bulk_covers::Phase::running && !ui.paused && !ui.cancelling;
    textLine(running && !state.current.empty() ? state.current : bulk_covers_ui::status(ui), x, p.top + sheet_header + 54, w, desktop_strong_font_.Get(), palette::text());
    textLine(bulk_covers_ui::summary(ui), x, p.top + sheet_header + 80, w, desktop_font_.Get(), palette::muted());
    const float ratio = state.total ? std::min(1.0f, static_cast<float>(state.completed()) / static_cast<float>(state.total)) : 0.0f;
    const float bar_y = p.top + sheet_header + 108;
    desktopFill({x, bar_y, x + w, bar_y + 6}, 3, gray(1, 0.1f));
    if (ratio > 0) desktopFill({x, bar_y, x + w * ratio, bar_y + 6}, 3, uiAccent());
    auto progress = std::to_wstring(state.completed()) + L" / " + std::to_wstring(state.total);
    if (!state.terminal() && !ui.paused) {
        if (state.wait_seconds) progress += std::wstring(L" · ") + tr(L"Ponowienie za: ") + bulk_covers_ui::duration(state.wait_seconds);
        else if (state.eta_seconds) progress += std::wstring(L" · ") + tr(L"Pozostało: ") + bulk_covers_ui::duration(*state.eta_seconds);
    }
    textLine(progress, x, bar_y + 24, w, desktop_small_font_.Get(), palette::muted());
    const float by = p.bottom - 20 - 38;
    const Rect primary{p.right - 22 - 150, by, p.right - 22, by + 38};
    const bool primary_enabled = !ui.cancelling && state.phase != bulk_covers::Phase::scanning;
    desktopButton(primary, 2, smoothHover(0xD760, hover == SheetHit{Kind::row, 0}), false, primary_enabled, 0, bulk_covers_ui::primary(ui));
    if (kb && ui.focus == 0) desktopFocusRing(primary, 8);
    desktopModalHot({Kind::row, 0}, primary);
    if (ui.buttons() > 1) {
        const Rect cancel{primary.left - 10 - 120, by, primary.left - 10, by + 38};
        desktopButton(cancel, 1, smoothHover(0xD761, hover == SheetHit{Kind::row, 1}), false, true, 0, tr(L"Anuluj"));
        if (kb && ui.focus == 1) desktopFocusRing(cancel, 8);
        desktopModalHot({Kind::row, 1}, cancel);
    }
    desktop_modal_ = DialogKind::bulk_covers;
    target_->SetTransform(saved);
}

// ---- Co nowego (Desktop) -----------------------------------------------------------------------

void Renderer::drawDesktopWhatsNew() {
    auto& state = *context_->whats_new;
    const auto& hover = context_->desktop_dialog_hover;
    const bool kb = (context_->desktop && context_->desktop->keyboard) || (context_->desktop_sheet && context_->desktop_sheet->keyboard);
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    const std::wstring title = state.title.empty() ? std::wstring(tr(L"Co nowego w Launchme ")) + state.version : state.title;
    const auto p = desktopDialogFrame(view, 680, std::min(560.0f, view.height - 80), title, false);
    const float x = p.left + 22, w = p.right - p.left - 44;
    textLine(state.title.empty() ? std::wstring(tr(L"Zaktualizowano. Zmiany w tej wersji:")) : state.subtitle, x, p.top + sheet_header + 22, w,
             desktop_small_font_.Get(), palette::muted());
    const Rect area{x, p.top + sheet_header + 44, p.right - 26, p.bottom - 76};
    const auto& body = state.text.empty() ? std::wstring(tr(L"Brak opisu zmian.")) : state.text;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    desktop_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    if (SUCCEEDED(dwrite_->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()), desktop_font_.Get(), area.right - area.left - 10, 100000, layout.GetAddressOf()))) {
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        state.content = metrics.height;
        const float max_scroll = std::max(0.0f, state.content - (area.bottom - area.top));
        state.scroll = std::clamp(state.scroll, 0.0f, max_scroll);
        target_->PushAxisAlignedClip(D2D1::RectF(area.left, area.top, area.right, area.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        brush(palette::text());
        target_->DrawTextLayout(D2D1::Point2F(area.left, area.top - state.scroll), layout.Get(), solid_.Get());
        target_->PopAxisAlignedClip();
        if (max_scroll > 0) {
            const float h = area.bottom - area.top, thumb = std::max(30.0f, h * h / (h + max_scroll));
            const float ty = area.top + (h - thumb) * std::min(1.0f, state.scroll / max_scroll);
            desktopFill({area.right + 4, ty, area.right + 8, ty + thumb}, 2, gray(1, 0.28f));
        }
    }
    desktop_font_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const std::wstring button = state.button.empty() ? std::wstring(L"OK") : state.button;
    const float button_width = std::max(120.0f, std::ceil(textAdvance(button, desktop_font_.Get())) + 40);
    const Rect ok{p.right - 22 - button_width, p.bottom - 20 - 38, p.right - 22, p.bottom - 20};
    desktopButton(ok, 2, smoothHover(0xD770, hover == SheetHit{Kind::row, 0}), false, true, 0, button);
    if (kb) desktopFocusRing(ok, 8);
    desktopModalHot({Kind::row, 0}, ok);
    desktop_modal_ = DialogKind::whats_new;
    target_->SetTransform(saved);
}