// Included after LauncherUiTest: user-added games ("Moje gry") through the Settings →
// Library editor. The Windows file dialog and ShellExecute are injected fakes, so this
// test never opens a dialog or starts anything.
#include "../src/library/search.hpp"

#include <set>

namespace {
std::vector<GameAction> custom_launches;
INT_PTR customExecute(HWND, const GameAction& action) {
    custom_launches.push_back(action);
    return 33;
}
// GetKeyState() follows the thread keyboard state, so Ctrl+A goes through the real key path.
void pressWithControl(Launcher& app, WPARAM key) {
    const HeldKey control(VK_CONTROL);
    app.customEditorKey(key, false);
}
} // namespace

int LauncherUiTest::customGames(HWND window) {
    using custom_game_ui::Item;
    namespace ui = custom_game_ui;
    const auto root = userConfigDirectory() / L"custom-fixtures";
    const auto tools = root / L"Tools";
    std::filesystem::create_directories(tools);
    const auto exe = root / L"Space Pirates.exe";
    std::ofstream(exe) << "fixture";
    const auto list_file = userConfigDirectory() / L"custom-games.json";
    Launcher app;
    app.hwnd_ = window; app.execute_ = customExecute;
    app.settings_.launch_animation = false;
    std::vector<bool> picks; // Folder flag of every "Wybierz…" request.
    app.pick_path_ = [&](HWND, bool folder, const std::filesystem::path&) { picks.push_back(folder); return folder ? tools : exe; };
    if (!app.renderer_.initialize(window)) return 600;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) return true;
        InvalidateRect(window, nullptr, FALSE);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto category = [&](const char* id) {
        return std::find_if(app.categories_.begin(), app.categories_.end(), [&](const auto& item) { return item.id == id; });
    };
    const auto findRow = [&](settings_ui::Id id, const std::string& key = {}) {
        const auto row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const settings_ui::Row& item) {
            return item.id == id && (key.empty() || item.key == key);
        });
        return row == app.settings_rows_.end() ? -1 : static_cast<int>(row - app.settings_rows_.begin());
    };
    // Settings → Library → DRM-free: "Dodaj grę" on top, one "Gry dodane ręcznie" total; its page holds the games.
    const auto settingsRow = [&](settings_ui::Id id, const std::string& key = {}) {
        app.openSettings();
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library));
        app.buildSettingsRows();
        app.openPlatformSettings(GameSource::drmfree);
        const int total = findRow(settings_ui::Id::custom_games);
        if (total < 0 || app.settings_rows_[total].control != settings_ui::Control::count ||
            app.settings_rows_[total].value != std::to_wstring(app.custom_games_.size()) ||
            findRow(settings_ui::Id::custom_add) != 0 || findRow(settings_ui::Id::custom_game) >= 0) return false;
        app.settings_state_.enter(static_cast<int>(app.settings_rows_.size()));
        if (id == settings_ui::Id::custom_add) { app.settings_state_.selected[app.settings_state_.category] = 0; return true; }
        app.settings_state_.selected[app.settings_state_.category] = total;
        app.settingsActivate();
        if (!app.settings_state_.at(settings_ui::Page::custom_games) || app.settings_state_.row() != 0) return false;
        const int row = findRow(id, key);
        if (row < 0) return false;
        app.settings_state_.selected[app.settings_state_.category] = row;
        return true;
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    Game steam{9100, L"Steam fixture"}; steam.last_played = 100; library->games.push_back(steam);
    app.onLibrary(std::move(library));
    // No store enabled and no user-added game: no "Platformy PC" shelf yet.
    if (category("pc-platforms") != app.categories_.end()) return 601;

    // Właściwości gry: whatever the game, every option and every field has a page, and something on it to stop at.
    {
        ui::State all;
        all.open = true; all.flags = true; all.compat = true;
        all.general_offered = all.artwork_offered = all.music_offered = all.mods_offered = all.nfc_offered = all.vars_offered = all.vars_ready = all.changes_offered = true;
        all.nfc_reader = L"Czytnik"; all.nfc_uid = L"04:A2"; // The card part shows with a reader or a card.
        all.mod_rows.resize(2); all.var_rows.resize(3); all.change_rows.resize(3); all.changes_count = 2; all.changes_from = L"Hades";
        for (int kind = 0; kind <= static_cast<int>(ui::ExtraRow::Kind::shortcut_sunshine); ++kind) { all.extra_rows.emplace_back(); all.extra_rows.back().kind = static_cast<ui::ExtraRow::Kind>(kind); }
        for (int kind = 0; kind <= static_cast<int>(ui::Option::Kind::detected_file); ++kind) all.options.push_back({static_cast<ui::Option::Kind>(kind), L"Opcja"});
        std::array<bool, ui::field_count> fields{};
        std::vector<int> options(all.options.size(), 0);
        std::set<Item> items;
        for (const auto target : {ui::Target::custom, ui::Target::drm_free, ui::Target::steam, ui::Target::other}) for (const bool emulated : {false, true}) {
            all.target = target;
            all.fields[ui::platform_field] = emulated ? L"snes" : L"";
            std::array<ui::Tab, ui::max_tabs> pages{};
            const int count = all.pages(pages);
            if (count != ui::max_tabs) return 6010;
            for (int i = 0; i < count; ++i) {
                all.tab = pages[static_cast<size_t>(i)];
                const auto layout = ui::Layout::of(all, 1600, 900);
                const auto spots = layout.spots();
                const auto panel = layout.panel();
                for (const auto& spot : spots) {
                    items.insert(spot.item);
                    if (spot.item == Item::option) ++options[static_cast<size_t>(spot.sub)];
                    if (spot.r.right <= spot.r.left || spot.r.bottom <= spot.r.top || spot.r.left < panel.left || spot.r.right > panel.right) {
                        std::cerr << "off the panel: page " << static_cast<int>(all.tab) << ", item " << static_cast<int>(spot.item) << " " << spot.sub << '\n';
                        return 6011;
                    }
                }
                for (int field = 0; field < ui::field_count; ++field)
                    fields[static_cast<size_t>(field)] |= std::any_of(spots.begin(), spots.end(), [&](const auto& spot) { return spot.item == ui::fieldItem(field); });
            }
        }
        for (size_t option = 0; option < options.size(); ++option) if (!options[option]) { std::cerr << "no page has option " << option << '\n'; return 6012; }
        // The title of a game with a page "Gra" is that page's; name_field is a new game's.
        for (int field = 1; field < ui::field_count; ++field) if (!fields[static_cast<size_t>(field)]) { std::cerr << "no page has field " << field << '\n'; return 6013; }
        for (const auto item : {Item::file_browse, Item::directory_browse, Item::test_before, Item::test_started, Item::test_exited, Item::wine_page, Item::chip, Item::page_link,
                                Item::page_back, Item::mods_folder, Item::mods_open, Item::var_tool, Item::var_card, Item::change_undo, Item::changes_copy, Item::changes_paste, Item::extra_row, Item::nfc_bind, Item::nfc_suspend, Item::save})
            if (!items.contains(item)) { std::cerr << "no page has item " << static_cast<int>(item) << '\n'; return 6014; }
        // A pill writes its option among those typed and takes out only its own.
        std::wstring typed = L"-v -dx11 +map e1";
        typed = ui::switchChip(typed, 0);
        if (typed.find(L"-skipintro") == std::wstring::npos || typed.find(L"-v") == std::wstring::npos || typed.find(L"+map e1") == std::wstring::npos) return 6015;
        if (ui::switchChip(typed, 0) != L"-v -dx11 +map e1") return 6016;
    }

    // Settings → Library → DRM-free → "Dodaj grę" opens the panel at "Wskaż plik".
    if (!settingsRow(settings_ui::Id::custom_add)) return 602;
    app.settingsActivate();
    auto& editor = app.custom_editor_;
    if (!app.customEditorOpen() || editor.editing() || editor.focus != Item::pick_file) return 603;
    // D-pad/arrows reach Save; saving an empty form shows the inline error at the name.
    for (int i = 0; i < 5; ++i) app.customEditorKey(VK_DOWN, false);
    if (editor.focus != Item::save) return 604;
    app.customEditorKey(VK_RETURN, false);
    if (!app.customEditorOpen() || editor.error.empty() || editor.focus != Item::name || !app.custom_games_.empty()) return 605;
    if (!capture(L"custom-game-editor-error.png")) return 643;
    // "Wybierz…": the injected picker stands in for IFileOpenDialog. Name and folder follow the file.
    app.customEditorFocus(Item::pick_file);
    app.customEditorKey(VK_RETURN, false);
    if (picks != std::vector<bool>{false} || editor.fields[ui::file_field] != exe.wstring() || editor.fields[ui::name_field] != L"Space Pirates" ||
        editor.fields[ui::directory_field] != root.wstring() || editor.focus != Item::save || !editor.error.empty()) return 606;
    // TV text fields need Enter to enter edit mode; typing before Enter is ignored.
    app.customEditorKey(VK_UP, false); app.customEditorKey(VK_UP, false);
    if (editor.focus != Item::arguments || editor.field_editing) return 607;
    app.onCharacter(L'Z');
    if (!editor.fields[ui::arguments_field].empty()) return 6071;
    app.customEditorKey(VK_RETURN, false);
    if (!editor.field_editing) return 6072;
    for (const wchar_t ch : std::wstring(L"-windowedXY")) app.onCharacter(ch);
    app.customEditorKey(VK_BACK, false); app.customEditorKey(VK_BACK, false);
    app.customEditorInsert(L" -skipintro\r\n"); // Pasted text stays one line.
    app.customEditorKey(VK_HOME, false);
    for (const wchar_t ch : std::wstring(L"-v ")) app.onCharacter(ch);
    if (editor.fields[ui::arguments_field] != L"-v -windowed -skipintro") return 608;
    app.customEditorKey(VK_HOME, false);
    for (int i = 0; i < 3; ++i) app.customEditorKey(VK_DELETE, false);
    if (editor.fields[ui::arguments_field] != L"-windowed -skipintro" || editor.caret != 0) return 609;
    app.customEditorKey(VK_RETURN, false); // Enter leaves edit mode.
    if (editor.field_editing) return 6091;
    // Working directory: in navigation mode Right moves straight to its "Wybierz…" (folder picker).
    app.customEditorTab(ui::Tab::scripts); // "Dla zaawansowanych", a new game's second tab.
    app.customEditorKey(VK_DOWN, false);
    if (editor.focus != Item::directory) return 6101;
    app.customEditorKey(VK_RIGHT, false);
    if (editor.focus != Item::directory_browse) return 610;
    app.customEditorKey(VK_RETURN, false);
    if (picks != std::vector<bool>{false, true} || editor.fields[ui::directory_field] != tools.wstring()) return 611;
    app.customEditorTab(ui::Tab::launch);
    app.customEditorFocus(Item::arguments);
    if (!capture(L"custom-game-editor.png")) return 612;
    app.customEditorKey(VK_RETURN, false);
    if (!editor.field_editing || !capture(L"custom-game-editor-editing.png")) return 6121;
    app.customEditorKey(VK_ESCAPE, false); // Esc exits edit mode without closing the dialog.
    if (!app.customEditorOpen() || editor.field_editing) return 6122;
    app.customEditorFocus(Item::save);
    app.customEditorKey(VK_RETURN, false);
    if (app.customEditorOpen() || app.custom_games_.size() != 1) return 613;
    const auto id = app.custom_games_[0].id;
    const auto key = "custom:" + id;
    const auto stored = custom_games::load(list_file);
    if (!stored.readable || stored.games.size() != 1 || stored.games[0].id != id || stored.games[0].path != exe ||
        stored.games[0].arguments != L"-windowed -skipintro" || stored.games[0].directory != tools) return 614;
    // Its settings row is focused: name, file name + options, "Edytuj".
    const auto& saved_row = app.settings_rows_[app.settings_state_.row()];
    if (saved_row.id != settings_ui::Id::custom_game || saved_row.key != id || saved_row.title != L"Space Pirates" ||
        saved_row.description != L"Space Pirates.exe  -windowed -skipintro" || saved_row.value != L"Edytuj") return 615;
    if (!capture(L"custom-games-settings.png")) return 616;

    // Back: from the "Moje gry" page to its total on the Library page, now 1.
    app.back();
    if (!app.settingsOpen() || app.settings_state_.at(settings_ui::Page::custom_games) || app.settings_state_.row() != findRow(settings_ui::Id::custom_games) ||
        app.settings_rows_[app.settings_state_.row()].value != L"1" || findRow(settings_ui::Id::custom_game, id) >= 0) return 645;
    // Games added by hand are DRM-free games: its tile after the store tiles in "Platformy PC" (also with
    // no DRM-free folder), no tile of their own; it opens a store-like library.
    app.back(); app.back(); app.back();
    if (app.settingsOpen()) return 617;
    const auto pcs = category("pc-platforms");
    if (pcs == app.categories_.end() || pcs->games.back().kind != GameKind::pc_platform ||
        pcs->games.back().source != GameSource::drmfree || pcs->games.back().name != sourceName(GameSource::drmfree) ||
        std::any_of(pcs->games.begin(), pcs->games.end(), [](const Game& tile) { return tile.source == GameSource::custom; })) return 618;
    const auto tile = pcs->games.size() - 1;
    app.showCategory(static_cast<size_t>(pcs - app.categories_.begin()));
    app.focusCard(tile);
    settle();
    if (!capture(L"custom-games-shelf.png")) return 642;
    app.launch();
    if (app.screen_ != ScreenMode::library || app.pc_source_ != GameSource::drmfree || app.cards_.size() != 1 ||
        gameKey(app.cards_[0].game) != key || app.actionLabel(app.cards_[0].game) != L"Graj") return 619;
    settle();
    if (!capture(L"custom-games-library.png")) return 620;
    {
        // The same file once more: said so first, saved when it is meant.
        app.openCustomEditor(std::string{});
        editor.fields[ui::file_field] = exe.wstring(); editor.fields[ui::name_field] = L"Space Pirates 2";
        app.customEditorSave();
        if (!app.customEditorOpen() || editor.error.find(L"Space Pirates") == std::wstring::npos || app.custom_games_.size() != 1) return 6201;
        if (!capture(L"custom-game-twice.png")) return 6202;
        app.closeCustomEditor();
        if (app.customEditorOpen()) return 6203;
    }
    // Launch: ShellExecute gets the file, the options and the working directory.
    app.launch(); app.finishLaunch();
    if (custom_launches.size() != 1 || custom_launches[0].target != exe.wstring() || custom_launches[0].arguments != L"-windowed -skipintro" ||
        custom_launches[0].working_directory != tools || custom_launches[0].kind != ActionKind::play || !app.game_sessions_.contains(key)) return 621;
    // Once its process is seen, history uses the stable key: "Ostatnio grane", "Wszystkie gry", search.
    auto activity = std::make_unique<GameActivityMessage>();
    activity->generation = app.game_activity_jobs_->generation.load();
    activity->observed_at = GetTickCount64();
    activity->activities.push_back({key, GameActivity::running});
    app.onGameActivity(std::move(activity));
    const auto listed = [&](const std::vector<Game>& games) {
        return std::any_of(games.begin(), games.end(), [&](const Game& game) { return gameKey(game) == key; });
    };
    if (!app.library_state_.last_played.contains("local/" + key) || !listed(app.categories_[0].games) ||
        !listed(app.public_library_) || !listed(searchPublicGames(app.public_library_, L"pirates"))) return 622;

    // Edit from Settings: Ctrl+A replaces title and options, a new name keeps the ID and history.
    app.art_.at(key).cover = shareImage(pixel()); app.art_.resize(key);
    if (!settingsRow(settings_ui::Id::custom_game, id)) return 623;
    app.settingsActivate();
    if (!app.customEditorOpen() || !editor.editing() || editor.focus != Item::meta_title ||
        editor.fields[ui::arguments_field] != L"-windowed -skipintro") return 624;
    app.customEditorKey(VK_RETURN, false);
    pressWithControl(app, 'A');
    for (const wchar_t ch : std::wstring(L"Space Pirates II")) app.onCharacter(ch);
    app.customEditorTab(ui::Tab::launch);
    app.customEditorFocus(Item::arguments);
    if (editor.focus != Item::arguments) return 625;
    app.customEditorKey(VK_RETURN, false);
    pressWithControl(app, 'A');
    for (const wchar_t ch : std::wstring(L"-dx12")) app.onCharacter(ch);
    app.customEditorKey(VK_ESCAPE, false); // First Esc exits field edit mode.
    if (!app.customEditorOpen() || editor.field_editing || editor.confirm_discard) return 6260;
    // "Cofnij zmiany": the page again, as it was saved; Esc then closes.
    app.customEditorFocus(Item::cancel);
    if (editor.focus != Item::cancel) return 626;
    app.customEditorAccept();
    if (!app.customEditorOpen() || editor.dirty || editor.tab != ui::Tab::launch || editor.fields[ui::arguments_field] != L"-windowed -skipintro") return 626;
    app.customEditorKey(VK_ESCAPE, false);
    if (app.customEditorOpen() || app.custom_games_[0].arguments != L"-windowed -skipintro") return 626;
    app.settingsActivate();
    app.customEditorKey(VK_RETURN, false);
    pressWithControl(app, 'A');
    for (const wchar_t ch : std::wstring(L"Space Pirates II")) app.onCharacter(ch);
    app.customEditorTab(ui::Tab::launch);
    app.customEditorFocus(Item::arguments);
    app.customEditorKey(VK_RETURN, false);
    pressWithControl(app, 'A');
    for (const wchar_t ch : std::wstring(L"-dx12")) app.onCharacter(ch);
    app.customEditorFocus(Item::save); app.customEditorAccept();
    if (app.customEditorOpen() || app.custom_games_.size() != 1 || app.custom_games_[0].id != id ||
        app.custom_games_[0].name != L"Space Pirates II" || app.custom_games_[0].arguments != L"-dx12" ||
        app.art_.contains(key) || !app.library_state_.last_played.contains("local/" + key)) return 627;
    app.back(); app.back(); app.back(); app.back();
    if (app.settingsOpen()) return 646;
    app.openPcLibrary(GameSource::custom);
    // While the first start is still running, Graj switches to it instead of starting a second copy.
    const auto saved_find = app.quick_resume_.find;
    const auto saved_focus = app.quick_resume_.focus;
    app.quick_resume_.find = [&](const Game& g) {
        return gameKey(g) == key ? std::vector<GameProcess>{{9101, 1}} : std::vector<GameProcess>{};
    };
    app.quick_resume_.focus = [](const auto&) { return true; };
    app.launch();
    app.quick_resume_.find = saved_find;
    app.quick_resume_.focus = saved_focus;
    if (app.pending_launch_ || custom_launches.size() != 1) return 647;
    app.game_sessions_.clear(); // That run ended.
    app.launch(); app.finishLaunch();
    if (custom_launches.size() != 2 || custom_launches[1].arguments != L"-dx12" || custom_launches[1].working_directory != tools ||
        app.cards_.empty() || app.cards_[0].game.name != L"Space Pirates II") return 628;
    // Started from its library: Home, the game focused at the front of Recent.
    if (app.screen_ != ScreenMode::shelves || gameKey(app.cards_[app.selected_].game) != key) return 644;
    app.openPcLibrary(GameSource::custom);

    // A missing file (reported by the worker) stays listed without a launch action.
    auto check = std::make_unique<CustomGamesMessage>();
    check->generation = app.custom_token_->load();
    check->installed[id] = false;
    app.onCustomGames(std::move(check));
    if (app.cards_.size() != 1 || app.cards_[0].game.installed || app.actionLabel(app.cards_[0].game) != L"Brak pliku") return 629;
    app.notifications_.clear();
    app.game_sessions_.clear(); // The run from above ended.
    app.launch();
    if (app.pending_launch_ || custom_launches.size() != 2 || app.notifications_.empty() ||
        app.notifications_.back().title != L"Nie znaleziono pliku gry") return 630;
    check = std::make_unique<CustomGamesMessage>();
    check->generation = app.custom_token_->load();
    check->installed[id] = true;
    app.onCustomGames(std::move(check));
    if (!app.cards_[0].game.installed) return 631;

    // The top bar holds the stores of Platformy PC as tabs (this one shown); LB/RB move to the
    // neighbouring store in the same view.
    app.buildShelves(); app.openPcLibrary(GameSource::custom);
    {
        const auto tabs = app.libraryTabs();
        const int at = app.libraryTabIndex(tabs);
        if (!app.libraryTabsShown() || tabs.empty() || tabs[static_cast<size_t>(at)].id != sourceSlug(GameSource::drmfree) ||
            std::any_of(tabs.begin(), tabs.end(), [](const auto& tab) { return tab.id == sourceSlug(GameSource::custom); })) return 648;
        if (tabs.size() > 1) {
            const auto view = app.libraryView();
            const int step = at > 0 ? -1 : 1;
            app.switchLibraryTab(step);
            if (!app.pc_source_ || tabs[static_cast<size_t>(at + step)].id != sourceSlug(*app.pc_source_) || app.libraryView() != view) return 649;
            app.openPcLibrary(GameSource::custom);
        }
    }

    // Another launcher instance reads the same list.
    {
        Launcher other;
        other.hwnd_ = window; other.execute_ = customExecute;
        other.loadCustomGames();
        other.buildShelves();
        const auto other_pcs = std::find_if(other.categories_.begin(), other.categories_.end(), [](const auto& item) { return item.id == "pc-platforms"; });
        if (other.custom_library_.size() != 1 || gameKey(other.custom_library_[0]) != key || other_pcs == other.categories_.end()) return 632;
    }

    // English: the library and the editor.
    i18n::setLanguage(i18n::Language::en);
    app.notifications_.clear();
    app.buildShelves(); app.openPcLibrary(GameSource::custom); settle();
    if (!capture(L"custom-games-library-english.png")) return 633;
    if (!settingsRow(settings_ui::Id::custom_game, id)) return 634;
    app.settingsActivate();
    app.customEditorFocus(Item::remove);
    app.customEditorAccept(); // First press only arms "Remove".
    if (!editor.confirm_remove || app.custom_games_.size() != 1) return 635;
    if (!capture(L"custom-game-editor-english.png")) return 636;
    i18n::setLanguage(i18n::Language::pl);
    app.customEditorKey(VK_RIGHT, false); // Moving away disarms it.
    if (editor.confirm_remove || (editor.focus != Item::cancel && editor.focus != Item::save)) return 637;
    // Mouse: "Gotowe" closes; the panel for a new game has no "Usuń".
    const auto layout = custom_game_ui::Layout::of(editor, app.renderer_.viewport().width, app.renderer_.viewport().height);
    const auto done = layout.button(Item::save), remove = layout.button(Item::remove);
    if (layout.hit((remove.left + remove.right) * 0.5f, (remove.top + remove.bottom) * 0.5f) != Item::remove) return 641;
    app.click((done.left + done.right) * 0.5f * app.renderer_.viewport().scale, (done.top + done.bottom) * 0.5f * app.renderer_.viewport().scale, false);
    if (app.customEditorOpen() || app.custom_games_.size() != 1) return 638;

    // Remove: two presses; the tile, the shelf, the list entry and the history go.
    app.settingsActivate();
    app.customEditorFocus(Item::remove);
    app.customEditorKey(VK_RETURN, false);
    app.customEditorKey(VK_RETURN, false);
    if (app.customEditorOpen() || !app.custom_games_.empty() || !custom_games::load(list_file).games.empty() ||
        app.library_state_.last_played.contains("local/" + key) || category("pc-platforms") != app.categories_.end() ||
        listed(app.public_library_)) return 639;
    // The emptied page keeps "Dodaj grę"; Back leaves it, the Library page and Settings.
    const size_t add_rows = hostGameSystem() == GameSystem::windows ? 1 : 2; // Off Windows also "Dodaj grę z instalatora" (through Wine).
    if (!app.settings_state_.at(settings_ui::Page::custom_games) || app.settings_rows_.size() != add_rows || app.settings_rows_[0].id != settings_ui::Id::custom_add) return 647;
    app.back(); app.back(); app.back(); app.back();
    if (app.settingsOpen()) return 640;

    // "Opcje uruchamiania…" of a Steam game: its options (kept with the library state), passed through
    // steam.exe -applaunch, and its switches. Stores started through their clients' links have the switches alone.
    {
        Game steam_game = steam; steam_game.kind = GameKind::steam; steam_game.installed = true;
        Game gog = steam_game; gog.source = GameSource::gog; gog.kind = GameKind::store; gog.source_id = "1";
        if (!app.launchEditable(steam_game) || !app.launchEditable(gog)) return 650;
        {
            // Two remembered accounts (and Aurelia): "Konto Steam" among the options, a list to pick from
            // (kept until Zapisz); Aurelia's row has its "…".
            const auto accounts = app.steam_accounts_;
            app.steam_accounts_ = [] {
                using steam_accounts::Account;
                return std::vector<Account>{{steam_accounts::steam_id_offset + 2, "second", L"Second", true, false},
                                            {steam_accounts::steam_id_offset + 3, "third", L"Third", true, false}};
            };
            app.steam_accounts_cache_at_ = 0;
            const bool aurelia = app.aurelia_active_, aurelia_auth = app.aurelia_authenticated_;
            app.aurelia_active_ = true; app.aurelia_authenticated_ = true;
            app.openLaunchEditor(steam_game, ui::Tab::launch);
            const auto find = [&](ui::Option::Kind kind) {
                return static_cast<int>(std::find_if(editor.options.begin(), editor.options.end(), [&](const auto& o) { return o.kind == kind; }) - editor.options.begin());
            };
            const int account = find(ui::Option::Kind::steam_account), managed = find(ui::Option::Kind::aurelia);
            if (account >= static_cast<int>(editor.options.size()) || managed >= static_cast<int>(editor.options.size()) ||
                !editor.options[static_cast<size_t>(managed)].more) return 672;
            // Aurelia's own log: a switch, off until chosen, right after the game's logs; the line above says what Aurelia leaves out.
            const int aurelia_log = find(ui::Option::Kind::aurelia_log), logs = find(ui::Option::Kind::log);
            if (aurelia_log != logs + 1 || editor.options[static_cast<size_t>(aurelia_log)].choice() || editor.options[static_cast<size_t>(aurelia_log)].on ||
                editor.options[static_cast<size_t>(aurelia_log)].more) return 679;
            // Switched on, each gets its "…": the logs' own folder, Aurelia's inside the game's.
            std::vector<std::filesystem::path> shown;
            const auto reveal = app.reveal_download_;
            app.reveal_download_ = [&](const std::filesystem::path& path) { shown.push_back(path); return true; };
            app.customEditorTab(ui::Tab::scripts); // The logs are with the advanced ones.
            for (const int option : {logs, aurelia_log}) {
                app.customEditorOption(option); app.customEditorOptionAccept();
                if (!editor.options[static_cast<size_t>(option)].on || !editor.options[static_cast<size_t>(option)].more) return 680;
                app.customEditorFocus(Item::option_more); app.customEditorAccept();
            }
            const auto logs_folder = game_log::folder(userConfigDirectory(), steam_game.name, gameKey(steam_game));
            if (shown != std::vector<std::filesystem::path>{logs_folder, logs_folder / L"aurelia"} || !std::filesystem::is_directory(logs_folder / L"aurelia") ||
                app.aurelia_ui_.open) return 681;
            if (!capture(L"launch-options-log-folders.png")) return 682;
            app.customEditorOption(logs); app.customEditorOptionAccept(); // Off: no "…".
            if (editor.options[static_cast<size_t>(logs)].more) return 683;
            app.reveal_download_ = reveal;
            app.customEditorTab(ui::Tab::launch);
            app.customEditorOption(account);
            app.customEditorKey(VK_RETURN, false);
            if (!editor.dropdown.open || editor.dropdown.items.size() != 3 || editor.dropdown.chosen != 0 || editor.dropdown.focus != 0) return 673;
            if (!capture(L"launch-options-steam-account.png")) return 674;
            app.customEditorKey(VK_DOWN, false);
            app.customEditorKey(VK_RETURN, false);
            if (editor.dropdown.open || editor.options[static_cast<size_t>(account)].value != L"Second" ||
                !app.settings_.steam_launch_accounts.contains(std::to_string(steam_game.app_id))) return 675;
            app.customEditorOption(managed);
            app.customEditorKey(VK_RIGHT, false); // Right from Aurelia's switch: its "…".
            if (editor.focus != Item::option_more || editor.option != managed) return 676;
            if (!capture(L"launch-options-steam-aurelia.png")) return 677;
            app.closeCustomEditor();
            app.settings_.steam_launch_accounts.erase(std::to_string(steam_game.app_id));
            app.library_state_.launch_flags.erase(gameKey(steam_game));
            app.aurelia_active_ = aurelia; app.aurelia_authenticated_ = aurelia_auth;
            app.steam_accounts_ = accounts; app.steam_accounts_cache_at_ = 0;
        }
        app.openLaunchEditor(steam_game, ui::Tab::launch);
        if (!app.customEditorOpen() || editor.target != ui::Target::steam || (editor.focus != Item::arguments && editor.focus != Item::option) || editor.editing() ||
            editor.shows(ui::file_field) || editor.shows(ui::name_field) || !editor.shows(ui::arguments_field)) return 651;
        app.customEditorKey(VK_UP, false);
        if (editor.focus != Item::tab_launch || editor.scripts()) return 652; // The tabs, over the page.
        // Left / Right on a tab, PgUp / PgDn and Q / E from anywhere: the neighbouring tab.
        app.customEditorKey(VK_LEFT, false);
        if (!editor.artwork() || editor.focus != Item::tab_artwork) return 652;
        app.customEditorKey(VK_RIGHT, false);
        app.customEditorKey(VK_DOWN, false);
        if (editor.tab != ui::Tab::launch || (editor.focus != Item::arguments && editor.focus != Item::option)) return 652;
        app.customEditorKey(VK_PRIOR, false);
        if (!editor.artwork()) return 652;
        app.customEditorKey(VK_NEXT, false);
        if (editor.tab != ui::Tab::launch || editor.focus != Item::tab_launch) return 652;
        app.customEditorKey('Q', false);
        if (!editor.artwork()) return 652;
        app.customEditorKey('E', false);
        if (editor.tab != ui::Tab::launch) return 652;
        app.customEditorFocus(Item::arguments);
        app.customEditorInsert(L"-dx11 -skipintro");
        if (!editor.chipOn(0) || editor.chipOn(1)) return 6520; // The pills say what is typed.
        // Entering edit mode lets Left walk the caret inside the field without jumping to the tab rail.
        app.customEditorKey(VK_RETURN, false);
        const size_t end_caret = editor.caret;
        app.customEditorKey(VK_LEFT, false);
        if (editor.focus != Item::arguments || !editor.field_editing || editor.caret >= end_caret) return 6521;
        app.customEditorKey(VK_RETURN, false);
        if (editor.field_editing) return 6522;
        if (!capture(L"launch-options-steam.png")) return 653;
        app.customEditorKey(VK_DOWN, false);
        if (editor.focus != Item::chip || !editor.managed.starts_with(L"Uruchamia Steam.")) return 654; // The ready ones under the field…
        std::set<int> passed;
        bool advanced = false;
        // Down walks the whole Uruchamianie page from the top: location options, arguments, switches, links, then Save.
        app.customEditorFocus(Item::tab_launch);
        for (int i = 0; i < 30 && editor.focus != Item::save; ++i) {
            app.customEditorKey(VK_DOWN, false);
            if (editor.focus == Item::option) {
                passed.insert(editor.option);
                if (!editor.onLimit()) { app.customEditorKey(VK_RIGHT, false); if (editor.focus == Item::option) passed.insert(editor.option); app.customEditorKey(VK_LEFT, false); } // The one beside it.
            }
            advanced |= editor.focus == Item::page_link;
        }
        if (static_cast<int>(passed.size()) != editor.optionCount() || !advanced) return 678; // …the options, two in a row, "Dla zaawansowanych"…
        if (editor.focus != Item::save) return 654; // …then the buttons.
        app.customEditorKey(VK_RETURN, false);
        if (app.customEditorOpen() || app.launchArguments(steam_game) != L"-dx11 -skipintro" || !app.launchArguments(gog).empty()) return 655;
        custom_launches.clear();
        app.steam_executable_ = [] { return std::filesystem::path(fixturePath(L"C:\\Steam\\steam.exe")); };
        app.pending_game_ = steam_game; app.pending_launch_ = true; app.finishLaunch();
        if (custom_launches.size() != 1 || custom_launches[0].target != fixturePath(L"C:\\Steam\\steam.exe") ||
            custom_launches[0].arguments != L"-silent -applaunch 9100 -dx11 -skipintro") return 656;
        // Emptied, the game starts through its plain link again.
        app.openLaunchEditor(steam_game, ui::Tab::launch);
        if (editor.fields[ui::arguments_field] != L"-dx11 -skipintro") return 657;
        app.customEditorFocus(Item::arguments);
        app.customEditorKey(VK_RETURN, false);
        pressWithControl(app, 'A'); app.customEditorKey(VK_BACK, false);
        app.customEditorSave();
        if (app.customEditorOpen() || app.library_state_.launch_arguments.contains(gameKey(steam_game))) return 658;
    }
    // The frame limit's circles: along the row, one's own value by the arrows and the digits, the same in the window.
    {
        Game gog; gog.source = GameSource::gog; gog.kind = GameKind::store; gog.source_id = "78"; gog.name = L"Celeste"; gog.installed = true;
        const auto key = gameKey(gog);
        app.settings_.fps_game_limits.erase(key);
        app.openLaunchEditor(gog, ui::Tab::launch);
        const int row = editor.limitRow();
        if (row < 0) return 6530;
        app.customEditorSpot(Item::option, row);
        if (!editor.onLimit() || editor.ring != 0) return 6531;
#ifdef __APPLE__ // Only DXMT can hold a limit there: greyed with the reason until the game runs on it.
        const auto blocked = [&] { return editor.options[static_cast<size_t>(row)].blocked; };
        if (blocked().empty() || !capture(L"launch-limit-blocked.png")) return 65300;
        editor.ring = 2; app.customEditorKey(VK_RETURN, false);
        if (app.settings_.fps_game_limits.contains(key) || !editor.note_failed || editor.note != blocked()) return 65301;
        app.varsWrite("CX_GRAPHICS_BACKEND=dxmt %command%");
        if (!blocked().empty()) return 65302;
        editor.ring = 0;
#endif
        for (int i = 0; i < 4; ++i) app.customEditorKey(VK_RIGHT, false);
        if (editor.ring != 4 || app.settings_.fps_game_limits.contains(key)) return 6532; // Moving chooses nothing yet.
        app.customEditorKey(VK_RETURN, false);
        if (app.settings_.fps_game_limits[key] != 60) return 6533;
        app.customEditorKey(VK_RIGHT, false); app.customEditorKey(VK_RETURN, false);
        if (!editor.limit_open || app.settings_.fps_game_limits[key] != 60) return 6534;
        for (const char digit : {'1', '4', '1'}) app.customEditorKey(static_cast<WPARAM>(digit), false);
        app.customEditorKey(VK_RIGHT, false); app.customEditorKey(VK_RIGHT, false); app.customEditorKey(VK_UP, false); app.customEditorKey(VK_DOWN, false);
        if (editor.limit_value != 143) return 6535;
        editor.limit_hz = 144;
        if (!capture(L"launch-limit-own.png")) return 6536;
        app.customEditorKey(VK_RETURN, false);
        if (editor.limit_open || app.settings_.fps_game_limits[key] != 143) return 6537;
        if (!capture(L"launch-limit.png")) return 6538;
        app.customEditorKey(VK_RETURN, false); app.customEditorKey(VK_LEFT, false); app.customEditorKey(VK_ESCAPE, false);
        if (!app.customEditorOpen() || editor.limit_open || app.settings_.fps_game_limits[key] != 143) return 6539; // Back leaves it.
        app.desktop_mode_ = true; editor.desktop = true;
        bool window = capture(L"launch-limit-window.png");
        const auto press = [&](int ring) {
            app.paint();
            const desktop_ui::SheetHit wanted{desktop_ui::SheetHit::Kind::action, static_cast<int>(Item::limit_ring), ring};
            const auto& spots = app.renderer_.desktopModalHotspots();
            const auto spot = std::find_if(spots.begin(), spots.end(), [&](const auto& s) { return s.hit == wanted; });
            if (spot == spots.end()) return false;
            const float scale = app.renderer_.desktopViewport().scale;
            app.desktopModalClick((spot->rect.left + spot->rect.right) * 0.5f * scale, (spot->rect.top + spot->rect.bottom) * 0.5f * scale, false);
            return true;
        };
        window = window && press(ui::own_ring) && editor.limit_open && capture(L"launch-limit-window-own.png");
        app.customEditorKey('5', false); app.customEditorKey('9', false);
        window = window && press(2) && !editor.limit_open && app.settings_.fps_game_limits[key] == 30 && editor.options[static_cast<size_t>(row)].own == 59;
        window = window && press(0) && !app.settings_.fps_game_limits.contains(key);
        app.desktop_mode_ = false; editor.desktop = false;
        if (!window) return 6540;
        app.closeCustomEditor();
#ifdef __APPLE__
        launch_options_store::setGameOptions(key, {});
#endif
    }
    // "Co ta gra ma inaczej": a row per thing set for the game alone, undone and returned by one press; the set copied
    // onto another game. The saves are one card with the last copy's date.
    {
        using launcher_state::GameChange;
        Game first{9101, L"Hades"}, second{9102, L"Celeste"};
        first.kind = second.kind = GameKind::steam; first.installed = second.installed = true;
        const auto key = gameKey(first), other = gameKey(second);
        app.settings_.fps_game_limits[key] = 40;
        app.library_state_.launch_arguments[key] = L"-dx11 -skipintro";
        app.library_state_.launch_flags[key] = launch_flag::log;
        app.setLaunchScripts(key, {L"echo przed", {}, L"echo po"});
        metadata::Override own; own.description = L"Mój opis"; own.genres = L"Roguelike";
        app.metadata_overrides_.set(key, own);
        for (const auto& [language, name] : {std::pair{i18n::Language::de, L"de"}, {i18n::Language::fr, L"fr"}}) { // The longest texts, to look at.
            i18n::setLanguage(language);
            bool drawn = true;
            for (const auto& [tab, page] : {std::pair{ui::Tab::launch, L"launch"}, {ui::Tab::changes, L"changes"}, {ui::Tab::extras, L"saves"}, {ui::Tab::scripts, L"advanced"}}) {
                app.openLaunchEditor(first, tab);
                drawn = drawn && capture((std::wstring(L"properties-") + page + L"-" + name + L".png").c_str());
                app.closeCustomEditor();
            }
            i18n::setLanguage(i18n::Language::pl);
            if (!drawn) return 65309;
        }
        app.openLaunchEditor(first, ui::Tab::launch);
        const int all = 6;
        if (!editor.changes_offered || editor.changes_count != all || editor.links().back() != ui::Link::changes) { std::cerr << editor.changes_count << '\n'; return 65310; }
        if (!capture(L"properties-launch-tv.png")) return 65311;
        app.customEditorSpot(Item::page_link, static_cast<int>(editor.links().size()) - 1); app.customEditorAccept();
        if (!editor.changes() || !editor.subpage() || static_cast<int>(editor.change_rows.size()) != all) return 65312;
        if (!capture(L"properties-changes-tv.png")) return 65313;
        const auto rowOf = [&](GameChange change) { return static_cast<int>(std::find(app.changes_.rows.begin(), app.changes_.rows.end(), change) - app.changes_.rows.begin()); };
        const auto press = [&](GameChange change) { app.customEditorSpot(Item::change_undo, rowOf(change)); app.customEditorAccept(); };
        press(GameChange::limit);
        if (app.settings_.fps_game_limits.contains(key) || editor.changes_count != all - 1 || static_cast<int>(editor.change_rows.size()) != all ||
            !editor.change_rows[static_cast<size_t>(rowOf(GameChange::limit))].undone) return 65314;
        if (!capture(L"properties-changes-undone-tv.png")) return 65315;
        press(GameChange::limit);
        if (app.settings_.fps_game_limits[key] != 40 || editor.changes_count != all) return 65316;
        press(GameChange::metadata);
        if (app.metadata_overrides_.find(key)) return 65317;
        press(GameChange::metadata);
        if (const auto* back = app.metadata_overrides_.find(key); !back || back->description != L"Mój opis" || back->genres != L"Roguelike") return 65318;
        press(GameChange::before); // Typed fields go with the panel.
        if (!editor.fields[ui::before_field].empty() || !editor.dirty) return 65319;
        press(GameChange::before);
        press(GameChange::arguments);
        app.customEditorFocus(Item::changes_copy); app.customEditorAccept();
        if (app.changes_.copied.size() != 4 || app.changes_.copied_from != L"Hades" || !editor.changes_from.empty()) return 65320;
        app.customEditorSave();
        if (app.customEditorOpen() || app.library_state_.launch_arguments.contains(key) || !app.launchScripts(key) || app.launchScripts(key)->before != L"echo przed") return 65321;
        // Another game: the copied set onto it.
        app.openLaunchEditor(second, ui::Tab::changes);
        if (!editor.changes() || editor.changes_count || editor.changes_from != L"Hades") return 65322;
        app.customEditorFocus(Item::changes_paste);
        if (editor.focus != Item::changes_paste || !capture(L"properties-changes-empty-tv.png")) return 65323;
        app.customEditorAccept();
        if (app.settings_.fps_game_limits[other] != 40 || !(app.launchFlags(second) & launch_flag::log) || editor.fields[ui::exited_field] != L"echo po" || editor.changes_count != 4) return 65324;
        app.desktop_mode_ = editor.desktop = true;
        bool window = capture(L"properties-changes-window.png");
        const auto click = [&](Item item, int sub) {
            app.paint();
            const desktop_ui::SheetHit wanted{desktop_ui::SheetHit::Kind::action, static_cast<int>(item), sub};
            const auto& spots = app.renderer_.desktopModalHotspots();
            const auto spot = std::find_if(spots.begin(), spots.end(), [&](const auto& s) { return s.hit == wanted; });
            if (spot == spots.end()) return false;
            const float scale = app.renderer_.desktopViewport().scale;
            app.desktopModalClick((spot->rect.left + spot->rect.right) * 0.5f * scale, (spot->rect.top + spot->rect.bottom) * 0.5f * scale, false);
            return true;
        };
        window = window && click(Item::change_undo, rowOf(GameChange::limit)) && !app.settings_.fps_game_limits.contains(other);
        app.customEditorTab(ui::Tab::launch); app.customEditorInsert(L"");
        window = window && capture(L"properties-launch-window.png");
        app.customEditorTab(ui::Tab::scripts);
        window = window && capture(L"properties-advanced-window.png");
        // The saves: one card, its date and its buttons.
        app.saves_.loaded = true;
        app.saves_.games[other] = {{L"20261224-201500", 1798143300, 2048, 3}, {L"20261220-101500", 1797761700, 2048, 3}};
        app.customEditorTab(ui::Tab::extras);
        window = window && editor.saves_status.starts_with(tr(L"Ostatnia kopia: ")) && editor.saves_status.find(L"2") != std::wstring::npos && capture(L"properties-saves-window.png");
        app.desktop_mode_ = editor.desktop = false;
        if (!window) return 65325;
        if (!capture(L"properties-saves-tv.png")) return 65326;
        const auto saves = [&] { const auto parts = editor.sections(); return std::count_if(parts.begin(), parts.end(), [](const auto& section) { return std::wstring_view(section.title) == tr(L"Zapisy"); }); }();
        if (saves != 1 || editor.savesCount() < 2) return 65327;
        app.customEditorTab(ui::Tab::scripts);
        if (!capture(L"properties-advanced-tv.png")) return 65328;
        if (!editor.note.empty()) return 65329; // A note belongs to its page.
        app.closeCustomEditor();
        app.saves_.loaded = false; app.saves_.games.erase(other);
        app.changes_.copied.clear(); app.changes_.copied_from.clear();
        for (const auto& id : {key, other}) {
            app.settings_.fps_game_limits.erase(id); app.library_state_.launch_flags.erase(id); app.library_state_.launch_arguments.erase(id);
            app.setLaunchScripts(id, {}); app.metadata_overrides_.erase(id);
        }
    }
    // A DRM-free game: its file, options and working directory; the choice survives scans.
    {
        drm_free::Entry entry;
        entry.folder = root / L"DRM Pirates"; std::filesystem::create_directories(entry.folder);
        entry.id = drm_free::folderId(entry.folder); entry.name = L"Space Pirates DRM"; entry.title = entry.name;
        entry.executable = exe; entry.arguments = L"-gog";
        app.drm_catalog_.roots.push_back(root);
        app.drm_catalog_.games.push_back(entry);
        app.rebuildDrmLibrary();
        const auto game = drm_free::makeGame(entry);
        if (!app.launchEditable(game)) return 659;
        app.openLaunchEditor(game, ui::Tab::launch);
        if (!app.customEditorOpen() || editor.target != ui::Target::drm_free || (editor.focus != Item::file && editor.focus != Item::option) || editor.shows(ui::name_field) ||
            editor.fields[ui::arguments_field] != L"-gog") return 660;
        app.customEditorTab(ui::Tab::scripts);
        if (!editor.shows(ui::directory_field)) return 660;
        app.customEditorTab(ui::Tab::launch);
        app.customEditorFocus(Item::file);
        app.customEditorKey(VK_DOWN, false);
        if (editor.focus != Item::arguments) return 661;
        app.customEditorKey(VK_END, false); app.customEditorInsert(L" -windowed");
        if (!capture(L"launch-options-drm-free.png")) return 662;
        app.customEditorSave();
        const auto& saved = app.drm_catalog_.games.back();
        if (app.customEditorOpen() || saved.arguments != L"-gog -windowed" || !saved.manual_executable ||
            drm_free::action(saved).arguments != L"-gog -windowed" || drm_free::load(userConfigDirectory() / L"drm-free.json").catalog.games.empty()) return 663;
        // The file's "Wybierz…" keeps the options typed beside it.
        app.openLaunchEditor(drm_free::makeGame(saved), ui::Tab::launch);
        app.customEditorFocus(Item::file_browse); app.customEditorAccept();
        if (editor.fields[ui::arguments_field] != L"-gog -windowed" || editor.fields[ui::file_field] != exe.wstring()) return 664;
        app.closeCustomEditor();
    }
