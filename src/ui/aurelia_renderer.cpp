// Aurelia's pages (src/app/aurelia_ui.cpp, src/ui/aurelia_view.hpp) in Launchme's own look: Tryb TV
// as its other dialogs (Opcje uruchamiania: the panel, Back and the heading, cards for the rows, one white
// ring that springs between the items, the accent only on switches), the desktop window as its desktop
// dialogs (desktop_dialogs_renderer.cpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"

#include <algorithm>
#include <cmath>

using Kind = desktop_ui::SheetHit::Kind;

namespace {
using palette::gray;
using settings_ui::Rect;
using render_detail::box;
float middle(Rect r) { return (r.top + r.bottom) * 0.5f; }
// A row's icon, the same ones the game's properties use.
wchar_t iconOf(const aurelia_ui::Row& row) {
    using A = aurelia_ui::Action;
    namespace glyph = desktop_ui::glyph;
    switch (row.action) {
    case A::cloud: case A::cloud_toggle: case A::auto_cloud: case A::resolve_cloud: case A::steam: case A::toggle: return 0xE753;
    case A::sync: case A::update: case A::reconnect: case A::login_refresh: case A::helper: return 0xE895;
    case A::dlc: return 0xEA86;
    case A::versions: return 0xE81C;
    case A::branches: case A::set_branch: return 0xE8EC;
    case A::workshop: return 0xE90F;
    case A::workshop_install: case A::workshop_subscribe: case A::install: return 0xE896;
    case A::workshop_unsubscribe: case A::uninstall: case A::forget_files: return 0xE74D;
    case A::enable_dlc: case A::disable_dlc: return 0xEA86;
    case A::verify: return 0xE73E;
    case A::move: case A::choose_library: return 0xEDA2;
    case A::relink: case A::import_files: case A::browse_library: return 0xE838;
    case A::resolve_local: return 0xE7F4;
    case A::pin: return 0xE72E;
    case A::unpin: return 0xE785;
    case A::pause: return 0xE769;
    case A::resume: return 0xE768;
    case A::cancel: case A::forget: case A::login_cancel: return 0xE711;
    case A::login: case A::login_start: case A::logout: return 0xE77B;
    case A::default_launch: case A::stand_in: return 0xE8AB;
    case A::duplicates: return 0xE8C8;
    case A::repository: return 0xE8A7;
    case A::windows_page: return 0xE770;
    case A::windows_builds: return 0xE8FD;
    case A::close: return 0xE76C;
    case A::none: return row.id ? wchar_t{0xEA86} : wchar_t{0xE7B8};
    default: return glyph::settings;
    }
}
}

