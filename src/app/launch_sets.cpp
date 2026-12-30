// Wersje: one game started in several ways named by the player (online without anything, mods with options or a program
// of their own). Edited from Opcje uruchamiania, asked for by every Graj (launch_sets.hpp).
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../library/custom_games.hpp"
#include "../library/steam.hpp"
#include "../library/versions.hpp"
#include "../platform/program_files.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

using library_manager_ui::Page;
using namespace library_manager_ui;

bool Launcher::launchSetsOffered(const Game& game) const {
    return isGame(game) && game.installed && !gameKey(game).empty() && !launcherTile(game) && !appEntry(game) && !versions::emulatedCopy(game) &&
           game.kind != GameKind::nonsteam && library_state_readable_;
}

// Its names, as the row in the properties lists them.
std::wstring Launcher::launchSetsText(const std::string& key) const {
    const auto found = library_state_.game_sets.find(key);
    if (found == library_state_.game_sets.end()) return {};
    std::wstring text = found->second.original.empty() ? tr(L"Oryginał") : found->second.original;
    for (const auto& set : found->second.sets) text += L"  ·  " + set.name;
    return text;
}

std::wstring Launcher::launchSetsOriginal(const Game& game) const {
    return localFileGame(game.source) && game.play_action ? game.play_action->arguments : launchArguments(game);
}

