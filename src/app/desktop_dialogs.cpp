// Desktop mode's dialogs over its pages (src/ui/desktop_dialogs_renderer.cpp): Kolekcje / Wersje,
// Dodaj / Edytuj grę and Zidentyfikuj grę. The renderer records each control it drew; a click maps
// onto Tryb TV's state and actions (collections.cpp, my_games.cpp, identify.cpp), keys and typing
// keep theirs. Only the dialog the renderer drew as a desktop dialog is handled here.
#include "launcher.hpp"
#include "launcher_internal.hpp"

using namespace desktop_ui;
using K = desktop_ui::SheetHit::Kind;

namespace {
bool matches(DialogKind drawn, Launcher::Modal modal) {
    return (drawn == DialogKind::collections && modal == Launcher::Modal::library_dialog) ||
           (drawn == DialogKind::custom_editor && modal == Launcher::Modal::custom_editor) ||
           (drawn == DialogKind::identify && modal == Launcher::Modal::identify) ||
           (drawn == DialogKind::power_menu && modal == Launcher::Modal::power_menu) ||
           (drawn == DialogKind::exit_prompt && modal == Launcher::Modal::exit_prompt) ||
           (drawn == DialogKind::aurelia && modal == Launcher::Modal::aurelia) ||
           (drawn == DialogKind::bulk_covers && modal == Launcher::Modal::bulk_covers) ||
           (drawn == DialogKind::dualsense_setup && modal == Launcher::Modal::dualsense_setup) ||
           (drawn == DialogKind::whats_new && modal == Launcher::Modal::whats_new);
}
}

bool Launcher::desktopModalShown() const { return desktop_mode_ && matches(renderer_.desktopModal(), topModal()); }

SheetHit Launcher::desktopModalHit(float mouse_x, float mouse_y) const {
    const float scale = renderer_.desktopViewport().scale, x = mouse_x / scale, y = mouse_y / scale;
    const auto& spots = renderer_.desktopModalHotspots();
    for (auto it = spots.rbegin(); it != spots.rend(); ++it) if (it->rect.contains(x, y)) return it->hit;
    return {};
}