void Renderer::drawAurelia() {
    if (!context_ || !context_->aurelia || !context_->aurelia->open) return;
    if (desktopDialogs()) { drawDesktopAurelia(); return; }
    auto& s = *context_->aurelia;
    const auto layout = aurelia_ui::layoutFor(s, viewport_.width, viewport_.height);
    const auto p = layout.panel();
    // As Tryb TV's other dialogs (Opcje uruchamiania, Edytuj metadane): the dim, the panel and their entrance
    // and exit (ViewContext::aurelia_motion), cards for the rows, glass buttons and one white ring that springs
    // to the focused item (ViewContext::aurelia_glide).
    dialogScrim(gray(0, 0.72f));
    const DialogMotion motion(*this, p);
    const auto shape = corners::rect(box(p), 22, 22);
    tvModalShadow(box(p), 22);
    glassFill(glassPanel(shape), gray(0.055f, 0.94f));
    if (panel_borders_) { brush(gray(1, 0.16f)); target_->DrawRoundedRectangle(shape, solid_.Get(), 1.0f); }
    std::optional<Rect> ring;
    float ring_radius = 0;
    const auto focusOn = [&](Rect r, float radius) { ring = r; ring_radius = radius; };
    const float note_was = s.notice_height; // Measured below: the rows it moves take the ring along at once.
    const auto drawRing = [&] { if (ring) tvFocusRing(*ring, ring_radius, s.notice_height == note_was ? context_->aurelia_glide : std::nullopt); };
    // Back (a glass circle with a back arrow) and the heading, the game beneath.
    const auto back = layout.back();
    drawBackArrow(box(back), drawButton(box(back), 0, 1, false, s.hover == -1));
    if (s.back_focus && !s.confirmation) focusOn(back, (back.bottom - back.top) * 0.5f);
    // A game's pages: its cover beside the heading.
    const bool art = !s.confirmation && s.page != aurelia_ui::Page::setup && s.page != aurelia_ui::Page::windows && s.game.app_id;
    if (art) {
        const auto cover = layout.cover();
        brush(gray(1, 0.06f)); target_->FillRoundedRectangle(corners::rect(box(cover), 8, 8), solid_.Get());
        if (auto* image = dialogImage(aurelia_cover_, s.cover)) fillPoster(*image, box(cover), 8, 1, false, nullptr);
        else desktopGlyph(0xE7FC, (cover.left + cover.right) * 0.5f, middle(cover), 24, gray(0.5f));
    }
    float title_left = art ? layout.cover().right + 20 : back.right + 20;
    if (s.ubisoft && desktopBrand("ubisoft", title_left + 23, middle(back), 46, gray(0.96f))) title_left += 62;
    textGroup(s.confirmation ? s.confirmation->title : s.title, s.confirmation ? std::wstring{} : s.subtitle, title_left, middle(back),
              p.right - layout.pad - title_left, settings_heading_font_.Get(), gray(0.96f), settings_body_font_.Get(), gray(0.58f), 1, false,
              heading_group_gap);
    if (s.busy || s.progress >= 0) {
        // Working: a thin bar under the header, its share when known, else a gliding segment.
        const float left = p.left + layout.pad, right = p.right - layout.pad, y = p.top + layout.header - 18;
        draw(ui::Bar{.left = left, .right = right, .y = y + 1.5f, .value = s.progress, .height = 3});
    }
    const auto button = [&](Rect r, const std::wstring& label, bool hover, bool enabled) {
        textLine(label, r.left + 12, middle(r), r.right - r.left - 24, settings_body_font_.Get(), drawButton(box(r), 0, 1, false, hover && enabled, enabled),
                 DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    if (s.confirmation) {
        // The question's consequence, then Anuluj / Potwierdź (the safe answer first).
        if (!s.confirmation->description.empty())
            paragraph(s.confirmation->description, p.left + layout.pad, p.top + layout.header, p.right - p.left - 2 * layout.pad, settings_body_font_.Get(), gray(0.78f), 4);
        const auto cancel = layout.cancel(), yes = layout.confirm();
        button(cancel, tr(L"Anuluj"), s.hover == -4, true);
        button(yes, tr(L"Potwierdź"), s.hover == -5, true);
        const auto chosen = s.confirm_focus ? yes : cancel;
        focusOn(chosen, (chosen.bottom - chosen.top) * 0.5f);
        s.visible = layout.visible(s);
        drawRing();
        return;
    }
    // Setup: a plain note under the header, measured, so the rows start below its last line.
    if (s.page == aurelia_ui::Page::setup && s.login == aurelia_ui::State::Login::none) {
        const float width = p.right - p.left - 2 * layout.pad;
        s.notice_height = paragraph(aurelia_ui::notice(), p.left + layout.pad, p.top + layout.header, width, settings_body_font_.Get(), gray(0.58f), 4);
    } else s.notice_height = 0;
    if (layout.showsQr(s)) {
        // The sign-in's QR code, then what to do with it.
        const auto code = layout.qr(s);
        drawQrCode(code, s.qr, s.qr_size);
        textLine(s.qr_scanned ? tr(L"Zatwierdź logowanie w aplikacji Steam Mobile") : tr(L"Zeskanuj kod aplikacją Steam Mobile"), p.left + layout.pad, code.bottom + 16,
                 p.right - p.left - 2 * layout.pad, settings_body_font_.Get(), gray(0.86f), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    s.visible = layout.cards ? layout.visible(s) : aurelia_ui::scrolled(s, layout.rowsRoom(s), layout.row_step, layout.heading);
    const auto toggle = [&](float right, float y, bool on, bool locked, uint64_t key) {
        draw(ui::Switch{.right = right, .y = y, .on = on ? 1.0f : 0.0f, .locked = locked, .key = key});
    };
    const int last = std::min(static_cast<int>(s.rows.size()), s.first + s.visible);
    for (int i = s.first; i < last; ++i) {
        const auto& row = s.rows[static_cast<size_t>(i)];
        const auto r = layout.row(s, i);
        const bool focused = !s.input_focus && !s.back_focus && s.focus == i, hover = s.hover == i;
        if (row.card) {
            drawAureliaCard(row, r, 22, 18, hover ? 1.0f : 0.0f, menu_font_.Get(), settings_body_font_.Get(), settings_body_font_.Get());
            if (focused) focusOn(r, 18);
            continue;
        }
        if (!row.heading.empty()) textLine(row.heading, r.left + 4, r.top - 21, r.right - r.left, settings_body_font_.Get(), gray(0.72f));
        // Rows as the launch options' cards: a faint card, a little lighter under the pointer; the focus is the ring.
        brush(gray(1, hover ? 0.065f : 0.04f));
        target_->FillRoundedRectangle(corners::rect(box(r), 16, 16), solid_.Get());
        if (focused) focusOn(r, 16);
        const auto ink = row.locked ? gray(0.45f) : row.danger ? palette::danger() : gray(0.95f);
        const float y = middle(r), left = r.left + 74;
        desktopGlyph(iconOf(row), r.left + 37, y, 22, ink);
        float right = r.right - 24;
        if (row.toggle) { toggle(right, y, row.checked, row.locked, rowKey(row.title, 2)); right -= 66 + 16; }
        else if (row.page) {
            desktopGlyph(desktop_ui::glyph::chevron_right, right - 6, y, 14, focused ? gray(0.95f) : gray(0.7f));
            right -= 28;
        }
        if (!row.value.empty() && !row.toggle) {
            const float w = std::min(320.0f, std::ceil(textAdvance(row.value, settings_body_font_.Get())) + 4);
            textLine(row.value, right - w, y, w, settings_body_font_.Get(), gray(row.locked ? 0.45f : 0.72f), DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= w + 20;
        }
        textGroup(row.title, row.description, left, y, right - left, menu_font_.Get(), ink, settings_body_font_.Get(), gray(0.58f), 1);
    }
    if (s.rows.empty() && !s.busy && !s.ubisoft)
        textLine(tr(L"Brak pozycji"), p.left + layout.pad + 4, layout.rowsTop(s) + 24, p.right - p.left - 2 * layout.pad, settings_body_font_.Get(), gray(0.58f));
    if (static_cast<int>(s.rows.size()) > s.visible) {
        const float top = layout.rowsTop(s), track = layout.rowsRoom(s) - (layout.row_step - layout.row_height);
        draw(ui::Scrollbar{.x = p.right - 18, .top = top, .bottom = top + track, .offset = static_cast<float>(s.first), .range = static_cast<float>(static_cast<int>(s.rows.size()) - s.visible), .page = static_cast<float>(s.visible)});
    }
    if (!s.status.empty()) textLine(s.status, p.left + layout.pad + 4, layout.statusY(s), p.right - p.left - 2 * layout.pad, settings_body_font_.Get(), gray(0.58f));
    if (layout.field(s)) {
        // The field as the launch options' wells (the ring while it types) and its button.
        const auto f = layout.input();
        const bool typing = s.input_focus;
        brush(gray(typing ? 0.045f : 0.025f + (s.hover == -2 ? 0.02f : 0.0f))); target_->FillRoundedRectangle(pill(box(f)), solid_.Get());
        if (typing) focusOn(f, (f.bottom - f.top) * 0.5f);
        const float text_left = f.left + 26, room = f.right - f.left - 52;
        // The password shows as dots.
        const auto value = s.input_secret ? std::wstring(s.input.size(), L'•') : s.input;
        const auto shown = value.size() > 90 ? L"…" + value.substr(value.size() - 89) : value;
        if (shown.empty()) textLine(s.input_hint, text_left, middle(f), room, menu_font_.Get(), gray(0.42f));
        else textLine(shown, text_left, middle(f), room, menu_font_.Get(), gray(0.95f));
        if (typing && std::sin(elapsed_ * 4.0f) >= 0)
            textLine(L"│", text_left + std::min(room - 6, shown.empty() ? 0.0f : textAdvance(shown, menu_font_.Get())) - 2, middle(f), 20, menu_font_.Get(), gray(0.95f));
        button(layout.send(), s.submit, s.hover == -3, !s.input.empty() && !s.busy);
    }
    drawRing();
}

// A way to choose (aurelia_ui::Row::card): its name and what it is, who it is for, then what it gives (a check)
// and what it costs (an exclamation mark). The chosen one is outlined in the accent. A shorter card drops facts from the end.
void Renderer::drawAureliaCard(const aurelia_ui::Row& row, Rect r, float pad, float radius, float hover, IDWriteTextFormat* title, IDWriteTextFormat* body,
                               IDWriteTextFormat* fine) {
    const auto accent = uiAccent();
    const auto shape = corners::rect(box(r), radius, radius);
    brush(row.checked ? D2D1::ColorF(accent.r, accent.g, accent.b, 0.13f) : cardLift(0.04f, 1, hover, 0.03f));
    target_->FillRoundedRectangle(shape, solid_.Get());
    brush(row.checked ? D2D1::ColorF(accent.r, accent.g, accent.b, 0.9f) : gray(1, 0.10f));
    target_->DrawRoundedRectangle(shape, solid_.Get(), row.checked ? 1.8f : 1.0f);
    const float left = r.left + pad, width = r.right - r.left - 2 * pad, unit = pad / 22; // Its marks and gaps follow the padding.
    const float bottom = r.bottom - pad * 0.7f;
    float y = r.top + pad * 0.8f, title_width = width;
    if (row.checked) {
        const float cx = r.right - pad - 9 * unit, cy = y + 14 * unit, k = 5 * unit;
        brush(accent); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 11 * unit, 11 * unit), solid_.Get());
        const auto ink = inkOn(accent);
        line(cx - k, cy, cx - k * 0.25f, cy + k * 0.75f, ink, 2 * unit); line(cx - k * 0.25f, cy + k * 0.75f, cx + k, cy - k * 0.7f, ink, 2 * unit);
        title_width -= 30 * unit;
    }
    y += paragraph(row.title, left, y, title_width, title, gray(0.96f), 1) + 2 * unit;
    // The cards stand side by side: the longest text sets where every one's line and list begin.
    float about = 0, whom = 0;
    for (const auto& other : context_->aurelia->rows) if (other.card) {
        about = std::max(about, paragraph(other.description, 0, 0, width, fine, gray(0), 2, false));
        whom = std::max(whom, paragraph(other.audience, 0, 0, width, body, gray(0), 3, false));
    }
    paragraph(row.description, left, y, width, fine, gray(0.58f), 2); y += about + 12 * unit;
    paragraph(row.audience, left, y, width, body, gray(0.86f), 3); y += whom + 12 * unit;
    line(left, y, left + width, y, gray(1, 0.10f));
    y += 12 * unit;
    const float foot = row.value.empty() ? 0.0f : 30 * unit; // What it still needs ("Wymaga macOS 15").
    for (const auto& fact : row.facts) {
        const float indent = 26 * unit, height = paragraph(fact.text, 0, 0, width - indent, fine, gray(0), 2, false);
        if (y + height > bottom - foot) break;
        const auto ink = fact.good ? D2D1::ColorF(0.45f, 0.82f, 0.56f) : D2D1::ColorF(0.95f, 0.72f, 0.36f);
        const float cx = left + 8 * unit, cy = y + 11 * unit, k = 5 * unit;
        if (fact.good) { line(cx - k, cy, cx - k * 0.25f, cy + k * 0.75f, ink, 1.8f * unit); line(cx - k * 0.25f, cy + k * 0.75f, cx + k, cy - k * 0.7f, ink, 1.8f * unit); }
        else { line(cx, cy - k * 1.1f, cx, cy + k * 0.25f, ink, 2 * unit); line(cx, cy + k * 0.95f, cx, cy + k * 1.2f, ink, 2 * unit); }
        paragraph(fact.text, left + indent, y, width - indent, fine, gray(0.78f), 2);
        y += height + 7 * unit;
    }
    if (foot > 0) textLine(row.value, left, r.bottom - pad * 0.7f - 9 * unit, width, fine, D2D1::ColorF(0.95f, 0.72f, 0.36f));
}

// The desktop window: a desktop dialog (its frame, ✕ and Back on inner pages), rows as the
// Kolekcje dialog's, switches, the field and buttons as the game editor's.
void Renderer::drawDesktopAurelia() {
    auto& s = *context_->aurelia;
    const auto& hover = context_->desktop_dialog_hover;
    const auto view = desktopViewport();
    D2D1_MATRIX_3X2_F saved{};
    target_->GetTransform(&saved);
    target_->SetTransform(D2D1::Matrix3x2F::Scale(view.scale, view.scale));
    using desktop_ui::SheetHit;
    using desktop_ui::sheet_header;
    const int cards = s.confirmation ? 0 : s.cards(); // Side by side, two and two in a narrow window.
    const float width = cards ? std::min(1080.0f, std::max(600.0f, view.width - 48)) : 640, line_h = 54, heading_h = 32, field_h = s.input_hint.empty() || s.confirmation ? 0.0f : 56.0f;
    const bool inner = s.page != aurelia_ui::Page::setup && s.page != aurelia_ui::Page::game; // Back leads to one of them.
    // The note (setup) and the game's name, measured; then as many rows as the window allows.
    const float text_width = width - 44;
    const bool art = s.page != aurelia_ui::Page::setup && s.page != aurelia_ui::Page::windows && s.game.app_id; // The game: its cover and name.
    const float subtitle = s.subtitle.empty() || s.confirmation ? 0.0f : art ? 76.0f : 24.0f;
    const float note = s.page == aurelia_ui::Page::setup && !s.confirmation && s.login == aurelia_ui::State::Login::none ?
        paragraph(aurelia_ui::notice(), 0, 0, text_width, desktop_small_font_.Get(), palette::muted(), 9, false) + 14 : 0.0f;
    const float status = s.status.empty() ? 0.0f : 28.0f;
    // The sign-in's QR code under the note.
    const bool qr = s.page == aurelia_ui::Page::setup && !s.confirmation && s.login == aurelia_ui::State::Login::form && !s.qr.empty() && s.qr_size > 0;
    constexpr float qr_side = 196;
    const float qr_h = qr ? qr_side + 40 : 0.0f;
    const float chrome = sheet_header + 12 + subtitle + note + qr_h + field_h + status + 14;
    const float most = std::min(cards ? 760.0f : 720.0f, view.height - (cards ? 40 : 64));
    const int columns = cards ? (width >= 900 ? cards : std::min(cards, 2)) : 1, lines = cards ? (cards + columns - 1) / columns : 0;
    constexpr float card_gap = 12;
    const float rows_h = static_cast<float>(static_cast<int>(s.rows.size()) - cards) * line_h;
    const float card_h = cards ? std::clamp((most - chrome - rows_h) / static_cast<float>(lines) - card_gap, 96.0f, 300.0f) : 0.0f;
    const float cards_h = static_cast<float>(lines) * (card_h + card_gap);
    const float room = most - chrome;
    int capacity = cards ? static_cast<int>(s.rows.size()) : aurelia_ui::scrolled(s, room, line_h, heading_h);
    if (s.confirmation) capacity = 0;
    const int count = static_cast<int>(s.rows.size());
    // As tall as all the rows with their headings, or as the window allows.
    float list_h = s.confirmation || s.ubisoft ? 0.0f : line_h * static_cast<float>(std::max(1, count) - cards);
    for (const auto& row : s.rows) list_h += row.heading.empty() ? 0.0f : heading_h;
    if (!cards) list_h = std::min(list_h, room);
    const float confirm_h = s.confirmation ? (s.confirmation->description.empty() ? 0.0f :
        paragraph(s.confirmation->description, 0, 0, text_width, desktop_font_.Get(), palette::muted(), 4, false) + 20) + 72 : 0.0f;
    const float height = s.confirmation ? sheet_header + 20 + confirm_h : chrome + cards_h + list_h;
    const auto p = desktopDialogFrame(view, width, height, s.confirmation ? s.confirmation->title : s.ubisoft ? L"" : s.title, inner && !s.confirmation);
    if (s.ubisoft && !s.confirmation) {
        float left = p.left + (inner ? 56 : 22);
        if (desktopBrand("ubisoft", left + 13, p.top + 28, 26, palette::text())) left += 36;
        textLine(s.title, left, p.top + 28, p.right - left - 60, desktop_title_font_.Get(), palette::text());
    }
    float y = p.top + sheet_header + 12;
    // Back on inner pages, else ✕, with the keyboard's or the pad's focus (Up from the first row).
    if (s.back_focus && !s.confirmation)
        desktopFocusRing(inner ? Rect{p.left + 12, p.top + 10, p.left + 48, p.top + 46} : Rect{p.right - 48, p.top + 10, p.right - 12, p.top + 46}, 8);
    if (s.busy || s.progress >= 0) {
        const float left = p.left + 1, right = p.right - 1, top = p.top + sheet_header - 1;
        float from = left, to = left + (right - left) * std::clamp(s.progress, 0.0f, 1.0f);
        if (s.progress < 0) { const float segment = (right - left) * 0.2f; from = left + (right - left - segment) * (0.5f + 0.5f * std::sin(elapsed_ * 2.4f)); to = from + segment; }
        desktopFill({from, top, to, top + 2}, 1, uiAccent());
    }
    if (s.confirmation) {
        if (!s.confirmation->description.empty())
            y += paragraph(s.confirmation->description, p.left + 22, y + 4, text_width, desktop_font_.Get(), palette::muted(), 4) + 20;
        const float by = p.bottom - 20 - 36;
        const Rect yes{p.right - 22 - 130, by, p.right - 22, by + 36}, no{yes.left - 10 - 110, by, yes.left - 10, by + 36};
        desktopButton(no, 1, hover == SheetHit{Kind::action, 1} ? 1.0f : 0.0f, false, true, 0, tr(L"Anuluj"));
        desktopButton(yes, 2, hover == SheetHit{Kind::action, 2} ? 1.0f : 0.0f, false, true, 0, tr(L"Potwierdź"));
        desktopFocusRing(s.confirm_focus ? yes : no, 8);
        desktopModalHot({Kind::action, 1}, no);
        desktopModalHot({Kind::action, 2}, yes);
        s.visible = 1;
        desktop_modal_ = desktop_ui::DialogKind::aurelia;
        target_->SetTransform(saved);
        return;
    }
    if (subtitle > 0 && art) {
        const Rect cover{p.left + 22, y + 2, p.left + 22 + 42, y + 2 + 62};
        desktopFill(cover, 6, gray(1, 0.06f));
        if (auto* image = dialogImage(aurelia_cover_, s.cover)) fillPoster(*image, box(cover), 6, 1, false, nullptr);
        else desktopGlyph(0xE7FC, (cover.left + cover.right) * 0.5f, middle(cover), 18, gray(0.5f));
        textLine(s.subtitle, cover.right + 14, middle(cover), p.right - 22 - cover.right - 14, desktop_strong_font_.Get(), palette::text());
        y += subtitle;
    } else if (subtitle > 0) { textLine(s.subtitle, p.left + 22, y + 8, p.right - p.left - 44, desktop_small_font_.Get(), palette::muted()); y += subtitle; }
    if (note > 0) { paragraph(aurelia_ui::notice(), p.left + 22, y + 2, text_width, desktop_small_font_.Get(), palette::muted(), 9); y += note; }
    if (qr) {
        const float cx = (p.left + p.right) * 0.5f;
        drawQrCode({cx - qr_side * 0.5f, y + 2, cx + qr_side * 0.5f, y + 2 + qr_side}, s.qr, s.qr_size);
        textLine(s.qr_scanned ? tr(L"Zatwierdź logowanie w aplikacji Steam Mobile") : tr(L"Zeskanuj kod aplikacją Steam Mobile"), p.left + 22, y + qr_side + 20,
                 p.right - p.left - 44, desktop_font_.Get(), palette::text(), DWRITE_TEXT_ALIGNMENT_CENTER);
        y += qr_h;
    }
    s.visible = capacity;
    if (cards) s.first = 0;
    for (int i = s.first; i < std::min(count, s.first + capacity); ++i) {
        const auto& row = s.rows[static_cast<size_t>(i)];
        if (row.card) {
            const float w = (p.right - p.left - 40 - card_gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
            const float x = p.left + 20 + static_cast<float>(i % columns) * (w + card_gap), card_top = y + static_cast<float>(i / columns) * (card_h + card_gap);
            const Rect card{x, card_top, x + w, card_top + card_h};
            drawAureliaCard(row, card, 16, 12, hover == SheetHit{Kind::row, i} ? 1.0f : 0.0f, desktop_strong_font_.Get(), desktop_font_.Get(), desktop_small_font_.Get());
            if (!s.back_focus && s.focus == i) desktopFocusRing(card, 12);
            desktopModalHot({Kind::row, i}, card);
            continue;
        }
        const float top = y + cards_h + (cards ? static_cast<float>(i - cards) * line_h : aurelia_ui::rowOffset(s, i, line_h, heading_h));
        const Rect r{p.left + 12, top, p.right - 12, top + line_h - 4};
        if (!row.heading.empty()) textLine(row.heading, r.left + 10, r.top - 14, r.right - r.left - 20, desktop_small_font_.Get(), palette::muted());
        const bool focused = !s.input_focus && !s.back_focus && s.focus == i, over = hover == SheetHit{Kind::row, i};
        draw(ui::Entry{.r = r, .focused = focused, .hover = over ? 1.0f : 0.0f});
        float right = r.right - 12;
        if (row.toggle) {
            desktopSwitch({right - 40, middle(r) - 11, right, middle(r) + 11}, row.checked ? 1.0f : 0.0f, row.locked, over ? 1.0f : 0.0f, rowKey(row.title, 2));
            right -= 52;
        } else if (row.page) { desktopGlyph(desktop_ui::glyph::chevron_right, right - 8, middle(r), 10, gray(0.6f)); right -= 26; }
        if (!row.value.empty() && !row.toggle) {
            const float w = std::min(240.0f, std::ceil(textAdvance(row.value, desktop_small_font_.Get())) + 4);
            textLine(row.value, right - w, middle(r), w, desktop_small_font_.Get(), palette::muted(), DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= w + 14;
        }
        const auto ink = row.locked ? gray(0.45f) : row.danger ? palette::danger() : palette::text();
        const float left = r.left + 44;
        desktopGlyph(iconOf(row), r.left + 23, middle(r), 17, ink);
        if (row.description.empty()) textLine(row.title, left, middle(r), right - left, desktop_font_.Get(), ink);
        else {
            textLine(row.title, left, middle(r) - 9, right - left, desktop_font_.Get(), ink);
            textLine(row.description, left, middle(r) + 9, right - left, desktop_small_font_.Get(), palette::muted());
        }
        if (!row.locked && row.action != aurelia_ui::Action::none) desktopModalHot({Kind::row, i}, r);
    }
    if (count > capacity) {
        draw(ui::Scrollbar{.x = p.right - 8, .top = y, .bottom = y + list_h - 8, .offset = static_cast<float>(s.first), .range = static_cast<float>(count - capacity), .page = static_cast<float>(capacity)});
    }
    if (!count && !s.busy && !s.ubisoft) textLine(tr(L"Brak pozycji"), p.left + 24, y + 22, p.right - p.left - 48, desktop_font_.Get(), palette::muted());
    y += cards_h + list_h;
    if (status > 0) textLine(s.status, p.left + 22, y + 12, p.right - p.left - 44, desktop_small_font_.Get(), palette::muted());
    if (field_h > 0) {
        const float fy = p.bottom - 20 - 40;
        const Rect f{p.left + 20, fy, p.right - 20 - 130, fy + 40}, b{p.right - 20 - 120, fy, p.right - 20, fy + 40};
        const auto value = s.input_secret ? std::wstring(s.input.size(), L'\u2022') : s.input; // The password shows as dots.
        desktopTextField(f, value, s.input_hint, value.size(), s.input_focus, false, hover.kind == Kind::field ? 1.0f : 0.0f);
        desktopModalHot({Kind::field}, f);
        const bool ready = !s.input.empty() && !s.busy;
        desktopButton(b, 2, hover == SheetHit{Kind::action, 0} ? 1.0f : 0.0f, false, ready, 0, s.submit);
        if (ready) desktopModalHot({Kind::action, 0}, b);
    }
    desktop_modal_ = desktop_ui::DialogKind::aurelia;
    target_->SetTransform(saved);
}

// A QR code: dark modules on a white square whose margin is its quiet zone; whole pixels per module.
void Renderer::drawQrCode(settings_ui::Rect r, const std::vector<uint8_t>& modules, int size) {
    if (size <= 0 || modules.size() != static_cast<size_t>(size) * static_cast<size_t>(size)) return;
    brush(D2D1::ColorF(1, 1, 1));
    target_->FillRoundedRectangle(corners::rect(box(r), 8, 8), solid_.Get());
    const float cell = std::max(1.0f, std::floor((r.right - r.left) / static_cast<float>(size + 6)));
    const float left = std::round(r.left + ((r.right - r.left) - cell * static_cast<float>(size)) * 0.5f);
    const float top = std::round(r.top + ((r.bottom - r.top) - cell * static_cast<float>(size)) * 0.5f);
    brush(D2D1::ColorF(0, 0, 0));
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size;) {
            if (!modules[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)]) { ++x; continue; }
            int end = x;
            while (end < size && modules[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(end)]) ++end; // One rectangle per run.
            target_->FillRectangle(D2D1::RectF(left + cell * static_cast<float>(x), top + cell * static_cast<float>(y),
                                                left + cell * static_cast<float>(end), top + cell * static_cast<float>(y + 1)), solid_.Get());
            x = end;
        }
}

void Renderer::drawCloudGlyph(float cx, float cy, D2D1_COLOR_F ink, std::optional<aurelia::CloudState> state) {
    using S = aurelia::CloudState;
    // The cloud: three round tops on a flat base, filled.
    brush(ink);
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 1.5f, cy - 2.5f), 7.0f, 7.0f), solid_.Get());
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 8.0f, cy + 1.5f), 4.8f, 4.8f), solid_.Get());
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 7.0f, cy + 1.0f), 5.4f, 5.4f), solid_.Get());
    target_->FillRoundedRectangle(corners::rect(D2D1::RectF(cx - 8.0f, cy + 0.5f, cx + 7.5f, cy + 6.4f), 2.5f, 2.5f), solid_.Get());
    if (!state) return;
    const bool synced = *state == S::synced, problem = *state == S::conflicts || *state == S::incomplete || *state == S::failed;
    const bool moving = *state == S::syncing || *state == S::checking;
    if (!synced && !problem && !moving) return;
    // The badge on its lower right: a tick, an exclamation mark, or two dots while it works.
    const float bx = cx + 9.5f, by = cy + 6.5f;
    brush(gray(0.07f)); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 7.2f, 7.2f), solid_.Get());
    brush(problem ? palette::dangerStrong() : ink); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by), 5.6f, 5.6f), solid_.Get());
    const auto mark = gray(0.07f);
    if (synced) { line(bx - 3.0f, by, bx - 0.8f, by + 2.4f, mark, 1.6f); line(bx - 0.8f, by + 2.4f, bx + 3.2f, by - 2.2f, mark, 1.6f); }
    else if (problem) { line(bx, by - 3.2f, bx, by + 0.6f, mark, 1.7f); brush(mark); target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by + 2.8f), 0.9f, 0.9f), solid_.Get()); }
    else { brush(mark); for (const float dx : {-2.2f, 2.2f}) target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx + dx, by), 1.1f, 1.1f), solid_.Get()); }
}