void Launcher::openLaunchSets(const Game& game) {
    if (!profileMay(profiles::Action::game_properties) || !launchSetsOffered(game)) return;
    auto& ui = library_dialog_;
    ui = {}; ui.open = true; ui.page = Page::sets; ui.account = account_; ui.game = game;
    if (const auto found = library_state_.game_sets.find(gameKey(game)); found != library_state_.game_sets.end()) ui.sets = found->second;
    ui.saved_sets = ui.sets;
    ui.set_options = launchSetsOriginal(game);
    ui.set_no_options = aureliaManaged(game);
    ui.focus = ui.sets.sets.empty() ? 1 : 0; // With none yet: on Dodaj wersję.
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu();
    audio_.drawer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---- Typing ------------------------------------------------------------------------------------------------------
void Launcher::launchSetsType(int field) {
    auto& ui = library_dialog_;
    ui.set_field = ui.set ? field : 0;
    ui.input = *ui.setText();
    ui.selected = false; ui.confirm = false;
    ui.focus = -2;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::launchSetsEdit(wchar_t ch) {
    auto& ui = library_dialog_;
    if (ch < L' ' || ch == 127) return;
    if (ui.focus == focus_name || ui.focus == focus_options) launchSetsType(ui.focus - focus_name);
    if (ui.focus != -2) return;
    if (ui.selected) { ui.input.clear(); ui.selected = false; }
    if (ui.input.size() < (ui.set_field ? launch_sets::max_options : launch_sets::max_name)) ui.input += ch;
    *ui.setText() = ui.input;
    ui.error.clear(); ui.confirm = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::launchSetsPaste() {
    if (!OpenClipboard(hwnd_)) return;
    if (const auto handle = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* text = static_cast<const wchar_t*>(GlobalLock(handle))) {
            const size_t limit = std::min<size_t>(GlobalSize(handle) / sizeof(wchar_t), launch_sets::max_options);
            for (size_t i = 0; i < limit && text[i]; ++i) launchSetsEdit(text[i]);
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
}

// ---- Keys, the pad and the mouse ---------------------------------------------------------------------------------
void Launcher::launchSetsKey(WPARAM key, bool repeated) {
    auto& ui = library_dialog_;
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0, shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (ui.focus == -2) {
        if (key == 'A' && control) { ui.selected = true; InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (key == 'V' && control) { launchSetsPaste(); return; }
        if (key == VK_BACK || key == VK_DELETE) {
            if (ui.selected || key == VK_DELETE) ui.input.clear(); else if (!ui.input.empty()) ui.input.pop_back();
            ui.selected = false; ui.error.clear();
            *ui.setText() = ui.input;
            InvalidateRect(hwnd_, nullptr, FALSE); return;
        }
        if (key == VK_SPACE || key == VK_LEFT || key == VK_RIGHT) return; // Its character comes on its own.
        if (key == VK_RETURN || key == VK_UP || key == VK_DOWN || key == VK_TAB) ui.focus = focus_name + ui.set_field; // Done; an arrow goes on from it.
        if (key == VK_RETURN) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
    }
    if ((key == VK_RETURN || key == VK_SPACE) && !repeated) { launchSetsAccept(); return; }
    if (key == VK_BACK) { collectionDialogBack(); return; }
    if (key == VK_DELETE && ui.set && ui.focus >= 0) { ui.focus = focus_delete; launchSetsAccept(); return; }
    if (key == VK_TAB) key = shift ? VK_UP : VK_DOWN;
    const int rows = ui.setRows();
    int next = ui.focus;
    const bool own = ui.set && !ui.sets.sets[static_cast<size_t>(ui.set - 1)].program.empty();
    if (key == VK_UP) {
        if (ui.focus >= focus_save) next = ui.set ? focus_program : focus_name;
        else if (ui.focus == focus_clear) next = focus_options;
        else if (ui.focus > focus_name) next = ui.focus - 1;
        else next = ui.focus == focus_name ? -1 : std::max(-1, ui.focus - 1);
    } else if (key == VK_DOWN) {
        if (ui.focus == -1) next = 0;
        else if (ui.focus == focus_clear || ui.focus == focus_program) next = focus_save;
        else if (ui.focus >= focus_name && ui.focus < focus_program) next = ui.set ? ui.focus + 1 : focus_save;
        else if (ui.focus < rows - 1) next = ui.focus + 1;
    } else if (key == VK_RIGHT) {
        if (ui.focus >= 0 && ui.focus < focus_name) next = ui.focus > static_cast<int>(ui.sets.sets.size()) ? ui.focus : focus_name;
        else if (ui.focus == focus_program && own) next = focus_clear;
        else if (ui.focus == focus_save && ui.set) next = focus_delete;
    } else if (key == VK_LEFT) {
        if (ui.focus == focus_clear) next = focus_program;
        else if (ui.focus == focus_delete) next = focus_save;
        else if (ui.focus >= focus_name) next = ui.set;
    } else return;
    if (next == ui.focus) { navigationBoundary(); return; }
    ui.focus = next; ui.confirm = false;
    if (next >= 0 && next <= static_cast<int>(ui.sets.sets.size())) { ui.set = next; ui.set_field = 0; } // The row under the focus is the one shown.
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::launchSetsClick(int hit) {
    auto& ui = library_dialog_;
    if (hit != -1) ui.confirm = false;
    ui.focus = hit;
    launchSetsAccept();
}

void Launcher::launchSetsAccept() {
    auto& ui = library_dialog_;
    if (!ui.open || ui.account != account_) { ui = {}; return; }
    if (ui.focus == -1) { collectionDialogBack(); return; }
    if (ui.focus == focus_name || ui.focus == focus_options) { launchSetsType(ui.focus - focus_name); return; }
    if (ui.focus == focus_program) { launchSetsBrowse(); return; }
    if (ui.focus == focus_clear && ui.set) { ui.sets.sets[static_cast<size_t>(ui.set - 1)].program.clear(); ui.focus = focus_program; }
    else if (ui.focus == focus_save) { launchSetsSave(); return; }
    else if (ui.focus == focus_delete && ui.set) {
        ui.sets.sets.erase(ui.sets.sets.begin() + (ui.set - 1));
        if (ui.sets.last == ui.set) ui.sets.last = 0; else if (ui.sets.last > ui.set) --ui.sets.last;
        ui.set = ui.focus = ui.set - 1; ui.error.clear();
    } else if (ui.focus >= 0 && ui.focus <= static_cast<int>(ui.sets.sets.size())) { ui.set = ui.focus; ui.set_field = 0; }
    else if (ui.focus >= 0 && ui.focus < ui.setRows()) { // Dodaj wersję: its name is typed at once.
        const bool fits = text_encoding::utf8(ui.set_options).size() <= launch_sets::max_options;
        ui.sets.sets.push_back({{}, ui.set_no_options || !fits ? std::wstring{} : ui.set_options, {}});
        ui.set = static_cast<int>(ui.sets.sets.size());
        launchSetsType(0);
    }
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::launchSetsBrowse() {
    auto& ui = library_dialog_;
    if (!ui.set) return;
    const auto now = std::filesystem::path(ui.sets.sets[static_cast<size_t>(ui.set - 1)].program);
    std::filesystem::path initial = !now.empty() ? now.parent_path() : !ui.game.install_directory.empty() ? ui.game.install_directory.get() :
                                    localFileGame(ui.game.source) && ui.game.play_action ? std::filesystem::path(ui.game.play_action->target).parent_path() : std::filesystem::path{};
    if (!initial.is_absolute()) initial.clear();
    const auto apply = [this, index = ui.set](const std::filesystem::path& picked) {
        auto& ui = library_dialog_;
        if (ui.open && ui.page == Page::sets && !picked.empty() && picked.is_absolute() && index <= static_cast<int>(ui.sets.sets.size())) {
            ui.sets.sets[static_cast<size_t>(index - 1)].program = picked.wstring();
            ui.error.clear();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    if (pick_path_) { apply(pick_path_(hwnd_, false, initial)); return; } // Tests.
    file_browser::Request request;
    request.mode = file_browser::Mode::file;
    request.title = tr(L"Wybierz program tej wersji");
    request.extensions = program_files::extensions();
    request.programs = true;
    request.filter_label = tr(L"Programy i skróty");
    request.all_files_option = true;
    request.initial = now.is_absolute() ? now : initial;
    request.native = [this, initial, extensions = request.extensions, label = request.filter_label] {
        return pickPath(hwnd_, false, tr(L"Wybierz program tej wersji"), extensions, label, true, initial); };
    openFileBrowser(std::move(request), apply);
}

void Launcher::launchSetsSave() {
    auto& ui = library_dialog_;
    if (!library_state_readable_) return;
    const auto fail = [&](int set, int focus, const wchar_t* message) {
        ui.set = set; ui.focus = focus; ui.error = message;
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    ui.sets.original = custom_games::trim(ui.sets.original);
    for (size_t i = 0; i < ui.sets.sets.size(); ++i) {
        auto& set = ui.sets.sets[i];
        set.name = custom_games::trim(set.name); set.options = custom_games::trim(set.options);
        const int index = static_cast<int>(i) + 1;
        if (set.name.empty()) { fail(index, focus_name, tr(L"Nazwij tę wersję")); return; }
        if (text_encoding::utf8(set.options).size() > launch_sets::max_options) { fail(index, focus_options, tr(L"Opcje uruchamiania: jedna linia, do 1000 znaków.")); return; }
        if (text_encoding::utf8(set.program).size() > launch_sets::max_options) { fail(index, focus_program, tr(L"Ta ścieżka jest za długa")); return; }
    }
    const auto key = gameKey(ui.game);
    if (ui.sets.sets.empty()) library_state_.game_sets.erase(key);
    else library_state_.game_sets[key] = ui.sets;
    library_state_dirty_ = true;
    saveLibraryPreferences();
    if (settings_.shortcuts_direct && ui.sets.sets.empty() != ui.saved_sets.sets.empty()) refreshShortcuts(); // A shortcut past Launchme could not ask.
    ui.saved_sets = ui.sets;
    showNotification(NotificationKind::launch, tr(L"Zapisano"), ui.game.name);
    collectionDialogBack();
}

bool Launcher::launchSetsKept() {
    auto& ui = library_dialog_;
    if (ui.sets == ui.saved_sets || ui.confirm) return false;
    ui.confirm = true;
    ui.error = tr(L"Niezapisane zmiany - naciśnij ponownie, aby odrzucić");
    if (ui.focus == -2) ui.focus = focus_name + ui.set_field;
    navigationBoundary();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// ---- Starting ----------------------------------------------------------------------------------------------------
const launch_sets::Set* Launcher::launchSet(const std::string& key, int index) const {
    const auto found = library_state_.game_sets.find(key);
    if (found == library_state_.game_sets.end() || index < 1 || index > static_cast<int>(found->second.sets.size())) return nullptr;
    return &found->second.sets[static_cast<size_t>(index - 1)];
}

bool Launcher::askLaunchSet(const Game& game, bool via_steam) {
    const auto key = gameKey(game);
    const auto found = library_state_.game_sets.find(key);
    if (found == library_state_.game_sets.end() || !launchSetsOffered(game)) { launch_set_choice_ = {}; return false; }
    if (launch_set_choice_.key == key && launch_set_choice_.index >= 0) return false; // Just picked.
    if (via_steam) { launch_set_choice_ = {key, found->second.last}; return false; }  // Its helper refused: Steam starts the one picked for it.
    auto& ui = library_dialog_;
    ui = {}; ui.open = true; ui.page = Page::pick_set; ui.account = account_; ui.game = game;
    ui.sets = found->second;
    ui.title = std::wstring(tr(L"W co gramy?")) + L"  ·  " + game.name;
    for (int i = 0; i <= static_cast<int>(ui.sets.sets.size()); ++i) {
        ui.rows.push_back({ui.setName(i), ui.setText(i), "@set:" + std::to_string(i)});
        if (i == ui.sets.last) ui.rows.back().tag = tr(L"Ostatnio");
    }
    ui.focus = std::clamp(ui.sets.last, 0, static_cast<int>(ui.rows.size()) - 1);
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu();
    audio_.drawer();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::launchSetChosen(int index) {
    const auto key = gameKey(library_dialog_.game);
    const auto player = library_dialog_.game.epic_player;
    library_dialog_ = {};
    mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (const auto found = library_state_.game_sets.find(key); found != library_state_.game_sets.end() && found->second.last != index) {
        found->second.last = index;
        library_state_dirty_ = true; saveLibraryPreferences();
    }
    // The game as it is in the library now.
    for (const auto* games : {&public_library_, &private_category_.games})
        for (const auto& game : *games) if (gameKey(game) == key) {
            Game copy = game;
            copy.epic_player = player;
            launch_set_choice_ = {key, index};
            launchGame(copy);
            return;
        }
}

GameAction Launcher::launchSetAction(const Game& game, const launch_sets::Set* set) {
    auto action = primaryGameAction(game);
    if (set && !set->program.empty()) {
        const std::filesystem::path program(set->program);
        return {program.wstring(), set->options, program.parent_path(), ActionKind::play};
    }
    if (const auto custom_exe = launchProgram(game); !custom_exe.empty() && action.kind == ActionKind::play) {
        const std::filesystem::path program(custom_exe);
        const auto args = set ? set->options : launchArguments(game);
        const auto workdir = game.install_directory.is_absolute() ? game.install_directory.get() : program.parent_path();
        return {program.wstring(), args, workdir, ActionKind::play};
    }
    if (!set) return action;
    if (action.kind != ActionKind::play || (game.source == GameSource::steam && game.kind == GameKind::steam)) return action; // Steam's go through steam.exe.
    if (localFileGame(game.source)) action.arguments = set->options;
    else if (set->options.empty()) return action;
    else if (action.target.find(L"://") == std::wstring::npos) action.arguments += (action.arguments.empty() ? L"" : L" ") + set->options;
    else if (game.executable.is_absolute()) // Its client takes no options: the program itself.
        action = {game.executable.wstring(), set->options, game.install_directory.empty() ? game.executable.parent_path() : game.install_directory.get(), ActionKind::play};
    return action;
}
