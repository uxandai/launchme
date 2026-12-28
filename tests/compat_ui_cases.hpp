#pragma once
// Wine i Soju / Proton i Wine: the overview, the stores, the prefixes, one prefix and a game's options, with
// made-up tools. On macOS none of them may name what only Linux has.
#ifndef _WIN32
#include "../src/app/compat_internal.hpp"

int LauncherUiTest::compatPages(HWND window) {
    namespace fs = std::filesystem;
    using settings_ui::Id;
    using settings_ui::Page;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 12600;
    app.onLibrary(std::make_unique<LibraryMessage>());
    const auto root = fs::temp_directory_path() / (L"launchme-compat-ui-" + std::to_wstring(GetCurrentProcessId()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    const auto prefix = root / "Ubisoft";
    fs::create_directories(prefix / "drive_c" / "windows");
    { std::ofstream(prefix / "system.reg") << "reg"; }
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { app.paint(); return true; }
        return app.renderer_.captureForTest(fs::path(folder) / name, [&] { app.paint(); });
    };
    bool foreign = false;
    const auto look = [&](const char* page) {
#ifdef __APPLE__
        for (const auto& row : app.settings_rows_) {
            if (row.id == Id::launch_protondb) continue; // The site's own name.
            std::wstring all = row.section + L"|" + row.title + L"|" + row.description + L"|" + row.value + L"|" + row.detail;
            for (const auto& choice : row.choices) all += L"|" + choice.label;
            for (const auto* word : {L"Proton", L"umu", L"gamescope", L"Steam Deck", L"MangoHud", L"Linux"})
                if (all.find(word) != std::wstring::npos) { std::cerr << page << ": " << text_encoding::utf8(all) << "\n"; foreign = true; break; }
        }
#else
        (void)page;
#endif
    };
    const auto find = [&](Id id) { return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& row) { return row.id == id; }); };
    const auto none = [&](Id id) { return find(id) == app.settings_rows_.end(); };

    // Nothing installed yet.
    app.compat_.tools_loading = true; // No look at this computer's own tools.
    app.compat_.tools_loaded = true;
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::compat)); app.buildSettingsRows(); // Its list is the overview.
    if (app.settings_rows_.empty()) return 12601;
    look("empty");
#ifdef __APPLE__
    if (none(Id::compat_engine) || find(Id::compat_engine)->locked || !none(Id::compat_umu)) return 12602;
#endif
    if (!capture(L"compat-empty.png")) return 12603;

    compat_tools::Tool tool;
    tool.id = "soju:cx26-engine"; tool.name = L"Soju (Apple GPTK)"; tool.family = "Soju"; tool.version = "11.0";
    tool.kind = compat_tools::Kind::wine; tool.origin = compat_tools::Origin::soju; tool.path = root / "engine"; tool.wine = root / "engine" / "bin" / "wine";
    app.compat_.tools = {tool};
    launch_options_store::PrefixEntry entry; entry.path = prefix; entry.info.name = L"Ubisoft"; entry.named = true;
    app.compat_.prefixes = {entry};
    app.compat_.sizes[prefix.lexically_normal()] = 3400ull * 1024 * 1024;
    app.buildSettingsRows(); look("overview");
#ifdef __APPLE__
    if (none(Id::compat_engine) || !find(Id::compat_engine)->locked || none(Id::compat_command) || find(Id::compat_command)->locked) return 12604; // GPTK is not in this engine.
#endif
    if (none(Id::compat_tool) || !capture(L"compat-overview.png")) return 12605;
    app.openSettingsPage(Page::compat_stores); look("stores");
    if (!capture(L"compat-stores.png")) return 12606;
    app.closeSettingsPage();
    app.openSettingsPage(Page::prefixes); look("prefixes");
    if (none(Id::prefix_entry) || !capture(L"compat-prefixes.png")) return 12607;
    app.openSettingsPage(Page::prefix, compat_detail::keyOf(prefix)); look("prefix");
    if (none(Id::prefix_copy) || find(Id::prefix_copy)->locked || none(Id::prefix_delete) || !capture(L"compat-prefix.png")) return 12608;
    app.closeSettingsPage(); app.closeSettingsPage();
    app.compat_.expanded.clear();
    app.openSettingsPage(Page::launch_options);
    if (!capture(L"compat-options-sections.png")) return 12609;
    app.closeSettingsPage();
    for (const auto& fold : compat_detail::folds) app.compat_.expanded.insert(fold.id);
    app.openSettingsPage(Page::launch_options); look("options");
    if (none(Id::launch_option) || !capture(L"compat-options.png")) return 12609;
    if (foreign) return 12610;
    // The window's: the same sections, then System i pamięć with the disks first, in both modes.
    app.compat_.expanded = {"runner", "upscaling"};
    app.closeSettingsPage();
    for (const bool desktop : {true, false}) {
        app.setDesktopMode(desktop);
        app.openSettings();
        if (desktop) {
            app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::compat)); app.buildSettingsRows();
            app.openSettingsPage(Page::launch_options);
            if (none(Id::launch_option) || !capture(L"compat-options-desktop.png")) return 12611;
            app.closeSettingsPage();
        }
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::system)); app.buildSettingsRows();
        if (app.settings_rows_.empty() || app.settings_rows_[0].page != Page::storage || app.settings_rows_[0].icon == 0) return 12612;
        if (!capture(desktop ? L"system-storage-desktop.png" : L"system-storage-tv.png")) return 12613;
        app.openSettingsPage(Page::storage);
        if (!capture(desktop ? L"system-storage-page-desktop.png" : L"system-storage-page-tv.png")) return 12614;
        app.closeSettingsPage();
    }
    // The games on a disk, each with a bin; the red one asks once more.
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    const wchar_t* names[] = {L"Alan Wake", L"Celeste", L"Hades"};
    for (uint32_t i = 0; i < 3; ++i) {
        Game game{9700 + i, names[i]};
        game.installed = true;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    for (const bool desktop : {true, false}) {
        app.setDesktopMode(desktop);
        app.openSettings();
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::system)); app.buildSettingsRows();
        app.openSettingsPage(Page::storage); app.openSettingsPage(Page::storage_games);
        app.storageCancel();
        app.storage_.measured = true; app.storage_.games.clear();
        for (uint32_t i = 0; i < 3; ++i) {
            storage::GameSizeEntry entry;
            entry.key = gameKey(app.public_library_[i]); entry.name = app.public_library_[i].name; entry.platform = L"Steam"; entry.bytes = (30ull - 9 * i) << 30;
            app.storage_.games.push_back(std::move(entry));
        }
        app.storage_.confirm_delete_key = app.storage_.games[1].key;
        app.buildSettingsRows();
        int first = -1, bins = 0;
        for (size_t i = 0; i < app.settings_rows_.size(); ++i)
            if (app.settings_rows_[i].badge_danger && ++bins == 1) first = static_cast<int>(i);
        if (bins != 3) return 12615;
        app.desktop_strip_hover_ = 2; app.settings_hover_badge_ = first; // The window's X and the first bin under the pointer.
        if (!capture(desktop ? L"system-storage-games-desktop.png" : L"system-storage-games-tv.png")) return 12616;
        app.desktop_strip_hover_ = -1; app.settings_hover_badge_ = -1;
        app.closeSettingsPage(); app.closeSettingsPage();
    }
    return 0;
}