#ifndef _WIN32
    // "Proton i zmienne" (Proton's set and the Mac's): a page behind Uruchamianie, the options as text over one column of
    // switches and lists that write that text; the full Proton / Wine settings hold the same thing.
    for (const bool proton : {true, false}) {
        app.vars_proton_ = proton;
        const auto game = drm_free::makeGame(app.drm_catalog_.games.back());
        const auto key = gameKey(game);
        app.openLaunchEditor(game, ui::Tab::launch);
        const auto links = editor.links();
        if (!editor.compat || !editor.vars_offered || editor.vars_steam || editor.shows(ui::wine_field)) return 6750;
        const auto variables = std::find(links.begin(), links.end(), ui::Link::variables); // After Wersje, where the game has them.
        if (variables == links.end()) return 6750;
        if (!capture(proton ? L"launch-with-variables.png" : L"launch-with-variables-mac.png")) return 6751;
        app.customEditorSpot(Item::page_link, static_cast<int>(variables - links.begin())); app.customEditorAccept();
        if (!editor.variables() || !editor.subpage() || !editor.shows(ui::wine_field) || editor.var_rows.size() < 8 || editor.vars_title.empty()) return 6752;
        app.vars_.programs = {"gamemoderun", "mangohud"};
        app.varsFill();
        const auto text = [&] { return editor.fields[ui::wine_field]; };
        const auto rowOf = [&](const char* id) { return static_cast<int>(std::find(app.vars_.cards.begin(), app.vars_.cards.end(), id) - app.vars_.cards.begin()); };
        const auto accept = [&](const char* id) { app.customEditorSpot(Item::var_card, rowOf(id)); app.customEditorAccept(); };
        const auto stored = [&] { return launch_options_store::gameOptions(key).value_or(LaunchOptions{}); };
        const char* const flip = proton ? "wayland" : "dlss";
        accept(flip);
        if (text() != (proton ? L"PROTON_ENABLE_WAYLAND=1 %command%" : L"D3DM_ENABLE_METALFX=1 %command%") || !editor.var_rows[static_cast<size_t>(rowOf(flip))].on || editor.note_failed) {
            std::cerr << text_encoding::utf8Lenient(text()) << " | " << text_encoding::utf8Lenient(editor.error) << '\n';
            return 6753;
        }
        if (proton ? !stored().wayland || !stored().environment.empty() : stored().environment.size() != 1) return 6754;
        // A list: its values under the row; one writes its variable and "Automatycznie" takes it out.
        const char* const list = proton ? "hdr" : "engine";
        accept(list);
        if (!editor.dropdown.open || editor.dropdown.items.size() != 3 || editor.dropdown.chosen != 0) return 6755;
        app.customEditorKey(VK_DOWN, false); app.customEditorKey(VK_DOWN, false);
        if (!capture(proton ? L"variables-tv-list.png" : L"variables-mac-tv-list.png")) return 6756;
        app.customEditorKey(VK_RETURN, false);
        if (text().find(proton ? L"DXVK_NO_HDR=1" : L"CX_GRAPHICS_BACKEND=dxmt") == std::wstring::npos) return 6757;
        accept(list); app.customEditorKey(VK_UP, false); app.customEditorKey(VK_UP, false); app.customEditorKey(VK_RETURN, false);
        if (text().find(proton ? L"HDR" : L"CX_") != std::wstring::npos) return 6758;
        // Down goes row by row to the end of the column, which follows, and on to "Gotowe".
        app.customEditorSpot(Item::var_card, 0);
        if (editor.flow_scroll != 0) return 6759;
        for (size_t i = 1; i < editor.var_rows.size(); ++i) app.customEditorKey(VK_DOWN, false);
        if (editor.focus != Item::var_card || editor.var_row != static_cast<int>(editor.var_rows.size()) - 1 || editor.flow_scroll <= 0) return 6760;
        if (!capture(proton ? L"variables-tv-end.png" : L"variables-mac-tv-end.png")) return 6761;
        app.customEditorKey(VK_DOWN, false);
        if (editor.focus == Item::var_card) return 6762;
        app.customEditorSpot(Item::var_card, 1);
        if (!capture(proton ? L"variables-tv.png" : L"variables-mac-tv.png")) return 6763;
        if (proton) {
            // A value of the user's own shows, goes with its switch and comes back with it; the other words stay.
            app.customEditorFocus(Item::wine);
            editor.fields[ui::wine_field] = L"PROTON_DLSS_UPGRADE=310.2 gamemoderun %command% -dx11";
            app.varsFill();
            const auto dlss = static_cast<size_t>(rowOf("dlss"));
            if (!editor.var_rows[dlss].on || editor.var_rows[dlss].value != L"310.2") return 6764;
            accept("dlss");
            if (text() != L"gamemoderun %command% -dx11") return 6765;
            accept("dlss");
            if (text() != L"PROTON_DLSS_UPGRADE=310.2 gamemoderun %command% -dx11") return 6766;
            // One the chosen Proton does not know cannot be switched on.
            compat_tools::Tool tool; tool.id = "launchme:GE-Proton11-11"; tool.name = L"GE-Proton11-11"; tool.kind = compat_tools::Kind::proton;
            app.compat_.tools.push_back(tool);
            app.varsChoose(Item::var_tool, 0, static_cast<int>(app.vars_.tools.size()) - 1); app.varsFill();
            for (size_t i = 0; i < app.vars_.tools.size(); ++i) if (app.vars_.tools[i].first == tool.id) app.varsChoose(Item::var_tool, 0, static_cast<int>(i));
            if (stored().compat_tool != tool.id || editor.vars_tool != tool.name || editor.var_rows[static_cast<size_t>(rowOf("low_latency"))].known) return 6767;
            accept("low_latency");
            if (!editor.note_failed || text().find(L"LATENCY") != std::wstring::npos) return 6768;
        }
        app.desktop_mode_ = editor.desktop = true;
        app.customEditorSpot(Item::var_card, 0);
        bool window_shots = capture(proton ? L"variables-window.png" : L"variables-mac-window.png");
        window_shots = window_shots && app.customEditorScroll(-4) && editor.flow_scroll > 0 && capture(proton ? L"variables-window-scrolled.png" : L"variables-mac-window-scrolled.png");
        const auto click = [&](Item item, int sub) {
            app.paint();
            const desktop_ui::SheetHit wanted{desktop_ui::SheetHit::Kind::action, static_cast<int>(item), sub};
            const auto& spots = app.renderer_.desktopModalHotspots();
            const auto spot = std::find_if(spots.begin(), spots.end(), [&](const auto& s) { return s.hit == wanted; });
            if (spot == spots.end()) return false;
            const float scale = app.renderer_.desktopViewport().scale;
            app.desktopModalClick((spot->rect.left + spot->rect.right) * 0.5f * scale, (spot->rect.top + spot->rect.bottom) * 0.5f * scale, false);
            return true;
        };
        const auto hud = rowOf("hud");
        app.customEditorSpot(Item::var_card, hud);
        window_shots = window_shots && click(Item::var_card, hud) && editor.var_rows[static_cast<size_t>(hud)].on;
        // Mody as they look here with a game's rows: the folder is read by Launchme for Windows only.
        editor.mods_offered = true; editor.tab = ui::Tab::mods; editor.note.clear(); editor.flow_scroll = 0;
        editor.mod_folder = L"C:\\Gry\\Cyberpunk 2077\\bin\\x64";
        editor.mod_warning = proton ? L"Easy Anti-Cheat" + std::wstring(tr(L" w tej grze: mody tylko w trybie offline, online grozi blokada konta.")) : std::wstring{};
        const auto row = [&](const wchar_t* heading, wchar_t icon, const wchar_t* name, const wchar_t* detail, std::wstring state, const wchar_t* method, const wchar_t* action, bool installed, bool current, bool methods) {
            ui::ModRow line; line.heading = heading; line.icon = icon; line.name = name; line.detail = detail; line.state = std::move(state); line.method = method; line.action = action;
            line.installed = installed; line.current = current; line.methods = methods; line.available = true; line.removable = installed;
            editor.mod_rows.push_back(std::move(line));
        };
        editor.mod_rows.clear(); editor.mod_row = 0;
        row(tr(L"Aktywne"), 0xE771, L"ReShade", tr(L"Filtry obrazu i dodatki do gry."), std::wstring(tr(L"Najnowsza wersja")) + L" · 6.8.0", L"DirectX 11 / 12", L"", true, true, true);
        row(L"", 0xE8B9, L"RenoDX", tr(L"Prawdziwy HDR. Działa przez ReShade."), tr(L"Zainstalowany"), L"", tr(L"Aktualizuj"), true, false, false);
        ui::ModRow closed; closed.group = ui::ModGroup::graphics; closed.heading = tr(L"Dostępne"); closed.name = std::wstring(tr(L"Grafika i HDR")) + L"  ·  1"; closed.status = L"RenoDX"; closed.action = tr(L"Rozwiń");
        editor.mod_rows.push_back(closed);
        closed.group = ui::ModGroup::scaling; closed.heading.clear(); closed.name = std::wstring(tr(L"Skalowanie i generowanie klatek")) + L"  ·  4"; closed.status = L"OptiScaler, DLSS, DLSS 5, ANR FG"; closed.action = tr(L"Zwiń");
        editor.mod_rows.push_back(closed); editor.openMods(ui::ModGroup::scaling, true);
        row(L"", 0xE740, L"OptiScaler", tr(L"Zamienia DLSS, FSR i XeSS między sobą."), L"", L"dxgi.dll", tr(L"Zainstaluj"), false, false, true);
        row(L"", 0xE896, L"DLSS", tr(L"Nowsze pliki DLSS zamiast plików gry."), std::wstring(tr(L"Pliki gry")) + L" 310.1", L"", tr(L"Aktualizuj"), false, false, false);
        row(L"", 0xE945, L"DLSS 5", tr(L"Obraz poprawiany przez sieć neuronową."), L"", L"", tr(L"Zainstaluj"), false, false, false);
        row(L"", 0xEC4A, L"ANR FG", tr(L"Generowanie klatek w grach 64-bitowych."), L"", L"", tr(L"Zainstaluj"), false, false, false);
        editor.focus = Item::mod_action; editor.mod_row = 1;
        window_shots = window_shots && capture(proton ? L"mods-window-anticheat.png" : L"mods-window.png");
        app.desktop_mode_ = editor.desktop = false;
        if (!window_shots) return 6769;
        if (!capture(proton ? L"mods-tv-anticheat.png" : L"mods-tv.png")) return 6770;
        editor.mod_row = 7; app.customEditorReveal();
        if (!capture(proton ? L"mods-tv-end-anticheat.png" : L"mods-tv-end.png")) return 6771;
        app.closeCustomEditor();
        launch_options_store::setGameOptions(key, {});
    }
    // A Steam game: the text is Steam's launch options, read when the page opens and kept for the panel's end. What Steam
    // says is set here and the game is forgotten before the panel closes: nothing is written to a real Steam.
    {
        app.vars_proton_ = true;
        Game steam_game{9100, L"Steam fixture"}; steam_game.kind = GameKind::steam; steam_game.installed = true;
        app.openLaunchEditor(steam_game, ui::Tab::launch);
        if (!editor.vars_offered || !editor.vars_steam || editor.compat || editor.shows(ui::wine_field) || !editor.shows(ui::arguments_field)) return 6780;
        app.customEditorTab(ui::Tab::variables);
        auto& state = app.steam_game_;
        ++state.generation; // The real answer is not waited for.
        if (editor.vars_ready || app.vars_.loaded || editor.browses(ui::wine_field)) return 6781;
        app.customEditorSpot(Item::var_card, 0); app.customEditorAccept();
        if (!editor.fields[ui::wine_field].empty() && editor.fields[ui::wine_field] != L"%command%") return 6782; // Not before Steam's are here.
        state.loading = state.failed = false; state.pending.reset();
        state.settings.launch_options = "mangohud %command% -novid"; state.settings.compat_tool = "proton_9";
        state.settings.tools = {{"proton_9", L"Proton 9.0"}, {"GE-Proton11-11", L"GE-Proton11-11"}};
        app.varsSteamLoaded();
        const auto rowOf = [&](const char* id) { return static_cast<int>(std::find(app.vars_.cards.begin(), app.vars_.cards.end(), id) - app.vars_.cards.begin()); };
        if (!editor.vars_ready || editor.fields[ui::wine_field] != L"mangohud %command% -novid" || editor.vars_tool != L"Proton 9.0" ||
            editor.var_rows[static_cast<size_t>(rowOf("wayland"))].known || rowOf("preload") == static_cast<int>(app.vars_.cards.size())) return 6783;
        for (int i = 0; i < static_cast<int>(app.vars_.tools.size()); ++i) if (app.vars_.tools[static_cast<size_t>(i)].first == "GE-Proton11-11") app.varsChoose(Item::var_tool, 0, i);
        if (!editor.var_rows[static_cast<size_t>(rowOf("wayland"))].known || app.vars_.tool != "GE-Proton11-11") return 6784;
        app.customEditorSpot(Item::var_card, rowOf("preload")); app.customEditorAccept();
        if (app.vars_.text != "LD_PRELOAD=\"\" mangohud %command% -novid" || app.vars_.opened_text != "mangohud %command% -novid") return 6785;
        if (!capture(L"variables-steam-tv.png")) return 6786;
        app.varsDiscard();
        if (app.vars_.text != app.vars_.opened_text || app.vars_.tool != app.vars_.opened_tool) return 6787;
        state.app = 0;
        app.closeCustomEditor();
        if (state.saving) return 6788;
    }
