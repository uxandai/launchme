// The Stores' "Switch" tab, macOS only: the games nxnative (https://github.com/seedds/nxnative, MIT) turns
// from the player's own copy into Mac applications. The list says how each one does; a game's page, the
// installer, the queue and what is installed are Recompy's (recomps.cpp), with what differs said here.
// Building is src/library/nxnative_build.cpp. The tab links no games and no keys, only what is known of them.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"

using namespace recomps_ui;
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;

namespace {
plugin_ui::Row heading(std::wstring title, std::wstring meta = {}) {
    plugin_ui::Row row{std::move(title), {}, {}, {}, true};
    row.meta = std::move(meta);
    return row;
}
std::wstring joined(std::initializer_list<std::wstring> parts) {
    std::wstring out;
    for (const auto& part : parts) if (!part.empty()) out += (out.empty() ? L"" : L"  ·  ") + part;
    return out;
}
std::wstring stateName(const std::string& id) {
    static const std::pair<const char*, const wchar_t*> names[]{{"works", trKey(L"Działa na Macu")}, {"partial", trKey(L"Działa częściowo")}, {"listed", trKey(L"Jeszcze niesprawdzona")}, {"broken", trKey(L"Na razie nie działa")}};
    for (const auto& [key, name] : names) if (id == key) return tr(name);
    return {};
}
std::wstring needName(nxnative::Need::Kind kind) {
    switch (kind) {
    case nxnative::Need::Kind::chip: return tr(L"Mac z procesorem Apple Silicon");
    case nxnative::Need::Kind::system: return tr(L"macOS 26.6 lub nowszy");
    case nxnative::Need::Kind::xcode: return tr(L"Xcode 27 lub nowszy");
    case nxnative::Need::Kind::brew: return L"Homebrew";
    }
    return {};
}
std::wstring needNote(const nxnative::Need& need) {
    switch (need.kind) {
    case nxnative::Need::Kind::chip: return tr(L"Na Macu z procesorem Intela te gry nie ruszą.");
    case nxnative::Need::Kind::system: return std::wstring(tr(L"Masz macOS")) + L" " + wideLenient(need.found);
    case nxnative::Need::Kind::xcode: return need.found.empty() ? std::wstring(tr(L"Darmowy, z App Store. Tłumaczy grafikę gry na Metal.")) : std::wstring(tr(L"Masz Xcode")) + L" " + wideLenient(need.found);
    case nxnative::Need::Kind::brew: return tr(L"Launcher doinstaluje przez niego brakujące narzędzia.");
    }
    return {};
}
}

bool Launcher::switchGame(const std::string& id) { return id.size() == 19 && id.starts_with("nx-0"); }

// The list, what this Mac has for a build and the games already built on it.
void Launcher::switchLoad(bool refresh) {
    auto& nx = recomps_.nx;
    if (nx.loading) return;
    if (!refresh && nx.catalog && GetTickCount64() - nx.loaded_at < static_cast<uint64_t>(recomp::refresh_seconds) * 1000) return;
    nx.loading = true; nx.manual = refresh;
    struct Loaded { std::shared_ptr<const recomp::Catalog> catalog; bool failed = false; nxnative::Machine machine; std::vector<nxnative::Found> found; bool art_stale = false; };
    if (!runOnWorker([folder = userConfigDirectory() / L"recomps", refresh, fetch = recomp_download_, machine = switch_machine_] {
            Loaded out;
            auto list = recomp::loadCatalog(folder, static_cast<int64_t>(unix_time::now()), refresh ? recomp::manual_refresh_seconds : recomp::refresh_seconds, fetch, nxnative::listSource());
            if (list.catalog) nxnative::applyArt(*list.catalog, nxnative::keptArt(folder, static_cast<int64_t>(unix_time::now()), out.art_stale));
            if (list.catalog) out.catalog = std::make_shared<const recomp::Catalog>(std::move(*list.catalog));
            out.failed = list.failed;
            out.machine = machine ? machine() : nxnative::inspect();
            if (!machine) out.found = nxnative::findApps(nxnative::usualFolders());
            return out;
        }, [](Launcher& app, std::optional<Loaded> result) {
            auto& r = app.recomps_;
            auto& nx = r.nx;
            nx.loading = false;
            nx.failed = !result || result->failed;
            nx.loaded_at = GetTickCount64();
            bool art = false;
            if (result) {
                art = result->art_stale && result->catalog;
                if (result->catalog) nx.catalog = std::move(result->catalog);
                nx.machine = std::move(result->machine);
                app.switchFound(result->found);
            }
            r.picture_failed.clear();
            if (nx.failed && nx.manual && nx.catalog) app.showNotification(NotificationKind::error, L"Switch", tr(L"Nie udało się odświeżyć katalogu. Pokazuję ostatnią kopię."));
            nx.manual = false;
            app.storeHubRefresh();
            if (app.recompOpen()) app.composeRecomp();
            if (art) app.switchArt();
            app.switchScan();
        })) nx.loading = false;
}

