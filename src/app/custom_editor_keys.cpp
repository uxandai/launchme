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
                                item == Item::tab_scripts ? Tab::scripts : Tab::launch;
            customEditorTab(target);
        }
        return;
    }
    if (item == Item::meta_identify && (!ui.general() || !ui.meta_identify_offered)) return;
    if (item == Item::meta_restore && (!ui.general() || !ui.meta_overridden)) return;
    if (custom_game_ui::artItem(item) && !ui.artwork()) return;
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
    if (item == Item::mods_folder || custom_game_ui::modItem(item)) { // The Mody tab's folder and its rows.
        if (!ui.mods() || (item == Item::mods_folder && mods_.emulator)) return;
        const auto* line = ui.mod_row < ui.modCount() ? &ui.mod_rows[static_cast<size_t>(ui.mod_row)] : nullptr;
        if (custom_game_ui::modItem(item) && !line) return;
        if (item == Item::mod_remove && !line->removable) return;
        if (item == Item::mod_method && !line->methods) return;
    }
    if (item == Item::option && ui.option >= ui.optionCount()) return;
    if (item == Item::option_more && (ui.option >= ui.optionCount() || !ui.options[static_cast<size_t>(ui.option)].more)) return;
    if (((item == Item::pick_file || item == Item::pick_installer) && !ui.pills()) || (item == Item::pick_folder && !ui.pills() && !ui.folderButton())) return;
    if (item == Item::file_browse && !ui.browses(custom_game_ui::file_field)) return;
    if (item == Item::identify) ui.identify_from = ui.focus;
    if (const int row = custom_game_ui::row(item); row < custom_game_ui::field_count && !ui.shows(row)) return;
    ui.focus = item;
    ui.selected = ui.field_editing = ui.confirm_remove = ui.meta_confirm_restore = ui.confirm_discard = false;
    if (const int index = custom_game_ui::field(item); index >= 0) ui.caret = ui.fields[index].size();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorMove(int horizontal, int vertical) {
    const auto focus = custom_editor_.focus;
    auto next = focus;
    const bool poster = custom_editor_.posterVisible();
    const bool pills = custom_editor_.pills();
    const bool tabs = custom_editor_.tabs();
    const bool file_browse = custom_editor_.browses(custom_game_ui::file_field);
    const int options = custom_editor_.optionCount();
    const auto lastField = [&] { // The last row of fields shown, -1 when none.
        int row = custom_game_ui::field_count - 1;
        while (row >= 0 && !custom_editor_.shows(row)) --row;
        return row;
    };
    const auto fieldItem = [](int row) { return custom_game_ui::fieldItem(row); };
    const auto firstRow = [&] { // Down from above the fields: the first field, else the options or the buttons.
        int row = 0;
        while (row < custom_game_ui::field_count && !custom_editor_.shows(row)) ++row;
        if (row < custom_game_ui::field_count) return fieldItem(row);
        if (options) custom_editor_.option = 0;
        return options ? Item::option : Item::save;
    };
    if (custom_game_ui::tabItem(focus)) {
        // Left vertical navigation rail: Up/Down switches tabs, Right enters the tab's content.
        if (vertical) customEditorTabStep(vertical > 0 ? 1 : -1);
        else if (horizontal > 0 && custom_editor_.artwork()) customEditorFocus(Item::art_cover);
        else if (horizontal > 0 && custom_editor_.mods()) {
            if (mods_.emulator) { custom_editor_.mod_row = 0; customEditorFocus(Item::mod_action); }
            else customEditorFocus(Item::mods_folder);
        }
        else if (horizontal > 0 && custom_editor_.music()) {
            customEditorFocus(custom_editor_.music_has ? Item::music_current : custom_editor_.music_silenced ? Item::music_forget : Item::music_query);
        }
        else if (horizontal > 0 && custom_editor_.extras()) {
            if (custom_editor_.extraCount() > 0) { custom_editor_.extra_row = 0; customEditorFocus(Item::extra_row); }
            else if (custom_editor_.nfc()) customEditorFocus(Item::nfc_bind);
            else customEditorFocus(Item::save);
        }
        else if (horizontal > 0) customEditorFocus(pills ? Item::pick_file : firstRow());
        else navigationBoundary();
        return;
    }
    if (custom_editor_.music() && musicTabMove(horizontal, vertical)) return;
    if (custom_editor_.artwork() && (custom_game_ui::artItem(focus) || custom_game_ui::row(focus) == custom_game_ui::buttons_row)) {
        constexpr Item slots[6] = {Item::art_cover, Item::art_poster, Item::art_landscape, Item::art_hero, Item::art_logo, Item::art_disc};
        constexpr Item actions[3] = {Item::art_crop_cover, Item::art_crop_hero, Item::art_retry};
        if (custom_game_ui::row(focus) == custom_game_ui::buttons_row) {
            if (vertical < 0) { customEditorFocus(Item::art_crop_cover); return; }
        } else if (custom_game_ui::artSlotItem(focus)) {
            const int i = static_cast<int>(std::find(std::begin(slots), std::end(slots), focus) - std::begin(slots));
            const int r = i / 3, c = i % 3;
            if (vertical < 0) {
                if (r > 0) customEditorFocus(slots[c]);
                else if (tabs) customEditorFocus(Item::tab_artwork);
                else navigationBoundary();
            } else if (vertical > 0) {
                if (r == 0) customEditorFocus(slots[3 + c]);
                else customEditorFocus(actions[c]);
            } else if (horizontal < 0 && c == 0 && tabs) customEditorFocus(Item::tab_artwork);
            else if (horizontal && c + horizontal >= 0 && c + horizontal < 3) customEditorFocus(slots[r * 3 + c + horizontal]);
            else navigationBoundary();
            return;
        } else {
            const int i = static_cast<int>(std::find(std::begin(actions), std::end(actions), focus) - std::begin(actions));
            if (vertical < 0) customEditorFocus(slots[3 + std::min(i, 2)]);
            else if (vertical > 0) customEditorFocus(Item::save);
            else if (horizontal < 0 && i == 0 && tabs) customEditorFocus(Item::tab_artwork);
            else if (horizontal && i + horizontal >= 0 && i + horizontal < 3) customEditorFocus(actions[i + horizontal]);
            else navigationBoundary();
            return;
        }
    }
    if (custom_editor_.general() && (focus == Item::meta_identify || focus == Item::meta_restore ||
        (vertical > 0 && focus == Item::meta_playtime) || (vertical < 0 && custom_game_ui::row(focus) == custom_game_ui::buttons_row))) {
        const bool has_id = custom_editor_.meta_identify_offered, has_res = custom_editor_.meta_overridden;
        if (focus == Item::meta_playtime && vertical > 0 && (has_id || has_res)) {
            customEditorFocus(has_id ? Item::meta_identify : Item::meta_restore); return;
        }
        if (custom_game_ui::row(focus) == custom_game_ui::buttons_row && vertical < 0 && (has_id || has_res)) {
            customEditorFocus(has_id ? Item::meta_identify : Item::meta_restore); return;
        }
        if (focus == Item::meta_identify || focus == Item::meta_restore) {
            if (vertical < 0) customEditorFocus(Item::meta_playtime);
            else if (vertical > 0) customEditorFocus(Item::save);
            else if (focus == Item::meta_identify && horizontal > 0 && has_res) customEditorFocus(Item::meta_restore);
            else if (focus == Item::meta_restore && horizontal < 0 && has_id) customEditorFocus(Item::meta_identify);
            else if (horizontal < 0 && tabs) customEditorFocus(Item::tab_general);
            else navigationBoundary();
            return;
        }
    }
    if (custom_editor_.extras() && (focus == Item::extra_row || custom_game_ui::nfcItem(focus) || custom_game_ui::row(focus) == custom_game_ui::buttons_row)) {
        const int extras = custom_editor_.extraCount();
        const bool has_nfc = custom_editor_.nfc();
        const bool can_unbind = has_nfc && !custom_editor_.nfc_uid.empty() && !custom_editor_.nfc_pairing;
        if (custom_game_ui::row(focus) == custom_game_ui::buttons_row) {
            if (vertical < 0) {
                if (has_nfc) customEditorFocus(Item::nfc_suspend);
                else if (extras > 0) { custom_editor_.extra_row = extras - 1; customEditorFocus(Item::extra_row); }
                return;
            }
        } else if (focus == Item::extra_row) {
            if (vertical < 0) {
                if (custom_editor_.extra_row > 0) { --custom_editor_.extra_row; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
                else if (tabs) customEditorFocus(Item::tab_extras);
                else navigationBoundary();
            } else if (vertical > 0) {
                if (custom_editor_.extra_row + 1 < extras) { ++custom_editor_.extra_row; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
                else if (has_nfc) customEditorFocus(Item::nfc_bind);
                else customEditorFocus(Item::save);
            } else if (horizontal < 0 && tabs) customEditorFocus(Item::tab_extras);
            else navigationBoundary();
            return;
        } else if (focus == Item::nfc_bind) {
            if (vertical < 0) {
                if (extras > 0) { custom_editor_.extra_row = extras - 1; customEditorFocus(Item::extra_row); }
                else customEditorFocus(Item::tab_extras);
            } else if (vertical > 0) customEditorFocus(Item::nfc_suspend);
            else if (horizontal < 0 && can_unbind) customEditorFocus(Item::nfc_unbind);
            else if (horizontal < 0 && tabs) customEditorFocus(Item::tab_extras);
            else navigationBoundary();
            return;
        } else if (focus == Item::nfc_unbind) {
            if (vertical < 0) {
                if (extras > 0) { custom_editor_.extra_row = extras - 1; customEditorFocus(Item::extra_row); }
                else customEditorFocus(Item::tab_extras);
            } else if (vertical > 0) customEditorFocus(Item::nfc_suspend);
            else if (horizontal > 0) customEditorFocus(Item::nfc_bind);
            else if (horizontal < 0 && tabs) customEditorFocus(Item::tab_extras);
            else navigationBoundary();
            return;
        } else { // Item::nfc_suspend
            if (vertical < 0) customEditorFocus(Item::nfc_bind);
            else if (vertical > 0) customEditorFocus(Item::save);
            else if (horizontal < 0 && tabs) customEditorFocus(Item::tab_extras);
            else navigationBoundary();
            return;
        }
    }
    if (custom_editor_.mods() && (focus == Item::mods_folder || custom_game_ui::modItem(focus) || custom_game_ui::row(focus) == custom_game_ui::buttons_row)) {
        // The Mody tab: the folder, then a row per mod (its method, install, "Usuń"), then the buttons.
        auto& ui = custom_editor_;
        const int count = ui.modCount();
        const auto rowItem = [&](int row, Item wanted) { // The same column where the row has it, else its install.
            const auto& line = ui.mod_rows[static_cast<size_t>(row)];
            if (wanted == Item::mod_remove && !line.removable) return Item::mod_action;
            if (wanted == Item::mod_method && !line.methods) return Item::mod_action;
            return custom_game_ui::modItem(wanted) ? wanted : Item::mod_action;
        };
        const auto toRow = [&](int row, Item wanted) {
            if (row != ui.mod_row) mods_.remove_row = mods_.anticheat_row = -1;
            ui.mod_row = row;
            const auto item = rowItem(row, wanted);
            if (ui.focus == item) audio_.navigate();
            else customEditorFocus(item);
            modsPanelRefresh(false);
        };
        if (focus == Item::mods_folder) {
            if (vertical > 0 && count) toRow(0, Item::mod_action);
            else if ((vertical < 0 || horizontal < 0) && tabs) customEditorFocus(Item::tab_mods);
            else navigationBoundary();
            return;
        }
        if (custom_game_ui::row(focus) == custom_game_ui::buttons_row) {
            if (vertical < 0 && count) { toRow(count - 1, Item::mod_action); return; }
        } else {
            // The row's controls left to right: the left tab rail, the method dropdown (Enter/A opens it), "Usuń", install.
            const auto& line = ui.mod_rows[static_cast<size_t>(ui.mod_row)];
            if (horizontal > 0) {
                if (focus == Item::mod_method) customEditorFocus(line.removable ? Item::mod_remove : Item::mod_action);
                else if (focus == Item::mod_remove) customEditorFocus(Item::mod_action);
                else navigationBoundary();
                return;
            }
            if (horizontal < 0) {
                if (focus == Item::mod_action && line.removable) customEditorFocus(Item::mod_remove);
                else if (focus != Item::mod_method && line.methods) customEditorFocus(Item::mod_method);
                else if (tabs) customEditorFocus(Item::tab_mods);
                else navigationBoundary();
                return;
            }
            if (vertical < 0) {
                if (ui.mod_row > 0) toRow(ui.mod_row - 1, focus);
                else if (mods_.emulator) customEditorFocus(Item::tab_mods);
                else customEditorFocus(Item::mods_folder);
                return;
            }
            if (vertical > 0) {
                if (ui.mod_row + 1 < count) toRow(ui.mod_row + 1, focus);
                else customEditorFocus(Item::save);
            }
            return;
        }
    }
    if (focus == Item::option || focus == Item::option_more) {
        // The options, a row each: Left returns to the left tab rail (A/Enter opens a choice dropdown or flips a switch;
        // Right from a switch opens its "…"), Up/Down steps rows.
        const int current = std::clamp(custom_editor_.option, 0, options - 1);
        const auto& option = custom_editor_.options[static_cast<size_t>(current)];
        if (horizontal) {
            if (focus == Item::option_more) { if (horizontal < 0) customEditorFocus(Item::option); else navigationBoundary(); }
            else if (horizontal < 0 && tabs) customEditorFocus(custom_editor_.tabItemOf(custom_editor_.tab));
            else if (horizontal > 0 && option.more) customEditorFocus(Item::option_more);
            else navigationBoundary();
            return;
        }
        const int other = current + (vertical > 0 ? 1 : -1);
        if (other >= 0 && other < options) { customEditorOption(other); return; }
        if (vertical > 0) next = Item::save;
        else if (const int row = lastField(); row >= 0) next = fieldItem(row);
        else if (tabs) next = custom_editor_.scripts() ? Item::tab_scripts : Item::tab_launch;
        else { navigationBoundary(); return; }
        customEditorFocus(next);
        return;
    }
    // Up from the buttons, Down from the last field: the options between them.
    const bool last_row = custom_game_ui::row(focus) == lastField() && custom_game_ui::row(focus) < custom_game_ui::field_count;
    if (options && vertical < 0 && custom_game_ui::row(focus) == custom_game_ui::buttons_row) { customEditorOption(options - 1); return; }
    if (options && vertical > 0 && last_row) { customEditorOption(0); return; }
    if (focus == Item::pick_file || focus == Item::pick_folder || focus == Item::pick_installer) {
        // The pills' row above the fields: Left/Right between them (then the poster's column), Down to the first field.
        if (vertical > 0) {
            int row = 0;
            while (row < custom_game_ui::field_count && !custom_editor_.shows(row)) ++row;
            next = row == 0 ? Item::name : row == 1 ? Item::file : Item::save;
        } else if (vertical < 0) {
            if (tabs) next = Item::tab_launch; // Above them: the tabs.
            else { navigationBoundary(); return; }
        }
        else if (horizontal > 0) next = focus == Item::pick_file ? Item::pick_folder : focus == Item::pick_folder ? Item::pick_installer : poster ? Item::identify : focus;
        else if (horizontal < 0) next = focus == Item::pick_installer ? Item::pick_folder : focus == Item::pick_folder ? Item::pick_file : (tabs ? Item::tab_launch : focus);
    } else if (focus == Item::identify) {
        // The poster's column: Left back to the row it was reached from, Down to the bottom buttons.
        if (horizontal < 0) next = custom_editor_.identify_from == Item::identify ? Item::name : custom_editor_.identify_from;
        else if (vertical > 0) next = Item::save;
        else { navigationBoundary(); return; }
    } else if (vertical) {
        // Rows the panel leaves out (launch options) are passed over.
        int row = custom_game_ui::row(focus);
        do row += vertical; while (row >= 0 && row < custom_game_ui::field_count && !custom_editor_.shows(row));
        if (row < 0) {
            if (pills) { customEditorFocus(Item::pick_file); return; } // Up from the first field: the pills, then the tabs.
            if (tabs) customEditorFocus(custom_editor_.tabItemOf(custom_editor_.tab));
            return;
        }
        row = std::min(row, custom_game_ui::buttons_row);
        const bool right = focus == Item::file_browse || focus == Item::directory_browse || focus == Item::wine_page || focus == Item::save ||
                           custom_game_ui::testItem(focus);
        if (row < custom_game_ui::field_count) {
            next = right && custom_game_ui::browseRow(row) && custom_editor_.browses(row) ? custom_game_ui::browseItem(row) : fieldItem(row);
        } else if (custom_game_ui::row(focus) != custom_game_ui::buttons_row) {
            next = Item::save;
        }
    } else if (horizontal) {
        const bool forward = horizontal > 0;
        // The rightmost item of a field row continues to "Zidentyfikuj grę" under the poster.
        switch (focus) {
        case Item::name: case Item::arguments: case Item::dll: case Item::platform:
            if (forward && poster) next = Item::identify;
            else if (!forward && tabs) next = custom_editor_.tabItemOf(custom_editor_.tab);
            break;
        case Item::meta_title: case Item::meta_desc: case Item::meta_dev: case Item::meta_pub:
        case Item::meta_release: case Item::meta_genres: case Item::meta_playtime:
            if (!forward && tabs) next = custom_editor_.tabItemOf(custom_editor_.tab);
            break;
        case Item::file: next = forward ? (file_browse ? Item::file_browse : poster ? Item::identify : focus) : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : focus); break;
        case Item::file_browse: next = forward ? (poster ? Item::identify : focus) : Item::file; break;
        case Item::directory: next = forward ? Item::directory_browse : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : focus); break;
        case Item::directory_browse: next = forward ? (poster ? Item::identify : focus) : Item::directory; break;
        case Item::wine: next = forward ? Item::wine_page : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : focus); break;
        case Item::wine_page: next = forward ? (poster ? Item::identify : focus) : Item::wine; break;
        case Item::before: case Item::started: case Item::exited: next = forward ? custom_game_ui::browseItem(custom_game_ui::row(focus)) : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : focus); break;
        case Item::test_before: case Item::test_started: case Item::test_exited: if (!forward) next = fieldItem(custom_game_ui::row(focus)); break;
        case Item::remove: next = forward ? (custom_editor_.instantTab() ? Item::save : Item::cancel) : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : focus); break;
        case Item::cancel: next = forward ? Item::save : custom_editor_.editing() ? Item::remove : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : Item::cancel); break;
        case Item::save: if (!forward) next = custom_editor_.instantTab() ? (custom_editor_.editing() ? Item::remove : (tabs ? custom_editor_.tabItemOf(custom_editor_.tab) : Item::save)) : Item::cancel; break;
        default: break;
        }
    }
    customEditorFocus(next);
}

