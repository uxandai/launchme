// Desktop mode, the keyboard: shortcuts, arrows over the sections and the grid, Enter and Back,
// type-to-search and the search field.
#include "launcher.hpp"
#include "launcher_internal.hpp"

#include <algorithm>

using namespace desktop_ui;
using library_manager_ui::Page;

// ---- Keys ------------------------------------------------------------------------------------

bool Launcher::desktopKey(WPARAM key, bool repeated) {
    if (discordDocked() && topModal() == Modal::none && !desktop_menu_ && !desktop_downloads_open_ && !desktop_quick_.open) {
        // The window's own shortcuts leave the page; the library under it takes no key.
        const bool control = keyDown(VK_CONTROL) && !keyDown(VK_MENU);
        if (key == VK_ESCAPE || key == VK_BACK) { if (!repeated) discordUndock(); return true; }
        if (!control && key != VK_F11 && key != VK_F3) return true;
        if (control && key != VK_CONTROL && key != 'J') discordUndock();
    }
    if (desktopTextKey(key)) return true; // Selection, words and the clipboard in the focused field.
    // Inline header search in Desktop Settings (no separate search screen).
    if (desktop_mode_ && screen_ == ScreenMode::settings && topModal() == Modal::none && !friends_open_ && !keyboard_.open && !launchAnimationActive()) {
        const bool control = keyDown(VK_CONTROL) && !keyDown(VK_MENU);
        if (desktopSettingsSearchFocused()) {
            auto& query = settings_search_query_;
            auto& caret = desktop_settings_search_caret_;
            caret = std::min(caret, query.size());
            if ((control && key == 'F') || key == VK_F3) {
                desktop_text_anchor_ = query.empty() ? std::wstring::npos : 0;
                caret = query.size();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return true;
            }
            switch (key) {
            case VK_ESCAPE:
                if (!query.empty()) desktopSettingsSearchClear(false);
                else desktopSettingsSearchFocus(false);
                return true;
            case VK_RETURN:
                if (!query.empty() && !settings_rows_.empty() &&
                    settings_rows_[0].id == settings_ui::Id::settings_hit && !settings_rows_[0].locked) {
                    settingsSearchJump(static_cast<size_t>(std::stoul(settings_rows_[0].key)));
                } else {
                    desktopSettingsSearchFocus(false);
                }
                return true;
            case VK_DOWN: case VK_TAB:
                desktopSettingsSearchFocus(false);
                desktop_sheet_keyboard_ = true;
                if (!settings_rows_.empty()) {
                    settings_state_.enter(static_cast<int>(settings_rows_.size()));
                    settings_state_.selected[settings_state_.category] = 0;
                    desktop_sheet_row_ = 0;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return true;
            case VK_BACK:
                if (caret > 0) {
                    query.erase(caret - 1, 1);
                    --caret;
                    desktopSettingsSearchChanged();
                }
                return true;
            case VK_DELETE:
                if (caret < query.size()) {
                    query.erase(caret, 1);
                    desktopSettingsSearchChanged();
                }
                return true;
            default:
                return !control && key != VK_F11 && key != VK_F8;
            }
        }
        if (desktopSettingsSearchActive()) {
            if (key == VK_ESCAPE && !repeated) { desktopSettingsSearchClear(true); return true; }
            if (key == VK_UP && settings_state_.options && settings_state_.row() == 0) {
                desktopSettingsSearchFocus(true);
                return true;
            }
        }
    }
    // The game's menu from Szczegóły' "…" (a page in the library's place): it takes the keys.
    if (desktop_menu_ && desktopSheet() && topModal() == Modal::none && !friends_open_) { desktopMenuKey(key); return true; }
    if (desktop_mode_ && screen_ == ScreenMode::store && topModal() == Modal::none && !friends_open_ && !keyboard_.open && !launchAnimationActive() && !keyDown(VK_MENU))
        return desktopStoreKey(key);
    if (desktop_mode_ && screen_ == ScreenMode::screenshots && topModal() == Modal::none && !friends_open_ && !keyboard_.open && !launchAnimationActive()) {
        screenshotsKey(key);
        return true;
    }
    if (desktop_mode_ && screen_ == ScreenMode::music && topModal() == Modal::none && !friends_open_ && !keyboard_.open && !launchAnimationActive()) {
        return musicKey(static_cast<UINT>(key), repeated);
    }
    if (desktop_meta_.open) {
        if (desktopActive() && topModal() == Modal::none && !friends_open_) return desktopMetaKey(key);
        desktopMetaClose();
    }
    if (desktop_quick_.open) {
        if (desktopActive() && topModal() == Modal::none && !friends_open_) return desktopQuickKey(key);
        desktopQuickClose();
    }
    if (!desktopActive() || topModal() != Modal::none || friends_open_ || keyboard_.open || launchAnimationActive()) return false;
    const bool control = keyDown(VK_CONTROL), shift = keyDown(VK_SHIFT);
    if (keyDown(VK_MENU)) return false;
    if (control && key == 'K') { if (!repeated) desktopQuickOpen(); return true; } // Quick search over the library.
    if (pending_launch_) return key != VK_F8;
    if (desktop_menu_) { desktopMenuKey(key); return true; }
    if (desktop_downloads_open_ && (key == VK_ESCAPE || key == VK_BACK)) { desktop_downloads_open_ = false; InvalidateRect(hwnd_, nullptr, FALSE); return true; }
    if (key == VK_F11) { if (!repeated) toggleMaximized(); return true; }
    if (key == VK_F5) {
        if (!repeated) {
            desktopRefreshLibraries();
        }
        return true;
    }
    if (control && key == 'F') { desktopSearchFocus(true); return true; }
    // The title bar's tools from the keyboard: Ctrl+, Ustawienia, Ctrl+J Pobierania.
    if (control && key == VK_OEM_COMMA) { if (!repeated) openSettings(); return true; }
    if (control && key == 'J') { if (!repeated) desktopToggleDownloads(); return true; }
    if (control && key == 'H') { if (!repeated) togglePrivateCategory(); return true; }
    if (control && key == 'Z') { if (!repeated && !undoLast()) navigationBoundary(); return true; }
    if (control && (key == VK_OEM_PLUS || key == VK_ADD)) { desktopSetPoster(static_cast<float>(settings_.desktop_poster) + 16); return true; }
    if (control && (key == VK_OEM_MINUS || key == VK_SUBTRACT)) { desktopSetPoster(static_cast<float>(settings_.desktop_poster) - 16); return true; }
    if (control && (key == '0' || key == VK_NUMPAD0)) { desktopSetPoster(poster_default); return true; }
    if (desktop_search_focus_) {
        auto& query = desktop_query_;
        auto& caret = desktop_caret_;
        caret = std::min(caret, query.size());
        const auto edited = [&] { desktop_query_dirty_ = true; desktop_query_edited_ = std::chrono::steady_clock::now(); InvalidateRect(hwnd_, nullptr, FALSE); };
        switch (key) {
        case VK_ESCAPE:
            if (!query.empty()) { query.clear(); caret = 0; desktopApplyQuery(); }
            else desktopSearchFocus(false);
            return true;
        case VK_RETURN: case VK_DOWN: case VK_TAB:
            desktopSearchFocus(false);
            desktop_zone_ = 1; desktop_keyboard_ = true;
            if (desktop_query_dirty_) desktopApplyQuery();
            if (!cards_.empty()) desktopFocus(0);
            if (key == VK_RETURN && cards_.size() == 1) desktopPickSelected(); // One result: Enter picks it.
            return true;
        case VK_LEFT: if (caret) --caret; InvalidateRect(hwnd_, nullptr, FALSE); return true;
        case VK_RIGHT: if (caret < query.size()) ++caret; InvalidateRect(hwnd_, nullptr, FALSE); return true;
        case VK_HOME: caret = 0; InvalidateRect(hwnd_, nullptr, FALSE); return true;
        case VK_END: caret = query.size(); InvalidateRect(hwnd_, nullptr, FALSE); return true;
        case VK_BACK:
            if (!caret) { if (!repeated) desktopClearScope(); return true; }
            if (control) { // The word before the caret.
                size_t start = caret;
                while (start && query[start - 1] == L' ') --start;
                while (start && query[start - 1] != L' ') --start;
                query.erase(start, caret - start); caret = start;
            } else { query.erase(caret - 1, 1); --caret; }
            edited();
            return true;
        case VK_DELETE: if (caret < query.size()) { query.erase(caret, 1); edited(); } return true;
        case 'V':
            if (control && OpenClipboard(hwnd_)) {
                if (const auto handle = GetClipboardData(CF_UNICODETEXT)) {
                    if (const auto* text = static_cast<const wchar_t*>(GlobalLock(handle))) {
                        const size_t limit = std::min<size_t>(GlobalSize(handle) / sizeof(wchar_t), 80);
                        for (size_t i = 0; i < limit && text[i] && query.size() < 80; ++i)
                            if (text[i] >= L' ') query.insert(caret++, 1, text[i]);
                        GlobalUnlock(handle);
                    }
                }
                CloseClipboard();
                edited();
            }
            return true;
        default: return !control; // WM_CHAR types the rest.
        }
    }
    desktop_keyboard_ = true;
    switch (key) {
    case VK_LEFT: desktopMove(-1, 0, shift); return true;
    case VK_RIGHT: desktopMove(1, 0, shift); return true;
    case VK_UP: desktopMove(0, -1, shift); return true;
    case VK_DOWN: desktopMove(0, 1, shift); return true;
    case VK_HOME: case VK_END:
        if (desktop_zone_ == 1 && !cards_.empty()) {
            const size_t target = key == VK_HOME ? 0 : cards_.size() - 1;
            if (shift) desktopMarkRange(desktop_anchor_, target); else { desktop_marked_.clear(); desktop_anchor_ = target; }
            desktopFocus(target);
        }
        return true;
    case VK_PRIOR: case VK_NEXT:
        if (downloadsOpen() && downloadsHasMultipleDrives()) {
            downloadsCycleStorage(key == VK_PRIOR ? -1 : 1);
        } else if (desktop_zone_ == 1 && !cards_.empty()) {
            const auto L = desktopLayout();
            const int rows = std::max(1, static_cast<int>(L.viewHeight() / L.rowStep()));
            desktopMove(0, key == VK_PRIOR ? -rows : rows, shift);
        }
        return true;
    case VK_RETURN:
        // Ctrl+Enter plays (or installs) the focused game at once, whatever Enter's default action.
        if (!repeated && control && desktop_zone_ == 1 && !cards_.empty() && selected_ < cards_.size() && isGame(cards_[selected_].game)) desktopLaunchSelected();
        else if (!repeated) desktopAccept();
        return true;
    case VK_DELETE:
        // Del hides the focused game (as the menu's Ukryj; again shows it).
        if (!repeated && desktop_zone_ == 1 && !cards_.empty() && selected_ < cards_.size() && !hideableCopies(cards_[selected_].game).empty()) {
            const auto game = cards_[selected_].game; // A copy: hiding rebuilds the cards.
            toggleHidden(game);
        }
        return true;
    case VK_SPACE:
        if (!repeated) {
            if (control && desktop_zone_ == 1 && !cards_.empty()) desktopToggleMark(selected_);
            else desktopAccept();
        }
        return true;
    case VK_APPS: case VK_F10:
        if (key == VK_F10 && !shift) return false;
        if (!cards_.empty()) {
            const auto r = desktopLayout().poster(selected_, desktop_scroll_);
            desktopOpenGameMenu(r.left + 16, r.top + 16, true);
        }
        return true;
    case VK_ESCAPE: case VK_BACK: desktopBack(); return true;
    case VK_TAB: {
        // Sidebar → grid → pane → search, Shift backwards.
        constexpr int order[] = {0, 1, 2, 3};
        int at = desktop_zone_;
        at = (at + (shift ? 3 : 1)) % 4;
        if (settings_.desktop_view == 4 && at == 2) at = shift ? 1 : 3;
        if (order[at] == 3) desktopSearchFocus(true);
        else {
            desktop_zone_ = order[at];
            if (desktop_zone_ == 0) {
                const auto rows = desktopRows();
                for (int i = 0; i < static_cast<int>(rows.size()); ++i)
                    if (!rows[static_cast<size_t>(i)].heading && rows[static_cast<size_t>(i)].entry == desktopEntryIndex(desktop_section_)) desktop_sidebar_focus_ = i;
            }
            if (desktop_zone_ == 2) desktop_pane_focus_ = 0;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    case VK_F2: {
        const auto* entry = desktopEntry();
        if (entry && entry->kind == EntryKind::collection) desktopCollectionDialog(entry->collection, Page::name);
        return true;
    }
    case 'A':
        if (control) { desktopMarkRange(0, cards_.empty() ? 0 : cards_.size() - 1); return true; }
        break;
    default: break;
    }
    if (control) return false;
    // Letters and digits: WM_CHAR starts the search with them.
    return (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') || (key >= VK_OEM_1 && key <= VK_OEM_8) || key == VK_OEM_102 ||
           (key >= VK_NUMPAD0 && key <= VK_DIVIDE);
}

void Launcher::desktopMove(int dx, int dy, bool extend) {
    if (!desktopActive()) return;
    desktop_keyboard_ = true;
    if (desktop_menu_) { desktopMenuKey(dy < 0 ? VK_UP : dy > 0 ? VK_DOWN : dx < 0 ? VK_LEFT : VK_RIGHT); return; }
    const auto L = desktopLayout();
    if (desktop_zone_ == 3) { if (dy > 0) { desktopSearchFocus(false); desktop_zone_ = 1; if (!cards_.empty()) desktopFocus(selected_); } return; }
    if (desktop_zone_ == 0) {
        const auto rows = desktopRows();
        if (rows.empty()) return;
        if (dx > 0) { desktop_zone_ = 1; if (!cards_.empty()) desktopFocus(selected_); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (dx < 0) {
            // Left on a heading folds its group, as in a tree.
            if (desktop_sidebar_focus_ >= 0 && desktop_sidebar_focus_ < static_cast<int>(rows.size()) && rows[static_cast<size_t>(desktop_sidebar_focus_)].heading) {
                desktop_collapsed_[static_cast<size_t>(rows[static_cast<size_t>(desktop_sidebar_focus_)].group)] = true;
                desktopSaveState();
            } else navigationBoundary();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        const int current = std::clamp(desktop_sidebar_focus_, 0, static_cast<int>(rows.size()) - 1);
        const int next = std::clamp(current + dy, 0, static_cast<int>(rows.size()) - 1);
        if (next == current && desktop_sidebar_focus_ >= 0) { navigationBoundary(); return; }
        desktop_sidebar_focus_ = next;
        const auto& row = rows[static_cast<size_t>(next)];
        if (!row.heading) desktopShowSection(desktop_entries_[static_cast<size_t>(row.entry)].id);
        // Keep the row in view.
        const auto r = L.sidebarRow(row, desktop_sidebar_scroll_);
        if (r.top < L.sidebarTop()) desktop_sidebar_scroll_ -= L.sidebarTop() - r.top;
        else if (r.bottom > L.sidebarBottom()) desktop_sidebar_scroll_ += r.bottom - L.sidebarBottom();
        desktop_sidebar_scroll_ = std::clamp(desktop_sidebar_scroll_, 0.0f, L.sidebarMaxScroll(rows));
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (desktop_zone_ == 2) {
        const bool bulk = desktopTargets().size() > 1;
        int focus = desktop_pane_focus_;
        // The buttons' line: Graj, Zmień wersję, the star, "…" (the ones shown); the quick actions below.
        std::vector<int> line{0};
        if (L.stream) line.push_back(Layout::pane_stream_focus);
        if (L.versions) line.push_back(Layout::pane_versions_focus);
        if (L.favorite) line.push_back(1);
        line.push_back(2);
        const auto at = std::find(line.begin(), line.end(), focus);
        const bool top = at != line.end();
        if (bulk) focus = std::clamp(focus + dy + dx, 0, Layout::bulk_count - 1);
        else if (dy > 0) focus = top ? 3 + std::min(static_cast<int>(at - line.begin()), Layout::quick_count - 1) : focus;
        else if (dy < 0) focus = top ? focus : line[std::min(static_cast<size_t>(focus - 3), line.size() - 1)];
        else if (dx < 0 && (focus == 0 || focus == 3)) { desktop_zone_ = 1; InvalidateRect(hwnd_, nullptr, FALSE); return; }
        else if (top) focus = line[std::clamp(static_cast<int>(at - line.begin()) + dx, 0, static_cast<int>(line.size()) - 1)];
        else focus = std::clamp(focus + dx, 3, 3 + Layout::quick_count - 1);
        if (focus == desktop_pane_focus_) navigationBoundary();
        desktop_pane_focus_ = focus;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    // The grid.
    if (cards_.empty()) {
        if (dx < 0) desktop_zone_ = 0;
        else if (dy < 0) desktopSearchFocus(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const int columns = L.columns();
    const int count = static_cast<int>(cards_.size()), current = static_cast<int>(selected_);
    // Kontynuuj grę's tiles are a row of their own above the grid: the grid's columns count after them.
    const int tiles = static_cast<int>(std::min(L.continueCards(), cards_.size()));
    const bool on_tile = current < tiles;
    const int column = on_tile ? current : (current - tiles) % columns;
    const int last_column = on_tile ? tiles - 1 : columns - 1;
    // Up or down across the tiles' edge: the card nearest below or above, by its middle.
    const auto nearest = [&](int from, int to) {
        const auto r = L.poster(static_cast<size_t>(current), 0);
        const float middle = (r.left + r.right) * 0.5f;
        int best = from;
        float best_distance = 1e9f;
        for (int i = from; i < to && i < count; ++i) {
            const auto c = L.poster(static_cast<size_t>(i), 0);
            const float distance = std::abs((c.left + c.right) * 0.5f - middle);
            if (distance < best_distance) { best_distance = distance; best = i; }
        }
        return best;
    };
    if (settings_.desktop_view == 4 && dx && !extend && (dx > 0 || desktop_table_.scroll > 0)) {
        desktopTableScroll(150.0f * dx); return;
    }
    if (dx < 0 && column == 0 && !extend) {
        desktop_zone_ = 0;
        const auto rows = desktopRows();
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
            if (!rows[static_cast<size_t>(i)].heading && rows[static_cast<size_t>(i)].entry == desktopEntryIndex(desktop_section_)) desktop_sidebar_focus_ = i;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (dx > 0 && (column == last_column || current + 1 >= count) && !extend) { desktop_zone_ = 2; desktop_pane_focus_ = 0; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (dy < 0 && (on_tile || (!tiles && current < columns)) && !extend) { desktopSearchFocus(true); return; }
    int next = std::clamp(current + dx + dy * columns, 0, count - 1);
    if (dy > 0 && on_tile) next = tiles < count ? nearest(tiles, tiles + columns) : current;
    else if (dy < 0 && tiles && current - tiles < columns) next = nearest(0, tiles);
    else if (!on_tile && dx < 0 && next < tiles) next = current;
    if (next == current) { navigationBoundary(); return; }
    if (extend) desktopMarkRange(desktop_anchor_, static_cast<size_t>(next));
    else { desktop_marked_.clear(); desktop_anchor_ = static_cast<size_t>(next); }
    desktopFocus(static_cast<size_t>(next));
}

void Launcher::desktopAccept() {
    if (desktop_menu_) { desktopMenuKey(VK_RETURN); return; }
    switch (desktop_zone_) {
    case 0: {
        const auto rows = desktopRows();
        if (desktop_sidebar_focus_ < 0 || desktop_sidebar_focus_ >= static_cast<int>(rows.size())) { desktop_zone_ = 1; break; }
        const auto& row = rows[static_cast<size_t>(desktop_sidebar_focus_)];
        if (row.heading) desktopActivate({Target::sidebar_row, desktop_sidebar_focus_});
        else if (actionEntry(desktop_entries_[static_cast<size_t>(row.entry)].kind)) desktopPickEntry(desktop_entries_[static_cast<size_t>(row.entry)]);
        else desktop_zone_ = 1;
        break;
    }
    case 2: {
        if (desktopTargets().size() > 1) { desktopActivate({Target::bulk, desktop_pane_focus_}); break; }
        const int focus = desktop_pane_focus_;
        if (focus == 0) desktopActivate({Target::pane_primary, 0});
        else if (focus == 1) desktopActivate({Target::pane_favorite, 0});
        else if (focus == 2) desktopActivate({Target::pane_more, 0});
        else if (focus == Layout::pane_versions_focus) desktopActivate({Target::pane_versions, 0});
        else if (focus == Layout::pane_stream_focus) desktopActivate({Target::pane_stream, 0});
        else desktopActivate({Target::pane_quick, focus - 3});
        break;
    }
    case 3: desktopKey(VK_RETURN, false); break;
    default: desktopPickSelected(); break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopBack() {
    if (desktop_menu_) { desktopCloseMenu(); return; }
    if (desktop_downloads_open_) desktop_downloads_open_ = false;
    else if (desktop_drag_.kind != DesktopDrag::Kind::none) { desktop_drag_ = {}; if (GetCapture() == hwnd_) ReleaseCapture(); }
    else if (desktop_search_focus_ || !desktop_query_.empty()) {
        if (!desktop_query_.empty()) { desktop_query_.clear(); desktop_caret_ = 0; desktopApplyQuery(); }
        desktopSearchFocus(false);
    } else if (!desktop_marked_.empty()) desktop_marked_.clear();
    else if (desktop_zone_ != 1) desktop_zone_ = 1;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::desktopCharacter(wchar_t character) {
    if (!desktopActive() || friends_open_ || desktop_menu_ || topDialog() != Modal::none) return false;
    if (character < L' ' || character == 127) return desktop_search_focus_;
    if (!desktop_search_focus_) {
        if (character == L' ') return true; // Space plays the game (WM_KEYDOWN); it starts no search.
        desktopSearchFocus(true);
        desktop_query_.clear(); desktop_caret_ = 0; // Typing over the grid starts a new search.
    }
    if (desktop_query_.size() >= 80) return true;
    desktop_caret_ = std::min(desktop_caret_, desktop_query_.size());
    desktop_query_.insert(desktop_caret_++, 1, character);
    desktop_query_dirty_ = true;
    desktop_query_edited_ = std::chrono::steady_clock::now();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::desktopSearchFocus(bool focus) {
    desktop_search_focus_ = focus;
    if (focus) { desktop_zone_ = 3; desktop_caret_ = desktop_query_.size(); desktop_downloads_open_ = false; }
    else if (desktop_zone_ == 3) desktop_zone_ = 1;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopApplyQuery() {
    desktop_query_dirty_ = false;
    desktop_marked_.clear();
    desktop_scroll_ = desktop_scroll_target_ = 0;
    desktop_focus_key_.clear();
    selected_ = 0;
    if (desktopActive()) rebuildCards(true);
}
