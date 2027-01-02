#pragma once
// Aurelia's management pages (src/app/aurelia_ui.cpp): the setup page and a game's pages (cloud,
// DLC, versions, Workshop, libraries). Tryb TV draws them as a standard dialog with this geometry
// (src/ui/aurelia_renderer.cpp); the desktop window as a desktop dialog that records its own
// hotspots. Friends and chat are not here: they live in the drawer (friend_chat_view.hpp).
#include "settings_view.hpp"
#include "../store/aurelia.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

namespace aurelia_ui {
inline const wchar_t* notice() {
    return tr(L"Aurelia instaluje i aktualizuje gry Steam oraz synchronizuje zapisy bez klienta Steam. Gry sieciowe i z DRM mogą go nadal wymagać.");
}
enum class Page { setup, windows, game, cloud, dlc, versions, branches, workshop, libraries };
enum class Action {
    none, toggle, cloud_toggle, default_launch, stand_in, helper, repository, login, logout, reconnect, refresh, close,
    login_start, login_refresh, login_cancel, // The in-app sign-in (setup page): open it, a new QR code, leave it.
    cloud, dlc, versions, branches, workshop,
    sync, resolve_cloud, resolve_local, install, update, verify, cancel, pause, resume, forget, forget_files, relink, import_files, duplicates, uninstall, steam, auto_cloud,
    enable_dlc, disable_dlc, pin, unpin, downgrade, set_branch, move, choose_library, browse_library,
    workshop_install, workshop_subscribe, workshop_unsubscribe,
    // macOS, the page "Gry Windows ze Steam": the way they run (Row::payload), then that way's own rows:
    // the Windows Steam client in Wine, or a patch of the Mac client (platform/steam_patch.hpp).
    windows_page, windows_mode, windows_builds, steam_wine, steam_wine_remove, patch_install, patch_undo, patch_page
};
struct Row {
    std::wstring title, description, value;
    Action action = Action::none;
    uint64_t id = 0;
    std::wstring payload;
    bool checked = false, toggle = false, danger = false, locked = false;
    bool page = false; // Opens a page of its own (a chevron).
    std::wstring heading; // Said above this row: the group it begins.
    // One of a few ways to choose from, compared side by side as cards above the plain rows: `title`,
    // what it is (`description`), who it is for, then what it gives and what it costs.
    struct Fact { bool good = true; std::wstring text; };
    bool card = false;
    std::wstring audience;
    std::vector<Fact> facts;
};
inline bool opensPage(Action action) {
    return action == Action::cloud || action == Action::dlc || action == Action::versions || action == Action::branches || action == Action::workshop || action == Action::windows_page;
}
struct State {
    bool open = false, intro = false, busy = false, input_focus = false;
    bool enabled = false, active = false, installed = false, authenticated = false;
    Page page = Page::setup;
    Game game;
    std::shared_ptr<const std::vector<uint8_t>> cover; // The game's, beside the heading.
    std::wstring title, subtitle, status, input, input_hint, submit;
    std::vector<Row> rows;
    int focus = 0, first = 0, hover = -9;
    std::optional<Row> confirmation;
    std::optional<bool> pinned; // From the game page's `available`; unknown until it answers.
    float progress = -1;
    float notice_height = 0; // The setup page's note, measured while drawing (Tryb TV).
    int visible = 0;         // Rows the last drawn dialog shows; 0 before the first frame.
    bool confirm_focus = false; // Confirmation: Potwierdź (true) or Anuluj (false) has the focus.
    bool confirm_only = false;  // Opened for its question alone (Odinstaluj from the game's menu): the answer closes it.
    // The sign-in page (src/app/aurelia_ui.cpp): Steam's QR code for the Steam Mobile app and, in the
    // same page, the field for the account's name and then its password (dots); a Steam Guard code
    // when Steam asks for one; waiting while the password's sign-in runs. The QR challenge comes as
    // rows of modules (1: dark), scanned or not.
    enum class Login { none, form, guard, waiting };
    Login login = Login::none;
    bool ubisoft = false; // Shared sign-in dialog, without Steam setup or QR.
    std::wstring login_account; // Typed: the field then takes the password.
    bool guard_email = false, qr_scanned = false, qr_failed = false, input_secret = false;
    std::vector<uint8_t> qr;
    int qr_size = 0;
    int cards() const { // The cards come first.
        int count = 0;
        while (count < static_cast<int>(rows.size()) && rows[static_cast<size_t>(count)].card) ++count;
        return count;
    }
    bool back_focus = false; // Back (Tryb TV and the desktop's inner pages) or ✕ has the focus.
};

// How many rows from `first` on fit in `room`, their groups' headings with them; past the last one plain rows are counted.
inline int fitting(const State& s, int first, float room, float step, float heading) {
    float y = 0;
    int i = std::max(0, first);
    for (;; ++i) {
        y += step + (i < static_cast<int>(s.rows.size()) && !s.rows[static_cast<size_t>(i)].heading.empty() ? heading : 0.0f);
        if (y > room + 0.5f) break;
    }
    return std::max(1, i - std::max(0, first));
}
// Scrolls just enough to show the focused row, and never past the last one. Returns how many rows are shown.
inline int scrolled(State& s, float room, float step, float heading) {
    const int count = static_cast<int>(s.rows.size());
    s.first = std::clamp(s.first, 0, std::max(0, std::min(s.focus, count - 1)));
    while (s.first < count - 1 && s.focus >= s.first + fitting(s, s.first, room, step, heading)) ++s.first;
    while (s.first > 0 && s.first - 1 + fitting(s, s.first - 1, room, step, heading) >= count) --s.first;
    return fitting(s, s.first, room, step, heading);
}
// Where a row begins below the first one shown.
inline float rowOffset(const State& s, int index, float step, float heading) {
    float y = 0;
    for (int i = s.first; i <= index && i < static_cast<int>(s.rows.size()); ++i)
        y += (i < index ? step : 0.0f) + (s.rows[static_cast<size_t>(i)].heading.empty() ? 0.0f : heading);
    return y;
}

// Tryb TV: a panel in the middle of the 1600 × 900 canvas, Back and the title at its top, the rows,
// and at the bottom the status line and an optional field. Hit codes: -1 Back, -2 the field,
// -3 its button, -4 Anuluj, -5 Potwierdź, a row's index, -9 nothing.
struct Layout {
    float width = 1600, height = 900;
    int cards = 0; // State::cards(): the panel is wider, with the cards in one line above the rows (layoutFor).
    bool compact_login = false;
    static constexpr float card_gap = 16, card_height = 372, cards_gap = 22;
    static constexpr float pad = 40, row_height = 64, row_step = 72, heading = 40, header = 136, status_space = 40;
    settings_ui::Rect panel() const {
        const float w = std::min(cards ? 1480.0f : 960.0f, width - 64), h = std::min(compact_login ? 276.0f : cards ? 852.0f : 808.0f, height - 32);
        return {(width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2};
    }
    settings_ui::Rect back() const { const auto p = panel(); return {p.left + pad, p.top + pad, p.left + pad + 48, p.top + pad + 48}; }
    // The game's cover after Back, the heading beside it.
    settings_ui::Rect cover() const { const auto b = back(); const float y = (b.top + b.bottom) * 0.5f; return {b.right + 18, y - 40, b.right + 18 + 54, y + 40}; }
    // The sign-in's QR code (on white, its quiet zone inside) under the note, centred; the rows below it.
    static constexpr float qr_side = 236, qr_block = qr_side + 44;
    float noteBottom(const State& s) const {
        const auto p = panel();
        const bool note = s.page == Page::setup && !s.confirmation && s.login == State::Login::none && s.notice_height > 0;
        return p.top + header + (note ? s.notice_height + 20 : 0.0f);
    }
    bool showsQr(const State& s) const { return s.page == Page::setup && !s.confirmation && s.login == State::Login::form && !s.qr.empty() && s.qr_size > 0; }
    settings_ui::Rect qr(const State& s) const {
        const auto p = panel(); const float top = noteBottom(s), cx = (p.left + p.right) * 0.5f;
        return {cx - qr_side * 0.5f, top, cx + qr_side * 0.5f, top + qr_side};
    }
    float rowsTop(const State& s) const { return noteBottom(s) + (showsQr(s) ? qr_block : 0.0f); }
    bool field(const State& s) const { return !s.input_hint.empty() && !s.confirmation; }
    settings_ui::Rect input() const { const auto p = panel(); return {p.left + pad, p.bottom - pad - 56, p.right - pad - 192, p.bottom - pad}; }
    settings_ui::Rect send() const { const auto p = panel(); return {p.right - pad - 180, p.bottom - pad - 56, p.right - pad, p.bottom - pad}; }
    settings_ui::Rect confirm() const { const auto p = panel(); return {p.right - pad - 200, p.bottom - pad - 56, p.right - pad, p.bottom - pad}; }
    settings_ui::Rect cancel() const { const auto c = confirm(); return {c.left - 14 - 200, c.top, c.left - 14, c.bottom}; }
    // The status line sits just above the field (or the panel's bottom padding).
    float statusY(const State& s) const { return (field(s) ? input().top - 14 : panel().bottom - pad) - status_space * 0.5f; }
    float rowsBottom(const State& s) const { return (field(s) ? input().top - 14 : panel().bottom - pad) - status_space; }
    float rowsRoom(const State& s) const { return rowsBottom(s) - rowsTop(s) + row_step - row_height; }
    int visible(const State& s) const {
        if (cards) return std::max(1, static_cast<int>(s.rows.size())); // Few rows: they never scroll.
        return fitting(s, s.first, rowsRoom(s), row_step, heading);
    }
    settings_ui::Rect row(const State& s, int index) const {
        const auto p = panel();
        if (index < cards) {
            const float w = (p.right - p.left - 2 * pad - card_gap * (cards - 1)) / cards, x = p.left + pad + index * (w + card_gap);
            return {x, rowsTop(s), x + w, rowsTop(s) + card_height};
        }
        const float y = rowsTop(s) + (cards ? card_height + cards_gap + (index - cards) * row_step : rowOffset(s, index, row_step, heading));
        return {p.left + pad, y, p.right - pad, y + row_height};
    }
    int hit(const State& s, float x, float y) const {
        if (back().contains(x, y)) return -1;
        if (s.confirmation) {
            if (cancel().contains(x, y)) return -4;
            if (confirm().contains(x, y)) return -5;
            return -9;
        }
        if (field(s)) {
            if (input().contains(x, y)) return -2;
            if (send().contains(x, y)) return -3;
        }
        for (int i = s.first; i < std::min(static_cast<int>(s.rows.size()), s.first + visible(s)); ++i)
            if (row(s, i).contains(x, y)) return i;
        return -9;
    }
    // Where the focus ring stands (it springs between them: ViewContext::aurelia_glide); none while hidden.
    std::optional<settings_ui::Rect> focusRect(const State& s) const {
        if (s.confirmation) return s.confirm_focus ? confirm() : cancel();
        if (s.back_focus) return back();
        if (s.input_focus) return field(s) ? std::optional<settings_ui::Rect>(input()) : std::nullopt;
        if (s.focus >= s.first && s.focus < std::min(static_cast<int>(s.rows.size()), s.first + visible(s))) return row(s, s.focus);
        return std::nullopt;
    }
};
inline Layout layoutFor(const State& s, float width, float height) {
    Layout layout{width, height};
    layout.compact_login = s.ubisoft;
    if (!s.confirmation) layout.cards = s.cards();
    return layout;
}
// The keys over cards: Left and Right along them; Down goes to the rows below, Up from there back to the chosen one.
inline std::optional<int> cardMove(const State& s, int dx, int dy) {
    const int cards = s.cards(), count = static_cast<int>(s.rows.size());
    if (!cards) return std::nullopt;
    if (s.focus < cards) {
        if (dx) return std::clamp(s.focus + dx, 0, cards - 1);
        if (dy > 0) return count > cards ? cards : s.focus;
        return std::nullopt; // Up: Back, as from any first row.
    }
    if (dy < 0 && s.focus == cards) {
        for (int i = 0; i < cards; ++i) if (s.rows[static_cast<size_t>(i)].checked) return i;
        return 0;
    }
    return std::nullopt;
}
}