void Launcher::customEditorKey(WPARAM key, bool repeated) {
    if (!customEditorOpen()) return;
    auto& ui = custom_editor_;
    if (key == VK_F8 && !repeated) { togglePerformance(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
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
        if (!desktop_mode_ && ui.field_editing) {
            ui.field_editing = false; ui.selected = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        customEditorCancel();
        return;
    }
    if ((key == VK_PRIOR || key == VK_NEXT) && ui.tabs()) { customEditorTabStep(key == VK_PRIOR ? -1 : 1); return; }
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
        const auto edited = [&] { ui.error.clear(); ui.dirty |= index != custom_game_ui::music_query_field; ui.confirm_discard = false; InvalidateRect(hwnd_, nullptr, FALSE); };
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
            InvalidateRect(hwnd_, nullptr, FALSE); return;
        case VK_LEFT:
            if (!desktop_mode_) {
                if (ui.selected || ui.caret > 0) {
                    ui.caret = ui.selected ? 0 : previousStop(text, ui.caret); ui.selected = false;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;
            }
            if (!pad_input_ && (ui.selected || ui.caret > 0)) {
                ui.caret = ui.selected ? 0 : previousStop(text, ui.caret); ui.selected = false;
                InvalidateRect(hwnd_, nullptr, FALSE); return;
            }
            break;
        case VK_RIGHT:
            if (!desktop_mode_) {
                if (ui.selected || ui.caret < text.size()) {
                    ui.caret = ui.selected ? text.size() : nextStop(text, ui.caret); ui.selected = false;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;
            }
            if (!pad_input_ && (ui.selected || ui.caret < text.size())) {
                ui.caret = ui.selected ? text.size() : nextStop(text, ui.caret); ui.selected = false;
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
        std::vector<Item> order;
        if (ui.tabs()) order.push_back(ui.tabItemOf(ui.tab));
        if (ui.mods()) {
            if (!mods_.emulator) order.push_back(Item::mods_folder);
            if (ui.mod_row < ui.modCount()) {
                const auto& line = ui.mod_rows[static_cast<size_t>(ui.mod_row)];
                if (line.methods) order.push_back(Item::mod_method);
                if (line.removable) order.push_back(Item::mod_remove);
                order.push_back(Item::mod_action);
            }
        }
        if (ui.artwork()) {
            for (const auto item : {Item::art_cover, Item::art_poster, Item::art_landscape, Item::art_hero, Item::art_logo, Item::art_disc,
                                    Item::art_crop_cover, Item::art_crop_hero, Item::art_retry})
                order.push_back(item);
        }
        if (ui.extras()) {
            if (ui.extraCount() > 0) order.push_back(Item::extra_row);
            if (ui.nfc()) {
                if (!ui.nfc_uid.empty() && !ui.nfc_pairing) order.push_back(Item::nfc_unbind);
                order.push_back(Item::nfc_bind);
                order.push_back(Item::nfc_suspend);
            }
        }
        if (ui.music()) {
            if (ui.music_has) order.push_back(Item::music_current);
            if (ui.music_has || ui.music_silenced) order.push_back(Item::music_forget);
            order.push_back(Item::music_query); order.push_back(Item::music_search);
            if (ui.musicCount()) { order.push_back(Item::music_row); order.push_back(Item::music_use); }
        }
        if (ui.pills()) { order.push_back(Item::pick_file); order.push_back(Item::pick_folder); order.push_back(Item::pick_installer); }
        for (const auto item : {Item::meta_title, Item::meta_desc, Item::meta_dev, Item::meta_pub, Item::meta_release, Item::meta_genres, Item::meta_playtime,
                                Item::name, Item::file, Item::file_browse, Item::arguments, Item::directory, Item::directory_browse,
                                Item::dll, Item::wine, Item::wine_page, Item::platform, Item::before, Item::test_before,
                                Item::started, Item::test_started, Item::exited, Item::test_exited})
            if (ui.shows(custom_game_ui::row(item)) && (item != Item::file_browse || ui.browses(custom_game_ui::file_field))) order.push_back(item);
        if (ui.general()) {
            if (ui.meta_identify_offered) order.push_back(Item::meta_identify);
            if (ui.meta_overridden) order.push_back(Item::meta_restore);
        }
        if (ui.optionCount()) order.push_back(Item::option);
        if (ui.posterVisible()) order.push_back(Item::identify);
        if (ui.folderButton()) order.push_back(Item::pick_folder);
        if (ui.editing()) order.push_back(Item::remove);
        if (!ui.instantTab()) order.push_back(Item::cancel);
        order.push_back(Item::save);
        if (ui.focus == Item::option && (back ? ui.option > 0 : ui.option + 1 < ui.optionCount())) { // Each option in turn.
            customEditorOption(ui.option + (back ? -1 : 1));
            break;
        }
        const auto position = static_cast<int>(std::find(order.begin(), order.end(), ui.focus) - order.begin());
        const int count = static_cast<int>(order.size());
        const auto target = order[(position + (back ? count - 1 : 1)) % count];
        if (target == Item::option) customEditorOption(back ? ui.optionCount() - 1 : 0);
        else customEditorFocus(target);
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
    case Item::art_cover: case Item::art_poster: case Item::art_landscape: case Item::art_hero: case Item::art_logo: case Item::art_disc:
    case Item::art_crop_cover: case Item::art_crop_hero: case Item::art_retry: propsArtAction(ui.focus); break;
    case Item::extra_row: propsExtraAccept(ui.extra_row); break;
    case Item::nfc_bind: nfcPanelTogglePair(); break;
    case Item::nfc_unbind: nfcPanelUnbind(); break;
    case Item::nfc_suspend: nfcPanelToggleSuspend(); break;
    case Item::mods_folder: modsPanelFolder(); break;
    case Item::mod_method: customEditorDropdown(Item::mod_method, ui.mod_row); break; // Its list; a pick goes on to the install.
    case Item::mod_action: modsPanelAction(false); break;
    case Item::mod_remove: modsPanelAction(true); break;
    case Item::test_before: case Item::test_started: case Item::test_exited: customEditorTestScript(custom_game_ui::row(ui.focus)); break;
    case Item::option: customEditorOptionAccept(); break;
    case Item::option_more: customEditorOptionMore(); break;
    case Item::save: customEditorSave(); break;
    case Item::cancel: customEditorCancel(); break;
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
    if (custom_editor_.dropdown.open) { // An open list: a row picks, anywhere else closes it.
        const int item = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).dropdownAt(x, y);
        if (item >= 0) customEditorDropdownChoose(item); else customEditorDropdownClose();
        return;
    }
    const auto hit = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).hit(x, y, custom_editor_.editing());
    if (!hit) return;
    if (*hit == custom_game_ui::Item::platform && custom_editor_.focus == custom_game_ui::Item::platform) { customEditorCyclePlatform(1); return; }
    if (custom_game_ui::modItem(*hit)) { // A mod row's control: that row first (its method opens its list).
        const auto layout = custom_game_ui::Layout::of(custom_editor_, view.width, view.height);
        const int row = layout.modAt(x, y);
        if (row < 0) return;
        if (row != custom_editor_.mod_row) mods_.remove_row = mods_.anticheat_row = -1;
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
    if (*hit == custom_game_ui::Item::option || *hit == custom_game_ui::Item::option_more) { // An option: a switch flips, a choice opens its list.
        const int index = custom_game_ui::Layout::of(custom_editor_, view.width, view.height).optionAt(x, y);
        if (index < 0) return;
        customEditorOption(index);
        if (*hit == custom_game_ui::Item::option_more) { customEditorFocus(*hit); customEditorOptionMore(); }
        else customEditorOptionAccept();
        return;
    }
    customEditorFocus(*hit);
    if (custom_game_ui::field(*hit) < 0) customEditorAccept();
    else if (!desktop_mode_ && custom_editor_.fieldEditable()) custom_editor_.field_editing = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

