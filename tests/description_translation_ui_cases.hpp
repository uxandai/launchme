// Included after LauncherUiTest: Tłumacz opisy gier (src/app/description_translation.cpp). Media i dane's rows,
// a description translated once (in memory, then from the disk cache), one already in the language never sent,
// Edytuj metadane's text translated unless already in the language, the games around the focus translated ahead
// (the one on screen first), the chosen language, a failure stopping the rest, and the settings round trip.
// DeepL's transport and key are injected: nothing reaches DeepL.
int LauncherUiTest::descriptionTranslation(HWND window) {
    Launcher app;
    app.hwnd_ = window;
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 9650;
    app.settings_ = AppSettings{};
    app.metadata_loaded_ = true; // No metadata_overrides.json of a real profile.

    int calls = 0;
    uint32_t status = 200;
    std::string last_body;
    auto& state = app.description_translation_;
    state.key = [] { return std::wstring(L"test-key:fx"); };
    state.post = [&](const std::wstring& url, const std::wstring& headers, const std::string& body) {
        ++calls; last_body = body;
        HttpResponse response; response.status = status;
        if (url != L"https://api-free.deepl.com/v2/translate" || headers.find(L"DeepL-Auth-Key test-key:fx") == std::wstring::npos) { response.status = 500; return response; }
        const std::string answer = R"({"translations":[{"detected_source_language":"EN","text":"Przemierzaj rozległą krainę."}]})";
        if (status == 200) response.body.assign(answer.begin(), answer.end());
        return response;
    };
    const std::wstring english = L"Explore a vast and dangerous land to help Link regain his memories following a 100-year slumber in this "
                                 L"critically-acclaimed open-air adventure. The kingdom is yours to explore.";
    const std::wstring polish = L"Przemierzaj rozległą i niebezpieczną krainę, aby pomóc Linkowi odzyskać wspomnienia po stuletnim śnie. "
                                L"Królestwo jest twoje i możesz wspinać się na wieże oraz góry.";
    const auto game = [&](const char* id, const std::wstring& description) {
        Game item; item.kind = GameKind::store; item.source = GameSource::custom; item.source_id = id; item.name = L"Zelda"; item.installed = true;
        GameDetails details; details.description = description;
        app.emulation_metadata_[gameKey(item)] = details;
        return item;
    };
    const auto first = game("translate-a", english), second = game("translate-b", english), native = game("translate-c", polish);
    const auto shown = [&](const Game& item) { app.desktop_details_key_.clear(); bool loading = false; return app.desktopDetails(item, loading).description; };

    // Off by default: the source's text, nothing asked.
    if (shown(first) != english || calls) return 9651;

    // Media i dane: the switch, then the language under it once it is on.
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::media));
    app.buildSettingsRows();
    using settings_ui::Id;
    const auto rowOf = [&](Id id) -> int {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i) if (app.settings_rows_[i].id == id) return static_cast<int>(i);
        return -1;
    };
    if (rowOf(Id::translate_descriptions) < 0 || rowOf(Id::translate_language) >= 0) return 9652;
    app.settings_state_.options = true;
    app.settings_state_.selected[app.settings_state_.category] = rowOf(Id::translate_descriptions);
    app.settingsActivate();
    if (!app.settings_.translate_descriptions || rowOf(Id::translate_language) < 0) return 9653;
    if (app.settings_rows_[static_cast<size_t>(rowOf(Id::translate_language))].choices.size() != 1 + description_translation::all.size()) return 9654;
    {
        wchar_t folder[32768]{};
        if (GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, static_cast<DWORD>(std::size(folder)))) {
            app.settings_state_.selected[app.settings_state_.category] = rowOf(Id::translate_language);
            if (!app.renderer_.captureForTest(std::filesystem::path(folder) / L"settings-description-translation.png", [&] { app.paint(); })) return 9669;
        }
    }

    // Translated once: the next look, another copy of the same text and the next start (the disk) send nothing.
    i18n::setLanguage(i18n::Language::pl);
    if (shown(first) != L"Przemierzaj rozległą krainę." || calls != 1 || last_body.find(R"("target_lang":"PL")") == std::string::npos) return 9655;
    if (shown(first) != L"Przemierzaj rozległą krainę." || shown(second) != L"Przemierzaj rozległą krainę." || calls != 1) return 9656;
    app.descriptionTranslationReset();
    if (shown(first) != L"Przemierzaj rozległą krainę." || calls != 1) return 9657;
    // The disk hit for the visible game bypasses another translation in flight, or a paused service.
    for (const bool stopped : {false, true}) {
        app.descriptionTranslationReset();
        state.busy = !stopped;
        state.stopped = stopped;
        app.runtime_started_ = true;
        const auto initial = shown(first);
        const auto until = GetTickCount64() + 3000;
        while (app.translatedDescription(english) == english && GetTickCount64() < until) {
            MSG msg{};
            while (PeekMessageW(&msg, window, remote_message, remote_message, PM_REMOVE))
                app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(msg.lParam)));
            Sleep(1);
        }
        app.runtime_started_ = false;
        if (initial != english || shown(first) != L"Przemierzaj rozległą krainę." || calls != 1 ||
            state.busy != !stopped || !state.waiting.empty()) return 10930;
    }
    state.stopped = false;
    Game steam{10931, L"Meadow"};
    app.emulation_metadata_[gameKey(steam)].description = english;
    if (app.preview_.find(steam) || app.gameSummary(steam) != L"Przemierzaj rozległą krainę.") return 10931;
    // Already Polish: shown as it is, never sent. Krótki opis takes the translation too.
    if (shown(native) != polish || calls != 1) return 9658;
    if (app.gameSummary(first) != L"Przemierzaj rozległą krainę.") return 9659;
    // Edytuj metadane's description ("Znajdź" keeps a store's English): translated; one typed in Polish stays.
    {
        const auto found = game("translate-d", english + L" Own.");
        metadata::Override value; value.description = L"Discover both sides of handcrafted stages in this crafted world, a platformer for the whole family to enjoy.";
        app.metadata_overrides_.set(gameKey(found), value);
        if (shown(found) != L"Przemierzaj rozległą krainę." || calls != 2 || app.gameSummary(found) != L"Przemierzaj rozległą krainę.") return 9660;
        value.description = polish + L" Moje słowa.";
        app.metadata_overrides_.set(gameKey(found), value);
        if (shown(found) != value.description || calls != 2) return 9670;
    }
    // Ahead of time: the focused game, then its neighbours, one per look; what is on screen jumps the queue.
    {
        app.screen_ = ScreenMode::shelves;
        const auto text = [&](const wchar_t* marker) { return english + L" " + marker + L" marker words for this one."; };
        const auto left = game("translate-l", text(L"Left")), focus = game("translate-f", text(L"Focus")), right = game("translate-r", text(L"Right"));
        app.cards_.clear();
        for (const auto& item : {left, focus, right}) { GameCard card; card.game = item; app.cards_.push_back(card); }
        app.selected_ = 1;
        const auto look = [&] { state.prefetch_at = {}; app.prefetchDescriptionTranslations(); };
        const int before = calls;
        look(); if (calls != before + 1 || last_body.find("Focus") == std::string::npos) return 9671;
        look(); if (calls != before + 2 || last_body.find("Right") == std::string::npos) return 9672;
        look(); if (calls != before + 3 || last_body.find("Left") == std::string::npos) return 9673;
        look(); if (calls != before + 3) return 9674; // All done: nothing more.
        state.busy = true; // A translation on its way: the queue waits.
        const auto later = text(L"Later"), now = text(L"Now");
        app.queueDescriptionTranslation(later, false); app.queueDescriptionTranslation(now, false);
        app.translatedDescription(now);
        if (state.waiting.size() != 2 || state.waiting.front().second != now) return 9675;
        app.descriptionTranslationReset();
        state.busy = false; // Reset keeps `busy` (a real text would finish on the worker); nothing is there here.
        calls = 1; // The steps below count from the first translation.
    }
    // Another language: asked again, in that language.
    app.settings_.translate_language = "de"; app.descriptionTranslationReset();
    if (app.descriptionLanguage() != description_translation::Language::de) return 9661;
    shown(first);
    if (calls != 2 || last_body.find(R"("target_lang":"DE")") == std::string::npos) return 9662;
    // A failure (the month's limit): the original stays, nothing more is asked in this run.
    app.settings_.translate_language = "fr"; app.descriptionTranslationReset();
    status = 456;
    if (shown(first) != english || calls != 3 || !app.description_translation_.stopped) return 9663;
    if (shown(game("translate-e", english + L" More.")) != english + L" More." || calls != 3) return 9664;
    // Who translates: DeepL, or the assistant's model once she is on and allowed to.
    if (app.descriptionsByModel()) return 9665;
    app.settings_.companion = true; app.settings_.companion_translates = true;
    if (!app.descriptionsByModel() || app.descriptionTranslationNote().find(L"asystentki") == std::wstring::npos) return 9666;
    // The settings round trip.
    const auto parsed = parseAppSettings("translate_descriptions=1\ntranslate_language=pt-BR\ncompanion_translates=1\n");
    if (!parsed.translate_descriptions || parsed.translate_language != "pt-BR" || !parsed.companion_translates) return 9667;
    if (!parseAppSettings("translate_language=xx\n").translate_language.empty()) return 9668;
    std::error_code ec;
    std::filesystem::remove_all(userConfigDirectory() / L"translations", ec);
    return 0;
}