// The pictures' list is large and comes after the page is up; what is on screen changes in place.
void Launcher::switchArt() {
    auto& nx = recomps_.nx;
    if (nx.art_loading || !nx.catalog) return;
    nx.art_loading = true;
    if (!runOnWorker([folder = userConfigDirectory() / L"recomps", list = nx.catalog, fetch = recomp_download_] {
            const auto art = nxnative::fetchArt(folder, *list, static_cast<int64_t>(unix_time::now()), fetch);
            if (art.empty()) return std::shared_ptr<const recomp::Catalog>{};
            auto dressed = std::make_shared<recomp::Catalog>(*list);
            nxnative::applyArt(*dressed, art);
            return std::shared_ptr<const recomp::Catalog>(std::move(dressed));
        }, [](Launcher& app, std::optional<std::shared_ptr<const recomp::Catalog>> result) {
            auto& nx = app.recomps_.nx;
            nx.art_loading = false;
            if (!result || !*result) return;
            nx.catalog = std::move(*result);
            app.storeHubRefresh();
            if (app.recompOpen()) { app.composeRecomp(); app.requestRecompArt(); }
        })) nx.art_loading = false;
}

// Which of the games the player already has, by the names and tickets in the folder they pointed at.
void Launcher::switchScan() {
    auto& nx = recomps_.nx;
    const auto folder = recompState().switch_folder;
    if (nx.scanning || folder.empty()) return;
    nx.scanning = true;
    if (!runOnWorker([folder, alive = alive_] { return nxnative::scan(folder, [alive] { return !alive->load(); }); },
                     [folder](Launcher& app, std::optional<std::map<std::string, nxnative::Owned>> found) {
            auto& nx = app.recomps_.nx;
            nx.scanning = false;
            if (folder != app.recompState().switch_folder) { app.switchScan(); return; } // Another one was picked meanwhile.
            nx.scanned = true;
            nx.owned = found ? std::move(*found) : std::map<std::string, nxnative::Owned>{};
            app.storeHubRefresh();
            if (app.recompOpen()) app.composeRecomp();
        })) nx.scanning = false;
}
void Launcher::switchFolder() {
    file_browser::Request request;
    request.mode = file_browser::Mode::folder;
    request.title = tr(L"Wskaż folder ze swoimi grami");
    request.initial = recompState().switch_folder;
    openFileBrowser(std::move(request), [this](const std::filesystem::path& folder) {
        if (folder.empty()) return;
        recompState().switch_folder = folder;
        recomp::saveState(recompState(), userConfigDirectory() / L"recomps");
        recomps_.nx.scanned = false;
        switchScan();
        storeHubRefresh();
    });
}

// Applications made by NX Play or by hand play from here too; one that is gone leaves the list.
void Launcher::switchFound(const std::vector<nxnative::Found>& found) {
    auto& state = recompState();
    bool changed = std::erase_if(state.games, [](const auto& game) { std::error_code ec; return game.foreign && !std::filesystem::exists(game.program, ec); }) > 0;
    for (const auto& one : found) {
        auto game = nxnative::installedOf(one);
        auto* known = state.find(game.id);
        if (known && (!known->foreign || known->program == game.program)) continue;
        if (known) { game.library = known->library; *known = std::move(game); } else state.games.push_back(std::move(game));
        changed = true;
    }
    if (changed) recomp::saveState(state, userConfigDirectory() / L"recomps");
}

