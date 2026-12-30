// Dodaj / Edytuj grę and Opcje uruchamiania (my_games.cpp): the panel's focus, its keys and pad, a
// tap or click on it. The Mody tab's rows (game_mods_panel.cpp) and the options under the launch tab's
// fields (launch_choices.cpp) move here like the rest.
#include "launcher.hpp"

#include <algorithm>

using custom_game_ui::Item;

namespace {
// Caret steps keep surrogate pairs together.
size_t previousStop(const std::wstring& text, size_t caret) {
    if (!caret) return 0;
    --caret;
    if (caret && IS_LOW_SURROGATE(text[caret]) && IS_HIGH_SURROGATE(text[caret - 1])) --caret;
    return caret;
}
size_t nextStop(const std::wstring& text, size_t caret) {
    if (caret >= text.size()) return text.size();
    ++caret;
    if (caret < text.size() && IS_LOW_SURROGATE(text[caret]) && IS_HIGH_SURROGATE(text[caret - 1])) ++caret;
    return caret;
}
} // namespace

void Launcher::customEditorFocus(Item item) {
    auto& ui = custom_editor_;
    if (!ui.open || ui.focus == item || (item == Item::remove && !ui.editing()) || (item == Item::identify && !ui.posterVisible()) || (item == Item::cancel && ui.instantTab())) return;
    if (custom_game_ui::tabItem(item)) { // A tab shows as soon as it is reached.
        if (ui.tabs()) {
            using custom_game_ui::Tab;
            const auto target = item == Item::tab_general ? Tab::general :
                                item == Item::tab_artwork ? Tab::artwork :
                                item == Item::tab_extras ? Tab::extras :
                                item == Item::tab_music ? Tab::music :
                                item == Item::tab_mods ? Tab::mods :
                                item == Item::tab_variables ? Tab::variables :
                                item == Item::tab_changes ? Tab::changes :
                                item == Item::tab_scripts ? Tab::scripts : Tab::launch;
            customEditorTab(target);
        }
        return;
    }
    if (item == Item::meta_identify && (!ui.general() || !ui.meta_identify_offered)) return;
    if (item == Item::meta_restore && (!ui.general() || !ui.meta_overridden)) return;
    if (custom_game_ui::artItem(item) && !ui.artwork()) return;
    if (item == Item::page_back && !ui.subpage()) return;
    if (item == Item::page_link && ui.link >= static_cast<int>(ui.links().size())) return;
    if (item == Item::chip && !ui.chipsShown()) return;
    if (item == Item::extra_row && (!ui.extras() || ui.extra_row >= ui.extraCount())) return;
    if (custom_game_ui::musicItem(item)) {
        if (!ui.music()) return;
        if (item == Item::music_current && !ui.music_has) return;
        if (item == Item::music_forget && !ui.music_has && !ui.music_silenced) return;
        if ((item == Item::music_row || item == Item::music_use) && ui.music_row >= ui.musicCount()) return;
    }
    if (item != Item::music_forget) ui.music_confirm_forget = false;
    if (custom_game_ui::nfcItem(item)) {
        if (!ui.nfc()) return;
        if (item == Item::nfc_unbind && (ui.nfc_uid.empty() || ui.nfc_pairing)) return;
    }
    if ((item == Item::var_tool || item == Item::var_card) && (!ui.variables() || (item == Item::var_card && ui.var_rows.empty()))) return;
    if ((item == Item::change_undo || item == Item::changes_copy || item == Item::changes_paste) &&
        (!ui.changes() || (item == Item::change_undo && ui.change_rows.empty()) || (item == Item::changes_copy && !ui.changes_count) || (item == Item::changes_paste && ui.changes_from.empty()))) return;
    if (item == Item::mods_open && !ui.mod_target.empty()) return;
    if (item == Item::mods_open || item == Item::mods_folder || custom_game_ui::modItem(item)) { // The Mody tab's folder and its rows.
        if (!ui.mods()) return;
        const auto* line = ui.mod_row < ui.modCount() ? &ui.mod_rows[static_cast<size_t>(ui.mod_row)] : nullptr;
        if (custom_game_ui::modItem(item) && !line) return;
        if (item == Item::mod_remove && !line->removable) return;
        if (item == Item::mod_method && !line->methods) return;
        if (item == Item::mod_action && line->action.empty()) return;
    }
    if (item == Item::option && !ui.optionOn(ui.option)) return;
    if (item == Item::option_more && (!ui.optionOn(ui.option) || !ui.options[static_cast<size_t>(ui.option)].more)) return;
    if (item == Item::option_reset && (!ui.optionOn(ui.option) || !ui.options[static_cast<size_t>(ui.option)].overridden)) return;
    if (((item == Item::pick_file || item == Item::pick_installer) && !ui.pills()) || (item == Item::pick_folder && !ui.pills() && !ui.folderButton())) return;
    if (item == Item::file_browse && !ui.browses(custom_game_ui::file_field)) return;
    if (item == Item::identify) ui.identify_from = ui.focus;
    if (const int row = custom_game_ui::row(item); row < custom_game_ui::field_count && !ui.shows(row)) return;
    ui.focus = item;
    ui.selected = ui.field_editing = ui.confirm_remove = ui.meta_confirm_restore = ui.confirm_discard = false;
    ui.suggestions_dismissed = false;
    customEditorClearSuggestions();
    if (const int index = custom_game_ui::field(item); index >= 0) ui.caret = ui.fields[index].size();
    customEditorReveal();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The focus on one of a row's things (Layout::Spot): which row first, then the item.
void Launcher::customEditorSpot(Item item, int sub) {
    auto& ui = custom_editor_;
    if (custom_game_ui::tabItem(item)) { customEditorFocus(item); return; }
    const bool other = custom_game_ui::Layout::subOf(ui, item) != sub;
    const bool mod = custom_game_ui::modItem(item);
    if (mod && other) modsPanelAskNothing();
    if (item == Item::option && sub == ui.limitRow() && (other || ui.focus != item)) ui.ring = custom_game_ui::ringOf(ui.options[static_cast<size_t>(sub)].limit); // Onto the chosen circle.
    if (item == Item::option || item == Item::option_more || item == Item::option_reset) ui.option = sub;
    else if (item == Item::extra_row) ui.extra_row = sub;
    else if (mod) ui.mod_row = sub;
    else if (item == Item::music_row || item == Item::music_use) ui.music_row = sub;
    else if (item == Item::chip) ui.chip = sub;
    else if (item == Item::var_card) ui.var_row = sub;
    else if (item == Item::change_undo) ui.change_row = sub;
    else if (item == Item::page_link) ui.link = sub;
    if (ui.focus != item) customEditorFocus(item);
    else if (other) { ui.confirm_remove = false; audio_.navigate(); }
    if (mod && other) modsPanelRefresh(false);
    customEditorReveal();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The column goes with the focus: its row is seen whole.
void Launcher::customEditorReveal() {
    auto& ui = custom_editor_;
    if (ui.lined() || ui.extras()) {
        if (desktop_mode_) { ui.flow_scroll = ui.desktopPageShowing(); return; }
        const auto view = renderer_.viewport();
        ui.flow_scroll = custom_game_ui::Layout::of(ui, view.width, view.height).pageShowing(ui);
        return;
    }
    if (!ui.onFlow()) return;
    if (desktop_mode_) { ui.flow_scroll = ui.flowShowing(custom_game_ui::desktop_flow, ui.desktopFlowView(), true); return; }
    const auto viewport = renderer_.viewport();
    const auto view = custom_game_ui::Layout::of(ui, viewport.width, viewport.height).flowView();
    ui.flow_scroll = ui.flowShowing(custom_game_ui::tv_flow, view.bottom - view.top, true);
}

bool Launcher::customEditorScroll(float notches) {
    auto& ui = custom_editor_;
    if (desktop_mode_ && (ui.lined() || ui.extras())) {
        if (ui.desktopPageOver() <= 0) return false;
        ui.flow_scroll = std::clamp(ui.flow_scroll - notches * custom_game_ui::State::desktop_line, 0.0f, ui.desktopPageOver());
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (ui.lined() || ui.extras()) {
        const auto view = renderer_.viewport();
        const auto layout = custom_game_ui::Layout::of(ui, view.width, view.height);
        ui.flow_scroll = std::clamp(layout.flow_scroll - notches * layout.page_step, 0.0f, layout.flowOver());
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (!ui.variables() && !ui.mods() && !ui.changes()) return false;
    const auto& sizes = desktop_mode_ ? custom_game_ui::desktop_flow : custom_game_ui::tv_flow;
    const auto viewport = renderer_.viewport();
    const auto view = custom_game_ui::Layout::of(ui, viewport.width, viewport.height).flowView();
    ui.flow_scroll -= notches * (sizes.row + sizes.gap);
    ui.flow_scroll = ui.flowShowing(sizes, desktop_mode_ ? ui.desktopFlowView() : view.bottom - view.top, false);
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// The arrows go by where things are on the page (Tryb TV's layout, the desktop window's order is the same): up and down to
// the nearest row, there to the nearest thing; left and right along the row.
void Launcher::customEditorMove(int horizontal, int vertical) {
    auto& ui = custom_editor_;
    auto layout = custom_game_ui::Layout::of(ui, 1600, 900);
    layout.flat = true;
    const auto spots = layout.spots();
    const auto sub = custom_game_ui::Layout::subOf(ui, ui.focus);
    const auto at = std::find_if(spots.begin(), spots.end(), [&](const auto& spot) { return spot.item == ui.focus && spot.sub == sub; });
    const bool on_tab = custom_game_ui::tabItem(ui.focus);
    if (on_tab && horizontal) { customEditorTabStep(horizontal); return; }
    if (at == spots.end()) { customEditorFocus(Item::save); return; }
    if (horizontal && ui.onLimit()) { // Along the frame limit's circles.
        const int next = ui.ring + (horizontal > 0 ? 1 : -1);
        if (next < 0 || next >= custom_game_ui::limit_rings) { navigationBoundary(); return; }
        ui.ring = next;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    // An option's secondary buttons ("…", Otwórz, ↺) lie within its own row.
    if (horizontal && (ui.focus == Item::option || ui.focus == Item::option_more || ui.focus == Item::option_reset)) {
        std::vector<Item> row_items{Item::option};
        for (const auto cand : {Item::option_more, Item::option_reset})
            if (std::any_of(spots.begin(), spots.end(), [&](const auto& spot) { return spot.item == cand && spot.sub == sub; })) row_items.push_back(cand);
        const auto pos = std::find(row_items.begin(), row_items.end(), ui.focus);
        if (pos != row_items.end()) {
            const int idx = static_cast<int>(pos - row_items.begin()) + (horizontal > 0 ? 1 : -1);
            if (idx >= 0 && idx < static_cast<int>(row_items.size())) { customEditorSpot(row_items[static_cast<size_t>(idx)], sub); return; }
        }
    }
    const auto from = at->r;
    const float x = (from.left + from.right) * 0.5f, y = (from.top + from.bottom) * 0.5f;
    const custom_game_ui::Layout::Spot* best = nullptr;
    float best_gap = 0, best_off = 0;
    for (const auto& spot : spots) {
        if (&spot == &*at) continue;
        const auto& r = spot.r;
        float gap = 0, off = 0;
        if (vertical) {
            gap = vertical > 0 ? r.top - from.bottom : from.top - r.bottom;
            // Into the page: its first thing; else the one over or under this one.
            off = on_tab ? r.left : x < r.left ? r.left - x : x > r.right ? x - r.right : 0.0f;
        } else {
            gap = horizontal > 0 ? r.left - from.right : from.left - r.right;
            if (std::min(r.bottom, from.bottom) - std::max(r.top, from.top) < 8) continue; // Not in this row.
            off = std::abs((r.top + r.bottom) * 0.5f - y);
        }
        if (gap < -4) continue;
        constexpr float same_row = 14;
        if (!best || gap < best_gap - same_row || (gap < best_gap + same_row && off < best_off)) { best = &spot; best_gap = gap; best_off = off; }
    }
    if (!best) { navigationBoundary(); return; }
    if (custom_game_ui::tabItem(best->item)) { customEditorFocus(ui.tabItemOf(ui.tab)); return; }
    const auto bottom = layout.button(Item::save);
    if (vertical > 0 && best->r.top >= bottom.top - 1) { customEditorFocus(Item::save); return; }
    customEditorSpot(best->item, best->sub);
}

// Another page of the tab, or a screen about the game: what was typed is saved first.
void Launcher::customEditorLink(int index) {
    using custom_game_ui::Link;
    using custom_game_ui::Tab;
    const auto links = custom_editor_.links();
    if (index < 0 || index >= static_cast<int>(links.size())) return;
    const auto link = links[static_cast<size_t>(index)];
    const auto page = link == Link::music ? Tab::music : link == Link::variables ? Tab::variables : link == Link::changes ? Tab::changes : Tab::scripts;
    if (link != Link::collections && link != Link::screenshots && link != Link::versions) {
        customEditorTab(page);
        customEditorMove(0, 1); // On its first thing.
        return;
    }
    const auto game = launch_choices_.game;
    if (!customEditorLeave()) return;
    if (link == Link::screenshots) { openScreenshots(gameKey(game)); return; }
    if (link == Link::versions) openLaunchSets(game); else openCollectionManager(game);
    if (!libraryDialogOpen()) return;
    props_return_game_ = game;
    props_return_tab_ = link == Link::versions ? Tab::launch : Tab::general;
}

// Back from a page of its own to its tab, on the row that opened it.
void Launcher::customEditorPageBack() {
    auto& ui = custom_editor_;
    if (!ui.subpage()) return;
    using custom_game_ui::Link;
    const auto link = ui.music() ? Link::music : ui.variables() ? Link::variables : ui.changes() ? Link::changes : Link::advanced;
    customEditorTab(ui.mainOf(ui.tab));
    const auto links = ui.links();
    if (const auto at = std::find(links.begin(), links.end(), link); at != links.end()) customEditorSpot(Item::page_link, static_cast<int>(at - links.begin()));
}

// Closes the panel with what was typed saved; false: a field to correct keeps it open.
bool Launcher::customEditorLeave() {
    if (!custom_editor_.open) return true;
    if (custom_editor_.instantTab()) closeCustomEditor();
    else customEditorSave();
    editor_hold_ = 0; // Something else opens over it.
    return !custom_editor_.open;
}

// "Cofnij zmiany": the page again as it was saved. A new game's "Anuluj" closes it.
void Launcher::customEditorDiscard() {
    if (!custom_editor_.flags) { closeCustomEditor(); return; }
    const auto game = launch_choices_.game;
    const auto tab = custom_editor_.tab;
    varsDiscard();
    closeCustomEditor();
    openLaunchEditor(game, tab);
}

void Launcher::customEditorKey(WPARAM key, bool repeated) {
    if (!customEditorOpen()) return;
    auto& ui = custom_editor_;
    if (key == VK_F8 && !repeated) { togglePerformance(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    if (ui.limit_open) { customEditorLimitKey(key, repeated); return; }
    if (ui.dropdown.open) { // An open list keeps the keys: Up/Down through it, A picks, B closes it.
        switch (key) {
        case VK_UP: customEditorDropdownMove(-1); break;
        case VK_DOWN: customEditorDropdownMove(1); break;
        case VK_RETURN: case VK_SPACE: if (!repeated) customEditorDropdownChoose(ui.dropdown.focus); break;
        case VK_ESCAPE: case VK_BACK: case VK_LEFT: case VK_RIGHT: case VK_TAB: customEditorDropdownClose(); break;
        default: break;
        }
        return;
    }
    if (key == VK_ESCAPE) {
        if (!ui.suggestions.empty() && !keyboard_.open) {
            customEditorClearSuggestions();
            ui.suggestions_dismissed = true;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (!desktop_mode_ && ui.field_editing) {
            ui.field_editing = false; ui.selected = false;
            customEditorClearSuggestions();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        customEditorCancel();
        return;
    }
    if ((key == VK_PRIOR || key == VK_NEXT) && ui.tabs()) { customEditorTabStep(key == VK_PRIOR ? -1 : 1); return; }
    // Q / E too, but where they are typed.
    if ((key == 'Q' || key == 'E') && ui.tabs() && !(ui.fieldEditable() && (desktop_mode_ || ui.field_editing))) {
        customEditorTabStep(key == 'Q' ? -1 : 1);
        return;
    }
    // AltGr reports Ctrl+Alt: AltGr+A types "ą" and must not select the field.
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000);
    const int index = custom_game_ui::field(ui.focus);
    const bool editing_field = index >= 0 && index != custom_game_ui::platform_field && (desktop_mode_ || ui.field_editing);
    // The platform is picked, never typed: Left/Right walk the consoles.
    if (index == custom_game_ui::platform_field) {
        if (key == VK_LEFT || key == VK_RIGHT) { customEditorCyclePlatform(key == VK_LEFT ? -1 : 1); return; }
        if (key == VK_BACK || key == VK_DELETE || key == 'V' || key == 'A') return;
    } else if (editing_field) {
        auto& text = ui.fields[index];
        ui.caret = std::min(ui.caret, text.size());
        const bool autocomplete_field = index == custom_game_ui::wine_field || index == custom_game_ui::dll_field;
        const bool popup_open = autocomplete_field && !ui.suggestions.empty() && !keyboard_.open;
        const auto edited = [&] {
            ui.error.clear(); ui.dirty |= index != custom_game_ui::music_query_field; ui.confirm_discard = false;
            if (index == custom_game_ui::wine_field) varsFill();
            if (autocomplete_field) { ui.suggestions_dismissed = false; customEditorUpdateSuggestions(); }
            changesRefresh(); InvalidateRect(hwnd_, nullptr, FALSE);
        };
        if (autocomplete_field && key == VK_SPACE && control) {
            ui.suggestions_dismissed = false;
            customEditorUpdateSuggestions(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (popup_open) {
            const int count = static_cast<int>(ui.suggestions.size());
            if (key == VK_DOWN) {
                ui.suggestion = (ui.suggestion + 1) % count;
                ui.suggestion_picked = true;
                audio_.navigate();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            if (key == VK_UP) {
                ui.suggestion = (ui.suggestion + count - 1) % count;
                ui.suggestion_picked = true;
                audio_.navigate();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            if (key == VK_TAB && !control && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                if (customEditorAcceptSuggestion()) return;
            }
            if (key == VK_RETURN && ui.suggestion_picked && !repeated) {
                if (customEditorAcceptSuggestion()) return;
            }
        }
        switch (key) {
        case 'V': if (control) { customEditorPaste(); return; } break;
        case 'A':
            if (control) { ui.selected = !text.empty(); ui.caret = text.size(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
            break;
        case VK_BACK: case VK_DELETE:
            if (ui.selected) { text.clear(); ui.caret = 0; }
            else if (key == VK_BACK && ui.caret) {
                const auto start = previousStop(text, ui.caret);
                text.erase(start, ui.caret - start); ui.caret = start;
            } else if (key == VK_DELETE && ui.caret < text.size()) text.erase(ui.caret, nextStop(text, ui.caret) - ui.caret);
            ui.selected = false; edited(); return;
        case VK_HOME: case VK_END:
            ui.caret = key == VK_HOME ? 0 : text.size(); ui.selected = false;
            if (autocomplete_field) customEditorUpdateSuggestions();
            InvalidateRect(hwnd_, nullptr, FALSE); return;
        case VK_LEFT:
            if (!desktop_mode_) {
                if (ui.selected || ui.caret > 0) {
                    ui.caret = ui.selected ? 0 : previousStop(text, ui.caret); ui.selected = false;
                    if (autocomplete_field) customEditorUpdateSuggestions();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;
            }
            if (!pad_input_ && (ui.selected || ui.caret > 0)) {
                ui.caret = ui.selected ? 0 : previousStop(text, ui.caret); ui.selected = false;
                if (autocomplete_field) customEditorUpdateSuggestions();
                InvalidateRect(hwnd_, nullptr, FALSE); return;
            }
            break;
        case VK_RIGHT:
            if (!desktop_mode_) {
                if (ui.selected || ui.caret < text.size()) {
                    ui.caret = ui.selected ? text.size() : nextStop(text, ui.caret); ui.selected = false;
                    if (autocomplete_field) customEditorUpdateSuggestions();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;
            }
            if (!pad_input_ && (ui.selected || ui.caret < text.size())) {
                ui.caret = ui.selected ? text.size() : nextStop(text, ui.caret); ui.selected = false;
                if (autocomplete_field) customEditorUpdateSuggestions();
                InvalidateRect(hwnd_, nullptr, FALSE); return;
            }
            break;
        case VK_RETURN:
            if (index == custom_game_ui::music_query_field) { // Enter searches (Tryb TV: and ends the typing).
                if (!repeated) { ui.field_editing = false; ui.selected = false; musicTabSearch(); }
                return;
            }
            if (!desktop_mode_) {
                if (!repeated) {
                    ui.field_editing = false; ui.selected = false;
                    customEditorClearSuggestions();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;
            }
            break;
        default: break;
        }
    } else if (key == VK_BACK) { customEditorCancel(); return; }
    switch (key) {
    case VK_UP: customEditorMove(0, -1); break;
    case VK_DOWN: customEditorMove(0, 1); break;
    case VK_LEFT: customEditorMove(-1, 0); break;
    case VK_RIGHT: customEditorMove(1, 0); break;
    case VK_TAB: {
        const bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (control && ui.tabs()) { customEditorTabStep(back ? -1 : 1); break; }
        auto layout = custom_game_ui::Layout::of(ui, 1600, 900);
        layout.flat = true;
        const auto spots = layout.spots();
        const int count = static_cast<int>(spots.size()), sub = custom_game_ui::Layout::subOf(ui, ui.focus);
        int position = 0;
        while (position < count && !(spots[static_cast<size_t>(position)].item == ui.focus && spots[static_cast<size_t>(position)].sub == sub)) ++position;
        if (!count) break;
        // The tabs are one stop: Ctrl+Tab goes between them.
        do position = (position + (back ? count - 1 : 1)) % count;
        while (custom_game_ui::tabItem(spots[static_cast<size_t>(position)].item) && spots[static_cast<size_t>(position)].item != ui.tabItemOf(ui.tab));
        customEditorSpot(spots[static_cast<size_t>(position)].item, spots[static_cast<size_t>(position)].sub);
        break;
    }
    case VK_RETURN: if (!repeated) customEditorAccept(); break;
    case VK_SPACE: if (!repeated && index < 0) customEditorAccept(); break; // In a field WM_CHAR types the space.
    default: break;
    }
}

void Launcher::customEditorAccept() {
    auto& ui = custom_editor_;
    if (!ui.open) return;
    switch (ui.focus) {
    case Item::pick_file: customEditorBrowse(false); break;
    case Item::pick_folder: customEditorPickFolder(); break; // One game, a ROM folder or a folder of games (add_game.cpp).
    case Item::pick_installer: customEditorPickInstaller(); break; // Setup .exe / .msi installer + auto-detect new binary.
    case Item::file_browse: customEditorBrowse(false); break;
    case Item::directory_browse: customEditorBrowse(true); break;
    case Item::chip:
        ui.fields[custom_game_ui::arguments_field] = custom_game_ui::switchChip(ui.fields[custom_game_ui::arguments_field], static_cast<size_t>(ui.chip));
        ui.dirty = true; ui.error.clear();
        changesRefresh();
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case Item::page_link: customEditorLink(ui.link); break;
    case Item::page_back: customEditorPageBack(); break;
    case Item::wine_page: {
        // Saved first (the page shows the same options), then the game's Proton / Wine page.
        const auto key = ui.game_key;
        customEditorSave();
        if (custom_editor_.open || key.empty()) break; // A field to correct.
        for (const auto* games : {&public_library_, &private_category_.games})
            for (const auto& game : *games)
                if (gameKey(game) == key) { openGameCompatSettings(game); return; }
        break;
    }
    case Item::platform: customEditorCyclePlatform(1); break;
    case Item::tab_general: customEditorTab(custom_game_ui::Tab::general); break;
    case Item::tab_artwork: customEditorTab(custom_game_ui::Tab::artwork); break;
    case Item::tab_launch: customEditorTab(custom_game_ui::Tab::launch); break;
    case Item::tab_scripts: customEditorTab(custom_game_ui::Tab::scripts); break;
    case Item::tab_mods: customEditorTab(custom_game_ui::Tab::mods); break;
    case Item::tab_extras: customEditorTab(custom_game_ui::Tab::extras); break;
    case Item::tab_music: customEditorTab(custom_game_ui::Tab::music); break;
    case Item::music_current: case Item::music_forget: case Item::music_search: case Item::music_row: case Item::music_use: musicTabAccept(); break;
    case Item::meta_identify: propsIdentify(); break;
    case Item::meta_restore: propsRestoreMetadata(); break;
    case Item::art_cover: case Item::art_poster: case Item::art_landscape: case Item::art_hero: case Item::art_logo: case Item::art_disc: case Item::art_scan:
    case Item::art_crop_cover: case Item::art_crop_hero: case Item::art_retry: propsArtAction(ui.focus); break;
    case Item::extra_row: propsExtraAccept(ui.extra_row); break;
    case Item::nfc_bind: nfcPanelTogglePair(); break;
    case Item::nfc_unbind: nfcPanelUnbind(); break;
    case Item::nfc_suspend: nfcPanelToggleSuspend(); break;
    case Item::tab_variables: customEditorTab(custom_game_ui::Tab::variables); break;
    case Item::tab_changes: customEditorTab(custom_game_ui::Tab::changes); break;
    case Item::change_undo: changesUndo(); break;
    case Item::changes_copy: changesCopy(); break;
    case Item::changes_paste: changesPaste(); break;
    case Item::var_tool: customEditorDropdown(Item::var_tool, 0); break;
    case Item::var_card: varsAccept(); break;
    case Item::mods_open: modsPanelOpenFolder(); break;
    case Item::mods_folder: modsPanelFolder(); break;
    case Item::mod_method: customEditorDropdown(Item::mod_method, ui.mod_row); break; // Its list; a pick goes on to the install.
    case Item::mod_action: modsPanelAction(false); break;
    case Item::mod_remove: modsPanelAction(true); break;
    case Item::test_before: case Item::test_started: case Item::test_exited: customEditorTestScript(custom_game_ui::row(ui.focus)); break;
    case Item::option: customEditorOptionAccept(); break;
    case Item::option_more: customEditorOptionMore(); break;
    case Item::option_reset: clearLaunchProgram(); break;
    case Item::save: customEditorSave(); break;
    case Item::cancel: customEditorDiscard(); break;
    case Item::identify: customEditorIdentify(); break;
    case Item::remove:
        if (ui.confirm_remove) { customEditorRemove(); break; }
        ui.confirm_remove = true;
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    default:
        if (ui.fieldEditable()) {
            if (!desktop_mode_) {
                ui.field_editing = true;
                ui.selected = false;
                ui.caret = ui.fields[custom_game_ui::field(ui.focus)].size();
                if (pad_input_ && pad_connected_) openKeyboard();
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else {
                customEditorMove(0, 1);
            }
        } else {
            customEditorMove(0, 1);
        }
        break;
    }
}

void Launcher::customEditorClick(float x, float y) {
    const auto view = renderer_.viewport();
    if (custom_editor_.limit_open) { // One's own frame limit: the sides step it, the number sets it, beside the panel closes it.
        const auto layout = custom_game_ui::Layout::of(custom_editor_, view.width, view.height);
        if (!layout.limitBox().contains(x, y)) customEditorLimitClose(false);
        else if (const int step = layout.limitStepAt(x)) customEditorLimitStep(step);
        else customEditorLimitClose(true);
        return;
    }
    if (custom_editor_.dropdown.open) { // An open list: a row picks, anywhere else closes it.
        const int item = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).dropdownAt(x, y);
        if (item >= 0) customEditorDropdownChoose(item); else customEditorDropdownClose();
        return;
    }
    if (!custom_editor_.suggestions.empty() && !keyboard_.open && custom_editor_.suggestion_field >= 0) {
        const auto layout = custom_game_ui::Layout::of(custom_editor_, view.width, view.height);
        const int count = static_cast<int>(custom_editor_.suggestions.size());
        if (const int item = layout.suggestAt(custom_editor_.suggestion_field, count, x, y); item >= 0) {
            customEditorAcceptSuggestion(item);
            return;
        }
        if (layout.suggestBox(custom_editor_.suggestion_field, count).contains(x, y)) return;
        customEditorClearSuggestions();
    }
    const auto hit = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).hit(x, y);
    if (!hit) return;
    if (*hit == custom_game_ui::Item::platform && custom_editor_.focus == custom_game_ui::Item::platform) { customEditorCyclePlatform(1); return; }
    if (custom_game_ui::modItem(*hit)) { // A mod row's control: that row first (its method opens its list).
        const auto layout = custom_game_ui::Layout::of(custom_editor_, view.width, view.height);
        const int row = layout.modAt(x, y);
        if (row < 0) return;
        if (row != custom_editor_.mod_row) modsPanelAskNothing();
        custom_editor_.mod_row = row;
        customEditorFocus(*hit);
        customEditorAccept();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (*hit == custom_game_ui::Item::music_row || *hit == custom_game_ui::Item::music_use) {
        const int row = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).musicAt(x, y);
        if (row < 0) return;
        custom_editor_.music_row = row;
        customEditorFocus(*hit);
        customEditorAccept();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (*hit == custom_game_ui::Item::extra_row) {
        const int row = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).extraAt(x, y);
        if (row < 0) return;
        custom_editor_.extra_row = row;
        customEditorFocus(*hit);
        customEditorAccept();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (*hit == custom_game_ui::Item::var_card) {
        customEditorSpot(*hit, custom_game_ui::Layout::of(custom_editor_, view.width, view.height).varAt(x, y));
        customEditorAccept();
        return;
    }
    if (*hit == custom_game_ui::Item::change_undo) {
        customEditorSpot(*hit, custom_game_ui::Layout::of(custom_editor_, view.width, view.height).changeAt(x, y));
        customEditorAccept();
        return;
    }
    if (*hit == custom_game_ui::Item::page_link || *hit == custom_game_ui::Item::chip) {
        const auto layout = custom_game_ui::Layout::of(custom_editor_, view.width, view.height);
        customEditorSpot(*hit, *hit == custom_game_ui::Item::chip ? layout.chipAt(x, y) : layout.linkAt(x, y));
        customEditorAccept();
        return;
    }
    if (*hit == custom_game_ui::Item::option || *hit == custom_game_ui::Item::option_more || *hit == custom_game_ui::Item::option_reset) { // An option: a switch flips, a choice opens its list.
        const auto layout = custom_game_ui::Layout::of(custom_editor_, view.width, view.height);
        const int index = layout.optionAt(x, y);
        if (index < 0) return;
        customEditorOption(index);
        if (index == custom_editor_.limitRow()) { // Only its circles take a click.
            if (const int ring = layout.ringAt(x, y); ring >= 0) customEditorLimitChoose(ring);
            return;
        }
        if (*hit == custom_game_ui::Item::option_more) { customEditorFocus(*hit); customEditorOptionMore(); }
        else if (*hit == custom_game_ui::Item::option_reset) { customEditorFocus(*hit); clearLaunchProgram(); }
        else customEditorOptionAccept();
        return;
    }
    customEditorFocus(*hit);
    if (custom_game_ui::field(*hit) < 0) customEditorAccept();
    else if (!desktop_mode_ && custom_editor_.fieldEditable()) custom_editor_.field_editing = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