// Every category and page of Settings: no row may speak of a system this is not.
int LauncherUiTest::systemWording(HWND window) {
    using settings_ui::Category;
    using settings_ui::Page;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 12650;
    app.onLibrary(std::make_unique<LibraryMessage>());
    app.compat_.tools_loading = app.compat_.tools_loaded = true;
    std::set<std::string> found;
    const auto look = [&](const std::string& where) {
        // What it says of another system is meant: Windows' installers and engine, the Deck's videos and sounds.
        constexpr std::array meant{L"Wideo startowe", L"Gry emulowane", L"Emulatory", L"Dodaj grę z instalatora", L"Silnik gier Windows", L"Motywy AudioLoadera", L"Usługa zastępcza Galaxy"};
        for (const auto& row : app.settings_rows_) {
            if (std::any_of(meant.begin(), meant.end(), [&](const wchar_t* title) { return row.title == tr(title); })) continue;
            std::wstring all = row.section + L" | " + row.title + L" | " + row.description + L" | " + row.value;
            for (const auto& choice : row.choices) all += L" | " + choice.label;
#ifdef __APPLE__
            constexpr std::array words{L"Windows", L"Linux", L"Proton", L"gamescope", L"Deck", L"systemd", L"Flat", L"zasobnik", L"Menu Start", L".exe", L"%APPDATA%", L"C:\\", L"Ctrl+Alt+Del", L"WASAPI", L"DirectX", L"AppImage", L"Wayland"};
#else
            constexpr std::array words{L"Windows", L"macOS", L"Soju", L"Finder", L"Menu Start", L"%APPDATA%", L"C:\\", L"WASAPI", L"Biurko"};
#endif
            const bool windows_games = all.find(L"gry Windows") != std::wstring::npos || all.find(L"gier Windows") != std::wstring::npos; // Says which games it is for.
            for (const auto* word : words)
                if (all.find(word) != std::wstring::npos && !(windows_games && std::wstring_view(word) == L"Windows")) { found.insert(where + ": " + text_encoding::utf8(all)); break; }
        }
    };
    app.openSettings();
    for (int category = 0; category <= static_cast<int>(Category::system); ++category) {
        app.settings_state_.selectCategory(category); app.buildSettingsRows();
        look("category " + std::to_string(category));
        // The pages the rows of this category lead to.
        std::vector<std::pair<Page, std::string>> pages;
        for (const auto page : {Page::interface_keys, Page::interface_details, Page::videos, Page::service_keys, Page::sounds, Page::screensaver, Page::sound_themes,
                                Page::hud, Page::fps_limiter, Page::controllers, Page::overlay, Page::quick_resume, Page::while_playing, Page::dualsense, Page::library_visibility, Page::library_views, Page::launching, Page::outside_shortcuts, Page::drm_roots,
                                Page::transfer, Page::storage, Page::screenshots, Page::companion, Page::companion_model, Page::companion_voice, Page::companion_remote, Page::phone, Page::achievements})
            pages.emplace_back(page, std::string{});
        for (const auto& [page, key] : pages) {
            app.openSettingsPage(page, key);
            look("category " + std::to_string(category) + " page " + std::to_string(static_cast<int>(page)));
            app.closeSettingsPage();
        }
    }
    for (const auto source : {GameSource::epic, GameSource::gog, GameSource::ea, GameSource::ubisoft, GameSource::battlenet, GameSource::xbox, GameSource::amazon, GameSource::itch,
                              GameSource::drmfree, GameSource::multimc, GameSource::steam}) {
        app.openPlatformSettings(source); look("platform " + std::to_string(static_cast<int>(source)));
    }
    std::set<std::string> texts; // One row is on more than one page.
    for (const auto& line : found) if (texts.insert(line.substr(line.find(": "))).second) std::cerr << line << "\n";
    return texts.empty() ? 0 : 12651;
}
#endif