#ifdef __APPLE__
    app.vars_proton_ = false;
#else
    app.vars_proton_ = true;
#endif
#endif
    // Another store's game: FPS limit + Zapisuj logi and HDR na czas gry. A launch with them writes
    // logs/games/<slug>/<time>.log and switches HDR on (a fake display), back off when it ends.
    {
        Game gog; gog.source = GameSource::gog; gog.kind = GameKind::store; gog.source_id = "77"; gog.name = L"Wiedźmin: Dziki Gon"; gog.installed = true;
        app.openLaunchEditor(gog, ui::Tab::launch);
        const auto findOpt = [&](ui::Option::Kind kind) {
            return static_cast<int>(std::find_if(editor.options.begin(), editor.options.end(), [&](const auto& o) { return o.kind == kind; }) - editor.options.begin());
        };
        const int log_opt = findOpt(ui::Option::Kind::log);
#ifndef _WIN32 // No HDR switch of the launcher's there: the frame limit and the log.
        if (!app.customEditorOpen() || editor.target != ui::Target::other || editor.options.size() != 2 || log_opt != 1) return 665;
        app.customEditorTab(ui::Tab::scripts); app.customEditorSpot(Item::option, log_opt); // The log is with the advanced ones.
        if (editor.focus != Item::option || editor.option != log_opt) return 666;
        app.customEditorAccept();
        app.customEditorSave();
        if (app.customEditorOpen() || app.launchFlags(gog) != launch_flag::log) return 668;
        GameAction native{L"goggalaxy://openGameView/77", {}, {}, ActionKind::play};
        app.launchFlagsBegin(gog, &native);
        const auto native_log = app.launchLog(gameKey(gog));
        if (native_log.empty() || native_log.parent_path().filename() != L"wiedzmin-dziki-gon") return 669;
        app.launchFlagsEnd(gameKey(gog), L"Ended");
        if (!app.launchLog(gameKey(gog)).empty()) return 670;
        app.openLaunchEditor(gog, ui::Tab::launch);
        app.customEditorTab(ui::Tab::scripts); app.customEditorSpot(Item::option, log_opt); app.customEditorAccept();
        app.customEditorSave();
#else
        const int hdr_opt = findOpt(ui::Option::Kind::hdr);
        if (!app.customEditorOpen() || editor.target != ui::Target::other || editor.focus != Item::option || editor.options.size() != 4 || editor.optionCount() != 3 ||
            log_opt < 0 || hdr_opt < 0 || editor.option != 0 || editor.shows(ui::arguments_field) || editor.managed.empty()) return 665;
        app.customEditorSpot(Item::option, hdr_opt);
        if (editor.focus != Item::option || editor.option != hdr_opt) return 666;
        app.customEditorAccept(); // HDR on.
        app.customEditorTab(ui::Tab::scripts); app.customEditorSpot(Item::option, log_opt); // Zapisuj logi is with the advanced ones.
        if (editor.focus != Item::option || editor.option != log_opt) return 666;
        app.customEditorAccept();
        if (!editor.switchOn(ui::Option::Kind::log) || !editor.switchOn(ui::Option::Kind::hdr)) return 666;
        if (!capture(L"launch-options-switches.png")) return 667;
        app.customEditorSave();
        if (app.customEditorOpen() || app.launchFlags(gog) != (launch_flag::log | launch_flag::hdr)) return 668;
        std::vector<std::pair<std::wstring, bool>> switched;
        app.hdr_.query = [](HWND) { return std::optional<hdr_display::State>(hdr_display::State{L"\\\\.\\DISPLAY9", true, false}); };
        app.hdr_.set = [&](const std::wstring& device, bool on) { switched.emplace_back(device, on); return true; };
        GameAction action{L"goggalaxy://openGameView/77", {}, {}, ActionKind::play};
        app.launchFlagsBegin(gog, &action);
        const auto log = app.launchLog(gameKey(gog));
        if (switched.size() != 1 || !switched[0].second || log.empty() || log.parent_path().filename() != L"wiedzmin-dziki-gon" ||
            log.parent_path().parent_path() != userConfigDirectory() / L"logs" / L"games") return 669;
        app.launchFlagsEnd(gameKey(gog), L"Ended");
        std::ifstream input(log, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(input), {}};
        if (switched.size() != 2 || switched[1].second || switched[1].first != L"\\\\.\\DISPLAY9" || !app.launchLog(gameKey(gog)).empty() ||
            text.find("Target: goggalaxy://openGameView/77") == std::string::npos || text.find("HDR: switched on") == std::string::npos ||
            text.find("HDR: switched back off") == std::string::npos) return 670;
        // Both switched off again: nothing of the game stays in the library state.
        app.openLaunchEditor(gog, ui::Tab::launch);
        app.customEditorSpot(Item::option, hdr_opt); app.customEditorAccept();
        app.customEditorTab(ui::Tab::scripts); app.customEditorSpot(Item::option, log_opt); app.customEditorAccept();
        app.customEditorSave();
#endif
        if (app.library_state_.launch_flags.contains(gameKey(gog))) return 671;
        app.hdr_ = {};
        // Grafika: every picture whole and in its own proportions, its slot as wide as its kind asks.
        const auto slot = [](int which) { return ui::artSlotRect(which, 0, 0, 900, 190, 14, 10, 42); };
        const auto wide = [&](int which) { return slot(which).right - slot(which).left; };
        if (!(wide(1) < wide(0)) || !(wide(0) < wide(2)) || !(wide(6) < wide(5)) || !(wide(5) < wide(3)) || std::abs(slot(2).right - 900) > 0.01f || std::abs(slot(6).right - 900) > 0.01f) return 672;
        for (const bool desktop : {false, true}) {
            app.setDesktopMode(desktop);
            app.openLaunchEditor(gog, ui::Tab::artwork);
            if (!app.customEditorOpen() || !editor.artwork()) return 673;
            constexpr std::pair<uint32_t, uint32_t> sizes[6]{{512, 512}, {400, 600}, {460, 215}, {960, 310}, {480, 160}, {300, 300}};
            for (size_t i = 0; i < 6; ++i) app.props_art_[i] = shareImage(pngFixture(static_cast<uint8_t>(20 + i * 35), sizes[i].first, sizes[i].second));
            if (!capture(desktop ? L"game-artwork-desktop.png" : L"game-artwork-tv.png")) return 674;
            app.closeCustomEditor();
        }
        app.setDesktopMode(false);
    }
    return 0;
}
