// Included after LauncherUiTest: Ustawienia → Pluginy → Katalog pluginów (src/app/plugin_catalogue.cpp): the list, a plugin's
// page, a download with a wrong checksum, the installation that switches the plugin on, an update; and what a plugin asks
// Launchme to fetch (src/app/plugin_requests.cpp): the answer goes back to the same command, leaving the page drops it.
// Captures: plugin-catalogue*.png, plugin-waiting.png.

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

    // ---- Without the network the page says so and offers another try.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::plugins)); app.buildSettingsRows();
    if (app.settings_rows_.size() != 2 || app.settings_rows_[0].page != Page::plugin_catalogue || find(Id::plugin_install) != 1) return 23001;
    press(0);
    if (!app.settings_state_.at(Page::plugin_catalogue) || app.settings_rows_.size() != 1 || app.settings_rows_[0].id != Id::plugin_catalogue_retry || app.settings_rows_[0].locked) return 23002;
    if (!capture(L"plugin-catalogue-offline.png")) return 23003;

    // ---- The list: this language's first, one for others below.
    const std::string sum(64, 'a'), system(plugins::host_architecture);
    const auto entry = [&](const char* id, const char* name, const char* about, const char* languages, int sdk, const char* credits) {
        return std::string(R"({"id":")") + id + R"(","version":"1.2.0","sdk":)" + std::to_string(sdk) + R"(,"name":")" + name + R"(","description":")" + about + R"(","author":"uxandai","license":"GPL-3.0",)" +
            R"("homepage":"https://github.com/uxandai/launchme-plugins","languages":[)" + languages + R"(],"credits":[)" + credits + R"(],"packages":{")" + system +
            R"(":{"url":"https://github.com/uxandai/launchme-plugins/releases/download/packages-1/)" + id + R"(.zip","sha256":")" + sum + R"(","size":245760}}})";
    };
    const auto current = text_encoding::utf8(std::wstring(i18n::localeName())).substr(0, 2);
    const auto list = std::string(R"({"format":1,"plugins":[)") +
        entry("test.translations", "NXTranslate", "Polskie tłumaczenia gier na Switcha, z wydań ich autorów. Instalują się jako mod w emulatorze.", ("\"" + current + "\"").c_str(), 2,
              R"j({"name":"NXTranslate (Tieru)","url":"https://github.com/TieruYT/NXTranslate"})j") + "," +
        entry("test.newer", "Plugin z przyszłości", "Potrzebuje nowszego programu.", "", 99, "") + "," +
        entry("test.other", "Fan translations", "Only for Japanese.", "\"ja\"", 1, "") + "]}";
    app.plugin_catalogue_get_ = [list](const std::wstring& url, size_t) {
        HttpResponse reply;
        if (url == plugins::catalogue::address) { reply.status = 200; reply.body.assign(list.begin(), list.end()); }
        return reply;
    };
    press(0);
    if (!pumpFor([&] { return app.plugin_catalogue_.read; }) || app.settings_rows_.size() != 3 || app.settings_rows_[0].key != "test.translations" || app.settings_rows_[2].key != "test.other" ||
        app.settings_rows_[2].section != tr(L"Dla innych języków")) return 23004;
    if (!capture(L"plugin-catalogue.png")) return 23005;

    // ---- One that needs a newer launchme cannot be installed; the pages open in the browser.
    press(1);
    if (!app.settings_state_.at(Page::plugin_offer) || find(Id::plugin_offer_install) != 0 || !app.settings_rows_[0].locked || app.settings_rows_[0].value != tr(L"Wymaga nowszego Launchme")) return 23006;
    press(0);
    if (!app.plugin_catalogue_.installing.empty()) return 23007;
    app.back(); press(0);
    if (find(Id::plugin_link, "https://github.com/TieruYT/NXTranslate") != 2 || !capture(L"plugin-catalogue-offer.png")) return 23008;
    press(2);
    if (opened.size() != 1 || opened[0] != L"https://github.com/TieruYT/NXTranslate") return 23009;

    // ---- A package that is not the catalogue's is thrown away.
    std::filesystem::path written;
    app.plugin_catalogue_fetch_ = [&](const std::wstring& url, const std::filesystem::path& file, uint64_t size) {
        if (!url.ends_with(L"/test.translations.zip")) return false;
        written = file;
        std::ofstream(file, std::ios::binary) << std::string(static_cast<size_t>(size), 'x');
        return true;
    };
    app.notifications_.clear();
    press(0);
    if (app.plugin_catalogue_.installing != "test.translations" || app.settings_rows_[0].value != tr(L"Pobieranie…")) return 23010;
    if (!pumpFor([&] { return app.plugin_catalogue_.installing.empty(); }) || std::filesystem::exists(written) || app.notifications_.size() != 1 ||
        app.notifications_[0].kind != NotificationKind::error || app.plugins_busy_) return 23011;

    // ---- Installed from here: on at once. An update keeps the switch as the player left it.
    plugins::Plugin plugin;
    plugin.manifest = plugins::parseManifest(R"({"apiVersion":1,"sdk":2,"architecture":")" + system + R"(","id":"test.translations","version":"1.0.0","entry":"fixture)" + std::string(plugins::library_extension) +
        R"(","name":"NXTranslate","network":["github.com"],"contributions":[{"id":"translate","kind":"context","platform":"Switch","title":"Polskie tłumaczenie","command":"open"},{"id":"list","kind":"page","title":"Wszystkie tłumaczenia","command":"list"}]})");
    const auto finish = [&](plugins::Job::Kind kind, bool enabled) {
        auto message = std::make_unique<PluginsMessage>();
        message->job.kind = kind; message->job.plugin = plugin.manifest.id; message->job.epoch = app.plugin_epoch_;
        plugin.enabled = enabled; message->snapshot.plugins = {plugin};
        app.onPlugins(std::move(message));
    };
    app.plugin_catalogue_.installing = app.plugin_catalogue_.switch_on = "test.translations";
    app.plugin_jobs_->jobs.clear(); app.plugins_busy_ = true;
    finish(plugins::Job::Kind::install, false);
    if (!app.plugin_catalogue_.installing.empty() || app.plugin_jobs_->jobs.size() != 1 || app.plugin_jobs_->jobs[0].kind != plugins::Job::Kind::enable || !app.plugin_jobs_->jobs[0].value.flag) return 23012;
    app.plugin_jobs_->jobs.clear();
    finish(plugins::Job::Kind::enable, true);
    if (app.settings_rows_[0].id != Id::plugin_offer_install || app.settings_rows_[0].value != tr(L"Zaktualizuj") || !capture(L"plugin-catalogue-update.png")) return 23013;
    while (app.settings_state_.subpage()) app.back();
    if (app.settings_rows_[0].value.find(L"1") == std::wstring::npos || find(Id::plugin_enabled, "test.translations") != 2 || app.settings_rows_[2].section != tr(L"Zainstalowane")) return 23014;
    if (!capture(L"plugin-settings-list.png")) return 23015;

    // ---- Its page, from its settings; the plugin asks for a file first.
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