plugin_ui::Page Launcher::switchPage() {
    auto& nx = recomps_.nx;
    plugin_ui::Page page;
    page.plugin = store_hub::switch_id;
    page.title = L"Switch";
    page.tiled = true; // Wide tiles: the shop's own banners.
    page.refresh_command = "refresh";
    page.loading = nx.loading;
    plugin_ui::Row search;
    search.input = true; search.command = "search"; search.extent = 0.001f;
    search.title = tr(L"Szukaj gry…");
    page.rows.push_back(std::move(search));
    page.query = nx.filter.query;
    page.search_open = !page.query.empty();

    const auto system = recomp::hostSystem();
    const auto& state = recompState();
    std::set<std::string> mine;
    for (const auto& game : state.games) if (switchGame(game.id)) mine.insert(game.id);
    const auto tile = [&](const std::string& id) {
        const auto app = recompApp(id); // With its icon once it is built.
        plugin_ui::Row row;
        row.tile = true; row.id = id; row.command = "recomp";
        if (!app) return row;
        row.title = app->title();
        row.subtitle = joined({app->origin == "switch2" ? L"Switch 2" : L"Switch", stateName(app->genre)});
        row.image = app->hero.empty() ? app->cover : app->hero;
        row.tone = consoleTone(app->origin);
        recompTile(row, state.find(id), &*app);
        if (!state.find(id) && !row.busy) if (const auto owned = nx.owned.find(id); owned != nx.owned.end() && !owned->second.base.empty()) { row.badge = tr(L"Masz tę grę"); row.badge_strong = true; }
        return row;
    };
    const bool narrowed = nx.catalog && (nx.filter.active() > 0 || !nx.filter.query.empty());
    if (!narrowed && !mine.empty()) {
        page.rows.push_back(heading(tr(L"Zainstalowane"), std::to_wstring(mine.size())));
        for (const auto& game : state.games) if (switchGame(game.id)) page.rows.push_back(tile(game.id));
    }
    if (!nx.catalog) {
        page.rows.push_back(heading(nx.loading || !nx.failed ? tr(L"Ładowanie katalogu…") : tr(L"Nie udało się pobrać katalogu. Sprawdź połączenie i odśwież.")));
        page.focus = page.next(1);
        return page;
    }

    const auto& catalog = *nx.catalog;
    if (!narrowed) {
        std::wstring missing;
        if (nx.machine.known) for (const auto& need : nxnative::needs(nx.machine)) if (!need.met) missing += (missing.empty() ? L"" : L", ") + needName(need.kind);
        plugin_ui::Row about{tr(L"Twoje gry ze Switcha jako aplikacje na Maca"),
                             missing.empty() ? std::wstring(tr(L"Twoja kopia gry jako aplikacja, bez emulatora.")) :
                                               std::wstring(tr(L"Listę możesz przeglądać już teraz. Do budowania brakuje:")) + L" " + missing + L".", {}, {}};
        about.command = "switch-credit";
        page.rows.push_back(std::move(about));
        std::vector<const recomp::App*> owned;
        for (const auto& app : catalog.apps) if (const auto found = nx.owned.find(app.id); found != nx.owned.end() && !found->second.base.empty() && !mine.contains(app.id)) owned.push_back(&app);
        const auto& folder = state.switch_folder;
        plugin_ui::Row check{folder.empty() ? tr(L"Sprawdź, które gry już masz") : tr(L"Twój folder z grami"),
                             folder.empty() ? std::wstring(tr(L"Wskaż folder ze swoimi zrzutami. Pliki pozostają bez zmian.")) :
                                              joined({folder.wstring(), nx.scanning ? std::wstring(tr(L"Sprawdzam…")) : std::wstring(tr(L"Gry z listy: ")) + std::to_wstring(owned.size())}), {}, {}};
        check.command = "switch-folder";
        page.rows.push_back(std::move(check));
        if (!owned.empty()) {
            page.rows.push_back(heading(tr(L"Masz w swoim folderze"), std::to_wstring(owned.size())));
            for (const auto* app : owned) page.rows.push_back(tile(app->id));
        }
    }
    const auto entries = recomp::select(catalog, nx.filter, system, mine);
    if (narrowed) {
        page.rows.push_back(heading(tr(L"Wyniki"), std::to_wstring(entries.size())));
        for (const auto& entry : entries) page.rows.push_back(tile(catalog.apps[entry.app].id));
    } else for (const char* group : {"works", "partial", "listed", "broken"}) {
        std::vector<const recomp::App*> apps;
        for (const auto& entry : entries) if (catalog.apps[entry.app].genre == group) apps.push_back(&catalog.apps[entry.app]);
        if (apps.empty()) continue;
        page.rows.push_back(heading(stateName(group), std::to_wstring(apps.size())));
        for (const auto* app : apps) page.rows.push_back(tile(app->id));
    }
    if (entries.empty()) {
        plugin_ui::Row none{tr(L"Nic nie pasuje. Zmień filtry albo wpisz inny tytuł."), {}, {}, {}};
        none.enabled = false;
        page.rows.push_back(std::move(none));
    }

    const auto item = [](std::wstring title, std::string command, bool checked) { plugin_ui::FilterItem one; one.title = std::move(title); one.command = std::move(command); one.checked = checked; return one; };
    plugin_ui::FilterGroup origins{tr(L"Konsola"), {item(tr(L"Wszystkie"), "origin-", nx.filter.origin.empty()), item(L"Switch", "origin-switch", nx.filter.origin == "switch"), item(L"Switch 2", "origin-switch2", nx.filter.origin == "switch2")}};
    plugin_ui::FilterGroup states{tr(L"Stan"), {item(tr(L"Wszystkie"), "genre-", nx.filter.genre.empty())}};
    for (const char* id : {"works", "partial", "listed", "broken"}) states.items.push_back(item(stateName(id), std::string("genre-") + id, nx.filter.genre == id));
    using recomp::Sort;
    plugin_ui::FilterGroup order{tr(L"Kolejność i widok"), {item(tr(L"Najlepiej działające"), "sort-popular", nx.filter.sort == Sort::popular), item(tr(L"Ostatnio aktualizowane"), "sort-updated", nx.filter.sort == Sort::updated),
        item(tr(L"Alfabetycznie"), "sort-name", nx.filter.sort == Sort::name), item(tr(L"Tylko zainstalowane"), "installed", nx.filter.installed), item(tr(L"Wyczyść filtry"), "clear", false)}};
    page.filter_label = tr(L"Filtry");
    page.filter_count = nx.filter.active();
    page.filter_groups = {std::move(origins), std::move(states), std::move(order)};
    page.focus = page.firstTile();
    return page;
}