bool Launcher::desktopModalClick(float mouse_x, float mouse_y, bool double_click) {
    if (!desktopModalShown()) return false;
    const auto hit = desktopModalHit(mouse_x, mouse_y);
    // The second click of a double-click never confirms a dialog on its own.
    if (double_click && hit.kind != K::field) return true;
    switch (topModal()) {
    case Modal::power_menu:
        if (hit.kind == K::row && hit.index >= 0 && hit.index + (hud_menu_ ? hud_menu_first_ : 0) < static_cast<int>(powerMenuCount())) {
            power_menu_ = hit.index + (hud_menu_ ? hud_menu_first_ : 0); powerMenuAccept();
        }
        else if (hit.kind != K::dialog) closePowerMenu(); // ✕ or beside it.
        return true;
    case Modal::exit_prompt:
        if (hit.kind == K::row && hit.index >= 0) { exit_prompt_ = hit.index; exitPromptAccept(); }
        else if (hit.kind != K::dialog) { exit_prompt_.reset(); prompt_kind_ = PromptKind::exit; InvalidateRect(hwnd_, nullptr, FALSE); }
        return true;
    case Modal::aurelia: aureliaDesktopClick(hit); return true;
    case Modal::bulk_covers:
        if (hit.kind == K::row && hit.index >= 0) { bulk_ui_.focus = hit.index; bulkCoversKey(VK_RETURN, false); }
        else if (hit.kind == K::close) bulkCoversClose();
        return true;
    case Modal::dualsense_setup:
        if (hit.kind == K::row && hit.index >= 0) { dualsense_.setup.focus = hit.index; dualSenseSetupAccept(); }
        else if (hit.kind == K::close) dualSenseSetupClose();
        return true;
    case Modal::whats_new:
        if (hit.kind == K::row && hit.index == 0) acceptWhatsNew();
        else if (hit.kind == K::row || hit.kind == K::close || hit.kind == K::none) closeWhatsNew();
        return true;
    case Modal::library_dialog: {
        auto& ui = library_dialog_;
        if (hit.kind == K::close) { for (int i = 0; i < 8 && libraryDialogOpen(); ++i) collectionDialogBack(); return true; }
        if (hit.kind == K::back) { ui.focus = -1; ui.confirm = false; collectionDialogAccept(); return true; }
        if (hit.kind == K::field) { ui.focus = -2; InvalidateRect(hwnd_, nullptr, FALSE); return true; }
        if (hit.kind == K::row) {
            if (hit.index != ui.focus) ui.confirm = false;
            ui.focus = hit.index;
            collectionDialogAccept();
        }
        return true;
    }
    case Modal::custom_editor: {
        using custom_game_ui::Item;
        auto& ui = custom_editor_;
        if (hit.kind == K::close) { customEditorLimitClose(true); customEditorCancel(); return true; }
        if (ui.limit_open) { // A click beside the field sets what is in it, then does its own.
            if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::limit_ring && hit.sub == custom_game_ui::own_ring) return true;
            customEditorLimitClose(true);
        }
        if (ui.dropdown.open) { // An open list: a row picks, anywhere else closes it.
            if (hit.kind == K::dropdown_item) customEditorDropdownChoose(hit.index);
            else if (hit.kind != K::dialog) customEditorDropdownClose();
            return true;
        }
        if (hit.kind == K::field && hit.index >= 0 && hit.index < custom_game_ui::field_count) {
            const Item item = custom_game_ui::fieldItem(hit.index);
            if (item == Item::platform) { // Picked, not typed: a click walks the consoles.
                ui.focus = Item::platform; customEditorCyclePlatform(1); return true;
            }
            if (ui.focus != item) { ui.focus = item; ui.caret = ui.fields[static_cast<size_t>(hit.index)].size(); }
            ui.selected = false;
            ui.confirm_remove = false;
            const float scale = renderer_.desktopViewport().scale; // The caret where the click falls; a drag selects.
            for (const auto& spot : renderer_.desktopModalHotspots())
                if (spot.hit == hit) { desktopTextPress(spot.rect.left + 12, mouse_x / scale, scale, double_click, false); break; }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        if (hit.kind == K::tile_action) {
            ui.focus = custom_game_ui::browseItem(hit.index);
            ui.confirm_remove = false;
            customEditorAccept();
            return true;
        }
        if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::suggestion) {
            customEditorAcceptSuggestion(hit.sub);
            return true;
        }
        if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::limit_ring) { customEditorLimitChoose(hit.sub); return true; }
        if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::option && hit.sub == ui.limitRow()) { customEditorOption(hit.sub); return true; }
        if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::option) { // A switch flips, a choice opens its list.
            customEditorOption(hit.sub);
            customEditorOptionAccept();
            return true;
        }
        if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::option_more) { // Aurelia's "…" or editable exe "Otwórz".
            customEditorOption(hit.sub);
            customEditorFocus(Item::option_more);
            customEditorOptionMore();
            return true;
        }
        if (hit.kind == K::action && static_cast<Item>(hit.index) == Item::option_reset) { // Editable exe reset.
            customEditorOption(hit.sub);
            clearLaunchProgram();
            return true;
        }
        if (hit.kind == K::action) {
            const auto item = static_cast<Item>(hit.index);
            if (custom_game_ui::modItem(item) && hit.sub >= 0 && hit.sub < ui.modCount()) {
                if (hit.sub != ui.mod_row) modsPanelAskNothing();
                ui.mod_row = hit.sub;
            }
            if (item == Item::extra_row && hit.sub >= 0 && hit.sub < ui.extraCount()) ui.extra_row = hit.sub;
            if ((item == Item::music_row || item == Item::music_use) && hit.sub >= 0 && hit.sub < ui.musicCount()) ui.music_row = hit.sub;
            if (item == Item::chip) ui.chip = hit.sub;
            if (item == Item::var_card) ui.var_row = hit.sub;
            if (item == Item::change_undo) ui.change_row = hit.sub;
            if (item == Item::page_link) ui.link = hit.sub;
            ui.focus = item;
            if (ui.focus != Item::remove) ui.confirm_remove = false;
            if (ui.focus != Item::meta_restore) ui.meta_confirm_restore = false;
            if (ui.focus != Item::cancel) ui.confirm_discard = false;
            customEditorAccept();
        }
        return true;
    }
    case Modal::identify: {
        auto& state = identify_state_;
        if (hit.kind == K::none || hit.kind == K::close) { closeIdentify(); return true; } // Beside it or ✕: as Back.
        if (state.applying) return true;
        if (!state.manual) { if (hit.kind == K::action) identifyManual(); } // Only "Dopasuj ręcznie" in the lookup view.
        else if (state.menu) { // The provider dropdown: a row picks, anywhere else closes it.
            if (hit.kind == K::dropdown_item) identifyPickProvider(hit.index); else state.menu = false;
        }
        else if (hit.kind == K::toggle) identifyToggleMenu();
        else if (hit.kind == K::action) identifySearch();
        else if (hit.kind == K::field) { state.query_focus = true; state.select_all = true; state.back_focus = false; }
        else if (hit.kind == K::row && !state.busy) {
            state.selected = hit.index; state.query_focus = state.back_focus = false;
            identifyAccept();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    default: return false;
    }
}

bool Launcher::desktopModalMove(float mouse_x, float mouse_y) {
    if (!desktopModalShown()) {
        if (!(desktop_dialog_hover_ == SheetHit{})) { desktop_dialog_hover_ = {}; InvalidateRect(hwnd_, nullptr, FALSE); }
        return false;
    }
    const auto hit = desktopModalHit(mouse_x, mouse_y);
    if (!(hit == desktop_dialog_hover_)) { desktop_dialog_hover_ = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
    return true;
}

LPCWSTR Launcher::desktopModalCursor(float mouse_x, float mouse_y) const {
    if (!desktopModalShown()) return nullptr;
    const auto hit = desktopModalHit(mouse_x, mouse_y);
    switch (hit.kind) {
    case K::none: case K::dialog: return IDC_ARROW;
    case K::field: return IDC_IBEAM;
    default: return IDC_HAND;
    }
}

// A text field of a desktop dialog: its caret blinks.
bool Launcher::tickDesktopDialog() {
    if (!desktopModalShown()) return false;
    const bool typing = (topModal() == Modal::library_dialog && library_dialog_.focus == -2 && library_dialog_.textField()) ||
                        (topModal() == Modal::custom_editor && custom_game_ui::field(custom_editor_.focus) >= 0) ||
                        (topModal() == Modal::identify && identify_state_.query_focus) ||
                        (topModal() == Modal::aurelia && aureliaTyping());
    if (!typing) return false;
    const auto phase = GetTickCount64() / 530;
    if (phase == desktop_dialog_caret_) return false;
    desktop_dialog_caret_ = phase;
    return true;
}
