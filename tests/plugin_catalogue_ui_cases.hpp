// Included after LauncherUiTest: the plugin shop (Sklepy → Pluginy, src/app/plugin_catalogue.cpp) and Ustawienia → Pluginy: the
// tiles, the search, a plugin's page, a download with a wrong checksum, the installation that switches the plugin on, an
// update, switching off and uninstalling from the list; and what a plugin asks
// Launchme to fetch (src/app/plugin_requests.cpp): the answer goes back to the same command, leaving the page drops it.
// Captures: plugin-shop*.png, plugin-offer*.png, plugin-settings*.png, plugin-waiting.png.

int LauncherUiTest::pluginCatalogue(HWND window) {
    using settings_ui::Id;
    using settings_ui::Page;
    Launcher app; app.hwnd_ = window; app.scanning_ = false; app.settings_.launch_animation = false;
    if (!app.renderer_.initialize(window)) return 23000;
    static std::vector<std::wstring> opened; opened.clear();
    app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { opened.push_back(action.target); return 33; };
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const wchar_t* name) {
        settle();
        wchar_t folder[32768]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, static_cast<DWORD>(std::size(folder)))) { app.paint(); return true; }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto pumpFor = [&](const std::function<bool()>& done) {
        for (const auto end = GetTickCount64() + 8000; GetTickCount64() < end; Sleep(5)) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
        }
        return false;
    };
    const auto find = [&](Id id, const std::string& key = {}) {
        const auto it = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& row) { return row.id == id && (key.empty() || row.key == key); });
        return it == app.settings_rows_.end() ? -1 : static_cast<int>(it - app.settings_rows_.begin());
    };
    const auto press = [&](int row) { app.settings_state_.options = true; app.settings_state_.selected[app.settings_state_.category] = row; app.settingsActivate(); };
    const auto tile = [&](const std::string& id) {
        const auto& rows = app.plugin_page_.rows;
        const auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.tile && row.id == id; });
        return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
    };
    const auto row = [&](const std::string& command) {
        const auto& rows = app.plugin_page_.rows;
        const auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& one) { return one.command == command; });
        return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
    };
    const auto choose = [&](int index) { app.plugin_page_.focus = index; app.selected_ = static_cast<size_t>(index); app.pluginPageAccept(); };
    const auto shop = [&] { return app.storeHubPage() && app.plugin_page_.plugin == store_hub::plugins_id && !app.recompOpen(); };
    using recomps_ui::Act;
    const auto button = [&](Act act) { for (const auto& one : app.recomps_.ui.buttons) if (one.act == act) return &one; return static_cast<const recomps_ui::Button*>(nullptr); };
    const auto plugins_settings = [&] { return app.settingsOpen() && app.settings_state_.category == static_cast<int>(settings_ui::Category::plugins) && !app.settings_state_.subpage(); };
    // Thumbnails: this repository's own.
    app.store_hub_image_ = [](const std::string& image) {
        std::filesystem::path folder = "plugins"; // The test runs in the repository or in its build folder.
        if (std::error_code ec; !std::filesystem::exists(folder / "achievements" / "thumbnail.jpg", ec)) folder = std::filesystem::path("..") / "plugins";
        if (const char* own = std::getenv("LAUNCHME_UI_PLUGIN_PICTURES"); own && image.find("nxtranslate") != image.npos) return file_io::readBytes(std::filesystem::path(own) / "nxtranslate" / "thumbnail.jpg", 4 * 1024 * 1024); // Its repository's.
        return file_io::readBytes(folder / (image.find("nxtranslate") != image.npos ? "achievements" : "howlongtobeat") / "thumbnail.jpg", 4 * 1024 * 1024);
    };

    // ---- From the settings; without the network the page says so and still has the way in for a ZIP.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::plugins)); app.buildSettingsRows();
    if (app.settings_rows_.size() != 2 || find(Id::plugin_shop) != 0 || find(Id::plugin_install) != 1) return 23001;
    press(0);
    if (!shop() || app.plugin_page_.status.empty() || row("zip") < 0 || !app.plugin_page_.hasSearch()) return 23002;
    if (!capture(L"plugin-shop-offline.png")) return 23003;
    app.back();
    if (!plugins_settings()) return 23030;

    // ---- The list: this language's first, one for others below; what came with Launchme is offered again.
    const std::string sum(64, 'a'), system(plugins::host_architecture), elsewhere = system.starts_with("windows") ? "linux-x64" : "windows-x64";
    const auto entry = [&](const char* id, const char* name, const char* about, const char* languages, int sdk, const char* credits, const char* author = "uxandai", const std::string& made_for = std::string(plugins::host_architecture)) {
        return std::string(R"({"id":")") + id + R"(","version":"1.2.0","sdk":)" + std::to_string(sdk) + R"(,"name":")" + name + R"(","description":")" + about + R"(","author":")" + author + R"(","license":"GPL-3.0",)" +
            R"("homepage":"https://github.com/uxandai/launchme-plugins","network":["github.com","api.github.com"],"image":"https://raw.githubusercontent.com/uxandai/launchme-plugins/main/plugins/)" + (std::string_view(id) == "test.translations" ? "nxtranslate" : id) + R"(/thumbnail.jpg",)" +
            R"("languages":[)" + languages + R"(],"credits":[)" + credits + R"(],"packages":{")" + made_for +
            R"(":{"url":"https://github.com/uxandai/launchme-plugins/releases/download/packages-1/)" + id + R"(.zip","sha256":")" + sum + R"(","size":245760}}})";
    };
    const auto current = text_encoding::utf8(std::wstring(i18n::localeName())).substr(0, 2);
    const auto list = std::string(R"({"format":1,"plugins":[)") +
        entry("test.translations", "NXTranslate", "Polskie tłumaczenia gier na Switcha, z wydań ich autorów. Instalują się jako mod w emulatorze, a grę zostawiają bez zmian.", ("\"" + current + "\"").c_str(), 2,
              R"j({"name":"NXTranslate (Tieru)","url":"https://github.com/TieruYT/NXTranslate"})j") + "," +
        entry("test.newer", "Plugin z przyszłości", "Potrzebuje nowszego programu.", "", 99, "") + "," +
        entry("test.other", "Fan translations", "Only for Japanese.", "\"ja\"", 1, "", "Ann") + "," +
        entry("test.elsewhere", "Shader helper", "Dla kart graficznych pod innym systemem.", "", 1, "", "Ann", elsewhere) + "]}";
    app.plugin_catalogue_get_ = [list](const std::wstring& url, size_t) {
        HttpResponse reply;
        if (url == plugins::catalogue::address) { reply.status = 200; reply.body.assign(list.begin(), list.end()); }
        return reply;
    };
    plugins::Shipped shipped;
    shipped.manifest = plugins::parseManifest(R"({"apiVersion":1,"architecture":")" + system + R"(","id":"launchme.howlongtobeat","version":"1.1.1","entry":"howlongtobeat)" + std::string(plugins::library_extension) +
        R"(","thumbnail":"thumbnail.jpg","name":"HowLongToBeat","description":"Czas głównej fabuły i porównanie z Twoim czasem gry w Szczegółach oraz widżecie aktywnej gry."})");
    shipped.zip = "howlongtobeat.zip"; shipped.thumbnail = "howlongtobeat.jpg"; // What store_hub_image_ above is asked for.
    app.plugins_.shipped = {shipped};
    app.openStores(); app.openStoreTab(store_hub::plugins_tab);
    if (!pumpFor([&] { return app.plugin_catalogue_.read; }) || !shop() || !app.storeTabsShown() || app.storeTabIndex() != store_hub::plugins_tab) return 23004;
    if (tile("test.translations") < 0 || tile("launchme.howlongtobeat") < 0 || tile("test.other") < tile("test.newer") || app.plugin_page_.rows[static_cast<size_t>(tile("test.newer"))].badge != tr(L"Wymaga nowszego Launchme")) return 23005;
    pumpFor([&] { return app.recomps_.picture_pending.empty(); });
    if (app.recomps_.pictures.empty()) { std::cerr << "thumbnails: failed " << app.recomps_.picture_failed.size() << ", cards " << app.cards_.size() << '\n'; return 23045; }
    if (!capture(L"plugin-shop.png")) return 23031;

    // ---- The search takes any word of the name, the description or the authors; Back leaves it first.
    app.plugin_page_.focus = 0; app.plugin_page_.query = L"tlumaczenia tieru"; app.pluginShopCommand("search", nullptr);
    if (tile("test.translations") < 0 || tile("test.newer") >= 0 || tile("launchme.howlongtobeat") >= 0) return 23032;
    if (!capture(L"plugin-shop-search.png")) return 23033;
    app.back();
    if (!shop() || tile("test.newer") < 0 || !app.plugin_page_.query.empty()) return 23034;
    const auto desktopCapture = [&](const wchar_t* name) { // The same moment in the window.
        app.desktop_mode_ = true; app.buildDesktopSidebar();
        const bool saved = capture(name);
        app.desktop_mode_ = false;
        return saved;
    };
    if (!desktopCapture(L"plugin-shop-desktop.png")) return 23054;

    // ---- One that needs a newer launchme cannot be installed; the pages open in the browser.
    choose(tile("test.newer"));
    if (!app.pluginOfferOpen() || !button(Act::install) || button(Act::install)->enabled || app.recomps_.ui.status.empty()) return 23006;
    app.back();
    if (!shop() || app.plugin_page_.rows[static_cast<size_t>(app.plugin_page_.focus)].id != "test.newer") return 23007;
    // One made for another system: last on the list, its button greyed, its systems told.
    choose(tile("test.elsewhere"));
    if (tile("test.elsewhere") < tile("test.other") || !app.pluginOfferOpen() || !button(Act::install) || button(Act::install)->enabled) return 23056;
    const std::wstring made_for = system.starts_with("windows") ? L"Linux" : L"Windows";
    if (std::none_of(app.recomps_.ui.facts.begin(), app.recomps_.ui.facts.end(), [&](const auto& fact) { return fact.first == tr(L"Systemy") && fact.second == made_for; })) return 23057;
    if (app.recomps_.ui.focus != 1 || !capture(L"plugin-offer-elsewhere.png")) return 23058; // On what can be pressed.
    app.back();
    choose(tile("test.translations"));
    if (!button(Act::install) || app.recomps_.ui.rows.size() != 2 || !capture(L"plugin-offer.png")) return 23008;
    if (!desktopCapture(L"plugin-offer-desktop.png")) return 23055;
    app.browse_ = [](const std::wstring& url) { opened.push_back(url); };
    app.recompAct(Act::issue, 0); app.recompAct(Act::page, -1);
    if (opened.size() != 2 || opened[0] != L"https://github.com/TieruYT/NXTranslate" || opened[1] != L"https://github.com/uxandai/launchme-plugins") return 23009;

    // ---- A package that is not the catalogue's is thrown away.
    std::filesystem::path written;
    app.plugin_catalogue_fetch_ = [&](const std::wstring& url, const std::filesystem::path& file, uint64_t size) {
        if (!url.ends_with(L"/test.translations.zip")) return false;
        written = file;
        std::ofstream(file, std::ios::binary) << std::string(static_cast<size_t>(size), 'x');
        return true;
    };
    app.notifications_.clear();
    app.recompAct(Act::install, -1);
    if (app.plugin_catalogue_.installing != "test.translations" || button(Act::install) || app.recomps_.ui.progress != -2) return 23010;
    if (!pumpFor([&] { return app.plugin_catalogue_.installing.empty(); }) || std::filesystem::exists(written) || app.notifications_.size() != 1 ||
        app.notifications_[0].kind != NotificationKind::error || app.plugins_busy_ || !button(Act::install)) return 23011;

    // ---- Installed from here: on at once. An update keeps the switch as the player left it.
    plugins::Plugin plugin;
    plugin.manifest = plugins::parseManifest(R"({"apiVersion":1,"sdk":3,"architecture":")" + system + R"(","id":"test.translations","version":"1.0.0","entry":"fixture)" + std::string(plugins::library_extension) +
        R"(","name":"NXTranslate","network":["github.com"],"settings":[{"id":"quiet","type":"boolean","title":"Bez powiadomień","default":false}],"contributions":[{"id":"translate","kind":"context","platform":"Switch","title":"Polskie tłumaczenie","command":"open"},{"id":"list","kind":"page","title":"Wszystkie tłumaczenia","command":"list"},{"id":"news","kind":"badges","platform":"Switch","command":"news"}]})");
    std::filesystem::path package = L"/own/another.zip";
    const auto finish = [&](plugins::Job::Kind kind, bool enabled, bool present = true) {
        auto message = std::make_unique<PluginsMessage>();
        message->job.kind = kind; message->job.plugin = plugin.manifest.id; message->job.epoch = app.plugin_epoch_;
        if (kind == plugins::Job::Kind::install) message->job.file = package;
        plugin.enabled = enabled; message->snapshot.shipped = {shipped};
        if (present) message->snapshot.plugins = {plugin};
        app.onPlugins(std::move(message));
    };
    app.plugin_catalogue_.installing = "test.translations"; app.plugins_busy_ = true; // On its way, and a ZIP chosen by hand is done first.
    finish(plugins::Job::Kind::install, false, false);
    if (app.plugin_catalogue_.installing != "test.translations") return 23057;
    package = userConfigDirectory() / L"plugins" / L"download" / L"test.translations.zip";
    app.plugin_catalogue_.installing = app.plugin_catalogue_.switch_on = "test.translations";
    app.plugin_jobs_->jobs.clear(); app.plugins_busy_ = true;
    finish(plugins::Job::Kind::install, false);
    if (!app.plugin_catalogue_.installing.empty() || app.plugin_jobs_->jobs.size() != 1 || app.plugin_jobs_->jobs[0].kind != plugins::Job::Kind::enable || !app.plugin_jobs_->jobs[0].value.flag) return 23012;
    app.plugin_jobs_->jobs.clear();
    finish(plugins::Job::Kind::enable, true);
    if (!app.pluginOfferOpen() || !button(Act::update) || !button(Act::play) || !button(Act::option) || button(Act::option)->label != tr(L"Wyłącz") || !capture(L"plugin-offer-update.png")) return 23013;
    app.recompAct(Act::option, -1);
    if (app.plugin_jobs_->jobs.size() != 1 || app.plugin_jobs_->jobs[0].value.flag) return 23035;
    app.plugin_jobs_->jobs.clear();
    finish(plugins::Job::Kind::enable, true);

    // ---- Its options and its own page, each back to the shop.
    app.recompAct(Act::settings, -1);
    if (!app.settingsOpen() || app.settings_state_.plugin() != "test.translations") return 23036;
    app.back();
    if (!shop() || !app.storeTabsShown() || app.plugin_page_.rows[static_cast<size_t>(tile("test.translations"))].badge != tr(L"Aktualizacja")) return 23037;
    if (!capture(L"plugin-shop-update.png")) return 23038;

    // ---- The settings' list: a switch, the options and "Odinstaluj", asked twice.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::plugins)); app.buildSettingsRows();
    const int own = find(Id::plugin_enabled, "test.translations");
    if (own != 1 || app.settings_rows_[0].badge.find(L"1") == std::wstring::npos || app.settings_rows_[1].section != tr(L"Aktywne pluginy") || !settings_ui::Layout::hasDangerBadge(app.settings_rows_[1])) return 23014;
    app.settings_state_.options = true; app.settings_state_.selected[app.settings_state_.category] = own;
    if (!capture(L"plugin-settings-list.png")) return 23015;
    if (!desktopCapture(L"plugin-settings-list-desktop.png")) return 23056;
    app.settingsAdjust(1);
    if (!app.settings_state_.editing || settings_ui::dangerFocused(app.settings_state_, app.settings_rows_[static_cast<size_t>(own)])) return 23039;
    app.settingsAdjust(1);
    if (!settings_ui::dangerFocused(app.settings_state_, app.settings_rows_[static_cast<size_t>(own)])) return 23040;
    app.settingsActivate();
    if (!app.plugin_jobs_->jobs.empty() || app.settings_rows_[static_cast<size_t>(own)].badge != tr(L"Potwierdź?") || !capture(L"plugin-settings-remove.png")) return 23041;
    app.settingsAdjust(-1);
    if (app.settings_rows_[static_cast<size_t>(own)].badge == tr(L"Potwierdź?")) return 23042;
    app.settingsAdjust(1); app.settingsActivate(); app.settingsActivate();
    if (app.plugin_jobs_->jobs.size() != 1 || app.plugin_jobs_->jobs[0].kind != plugins::Job::Kind::remove) return 23043;
    app.plugin_jobs_->jobs.clear();
    finish(plugins::Job::Kind::remove, false, false);
    if (find(Id::plugin_enabled) >= 0) return 23044;
    finish(plugins::Job::Kind::enable, true);

    // ---- What it has for the player's games: asked with the games it is for, told once, on the game's page until it is there.
    {
        Game stela; stela.kind = GameKind::nonsteam; stela.source = GameSource::custom; stela.name = L"Stela"; stela.platform = L"Switch"; stela.rom = L"/roms/Stela.nsp"; stela.installed = true; stela.app_id = 0x9100001;
        auto gris = stela; gris.name = L"Gris"; gris.rom = L"/roms/Gris.nsp"; gris.app_id = 0x9100002;
        auto other = stela; other.name = L"Halo"; other.platform.clear(); other.rom.clear(); other.app_id = 0x9100003;
        const auto library = app.public_library_;
        app.public_library_ = {stela, gris, other};
        const auto ask = [&](bool force) {
            app.plugin_jobs_->jobs.clear(); app.refreshPluginBadges(force);
            std::vector<plugins::Job> asked;
            for (const auto& one : app.plugin_jobs_->jobs) if (one.kind == plugins::Job::Kind::badges) asked.push_back(one);
            app.plugin_jobs_->jobs.clear();
            return asked;
        };
        const auto said = [&](const plugins::Job& to, const std::string& body) {
            auto message = std::make_unique<PluginsMessage>(); message->job = to; message->asked = to.value; message->job.value = {};
            message->snapshot = app.plugins_; message->response = *json::parse(body); app.onPlugins(std::move(message));
        };
        const auto badge = [&](const Game& game, bool installed) { return R"({"gameKey":")" + gameKey(game) + R"(","label":"Polskie tłumaczenie","tip":"Dostępne tłumaczenie: polski","installed":)" + (installed ? "true}" : "false}"); };
        auto asked = ask(true);
        if (asked.size() != 1 || plugins::wire::text(asked[0].value, "command") != "news" || plugins::wire::field(asked[0].value, "library").elements.size() != 2) return 23046;
        if (!ask(false).empty()) return 23047; // The same library: not again.
        asked = ask(true);
        app.notifications_.clear();
        said(asked[0], R"({"badges":[)" + badge(stela, false) + "," + badge(gris, true) + "]}");
        if (app.notifications_.size() != 1 || app.notifications_[0].title != L"Stela" || app.detailTip(stela).empty() || !app.detailTip(gris).empty() || !app.detailTip(other).empty() || app.pluginBadges(gris).size() != 1) return 23048;
        app.notifications_.clear();
        asked = ask(true); said(asked[0], R"({"badges":[)" + badge(stela, false) + "]}");
        if (!app.notifications_.empty()) return 23049;
        app.openDetails(stela);
        settle();
        app.detail_action_ = details_layout::mods_action;
        if (!app.detailsActions().mod_tip || !app.detailsActions().badges || !capture(L"plugin-badge-details.png")) return 23050;
        app.desktop_mode_ = true; const bool desktop = capture(L"plugin-badge-details-desktop.png"); app.desktop_mode_ = false;
        if (!desktop) return 23051;
        app.plugin_jobs_->jobs.clear(); app.launch();
        if (std::none_of(app.plugin_jobs_->jobs.begin(), app.plugin_jobs_->jobs.end(), [](const auto& one) { return one.kind == plugins::Job::Kind::command && plugins::wire::text(one.value, "command") == "open"; })) return 23052;
        app.plugin_command_pending_ = false; app.plugin_jobs_->jobs.clear();
        app.detail_action_ = details_layout::dismiss_mods_action; app.launch();
        if (!app.detailTip(stela).empty() || app.pluginBadges(stela).size() != 1) return 23053; // ✕ leaves the badge.
        app.back();

        // Its list: covers of the library's own games and of the others by their titles; a tile's command goes with its game.
        std::vector<std::wstring> looked;
        app.download_art_fetch_ = [&](const download_art::Target& target) { looked.push_back(target.name); return target.poster ? app.store_hub_image_("howlongtobeat") : std::vector<uint8_t>{}; };
        const auto tiles = [&](const Game* own, const char* name) {
            return R"({"tile":true,"title":")" + std::string(name) + R"(","subtitle":"Tieru · gra 1.0.1 · 12 MB","command":"show.1",)" +
                (own ? R"("gameKey":")" + gameKey(*own) + R"(","badge":"Zainstalowane"})" : R"("artworkName":")" + std::string(name) + R"(","platform":"Switch"})");
        };
        app.plugin_page_action_ = "list";
        app.openPluginPage("test.translations", *json::parse(R"({"title":"NXTranslate","tiled":true,"posters":true,"search":{"command":"list","placeholder":"Szukaj gry"},"sections":[{"title":"Twoje gry","items":[)" +
            tiles(&stela, "Stela") + R"(]},{"title":"Wszystkie","items":[)" + tiles(nullptr, "Celeste") + "," + tiles(nullptr, "Hades") + "," + tiles(nullptr, "Hollow Knight") + "]}]}"));
        app.plugin_page_action_ = "list";
        if (!app.plugin_page_.posters || app.plugin_page_.tile_height <= app.plugin_page_.tile_width) return 23057;
        const bool found = pumpFor([&] { app.pollDownloadArt(); MSG message{}; while (PeekMessageW(&message, window, download_art_message, download_art_message, PM_REMOVE)) app.onDownloadArt(std::unique_ptr<DownloadArtMessage>(reinterpret_cast<DownloadArtMessage*>(message.lParam))); return looked.size() >= 3 && app.download_art_active_.empty(); });
        if (!found || std::find(looked.begin(), looked.end(), L"Stela") != looked.end() || !capture(L"plugin-tiles.png")) return 23058;
        app.plugin_jobs_->jobs.clear();
        app.plugin_page_.focus = app.plugin_page_.firstTile(); app.pluginPageAccept();
        if (app.plugin_jobs_->jobs.size() != 1 || app.plugin_jobs_->jobs[0].game.name != L"Stela" || plugins::wire::text(plugins::wire::field(app.plugin_jobs_->jobs[0].value, "game"), "name") != "Stela") return 23059;
        app.dropPluginCommand(); app.plugin_jobs_->jobs.clear();
        app.plugin_page_.focus = app.plugin_page_.step(0, 1); app.pluginPageAccept();
        if (app.plugin_jobs_->jobs.size() != 1 || !app.plugin_jobs_->jobs[0].game.name.empty()) return 23060;
        app.dropPluginCommand(); app.plugin_jobs_->jobs.clear();
        app.download_art_fetch_ = {}; app.back(); app.public_library_ = library; app.plugin_badges_.known.clear();
    }

    // ---- Its page, from its settings; the plugin asks for a file first.
    if (!app.settingsOpen()) app.openSettings();
    app.openSettingsPage(Page::plugin, "test.translations");
    const int page = find(Id::plugin_open_page);
    if (page < 0 || !capture(L"plugin-settings-page.png")) return 23016;
    press(page);
    if (app.plugin_jobs_->jobs.size() != 1 || plugins::wire::text(app.plugin_jobs_->jobs[0].value, "command") != "list") return 23017;
    auto job = app.plugin_jobs_->jobs[0]; app.plugin_jobs_->jobs.clear();
    const auto answer = [&](const plugins::Job& to, const std::string& body) {
        auto message = std::make_unique<PluginsMessage>(); message->job = to; message->job.epoch = app.plugin_epoch_; message->asked = to.value; message->job.value = {};
        message->snapshot = app.plugins_; message->response = *json::parse(body);
        app.onPlugins(std::move(message));
    };
    const std::string shown = R"({"page":{"title":"NXTranslate","sections":[{"title":"Twoje gry","items":[{"title":"Stela","subtitle":"Tieru · gra 1.0.1","command":"open"},{"title":"Gris","subtitle":"Tieru · gra 1.0.0","command":"open"}]}]}})";
    answer(job, shown);
    if (app.screen_ != ScreenMode::plugin_page || app.plugin_page_.rows.size() < 3) return 23018;
    app.pluginPageCommand("open");
    if (app.plugin_jobs_->jobs.size() != 1) return 23019;
    job = app.plugin_jobs_->jobs[0]; app.plugin_jobs_->jobs.clear();
    std::atomic_bool go{false}, half{false};
    app.plugin_transport_ = {[](const plugins::host_requests::Request&) { return std::pair{200, std::string("{}")}; },
        [&](const plugins::host_requests::Request& one, const std::filesystem::path& file, const std::function<void(uint64_t)>& arrived) {
            std::filesystem::create_directories(file.parent_path());
            arrived(one.size * 42 / 100); half = true;
            while (!go) Sleep(2);
            std::ofstream(file, std::ios::binary) << std::string(static_cast<size_t>(one.size), 'p');
            return true;
        }};
    const std::string asks = R"({"requests":[{"id":"package","url":"https://github.com/a/b/releases/download/feed/x.nxt","file":"package.part","size":100}],"state":{"step":1},"status":"Pobieranie tłumaczenia…"})";
    answer(job, asks);
    if (!pumpFor([&] { return half && app.plugin_page_.status.find(L"42%") != std::wstring::npos; }) || !app.plugin_page_.loading || !app.plugin_command_pending_) return 23020;
    if (!capture(L"plugin-waiting.png")) return 23021;
    go = true;
    if (!pumpFor([&] { return !app.plugin_jobs_->jobs.empty(); })) return 23022;
    job = app.plugin_jobs_->jobs[0]; app.plugin_jobs_->jobs.clear();
    const auto& responses = plugins::wire::field(job.value, "responses");
    if (plugins::wire::text(job.value, "command") != "open" || responses.elements.size() != 1 || !plugins::wire::field(responses.elements[0], "ok").flag ||
        plugins::wire::field(plugins::wire::field(job.value, "state"), "step").numeric != 1 || job.round != 1) return 23023;
    answer(job, shown);
    if (app.plugin_page_.loading || !app.plugin_page_.status.empty() || app.plugin_command_pending_) return 23024;

    // ---- Left meanwhile: what arrives is dropped. A site the manifest does not name is refused.
    app.pluginPageCommand("open"); job = app.plugin_jobs_->jobs[0]; app.plugin_jobs_->jobs.clear();
    go = half = false;
    answer(job, asks);
    if (!pumpFor([&] { return half.load(); })) return 23025;
    app.back(); go = true;
    for (int i = 0; i < 40; ++i) { pumpFor([] { return true; }); Sleep(5); }
    if (std::any_of(app.plugin_jobs_->jobs.begin(), app.plugin_jobs_->jobs.end(), [](const auto& one) { return one.kind == plugins::Job::Kind::command; }) || app.plugin_command_pending_) return 23026;
    app.plugin_jobs_->jobs.clear(); app.notifications_.clear();
    app.pluginAction({"test.translations", plugin.manifest.contributions[1]}, {});
    if (app.plugin_jobs_->jobs.empty()) return 23027;
    job = app.plugin_jobs_->jobs.back(); app.plugin_jobs_->jobs.clear();
    answer(job, R"({"requests":[{"id":"x","url":"https://example.com/x"}]})");
    if (app.plugin_command_pending_ || app.notifications_.empty() || app.notifications_.back().kind != NotificationKind::error) return 23028;

    // ---- A mod's outcome is told in the player's words.
    app.notifications_.clear();
    {
        auto message = std::make_unique<PluginsMessage>(); message->job = job; message->job.generation = app.plugin_command_generation_; message->job.epoch = app.plugin_epoch_;
        message->snapshot = app.plugins_; message->response = *json::parse(R"({"mod":{"action":"install"}})"); message->mod = plugins::Result::ModOutcome::playing;
        app.onPlugins(std::move(message));
    }
    if (app.notifications_.size() != 1 || app.notifications_[0].subtitle != tr(L"Zamknij emulator przed zmianą modów.")) return 23029;
    return 0;
}