// A game's page: how it does and with which update, its open problems, and what can be done with it now.
void Launcher::switchGamePage(const recomp::App& app, const recomp::Installed* installed, bool working, bool waiting) {
    auto& r = recomps_;
    auto& ui = r.ui;
    const auto last = r.last.find(app.id);
    const auto button = [&](Act act, std::wstring label, bool primary = false, bool danger = false, bool enabled = true) { ui.buttons.push_back({act, std::move(label), primary, danger, enabled}); };
    const std::wstring console = app.origin == "switch2" ? L"Nintendo Switch 2" : L"Nintendo Switch";
    ui.eyebrow = joined({console, wideLenient(app.released.substr(0, 4)), app.genres});
    ui.subtitle = app.version.empty() ? std::wstring{} : std::wstring(tr(L"Zalecana aktualizacja:")) + L" " + wideLenient(app.version);
    if (installed && installed->ready) ui.badges.push_back(tr(L"Zainstalowane"));
    ui.badges.push_back(tr(L"Natywna · Apple Silicon"));
    if (!app.genre.empty()) ui.badges.push_back(stateName(app.genre));
    if (app.genre == "works") ui.description = tr(L"Ktoś już w nią grał na Macu lub iPhonie. Do zbudowania potrzebna jest Twoja własna kopia gry.");
    else if (app.genre == "partial") ui.description = tr(L"Uruchamia się, ale nie wszystko w niej działa. Zanim zbudujesz, zajrzyj do zgłoszonych problemów.");
    else if (app.genre == "listed") ui.description = tr(L"Nikt jeszcze nie potwierdził, że działa. Budowa może się udać, a gra nie ruszyć.");
    else if (app.genre == "broken") ui.description = tr(L"Według zgłoszeń ta gra jeszcze się nie uruchamia.");
    if (!app.description.empty()) ui.description += L"\n" + app.description;
    const auto fact = [&](const wchar_t* name, std::wstring value) { if (!value.empty()) ui.facts.emplace_back(name, std::move(value)); };
    if (const auto owned = r.nx.owned.find(app.id); !installed && owned != r.nx.owned.end() && !owned->second.base.empty()) {
        const auto wanted = nxnative::recommended(app.version);
        fact(tr(L"W Twoim folderze"), wanted > 0 && owned->second.version != wanted ? std::wstring(tr(L"Jest, brakuje zalecanej aktualizacji")) : std::wstring(tr(L"Jest")));
    }
    fact(tr(L"Wydawca"), app.publisher);
    if (installed && !installed->version.empty()) fact(tr(L"Twoja wersja"), wideLenient(installed->version));
    const bool rate = !app.needs.empty() && std::all_of(app.needs.begin(), app.needs.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
    fact(tr(L"Płynność"), rate ? app.needs + L" FPS" : app.needs);
    fact(tr(L"Ostatnia zmiana profilu"), wideLenient(app.updated.substr(0, 10)));
    fact(tr(L"Identyfikator"), wideLenient(app.id.substr(3)));

    if (r.confirm && installed) {
        ui.status = tr(L"Odinstalować tę grę? Zbudowana aplikacja zniknie z dysku. Zapisy oraz Twoje pliki gry zostaną na swoim miejscu.");
        button(Act::back, tr(L"Anuluj")); button(Act::uninstall_yes, tr(L"Odinstaluj"), false, true);
    } else if (working) {
        const auto& progress = r.job->progress;
        ui.status = joined({switchPhase(progress.phase), progress.text});
        ui.progress = progress.total ? static_cast<float>(static_cast<double>(progress.done) / static_cast<double>(progress.total)) : -2;
        button(Act::setup, tr(L"Pokaż budowę"), true); button(Act::cancel, tr(L"Przerwij"));
    } else if (waiting) {
        ui.status = tr(L"Czeka, aż skończy się poprzednia instalacja.");
        button(Act::cancel, tr(L"Usuń z kolejki"));
    } else if (installed) {
        button(Act::play, tr(L"Graj"), true);
        button(Act::settings, tr(L"Ustawienia gry"));
        if (!installed->foreign) button(Act::setup, tr(L"Zbuduj ponownie"));
        button(Act::folder, tr(L"Otwórz folder"));
        button(Act::page, tr(L"Strona projektu"));
        if (!installed->foreign) button(Act::uninstall, tr(L"Odinstaluj"), false, true);
        else ui.status = tr(L"Tę aplikację zbudował inny program. Launcher ją uruchamia, ale nie zmienia.");
    } else {
        button(Act::install, tr(L"Zbuduj z własnej kopii"), true);
        button(Act::page, tr(L"Strona projektu"));
        if (r.nx.machine.known && !nxnative::able(r.nx.machine)) ui.status = tr(L"Ten Mac nie spełnia jeszcze wymagań nxnative.") + std::wstring(L" ") + tr(L"Kreator pokaże, czego brakuje.");
    }
    if (last != r.last.end() && !working && !r.confirm && last->second.error != recomp::Error::none && last->second.error != recomp::Error::cancelled) {
        ui.status = tr(L"Ostatnia budowa nie powiodła się."); ui.failed = true;
        if (!last->second.detail.empty()) ui.status += L"\n" + last->second.detail;
    }
    if (r.confirm) return;
    if (!app.steps.empty()) {
        Row title; title.heading = true; title.title = tr(L"Uwagi graczy"); ui.rows.push_back(std::move(title));
        for (const auto& note : app.steps) ui.rows.push_back({Act::none, 0, note, {}, {}, Mark::none, false});
    }
    if (!app.issues.empty()) {
        Row title; title.heading = true; title.title = tr(L"Zgłoszone problemy"); ui.rows.push_back(std::move(title));
        for (size_t i = 0; i < app.issues.size(); ++i) ui.rows.push_back({Act::issue, static_cast<int>(i), app.issues[i].first, {}, {}, Mark::none, false});
    }
}

// What this Mac lacks, first among the installer's rows.
void Launcher::switchNeeds() {
    auto& r = recomps_;
    const auto needs = nxnative::needs(r.nx.machine);
    if (!r.nx.machine.known || nxnative::able(r.nx.machine)) return;
    Row title; title.heading = true; title.title = tr(L"Czego brakuje temu Macowi"); r.ui.rows.push_back(std::move(title));
    for (size_t i = 0; i < needs.size(); ++i) if (!needs[i].met) r.ui.rows.push_back({Act::need, static_cast<int>(i), needName(needs[i].kind), needNote(needs[i]), {}, Mark::bad, false});
    Row files; files.heading = true; files.title = tr(L"Twoje pliki"); r.ui.rows.push_back(std::move(files));
}

std::pair<std::wstring, std::wstring> Launcher::switchInput(const std::string& id, const recomp::App& app) {
    if (id == "keys") return {tr(L"Klucze Twojej konsoli"), tr(L"Plik prod.keys zgrany z własnego Switcha")};
    if (id == "update") return {tr(L"Aktualizacja gry"), app.version.empty() ? std::wstring{} : std::wstring(tr(L"Zalecana:")) + L" " + wideLenient(app.version)};
    if (id == "dlc") return {tr(L"Dodatki (DLC)"), {}};
    return {tr(L"Twoja kopia gry"), app.origin == "switch2" ? tr(L"Zrzut własnej gry: plik .nup albo rozpakowany folder") : tr(L"Zrzut własnej karty lub zakupu z eShopu")};
}
std::pair<std::wstring, std::wstring> Launcher::switchOption(const std::string& id) {
    if (id == "fast") return {tr(L"Szybsza budowa"), tr(L"Za to pierwsze uruchomienie gry potrwa dłużej.")};
    return {tr(L"Zachowaj pliki robocze"), tr(L"Kolejna budowa pójdzie szybciej, ale zajmą dużo miejsca.")};
}
std::wstring Launcher::switchPhase(recomp::Phase phase) {
    switch (phase) {
    case recomp::Phase::files: return tr(L"Narzędzia");
    case recomp::Phase::prepare: return tr(L"Budowanie gry");
    case recomp::Phase::finish: return tr(L"Kończenie");
    default: return tr(L"Pobieranie nxnative");
    }
}

// The prompts such a game draws itself, in the launcher's language: one line each, in nxnative's order
// (docs/frontends.md there): leaving with a held Home, and waiting for more controllers.
std::vector<std::pair<std::wstring, std::wstring>> Launcher::switchTexts(const std::wstring& name) {
    const auto lines = [](std::initializer_list<std::wstring> parts) { std::wstring out; for (const auto& part : parts) out += (out.empty() ? L"" : L"\n") + part; return out; };
    return {{L"DM_HOME_QUIT_TEXT", lines({tr(L"Przytrzymaj, aby wyjść"), std::wstring(tr(L"Zakończyć grę?")) + L" " + name, tr(L"Niezapisane postępy przepadną."), tr(L"Zakończ"), tr(L"Anuluj")})},
            {L"DM_CTRL_PROMPT_TEXT", lines({std::wstring(tr(L"Liczba graczy:")) + L" {min}", tr(L"Naciśnij przycisk na każdym padzie, aby dołączyć."), std::wstring(tr(L"Dołączyło:")) + L" {joined} / {min}", tr(L"Gotowe"), tr(L"Anuluj")})}};
}

// ---- A built game's settings, on a card for the pad ---------------------------------------------
// The same list and the same saved choices as nxnative's own window: what one changes the other shows.

std::filesystem::path Launcher::switchBundle(const std::string& id) {
    const auto* game = recompState().find(id);
    return game && !game->files.empty() ? game->folder / wideLenient(game->files.front()) : std::filesystem::path{};
}
void Launcher::switchSettingsOpen() {
    auto& r = recomps_;
    const auto bundle = switchBundle(r.ui.id);
    if (bundle.empty()) return;
    if (!runOnWorker([bundle] { return nxnative::loadSettings(bundle); }, [bundle, id = r.ui.id](Launcher& app, std::optional<std::vector<nxnative::Setting>> settings) {
            auto& r = app.recomps_;
            if (!r.ui.open || r.ui.id != id || r.ui.stage != Stage::game) return;
            if (settings && !settings->empty()) { r.nx.settings = std::move(*settings); r.nx.settings_changed = false; app.recompStage(Stage::settings); return; }
            // An older build without a list: its own window, which comes up when the application is opened by itself.
            if (app.execute_(app.hwnd_, GameAction{bundle.wstring(), {}, {}, ActionKind::open_client}) <= 32) app.showNotification(NotificationKind::error, r.ui.title, tr(L"Nie udało się otworzyć gry"));
        })) return;
}
void Launcher::switchSettingsRows() {
    auto& nx = recomps_.nx;
    auto& rows = recomps_.ui.rows;
    static const std::pair<const char*, const wchar_t*> sections[]{{"Game", trKey(L"Gra")}, {"Controls", trKey(L"Sterowanie")}, {"Performance", trKey(L"Wydajność")}};
    std::vector<std::string> order;
    for (const auto& one : nx.settings) if (std::find(order.begin(), order.end(), one.section) == order.end()) order.push_back(one.section);
    for (const auto& section : order) {
        Row title; title.heading = true;
        const auto known = std::find_if(std::begin(sections), std::end(sections), [&](const auto& item) { return section == item.first; });
        title.title = known == std::end(sections) ? wideLenient(section) : std::wstring(tr(known->second));
        rows.push_back(std::move(title));
        for (size_t i = 0; i < nx.settings.size(); ++i) { // Names and notes are nxnative's own.
            const auto& one = nx.settings[i];
            if (one.section != section || !nxnative::visible(nx.settings, one)) continue;
            Row row{Act::setting, static_cast<int>(i), one.label, one.note, {}, Mark::none, false};
            if (one.kind == nxnative::Setting::Kind::toggle) row.mark = one.on() ? Mark::on : Mark::off;
            else row.chips.push_back(one.shown());
            rows.push_back(std::move(row));
        }
    }
}
void Launcher::switchSettingsMove(int index, int direction) {
    auto& nx = recomps_.nx;
    if (index < 0 || index >= static_cast<int>(nx.settings.size())) return;
    auto& one = nx.settings[static_cast<size_t>(index)];
    const auto before = one.value;
    one.move(direction);
    if (one.value == before) { navigationBoundary(); return; }
    nx.settings_changed = true;
    composeRecomp();
}
void Launcher::switchSettingsSave() {
    auto& nx = recomps_.nx;
    if (!std::exchange(nx.settings_changed, false)) return;
    const auto bundle = switchBundle(recomps_.ui.id);
    if (bundle.empty()) return;
    runOnWorker([bundle, settings = nx.settings] { return nxnative::saveSettings(bundle, settings); }, [](Launcher& app, std::optional<bool> good) {
        if (!good || !*good) app.showNotification(NotificationKind::error, tr(L"Ustawienia gry"), tr(L"Nie udało się zapisać ustawień."));
    });
}
