// Recompy: the Stores' third built-in tab. PC ports made by recompiling console games, from
// RecompLauncher's catalogue (by Ripalda / elripalda, credited on the tab and on every game's page).
//   the tab      every game as a poster: installed first, a few featured, then the whole catalogue
//                with filters by console, genre and order, and a search that follows the typing;
//   a game       its page (Modal::recomp): install, play, update, its other ports, remove;
//   the installer takes the player's own disc or cartridge image, dropped on the window or picked,
//                checks that it is this game, then downloads the port and sets it up.
// The work itself is src/library/recomp_install.cpp on a worker; the screen src/ui/recomps_renderer.cpp.
// A finished game goes to Moje gry, so it launches, counts time and shows in the library as any other.
#include "../model/counts.hpp"
#include "launcher.hpp"
#include "../i18n/size_text.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"
#include "../ui/desktop_sheet.hpp"
#include "../ui/glance_view.hpp"

#include <shlobj.h>

using namespace recomps_ui;
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;

namespace {
constexpr size_t picture_limit = 260;
constexpr size_t parallel_pictures = 6;
constexpr size_t featured_limit = 12;

std::filesystem::path recompsFolder() { return userConfigDirectory() / L"recomps"; }
std::filesystem::path defaultRoot() {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path))) return userConfigDirectory() / L"Games" / L"Recomps";
    std::filesystem::path result(path);
    CoTaskMemFree(path);
    return result / L"Games" / L"Recomps";
}
plugin_ui::Row heading(std::wstring title, std::wstring meta = {}) {
    plugin_ui::Row row{std::move(title), {}, {}, {}, true};
    row.meta = std::move(meta);
    return row;
}
std::wstring genreName(const std::string& id) {
    static const std::pair<const char*, const wchar_t*> names[]{{"action", trKey(L"Akcja")}, {"adventure", trKey(L"Przygodowe")}, {"rpg", trKey(L"RPG")}, {"platformer", trKey(L"Platformowe")},
        {"shooter", trKey(L"Strzelanki")}, {"fighting", trKey(L"Bijatyki")}, {"racing", trKey(L"Wyścigi")}, {"sports", trKey(L"Sportowe")}, {"puzzle", trKey(L"Logiczne")}};
    for (const auto& [key, name] : names) if (id == key) return tr(name);
    return {};
}
std::wstring joined(std::initializer_list<std::wstring> parts) {
    std::wstring out;
    for (const auto& part : parts) if (!part.empty()) out += (out.empty() ? L"" : L"  ·  ") + part;
    return out;
}
std::wstring phaseText(recomp::Phase phase) {
    switch (phase) {
    case recomp::Phase::download: return tr(L"Pobieranie");
    case recomp::Phase::verify: return tr(L"Sprawdzanie pliku");
    case recomp::Phase::unpack: return tr(L"Rozpakowywanie");
    case recomp::Phase::files: return tr(L"Twoje pliki");
    case recomp::Phase::prepare: return tr(L"Przygotowanie gry");
    case recomp::Phase::finish: return tr(L"Kończenie");
    }
    return {};
}
wchar_t phaseGlyph(recomp::Phase phase) {
    switch (phase) {
    case recomp::Phase::download: return 0xE896;
    case recomp::Phase::verify: return 0xEA18;
    case recomp::Phase::unpack: return 0xE7B8;
    case recomp::Phase::files: return 0xE8B7;
    case recomp::Phase::prepare: return 0xE90F;
    case recomp::Phase::finish: return 0xE9D5;
    }
    return 0;
}
std::wstring errorText(const recomp::Outcome& outcome) {
    std::wstring text;
    switch (outcome.error) {
    case recomp::Error::none: case recomp::Error::cancelled: return {};
    case recomp::Error::network: text = tr(L"Nie udało się pobrać gry. Sprawdź połączenie i spróbuj ponownie."); break;
    case recomp::Error::unavailable: text = tr(L"Autor portu nie udostępnia teraz tego pliku."); break;
    case recomp::Error::checksum: text = tr(L"Pobrany plik różni się od tego z katalogu. Nic nie zostało zainstalowane."); break;
    case recomp::Error::blocked: text = tr(L"Skan uznał ten plik za szkodliwy. Launcher go nie zainstaluje."); break;
    case recomp::Error::archive: text = tr(L"Nie udało się rozpakować gry."); break;
    case recomp::Error::storage: text = tr(L"Nie udało się zapisać plików gry. Sprawdź folder i uprawnienia."); break;
    case recomp::Error::space: text = tr(L"Za mało miejsca na dysku."); break;
    case recomp::Error::input: text = tr(L"Gra nie przyjęła wskazanego pliku."); break;
    case recomp::Error::prepare: text = tr(L"Przygotowanie gry nie powiodło się."); break;
    case recomp::Error::wrong_system: text = tr(L"Ten port przygotowuje swoje pliki tylko w systemie Windows."); break;
    case recomp::Error::needs: text = tr(L"Ten Mac nie spełnia jeszcze wymagań nxnative."); break;
    case recomp::Error::program: text = tr(L"W pobranych plikach nie ma programu gry."); break;
    }
    if (!outcome.detail.empty()) text += L"\n" + outcome.detail;
    return text;
}
std::pair<std::wstring, Mark> checkText(const recomp::Checked& checked, const std::filesystem::path& path) {
    const auto name = path.filename().wstring();
    switch (checked.verdict) {
    case recomp::Verdict::good: return {name + L"  ·  " + tr(L"to ta gra"), Mark::good};
    case recomp::Verdict::unchecked: return {name, Mark::unchecked};
    case recomp::Verdict::missing: return {std::wstring(tr(L"Nie ma już tego pliku")) + L"  ·  " + name, Mark::bad};
    case recomp::Verdict::wrong_kind: return {std::wstring(tr(L"To nie ten rodzaj pliku")) + L"  ·  " + name, Mark::bad};
    case recomp::Verdict::damaged: return {std::wstring(tr(L"Plik jest pusty")) + L"  ·  " + name, Mark::bad};
    case recomp::Verdict::wrong_game: break;
    }
    return {std::wstring(tr(L"To inna gra lub inne wydanie")) + (checked.found.empty() ? L"" : L" (" + wideLenient(checked.found) + L")") + L"  ·  " + name, Mark::bad};
}
// The manifest a game's setup follows: the installed release's own, else the catalogue's.
std::string manifestOf(const recomp::App& app, const recomp::Installed* installed, recomp::System system) {
    return installed && !installed->manifest.empty() ? installed->manifest : app.build(system).manifest;
}
}

// ---- What is installed --------------------------------------------------------------------------

recomp::State& Launcher::recompState() {
    if (!recomps_.installed_read) { recomps_.installed = recomp::loadState(recompsFolder()); recomps_.installed_read = true; }
    return recomps_.installed;
}
std::filesystem::path Launcher::recompRoot() { auto& state = recompState(); return state.root.empty() ? defaultRoot() : state.root; }

// The library entry of an installed port gets the variables its setup asks for (rebuildCustomLibrary).
void Launcher::recompEnvironment(const std::string& entry, GameAction& action) {
    for (const auto& game : recompState().games) for (const auto& [pack, id] : game.library)
        if (id == entry) {
            action.environment = game.environment;
            if (switchGame(game.id)) for (const auto& text : switchTexts(game.name)) action.environment.push_back(text);
            return;
        }
}

// Moje gry holds one entry per game the port runs; an entry the player removed there comes back only with a new installation.
void Launcher::recompRegister(recomp::Installed& game) {
    const auto put = [&](const std::string& pack, const std::wstring& name, const std::wstring& arguments) {
        custom_games::Entry entry;
        entry.name = name.substr(0, custom_games::max_name);
        entry.path = game.program; entry.arguments = arguments; entry.directory = game.folder;
        auto& id = game.library[pack];
        const auto known = std::find_if(custom_games_.begin(), custom_games_.end(), [&](const auto& item) { return item.id == id; });
        if (id.empty() || known == custom_games_.end()) { id = addCustomGame(entry); return; }
        if (known->path == entry.path && known->arguments == entry.arguments && known->directory == entry.directory) return;
        auto next = custom_games_;
        auto& item = next[static_cast<size_t>(known - custom_games_.begin())];
        item.path = entry.path; item.arguments = entry.arguments; item.directory = entry.directory; // Its name is the player's.
        if (!custom_games::save(next, userConfigDirectory() / L"custom-games.json")) return;
        custom_games_ = std::move(next);
        applyCustomGames(); refreshCustomGames();
    };
    if (game.games.empty()) put({}, game.name, game.arguments);
    else for (const auto& [pack, name, arguments] : game.games) put(pack, name, arguments);
    std::erase_if(game.library, [](const auto& item) { return item.second.empty(); });
}

const Game* Launcher::recompLibraryGame(const recomp::Installed& game, const std::string& pack) const {
    const auto found = game.library.find(pack);
    if (found == game.library.end()) return nullptr;
    const auto key = "custom:" + found->second;
    for (const auto* list : {&public_library_, &custom_library_}) for (const auto& item : *list) if (gameKey(item) == key) return &item;
    return nullptr;
}
bool Launcher::recompRunning(const recomp::Installed& game) const {
    return std::any_of(game.library.begin(), game.library.end(), [&](const auto& entry) {
        const auto* item = recompLibraryGame(game, entry.first); return item && sessionState(*item) != SessionState::none; });
}

void Launcher::recompPlay(const std::string& id, const std::string& pack) {
    auto* game = recompState().find(id);
    if (!game || !game->ready) return;
    const auto key = pack.empty() && !game->games.empty() ? std::get<0>(game->games.front()) : pack;
    if (!recompLibraryGame(*game, key)) { recompRegister(*game); recomp::saveState(recompState(), recompsFolder()); }
    const auto* found = recompLibraryGame(*game, key);
    if (!found) { showNotification(NotificationKind::error, game->name, tr(L"Nie udało się dodać gry do biblioteki.")); return; }
    auto launched = *found; // Copied: starting may rebuild the lists.
    launched.installed = true; // Checked on a worker after it was added; its program was there a moment ago.
    closeRecomp();
    launchGame(launched);
}

// ---- The catalogue and the tab ------------------------------------------------------------------

void Launcher::recompsLoad(bool refresh) {
    auto& r = recomps_;
    if (r.loading) return;
    if (!refresh && r.catalog && GetTickCount64() - r.loaded_at < static_cast<uint64_t>(recomp::refresh_seconds) * 1000) return;
    r.loading = true; r.manual = refresh;
    if (!runOnWorker([folder = recompsFolder(), refresh, fetch = recomp_download_] {
            auto loaded = recomp::loadCatalog(folder, static_cast<int64_t>(unix_time::now()), refresh ? recomp::manual_refresh_seconds : recomp::refresh_seconds, fetch);
            // The second list is a bonus: without it the catalogue is whole.
            if (loaded.catalog) if (auto more = recomp::loadCatalog(folder, static_cast<int64_t>(unix_time::now()), refresh ? recomp::manual_refresh_seconds : recomp::refresh_seconds, fetch, {recomp::list_url, L"more-list", recomp::parseList}); more.catalog)
                recomp::merge(*loaded.catalog, std::move(*more.catalog));
            const auto now = static_cast<uint64_t>(unix_time::now()), age = static_cast<uint64_t>(std::max<int64_t>(0, loaded.age));
            const uint64_t checked = loaded.failed && !loaded.age ? 0 : now - std::min(now, age);
            return std::tuple(loaded.catalog ? std::make_shared<const recomp::Catalog>(std::move(*loaded.catalog)) : nullptr, loaded.failed, checked);
        }, [](Launcher& app, auto result) {
            auto& r = app.recomps_;
            r.loading = false;
            r.failed = !result || std::get<1>(*result);
            if (result) r.checked_at = std::get<2>(*result);
            r.loaded_at = GetTickCount64();
            const bool first = !r.catalog;
            if (result && std::get<0>(*result)) {
                auto fresh = std::move(std::get<0>(*result));
                if (r.manual && !r.failed && r.catalog) { // Asked for by the player: what came of it.
                    size_t added = 0;
                    std::wstring names;
                    for (const auto& one : fresh->apps) {
                        if (r.catalog->find(one.id) || (!recomp::systemFor(one, recomp::hostSystem()) && !recomp::listedFor(one, recomp::hostSystem()))) continue;
                        if (++added <= 3) names += (names.empty() ? L"" : L", ") + (one.title() == one.name || one.name.empty() ? one.title() : one.title() + L" (" + one.name + L")");
                    }
                    if (added > 3) names += L"…";
                    app.showNotification(NotificationKind::download, added ? std::wstring(tr(L"Nowe recompy: ")) + std::to_wstring(added) : std::wstring(tr(L"Lista recompów jest aktualna")), names);
                }
                r.catalog = std::move(fresh);
            }
            r.picture_failed.clear();
            if (r.failed && r.manual && r.catalog) app.showNotification(NotificationKind::error, tr(L"Recompy"), tr(L"Nie udało się odświeżyć katalogu. Pokazuję ostatnią kopię."));
            r.manual = false;
            app.storeHubRefresh();
            // The first tiles take the focus, unless the player went to the field or the filters meanwhile.
            auto& page = app.plugin_page_;
            if (first && r.catalog && app.storeHubPage() && page.plugin == store_hub::recomps_id && page.focus == plugin_ui::focus_back) {
                const auto tile = std::find_if(page.rows.begin(), page.rows.end(), [](const auto& row) { return row.tile; });
                if (tile != page.rows.end()) { page.focus = static_cast<int>(tile - page.rows.begin()); app.selected_ = static_cast<size_t>(page.focus); }
            }
            if (app.recompOpen()) app.composeRecomp();
        })) r.loading = false;
}

plugin_ui::Page Launcher::recompsPage() {
    auto& r = recomps_;
    plugin_ui::Page page;
    page.plugin = store_hub::recomps_id;
    page.title = tr(L"Recompy");
    page.tiled = page.posters = true;
    page.refresh_command = "refresh";
    page.loading = r.loading;
    plugin_ui::Row search;
    search.input = true; search.command = "search"; search.extent = 0.001f;
    search.title = tr(L"Szukaj gry, portu, autora albo konsoli…");
    page.rows.push_back(std::move(search));
    page.query = r.filter.query;
    page.search_open = !page.query.empty();

    const auto system = recomp::hostSystem();
    const auto& state = recompState();
    std::set<std::string> mine;
    for (const auto& game : state.games) if (!switchGame(game.id)) mine.insert(game.id);

    const auto dress = [&](plugin_ui::Row& row, const recomp::Installed* installed, const recomp::App* app) { recompTile(row, installed, app); };
    const auto tile = [&](const recomp::App& app, size_t versions) {
        plugin_ui::Row row;
        row.tile = true; row.id = app.id; row.command = "recomp";
        row.title = app.title();
        row.subtitle = joined({r.catalog->originName(app.origin), versions > 1 ? counts::ports(versions) : app.title() == app.name ? app.author : app.name});
        row.image = app.cover;
        row.tone = consoleTone(app.origin);
        dress(row, state.find(app.id), &app);
        return row;
    };
    if (!r.catalog) {
        page.rows.push_back(heading(r.loading || !r.failed ? tr(L"Ładowanie katalogu…") : tr(L"Nie udało się pobrać katalogu. Sprawdź połączenie i odśwież.")));
        // What is installed plays without the catalogue too.
        for (const auto& game : state.games) {
            if (switchGame(game.id)) continue;
            plugin_ui::Row row;
            row.tile = true; row.id = game.id; row.command = "recomp"; row.title = game.name; row.subtitle = wideLenient(game.version);
            row.tone = consoleTone({});
            dress(row, &game, nullptr);
            page.rows.push_back(std::move(row));
        }
        page.focus = page.next(1);
        return page;
    }

    const auto& catalog = *r.catalog;
    const auto entries = recomp::select(catalog, r.filter, system, mine);
    const bool narrowed = r.filter.active() > 0 || !r.filter.query.empty();
    if (!narrowed) {
        if (!mine.empty()) {
            page.rows.push_back(heading(tr(L"Zainstalowane"), std::to_wstring(mine.size())));
            for (const auto& game : state.games) {
                if (switchGame(game.id)) continue;
                if (const auto* app = catalog.find(game.id)) { page.rows.push_back(tile(*app, 1)); continue; }
                plugin_ui::Row row; // Gone from the catalogue: still the player's.
                row.tile = true; row.id = game.id; row.command = "recomp"; row.title = game.name; row.subtitle = wideLenient(game.version);
                dress(row, &game, nullptr);
                page.rows.push_back(std::move(row));
            }
            if (const auto updates = recompUpdates(); !updates.empty()) {
                std::wstring names;
                for (const auto* app : updates) names += (names.empty() ? L"" : L", ") + app->title();
                plugin_ui::Row all{std::wstring(tr(L"Aktualizuj wszystko")) + L"  ·  " + std::to_wstring(updates.size()), names, {}, {}};
                all.command = "recomp-update-all";
                page.rows.push_back(std::move(all));
            }
        }
        std::vector<const recomp::App*> featured;
        for (const auto& id : catalog.featured)
            if (const auto* app = catalog.find(id); app && featured.size() < featured_limit && recomp::systemFor(*app, system) && !mine.contains(id)) featured.push_back(app);
        if (!featured.empty()) {
            page.rows.push_back(heading(tr(L"Polecane")));
            for (const auto* app : featured) page.rows.push_back(tile(*app, 1));
        }
        plugin_ui::Row credit{std::wstring(tr(L"Katalog: RecompLauncher")) + L"  ·  " + tr(L"autor") + L" " + recomp::catalog_author,
                              tr(L"Lista: RecompLauncher. Potrzebna jest Twoja własna kopia gry."), {}, {}};
        credit.command = "recomp-credit";
        page.rows.push_back(std::move(credit));
        if (std::any_of(catalog.apps.begin(), catalog.apps.end(), [](const auto& app) { return !app.listed.empty(); })) {
            plugin_ui::Row more{std::wstring(tr(L"Więcej portów: ")) + L"recompiled-games-list  ·  " + tr(L"autor") + L" wangxiaoxiang5599", tr(L"Licencja CC BY 4.0. Te porty pobiera się ze stron ich autorów."), {}, {}};
            more.command = "recomp-credit-more";
            page.rows.push_back(std::move(more));
        }
    }
    { // Within reach while browsing and searching; the button in the bar and F5 do the same.
        const auto now = static_cast<uint64_t>(unix_time::now());
        plugin_ui::Row update{r.loading ? tr(L"Aktualizuję listę…") : tr(L"Aktualizuj listę"),
                              r.checked_at ? std::wstring(tr(L"Ostatnio sprawdzona: ")) + glance_ui::ago(r.checked_at, now) : std::wstring{}, {}, {}};
        update.id = update.command = "recomp-refresh";
        page.rows.push_back(std::move(update));
    }
    page.rows.push_back(heading(narrowed ? tr(L"Wyniki") : tr(L"Cały katalog"), size_text::grouped(entries.size())));
    for (const auto& entry : entries) page.rows.push_back(tile(catalog.apps[entry.app], entry.versions.size()));
    if (entries.empty()) {
        plugin_ui::Row none{tr(L"Nic nie pasuje. Zmień filtry albo wpisz inny tytuł."), {}, {}, {}};
        none.enabled = false;
        page.rows.push_back(std::move(none));
    }

    // Filters: the consoles with the most ports, the order with its switches, the genres.
    const auto item = [](std::wstring title, std::string command, bool checked) { plugin_ui::FilterItem one; one.title = std::move(title); one.command = std::move(command); one.checked = checked; return one; };
    std::map<std::string, size_t> ports;
    for (const auto& app : catalog.apps) if (recomp::systemFor(app, system) || recomp::listedFor(app, system)) ++ports[app.origin];
    std::vector<std::pair<size_t, std::string>> consoles;
    for (const auto& [id, total] : ports) if (!id.empty() && id != "other") consoles.emplace_back(total, id);
    std::sort(consoles.rbegin(), consoles.rend());
    if (consoles.size() > 11) consoles.resize(11);
    if (!r.filter.origin.empty() && std::none_of(consoles.begin(), consoles.end(), [&](const auto& one) { return one.second == r.filter.origin; })) consoles.back().second = r.filter.origin;
    plugin_ui::FilterGroup origins{tr(L"Konsola"), {item(tr(L"Wszystkie"), "origin-", r.filter.origin.empty())}};
    for (const auto& [total, id] : consoles) origins.items.push_back(item(catalog.originName(id), "origin-" + id, r.filter.origin == id));
    using recomp::Sort;
    plugin_ui::FilterGroup order{tr(L"Kolejność i widok"), {item(tr(L"Najpopularniejsze"), "sort-popular", r.filter.sort == Sort::popular), item(tr(L"Ostatnio dodane"), "sort-added", r.filter.sort == Sort::added),
        item(tr(L"Ostatnio aktualizowane"), "sort-updated", r.filter.sort == Sort::updated), item(tr(L"Najwyżej oceniane"), "sort-stars", r.filter.sort == Sort::stars),
        item(tr(L"Alfabetycznie"), "sort-name", r.filter.sort == Sort::name), item(tr(L"Tylko z prostą instalacją"), "easy", r.filter.easy), item(tr(L"Tylko zainstalowane"), "installed", r.filter.installed),
        item(tr(L"Bez użycia AI"), "no-ai", r.filter.no_ai)}};
    if (system == recomp::System::mac) order.items.push_back(item(tr(L"Tylko natywne dla Maca"), "native", r.filter.native));
    order.items.push_back(item(tr(L"Wyczyść filtry"), "clear", false));
    plugin_ui::FilterGroup genres{tr(L"Gatunek"), {item(tr(L"Wszystkie"), "genre-", r.filter.genre.empty())}};
    for (const char* id : {"action", "adventure", "rpg", "platformer", "shooter", "fighting", "racing", "sports", "puzzle"}) genres.items.push_back(item(genreName(id), std::string("genre-") + id, r.filter.genre == id));
    page.filter_label = tr(L"Filtry");
    page.filter_count = r.filter.active();
    page.filter_groups = {std::move(origins), std::move(order), std::move(genres)};

    page.focus = page.next(1);
    if (page.focus == 0) if (const auto first = std::find_if(page.rows.begin(), page.rows.end(), [](const auto& row) { return row.tile; }); first != page.rows.end())
        page.focus = static_cast<int>(first - page.rows.begin());
    return page;
}

// A tile's badge and bar: what runs for the game now, else what it is.
void Launcher::recompTile(plugin_ui::Row& row, const recomp::Installed* installed, const recomp::App* app) const {
    const auto& r = recomps_;
    row.badge.clear(); row.badge_strong = row.busy = false; row.progress = -1;
    if (r.job && r.job->request.app.id == row.id) {
        const auto& progress = r.job->progress;
        row.busy = true;
        row.badge = switchGame(row.id) ? switchPhase(progress.phase) : phaseText(progress.phase);
        row.progress = progress.total ? static_cast<float>(static_cast<double>(progress.done) / static_cast<double>(progress.total)) : 0;
        if (progress.total) row.badge += L" " + std::to_wstring(std::min(99, static_cast<int>(row.progress * 100))) + L"%";
        return;
    }
    if (std::any_of(r.queue.begin(), r.queue.end(), [&](const auto& job) { return job.request.app.id == row.id; })) { row.badge = tr(L"W kolejce"); return; }
    if (installed) {
        if (!installed->ready) { row.badge = tr(L"Dokończ instalację"); row.badge_strong = true; }
        else if (app && recomp::updateAvailable(*installed, *app)) { row.badge = tr(L"Aktualizacja"); row.badge_strong = true; }
        else row.badge = tr(L"Zainstalowane");
    } else if (app && app->soon) row.badge = tr(L"Wkrótce");
    else if (app && !app->listed.empty()) row.badge = tr(L"Na stronie autora");
    else if (const auto system = app ? recomp::systemFor(*app, recomp::hostSystem()) : std::nullopt; system && app->build(*system).easy && !switchGame(row.id)) row.badge = *system == recomp::System::mac ? tr(L"Natywna") : tr(L"Prosta instalacja");
    else if (system && *system == recomp::System::mac && !switchGame(row.id)) row.badge = tr(L"Natywna");
}

// Progress several times a second: the shown tiles change in place, the page is not built again.
void Launcher::recompsTiles() {
    if (!storeHubPage() || (plugin_page_.plugin != store_hub::recomps_id && plugin_page_.plugin != store_hub::switch_id)) return;
    const auto& state = recompState();
    const auto catalog = recomps_.job ? recompCatalog(recomps_.job->request.app.id) : nullptr;
    for (auto& row : plugin_page_.rows) if (row.tile && recomps_.job && row.id == recomps_.job->request.app.id)
        recompTile(row, state.find(row.id), catalog ? catalog->find(row.id) : nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::recompsCommand(const std::string& command, const std::wstring* query) {
    const bool nx = plugin_page_.plugin == store_hub::switch_id;
    auto& filter = nx ? recomps_.nx.filter : recomps_.filter;
    if (command == "refresh") { if (nx) switchLoad(true); else recompsLoad(true); storeHubRefresh(); return; }
    if (command == "search") filter.query = query ? *query : plugin_page_.query;
    else if (command.starts_with("origin-")) filter.origin = command.substr(7);
    else if (command.starts_with("genre-")) filter.genre = command.substr(6);
    else if (command == "sort-popular") filter.sort = recomp::Sort::popular;
    else if (command == "sort-added") filter.sort = recomp::Sort::added;
    else if (command == "sort-updated") filter.sort = recomp::Sort::updated;
    else if (command == "sort-stars") filter.sort = recomp::Sort::stars;
    else if (command == "sort-name") filter.sort = recomp::Sort::name;
    else if (command == "easy") filter.easy = !filter.easy;
    else if (command == "installed") filter.installed = !filter.installed;
    else if (command == "native") filter.native = !filter.native;
    else if (command == "no-ai") filter.no_ai = !filter.no_ai;
    else if (command == "clear") { const auto typed = filter.query; filter = {}; filter.query = typed; }
    else return;
    recomps_.query_at = 0;
    const int focus = plugin_page_.focus;
    plugin_page_.scroll = 0; desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    openStoreHub(nx ? store_hub::switch_tab : store_hub::recomps_tab, true);
    if (focus < 0) plugin_page_.focus = focus; // The filter button keeps it.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The field was edited: the list follows once the typing rests for a moment.
void Launcher::recompsTyped() {
    if (storeHubPage() && (plugin_page_.plugin == store_hub::recomps_id || plugin_page_.plugin == store_hub::switch_id)) recomps_.query_at = GetTickCount64() + 220;
}

void Launcher::recompsAccept(const plugin_ui::Row& row) {
    if (row.input) {
        closeKeyboard();
        const auto query = plugin_page_.query;
        recompsCommand("search", &query);
        // On to the results.
        const auto first = std::find_if(plugin_page_.rows.begin(), plugin_page_.rows.end(), [](const auto& item) { return item.tile; });
        if (first != plugin_page_.rows.end()) { plugin_page_.focus = static_cast<int>(first - plugin_page_.rows.begin()); selected_ = static_cast<size_t>(plugin_page_.focus); }
        return;
    }
    if (row.command == "switch-folder") { switchFolder(); return; }
    if (row.command == "switch-credit") { openGlanceBrowser(nxnative::list_page); return; }
    if (row.command == "recomp-credit") { openGlanceBrowser(recomp::catalog_page); return; }
    if (row.command == "recomp-credit-more") { openGlanceBrowser(recomp::list_page); return; }
    if (row.command == "recomp-refresh") { audio_.context(); recompsCommand("refresh", nullptr); return; }
    if (row.command == "recomp-update-all") { recompUpdateAll(); return; }
    if (row.tile) openRecomp(row.id);
}

void Launcher::pollRecomps() {
    auto& r = recomps_;
    if (r.query_at && GetTickCount64() >= r.query_at) {
        r.query_at = 0;
        const bool nx = plugin_page_.plugin == store_hub::switch_id;
        if (storeHubPage() && (nx || plugin_page_.plugin == store_hub::recomps_id) && plugin_page_.query != (nx ? r.nx.filter : r.filter).query) recompsCommand("search", nullptr);
    }
    // Scrolling brings new posters near; those already here cost a glance.
    if (storeHubPage() && std::abs(plugin_page_.scroll - r.art_scroll) > 60) {
        r.art_scroll = plugin_page_.scroll;
        requestRecompArt();
    }
    recompPump();
}

// The built-in tabs' pictures (all three): the ones near the screen; those far from it let go, on the card and then in memory.
void Launcher::requestRecompArt() {
    auto& r = recomps_;
    const auto now = GetTickCount64();
    std::vector<std::pair<float, std::string>> wanted;
    const auto want = [&](const std::string& image, float distance) {
        if (!image.empty() && !r.pictures.contains(image) && !r.picture_failed.contains(image) && !r.picture_pending.contains(image)) wanted.emplace_back(distance, image);
    };
    if (storeHubPage() && plugin_page_.tiled) {
        const float height = desktopStorePage() ? renderer_.desktopViewport().height : drawerViewport().height;
        const float top = plugin_page_.scroll, bottom = top + height;
        for (size_t i = 0; i < plugin_page_.rows.size() && i < cards_.size(); ++i) {
            const auto& row = plugin_page_.rows[i];
            if (!row.tile || row.image.empty()) continue;
            if (row.top + row.extent < top - 500 || row.top > bottom + 700) {
                if ((row.top + row.extent < top - 1600 || row.top > bottom + 1800) && renderer_.hasCover(i)) renderer_.releaseCover(i);
                continue;
            }
            if (const auto found = r.pictures.find(row.image); found != r.pictures.end()) {
                found->second.seen = now;
                if (!renderer_.hasCover(i)) { renderer_.setCover(i, found->second.bytes, {}, row.span > 1 ? 900 : 400); cards_[i].cover_opacity = 1; }
            } else want(row.image, 1000 + std::abs(row.top + row.extent * 0.5f - (top + bottom) * 0.5f));
        }
    }
    if (recompOpen()) if (const auto app = recompApp(r.ui.id)) {
        size_t slot = 0;
        for (const auto* image : {&app->cover, &app->hero, &app->logo}) { // The open game's own go first.
            if (const auto found = r.pictures.find(*image); found != r.pictures.end()) { found->second.seen = now; renderer_.setRecompImage(slot, found->second.bytes); }
            else want(*image, static_cast<float>(slot));
            ++slot;
        }
    }
    const auto waiting = [&](const auto& job) { want(job.request.app.cover, 10); }; // Their rows in Pobieranie i instalacja.
    if (r.job) waiting(*r.job);
    for (const auto& job : r.queue) waiting(job);
    if (romm_.job) want(romm_.job->rom.cover, 10);
    for (const auto& job : romm_.queue) want(job.rom.cover, 10);
    while (r.pictures.size() > picture_limit) {
        const auto oldest = std::min_element(r.pictures.begin(), r.pictures.end(), [](const auto& a, const auto& b) { return a.second.seen < b.second.seen; });
        if (oldest->second.seen == now) break;
        r.pictures.erase(oldest);
    }
    std::sort(wanted.begin(), wanted.end());
    for (const auto& [distance, image] : wanted) {
        if (r.picture_pending.size() >= parallel_pictures) break;
        if (!r.picture_pending.insert(image).second) continue;
        if (!runOnWorker([image, fetch = store_hub_image_, config = userConfigDirectory(), server = romm_.server, services = rommServices()] {
                return fetch ? fetch(image) : image.starts_with("romm:") ? romm::picture(server, image, services) : store_hub::tileImage(image, config);
            },
                         [image](Launcher& app, std::optional<std::vector<uint8_t>> bytes) {
                auto& r = app.recomps_;
                r.picture_pending.erase(image);
                if (!bytes || bytes->empty()) r.picture_failed.insert(image);
                else r.pictures[image] = {shareImage(std::move(*bytes)), GetTickCount64()};
                app.requestRecompArt();
                if (app.downloadsOpen()) app.requestDownloadsArt();
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            })) { r.picture_pending.erase(image); break; }
    }
}

// ---- A game's screen ----------------------------------------------------------------------------

std::optional<recomp::App> Launcher::recompApp(const std::string& id) {
    if (auto plugin = pluginOfferApp(id)) return plugin;
    const auto* game = recompState().find(id);
    const auto icon = [&](recomp::App& app) { // A Switch game's own icon, once it is built.
        if (game && switchGame(id) && !game->foreign) app.cover = "file:" + utf8Lenient((game->folder / L"icon.jpg").wstring());
    };
    if (const auto catalog = recompCatalog(id)) if (const auto* listed = catalog->find(id)) { auto app = *listed; icon(app); return app; }
    if (game) { // Installed, and not in the catalogue (offline, or taken off it).
        recomp::App app;
        if (switchGame(id)) { app.engine = nxnative::engine_name; app.origin = id[4] == '4' ? "switch2" : "switch"; app.mac.pattern = "*"; app.mac.manifest = game->manifest; icon(app); }
        app.id = game->id; app.name = game->name; app.version = game->version;
        return app;
    }
    return {};
}

std::shared_ptr<const recomp::Catalog> Launcher::recompCatalog(const std::string& id) const { return switchGame(id) ? recomps_.nx.catalog : recomps_.catalog; }

void Launcher::openRecomp(const std::string& id) {
    if (!profileMay(profiles::Action::stores)) return;
    auto& r = recomps_;
    const auto app = recompApp(id);
    if (!app || pending_launch_) return;
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); closeKeyboard(); cancelEnterHold();
    if (r.check_cancel) r.check_cancel->store(true);
    ++r.check_number;
    const auto shown = r.ui.shown;
    r.ui = {};
    r.ui.shown = shown + 1;
    r.ui.open = true; r.ui.id = id;
    r.given.clear(); r.checked.clear(); r.checking.clear(); r.options.clear(); r.confirm = false;
    renderer_.resetRecompImages(3);
    if (r.job && r.job->request.app.id == id) r.ui.stage = Stage::running;
    composeRecomp();
    requestRecompArt();
    audio_.context();
}

void Launcher::closeRecomp() {
    auto& r = recomps_;
    if (!r.ui.open) return;
    if (r.ui.stage == Stage::settings) switchSettingsSave();
    if (r.check_cancel) r.check_cancel->store(true);
    ++r.check_number;
    r.ui.open = false;
    renderer_.resetRecompImages(0);
    mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// What the screen says, from the facts as they are now. The focus stays on its button or row.
void Launcher::composeRecomp() {
    auto& r = recomps_;
    auto& ui = r.ui;
    if (!ui.open) return;
    const auto found = recompApp(ui.id);
    if (!found) { closeRecomp(); return; }
    const auto& app = *found;
    const auto* installed = recompState().find(app.id);
    const bool nx = !app.engine.empty();
    const auto catalog = recompCatalog(app.id);
    const auto host = recomp::hostSystem();
    const auto offered = recomp::systemFor(app, host);
    const auto system = installed ? installed->system : offered.value_or(host);
    const auto& build = app.build(system);
    const auto origin = app.origin.empty() ? std::wstring{} : catalog ? catalog->originName(app.origin) : wideLenient(app.origin);
    const bool working = r.job && r.job->request.app.id == app.id;
    const bool waiting = std::any_of(r.queue.begin(), r.queue.end(), [&](const auto& job) { return job.request.app.id == app.id; });
    const auto last = r.last.find(app.id);

    // What is focused, to find it again.
    Act focused = Act::none; int focused_index = -1;
    if (ui.focus >= focus_rows && ui.focus - focus_rows < static_cast<int>(ui.rows.size())) { focused = ui.rows[static_cast<size_t>(ui.focus - focus_rows)].act; focused_index = ui.rows[static_cast<size_t>(ui.focus - focus_rows)].index; }
    else if (ui.focus >= 0 && ui.focus < static_cast<int>(ui.buttons.size())) focused = ui.buttons[static_cast<size_t>(ui.focus)].act;
    const bool on_row = ui.focus >= focus_rows, on_back = ui.focus == focus_back;

    ui.title = app.title();
    ui.tone = consoleTone(app.origin); ui.medium = consoleMedium(app.origin); ui.shape = consoleShape(app.origin);
    ui.badges.clear(); ui.facts.clear(); ui.buttons.clear(); ui.rows.clear(); ui.steps.clear();
    ui.status.clear(); ui.failed = ui.notice = false; ui.progress = -1;
    ui.credit = nx ? std::wstring(tr(L"Lista zgodności: heyflorin i społeczność")) + L"  ·  nxnative (seedds), MIT" : app.origin.empty() ? std::wstring{} : !app.listed.empty() ? std::wstring(L"recompiled-games-list, wangxiaoxiang5599, CC BY 4.0") : std::wstring(tr(L"Katalog: RecompLauncher")) + L", " + tr(L"autor") + L" " + recomp::catalog_author;
    const auto button = [&](Act act, std::wstring label, bool primary = false, bool danger = false, bool enabled = true) { ui.buttons.push_back({act, std::move(label), primary, danger, enabled}); };

    if (pluginOfferOpen()) composePluginOffer(); // The plugin shop's page of one plugin (plugin_catalogue.cpp).
    else if (ui.stage == Stage::game && nx) switchGamePage(app, installed, working, waiting);
    else if (ui.stage == Stage::game) {
        ui.eyebrow = joined({origin, wideLenient(app.released.substr(0, 4)), app.genres.empty() ? genreName(app.genre) : app.genres});
        ui.subtitle = joined({app.name == app.title() ? std::wstring{} : app.name, app.author, app.version.empty() ? std::wstring{} : std::wstring(tr(L"wersja")) + L" " + wideLenient(app.version)});
        if (!origin.empty()) ui.badges.push_back(origin);
        if (installed && installed->ready) ui.badges.push_back(tr(L"Zainstalowane"));
        if (installed && recomp::updateAvailable(*installed, app)) ui.badges.push_back(tr(L"Aktualizacja"));
        if (!installed && build.easy) ui.badges.push_back(tr(L"Prosta instalacja"));
        if (offered && *offered == recomp::System::windows && host != recomp::System::windows) ui.badges.push_back(tr(L"Wersja dla Windows"));
        if (system == recomp::System::mac) ui.badges.push_back(tr(L"Natywna"));
        if (build.scan == "green") ui.badges.push_back(tr(L"Skan bez zastrzeżeń"));
        else if (build.scan == "yellow") ui.badges.push_back(tr(L"Skan z uwagami"));
        if (app.ai) ui.badges.push_back(tr(L"Powstał z użyciem AI"));
        ui.description = app.summary.empty() ? app.description : app.summary;
        if (!app.summary.empty() && !app.description.empty()) ui.description += L"\n" + app.description;
        if (!app.needs.empty()) ui.description += L"\n" + std::wstring(tr(L"Potrzebne:")) + L" " + app.needs;
        const auto fact = [&](const wchar_t* name, std::wstring value) { if (!value.empty()) ui.facts.emplace_back(name, std::move(value)); };
        fact(tr(L"Autor portu"), app.author);
        fact(tr(L"Twórcy gry"), app.developer.empty() ? app.publisher : app.developer);
        fact(tr(L"Rozmiar pobierania"), wideLenient(app.size));
        fact(tr(L"Pobrania"), app.downloads ? size_text::grouped(app.downloads) : std::wstring{});
        fact(tr(L"Ostatnia aktualizacja"), wideLenient(app.updated.substr(0, 10)));
        fact(tr(L"Licencja"), app.license);
        fact(tr(L"Stan portu"), app.stage == "Working" ? tr(L"Działa") : app.stage == "Beta" ? L"Beta" : app.stage == "Early" ? tr(L"Wczesna wersja") : L"");

        const bool installer = installed && !installed->ready && last != r.last.end() && last->second.installer;
        if (r.confirm && installed) {
            ui.status = tr(L"Odinstalować tę grę? Jej folder zniknie z dysku. Zapisy, które port zgłasza, zostaną najpierw skopiowane, a obraz płyty zostanie.");
            button(Act::back, tr(L"Anuluj")); button(Act::uninstall_yes, tr(L"Odinstaluj"), false, true);
        } else if (working) {
            const auto& progress = r.job->progress;
            ui.status = joined({phaseText(progress.phase), progress.text});
            ui.progress = progress.total ? static_cast<float>(static_cast<double>(progress.done) / static_cast<double>(progress.total)) : -2;
            button(Act::setup, tr(L"Pokaż instalację"), true); button(Act::cancel, tr(L"Przerwij"));
        } else if (waiting) {
            ui.status = tr(L"Czeka, aż skończy się poprzednia instalacja.");
            button(Act::cancel, tr(L"Usuń z kolejki"));
        } else if (installed) {
            const bool update = recomp::updateAvailable(*installed, app) && offered && !recomp::blocked(build);
            if (installed->ready) button(Act::play, tr(L"Graj"), true);
            else if (installer) button(Act::installer, tr(L"Uruchom instalator"), true);
            else button(Act::setup, tr(L"Dokończ instalację"), true);
            if (update) button(Act::update, tr(L"Aktualizuj"), !installed->ready);
            if (installed->ready && !installed->manifest.empty()) if (const auto manifest = recomp::parseManifest(installed->manifest, system); manifest && (!manifest->inputs.empty() || !manifest->options.empty())) button(Act::setup, tr(L"Zmień pliki gry"));
            button(Act::folder, tr(L"Otwórz folder"));
            if (!app.repo.empty()) button(Act::page, tr(L"Strona projektu"));
            button(Act::uninstall, tr(L"Odinstaluj"), false, true);
            if (installer) ui.status = tr(L"Autor udostępnia ten port jako program instalacyjny. Uruchom go sam, a potem dodaj grę przez Dodaj grę.");
        } else {
            const bool can = offered && !app.soon && !recomp::blocked(build);
            if (can) button(Act::install, tr(L"Zainstaluj"), true);
            if (!app.repo.empty()) button(Act::page, tr(L"Strona projektu"), !can);
            if (!app.listed.empty()) ui.status = tr(L"Pobierz ten port ze strony autora, a potem dodaj grę przez Dodaj grę.");
            else if (app.soon) ui.status = tr(L"Autor nie wydał jeszcze tego portu.");
            else if (!offered) ui.status = tr(L"Ten port nie ma wersji dla Twojego systemu.");
            else if (!can) ui.status = tr(L"Skan uznał ten plik za szkodliwy. Launcher go nie zainstaluje.");
        }
        if (ui.status.empty() && last != r.last.end()) if (auto text = errorText(last->second); !text.empty()) { ui.status = std::move(text); ui.failed = true; }
        if (r.catalog && !r.confirm) if (const auto versions = recomp::versionsOf(*r.catalog, app, host); versions.size() > 1) {
            Row title; title.heading = true; title.title = tr(L"Inne porty tej gry"); ui.rows.push_back(std::move(title));
            for (const auto index : versions) {
                const auto& other = r.catalog->apps[index];
                if (other.id == app.id) continue;
                Row row{Act::version, static_cast<int>(index), other.name, joined({other.author, wideLenient(other.version), size_text::grouped(other.downloads) + L" " + tr(L"pobrań")}), {}, Mark::none, false};
                if (recompState().find(other.id)) row.chips.push_back(tr(L"Zainstalowane"));
                if (const auto its = recomp::systemFor(other, host); its && other.build(*its).easy) row.chips.push_back(tr(L"Prosta instalacja"));
                ui.rows.push_back(std::move(row));
            }
            if (ui.rows.size() == 1) ui.rows.clear();
        }
    } else if (ui.stage == Stage::files && r.manifest) {
        const auto& manifest = *r.manifest;
        ui.eyebrow = joined({tr(L"Instalacja"), origin});
        if (nx) switchNeeds();
        const bool able = !nx || nxnative::able(r.nx.machine);
        ui.subtitle = manifest.inputs.empty() ? tr(L"Wybierz, jak przygotować grę.") : tr(L"Upuść plik ze swoją kopią gry na okno albo wskaż go z listy.");
        std::map<std::string, std::filesystem::path> usable;
        for (size_t i = 0; i < manifest.inputs.size(); ++i) {
            auto input = manifest.inputs[i];
            if (nx) std::tie(input.label, input.help) = switchInput(input.id, app);
            Row row{Act::input, static_cast<int>(i), input.label.empty() ? std::wstring(tr(L"Twoja kopia gry")) : input.label, input.help, {}, Mark::empty, false};
            if (r.checking.contains(input.id)) { row.mark = Mark::checking; row.note = tr(L"Sprawdzam, czy to ta gra…"); }
            else if (const auto given = r.given.find(input.id); given != r.given.end()) {
                const auto checked = r.checked.find(input.id);
                std::tie(row.note, row.mark) = checkText(checked == r.checked.end() ? recomp::Checked{recomp::Verdict::unchecked, {}} : checked->second, given->second);
                if (row.mark == Mark::good && input.check.nx == "keys") row.note = given->second.filename().wstring() + L"  ·  " + tr(L"plik kluczy w porządku");
                if (row.mark != Mark::bad) usable[input.id] = given->second;
            } else {
                if (input.optional) row.chips.push_back(tr(L"Opcjonalne"));
                if (input.folder) row.chips.push_back(tr(L"Folder"));
                if (row.note.empty()) {
                    std::vector<std::wstring> of;
                    for (const auto& pack : manifest.games) if (std::find(input.games.begin(), input.games.end(), pack.id) != input.games.end()) of.push_back(pack.name);
                    row.note = of.empty() ? std::wstring(tr(L"Wskaż plik")) : of.size() == 1 ? of.front() : std::wstring(tr(L"Wspólne dla kilku gier zestawu"));
                }
                // The kinds of file in the second line: a name often fills the first one.
                std::wstring kinds;
                for (size_t k = 0; k < input.extensions.size() && k < 4; ++k) kinds += (k ? L" ." : L"  ·  .") + wideLenient(input.extensions[k]);
                row.note += kinds;
            }
            ui.rows.push_back(std::move(row));
        }
        for (size_t i = 0; i < manifest.options.size(); ++i) {
            auto option = manifest.options[i];
            if (nx) std::tie(option.label, option.note) = switchOption(option.id);
            ui.rows.push_back({Act::option, static_cast<int>(i), option.label, option.note, {}, r.options.contains(option.id) ? Mark::on : Mark::off, false});
        }
        if (!installed) ui.rows.push_back({Act::root, 0, tr(L"Folder instalacji"), (recompRoot() / wideLenient(app.id)).wstring(), {tr(L"Zmień")}, Mark::none, false});
        const bool ready = able && r.checking.empty() && recomp::complete(manifest, usable);
        ui.loaded = !usable.empty();
        ui.failed = std::any_of(ui.rows.begin(), ui.rows.end(), [](const auto& row) { return row.mark == Mark::bad; });
        if (last != r.last.end() && last->second.error == recomp::Error::input) { ui.status = errorText(last->second); ui.failed = true; }
        button(Act::start, nx ? tr(L"Zbuduj grę") : tr(L"Dalej"), true, false, ready);
        if (nx && ui.status.empty()) ui.notice = true, ui.status = tr(L"Zwykle 30–60 minut. Potrzeba 10 GB i dwa razy tyle miejsca, ile zajmuje gra. Możesz grać dalej.");
        if (!installed && !ready && !nx) button(Act::later, tr(L"Pobierz, pliki wskażę później"));
        button(Act::back, tr(L"Wstecz"));
    } else if (ui.stage == Stage::settings) {
        ui.eyebrow = tr(L"Ustawienia gry"); ui.loaded = true;
        ui.subtitle = tr(L"Zmiany zadziałają od następnego uruchomienia.");
        switchSettingsRows();
        button(Act::back, tr(L"Gotowe"), true); button(Act::defaults, tr(L"Przywróć domyślne"));
    } else if (ui.stage == Stage::running) {
        ui.eyebrow = joined({tr(L"Instalacja"), origin});
        ui.subtitle = nx ? tr(L"Możesz schować to okno i grać dalej. Postęp zobaczysz w zakładce Pobieranie i instalacja.") : joined({app.name, wideLenient(app.size)});
        if (working) {
            const auto& job = *r.job;
            std::vector<recomp::Phase> phases;
            if (nx) phases = {recomp::Phase::download, recomp::Phase::files, recomp::Phase::prepare};
            else if (job.request.download) phases = {recomp::Phase::download, recomp::Phase::verify, recomp::Phase::unpack};
            const auto manifest = nx ? std::nullopt : recomp::parseManifest(manifestOf(app, installed, system), system);
            if (manifest && !job.request.inputs.empty()) phases.push_back(recomp::Phase::files);
            if (manifest && manifest->prepare) phases.push_back(recomp::Phase::prepare);
            phases.push_back(recomp::Phase::finish);
            for (const auto phase : phases) {
                const auto now = nx && (job.progress.phase == recomp::Phase::verify || job.progress.phase == recomp::Phase::unpack) ? recomp::Phase::download : job.progress.phase;
                ui.steps.push_back({nx ? switchPhase(phase) : phaseText(phase), phase < now ? 2 : phase == now ? 1 : 0, phaseGlyph(phase)});
            }
            ui.loaded = !job.request.inputs.empty();
            ui.progress = job.progress.total ? static_cast<float>(static_cast<double>(job.progress.done) / static_cast<double>(job.progress.total)) : -2;
            if (job.progress.phase == recomp::Phase::download || job.progress.phase == recomp::Phase::unpack || (job.progress.phase == recomp::Phase::files && job.progress.total))
                ui.status = job.progress.total ? size_text::of(job.progress.done) + L" / " + (job.progress.approximate ? L"~" : L"") + size_text::of(job.progress.total) : std::wstring{};
            if (!job.progress.text.empty()) ui.status = joined({job.progress.text, ui.status});
            if (ui.status.empty()) ui.status = (nx ? switchPhase(job.progress.phase) : phaseText(job.progress.phase)) + L"…";
            ui.facts.emplace_back(tr(L"Folder gry"), recomp::gameFolder(job.request.root, job.request.app).wstring());
        }
        button(Act::hide, nx ? tr(L"Ukryj, buduj w tle") : tr(L"Ukryj, instaluj w tle"), true);
        button(Act::cancel, tr(L"Przerwij"));
    } else { // Stage::done
        ui.eyebrow = joined({tr(L"Instalacja"), origin});
        const auto error = last == r.last.end() ? std::wstring{} : errorText(last->second);
        if (!error.empty()) {
            ui.subtitle = tr(L"Nie udało się");
            ui.status = error; ui.failed = true; ui.loaded = false;
            button(Act::retry, tr(L"Spróbuj ponownie"), true);
            if (r.manifest && !r.manifest->inputs.empty()) button(Act::setup, tr(L"Wskaż inne pliki"));
            button(Act::back, tr(L"Zamknij"));
        } else {
            const bool ready = installed && installed->ready;
            ui.subtitle = ready ? tr(L"Zainstalowane i dodane do biblioteki.") : tr(L"Pobrane. Został jeszcze jeden krok.");
            ui.loaded = true;
            if (ready && installed->games.size() > 1) {
                Row title; title.heading = true; title.title = tr(L"Wybierz grę"); ui.rows.push_back(std::move(title));
                for (size_t i = 0; i < installed->games.size(); ++i) ui.rows.push_back({Act::play, static_cast<int>(i), std::get<1>(installed->games[i]), {}, {}, Mark::none, false});
            } else if (!nx && (!installed || installed->manifest.empty()) && (!app.needs.empty() || !app.steps.empty())) {
                // A port without a setup description: its author's own steps.
                Row title; title.heading = true; title.title = tr(L"Zanim zagrasz"); ui.rows.push_back(std::move(title));
                if (!app.needs.empty()) ui.rows.push_back({Act::none, 0, app.needs, {}, {}, Mark::none, false});
                for (size_t i = 0; i < app.steps.size(); ++i) ui.rows.push_back({Act::none, 0, std::to_wstring(i + 1) + L". " + app.steps[i], {}, {}, Mark::none, false});
            }
            if (ready && ui.rows.empty()) { // What was done, and where it is.
                for (const auto* label : nx ? std::initializer_list<const wchar_t*>{tr(L"Twoje pliki"), tr(L"Budowanie gry"), tr(L"W bibliotece")}
                                            : std::initializer_list<const wchar_t*>{tr(L"Pobrana i sprawdzona"), tr(L"W bibliotece")}) ui.steps.push_back({label, 2});
                if (!installed->version.empty()) ui.facts.emplace_back(tr(L"Wersja"), wideLenient(installed->version));
                ui.facts.emplace_back(tr(L"Folder gry"), installed->folder.wstring());
            }
            if (ready && installed->games.size() < 2) button(Act::play, tr(L"Graj"), true);
            else if (installed && !ready) button(last != r.last.end() && last->second.installer ? Act::installer : Act::setup,
                                                 last != r.last.end() && last->second.installer ? tr(L"Uruchom instalator") : tr(L"Wskaż pliki"), true);
            button(Act::folder, tr(L"Otwórz folder"));
            button(Act::back, tr(L"Zamknij"));
        }
    }

    // The focus, back where it was; on a new stage the way forward.
    ui.focus = on_back ? focus_back : 0;
    bool kept = on_back;
    if (focused != Act::none) {
        if (on_row) { for (size_t i = 0; i < ui.rows.size(); ++i) if (ui.rows[i].act == focused && ui.rows[i].index == focused_index) { ui.focus = focus_rows + static_cast<int>(i); kept = true; } }
        else for (size_t i = 0; i < ui.buttons.size(); ++i) if (ui.buttons[i].act == focused) { ui.focus = static_cast<int>(i); kept = true; break; }
    }
    if (!kept) {
        for (size_t i = 0; ui.focus == 0 && i < ui.buttons.size(); ++i) if (ui.buttons[i].enabled) { ui.focus = static_cast<int>(i); break; } // Past a greyed one.
        if (ui.stage == Stage::files) for (size_t i = 0; i < ui.rows.size(); ++i) if (ui.rows[i].mark == Mark::empty || ui.rows[i].mark == Mark::bad) { ui.focus = focus_rows + static_cast<int>(i); break; }
        if (ui.stage == Stage::settings) for (size_t i = 0; i < ui.rows.size(); ++i) if (ui.rows[i].actionable()) { ui.focus = focus_rows + static_cast<int>(i); break; }
        if (ui.focus < focus_rows && ui.buttons.empty()) ui.focus = focus_back;
    }
    recompLayout().reveal(ui);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

recomps_ui::Layout Launcher::recompLayout() const { const auto view = dialogViewport(); return {view.width, view.height, 0.40f, recomps_.ui.wide}; }

void Launcher::recompStage(Stage stage) {
    auto& ui = recomps_.ui;
    if (ui.stage == Stage::settings && stage != Stage::settings) switchSettingsSave();
    ui.stage = stage; ui.focus = -2; ui.hover = -2; ui.first = 0; ++ui.shown;
    ui.rows.clear(); ui.buttons.clear();
    composeRecomp();
}

// The installer's first card: the files the port asks for, with those already known filled in.
void Launcher::recompSetup() {
    auto& r = recomps_;
    const auto app = recompApp(r.ui.id);
    if (!app) return;
    auto* installed = recompState().find(app->id);
    const auto system = installed ? installed->system : recomp::systemFor(*app, recomp::hostSystem()).value_or(recomp::hostSystem());
    r.manifest = recomp::parseManifest(app->engine.empty() ? manifestOf(*app, installed, system) : app->mac.manifest, system);
    if (!r.manifest || (r.manifest->inputs.empty() && r.manifest->options.empty())) { recompStart(true); return; }
    if (r.given.empty() && installed) r.given = installed->inputs;
    if (r.options.empty()) {
        if (installed && !installed->options.empty()) r.options = installed->options;
        else for (const auto& option : r.manifest->options) if (option.on) r.options.insert(option.id);
    }
    if (!app->engine.empty() && r.given.empty()) if (const auto owned = r.nx.owned.find(app->id); owned != r.nx.owned.end()) { // Found in the player's folder.
        for (const auto& [id, path] : {std::pair{"game", owned->second.base}, {"update", owned->second.update}, {"dlc", owned->second.dlc}}) if (!path.empty() && r.manifest->input(id)) r.given[id] = path;
    }
    if (!app->engine.empty() && r.manifest->input("keys") && !r.given.contains("keys")) // Where NX Play and others keep it too.
        if (const char* home = std::getenv("HOME")) if (const auto keys = std::filesystem::path(home) / ".switch" / "prod.keys"; file_io::isFile(keys)) r.given["keys"] = keys;
    recompStage(Stage::files);
    std::vector<std::pair<std::string, std::filesystem::path>> known;
    for (const auto& [id, path] : r.given) if (!r.checked.contains(id) && r.manifest->input(id)) known.emplace_back(id, path);
    if (!known.empty()) recompGive(std::move(known));
}

// Files for the port's inputs; an empty id: whichever input suits the file. Looked at on a worker (network drives, hashes).
void Launcher::recompGive(std::vector<std::pair<std::string, std::filesystem::path>> files) {
    auto& r = recomps_;
    if (!r.ui.open || r.ui.stage != Stage::files || !r.manifest || files.empty()) return;
    if (!r.check_cancel || r.check_cancel->load()) r.check_cancel = std::make_shared<std::atomic_bool>(false);
    for (const auto& [id, path] : files) {
        if (!id.empty()) { r.checking.insert(id); continue; }
        for (const auto& input : r.manifest->inputs) if (!r.given.contains(input.id)) { r.checking.insert(input.id); break; } // Something is seen to happen at once.
    }
    if (r.last.contains(r.ui.id) && r.last[r.ui.id].error == recomp::Error::input) r.last.erase(r.ui.id);
    composeRecomp();
    struct Found { std::string id; std::filesystem::path path; recomp::Checked checked; };
    const auto number = r.check_number;
    if (!runOnWorker([manifest = *r.manifest, files, given = r.given, cancel = r.check_cancel, alive = alive_]() mutable {
            std::vector<Found> found;
            for (auto& [id, path] : files) {
                if (cancel->load() || !alive->load()) break;
                if (id.empty()) { const int at = recomp::inputFor(manifest, path, given); if (at < 0) continue; id = manifest.inputs[static_cast<size_t>(at)].id; }
                const auto* input = manifest.input(id);
                if (!input) continue;
                given[id] = path;
                found.push_back({id, path, recomp::checkInput(*input, path, [&] { return cancel->load() || !alive->load(); })});
            }
            return found;
        }, [number](Launcher& app, std::optional<std::vector<Found>> found) {
            auto& r = app.recomps_;
            if (number != r.check_number) return;
            r.checking.clear();
            bool good = false;
            if (found) for (auto& item : *found) { good |= item.checked.usable(); r.given[item.id] = item.path; r.checked[item.id] = item.checked; }
            if (!found || found->empty()) app.showNotification(NotificationKind::error, tr(L"Ten plik nie pasuje do tej gry"), r.ui.title);
            else if (good) app.audio_.context();
            app.composeRecomp();
            // Everything is there: the focus waits on "Dalej".
            if (good && r.ui.stage == Stage::files && !r.ui.buttons.empty() && r.ui.buttons.front().enabled) { r.ui.focus = 0; InvalidateRect(app.hwnd_, nullptr, FALSE); }
        })) { r.checking.clear(); composeRecomp(); }
}

// Files dropped on the window while the screen is open.
void Launcher::recompDrop(const std::vector<std::filesystem::path>& files) {
    auto& r = recomps_;
    if (files.empty() || !r.ui.open) return;
    SetForegroundWindow(hwnd_);
    if (r.ui.stage == Stage::game && !(r.job && r.job->request.app.id == r.ui.id)) {
        const bool can = std::any_of(r.ui.buttons.begin(), r.ui.buttons.end(), [](const auto& item) { return item.act == Act::install || item.act == Act::setup; });
        const auto app = recompApp(r.ui.id);
        const auto system = app ? recomp::systemFor(*app, recomp::hostSystem()) : std::nullopt;
        // Only when the port asks for files: a drop never starts a download by itself.
        const auto manifest = app && system ? recomp::parseManifest(manifestOf(*app, recompState().find(app->id), *system), *system) : std::nullopt;
        if (can && manifest && !manifest->inputs.empty()) recompSetup();
    }
    if (r.ui.stage != Stage::files) return;
    std::vector<std::pair<std::string, std::filesystem::path>> given;
    for (const auto& file : files) if (given.size() < 64) given.emplace_back(std::string{}, file);
    recompGive(std::move(given));
}

void Launcher::recompPick(int index) {
    auto& r = recomps_;
    if (!r.manifest || index < 0 || index >= static_cast<int>(r.manifest->inputs.size())) return;
    const auto& input = r.manifest->inputs[static_cast<size_t>(index)];
    file_browser::Request request;
    request.mode = input.file ? file_browser::Mode::file : file_browser::Mode::folder;
    const auto app = recompApp(r.ui.id);
    request.title = app && !app->engine.empty() ? switchInput(input.id, *app).first : input.label.empty() ? std::wstring(tr(L"Twoja kopia gry")) : input.label;
    for (const auto& extension : input.extensions) request.extensions.push_back(L"." + wideLenient(extension));
    request.filter_label = tr(L"Pliki tej gry");
    request.all_files_option = input.file;
    request.folder_option = input.file && input.folder;
    if (const auto given = r.given.find(input.id); given != r.given.end()) request.initial = given->second.parent_path();
    openFileBrowser(std::move(request), [this, number = r.check_number, id = input.id](const std::filesystem::path& path) {
        if (path.empty() || number != recomps_.check_number) return;
        recompGive({{id, path}});
    });
}

// ---- Installing ---------------------------------------------------------------------------------

void Launcher::recompStart(bool with_files) {
    auto& r = recomps_;
    const auto app = recompApp(r.ui.id);
    if (!app) return;
    const auto* installed = recompState().find(app->id);
    if (installed && recompRunning(*installed)) { showNotification(NotificationKind::error, app->title(), tr(L"Najpierw zamknij grę.")); return; }
    const auto offered = recomp::systemFor(*app, recomp::hostSystem());
    if (!installed && !offered) return;
    launcher_state::Recomps::Job job;
    job.request.app = *app;
    job.request.system = installed ? installed->system : *offered;
    job.request.root = recompRoot(); job.request.config = recompsFolder();
    if (with_files) for (const auto& [id, path] : r.given) {
        const auto checked = r.checked.find(id);
        if (checked == r.checked.end() || checked->second.usable()) job.request.inputs[id] = path;
    }
    if (installed && r.given.empty()) job.request.inputs = installed->inputs;
    job.request.options = r.options.empty() && installed ? installed->options : r.options;
    if (installed) job.request.previous = *installed;
    // Installed already and nothing newer: only the setup again.
    job.request.download = !installed || recomp::updateAvailable(*installed, *app);
    job.number = ++r.next_number;
    r.last.erase(app->id);
    const bool queued = r.job.has_value();
    std::erase_if(r.queue, [&](const auto& other) { return other.request.app.id == app->id; });
    r.queue.push_back(std::move(job));
    audio_.context();
    recompPump();
    if (queued) { showNotification(NotificationKind::launch, tr(L"Dodano do kolejki pobierania"), app->title()); recompStage(Stage::game); }
    else recompStage(r.job ? Stage::running : Stage::game);
    storeHubRefresh();
}

std::vector<const recomp::App*> Launcher::recompUpdates() const {
    std::vector<const recomp::App*> result;
    const auto& r = recomps_;
    if (!r.catalog) return result;
    for (const auto& game : r.installed.games) {
        const auto* app = r.catalog->find(game.id);
        if (!app || !game.ready || !recomp::updateAvailable(game, *app) || recomp::blocked(app->build(game.system)) || recompRunning(game)) continue;
        if ((r.job && r.job->request.app.id == game.id) || std::any_of(r.queue.begin(), r.queue.end(), [&](const auto& job) { return job.request.app.id == game.id; })) continue;
        // A release that asks for more files is updated on its own page.
        const auto manifest = recomp::parseManifest(app->build(game.system).manifest, game.system);
        if (!manifest || recomp::complete(*manifest, game.inputs)) result.push_back(app);
    }
    return result;
}

void Launcher::recompUpdateAll() {
    auto& r = recomps_;
    const auto updates = recompUpdates();
    for (const auto* app : updates) {
        const auto* installed = recompState().find(app->id);
        launcher_state::Recomps::Job job;
        job.request.app = *app;
        job.request.system = installed->system;
        job.request.root = recompRoot(); job.request.config = recompsFolder();
        job.request.inputs = installed->inputs; job.request.options = installed->options;
        job.request.previous = *installed;
        job.number = ++r.next_number;
        r.last.erase(app->id);
        r.queue.push_back(std::move(job));
    }
    if (updates.empty()) { navigationBoundary(); return; }
    audio_.context();
    recompPump();
    showNotification(NotificationKind::launch, tr(L"Dodano do kolejki pobierania"), counts::games(updates.size()));
    storeHubRefresh();
}

// The next waiting installation, once nothing runs.
void Launcher::recompPump() {
    auto& r = recomps_;
    if (r.job || r.queue.empty() || closing_) return;
    r.job = std::move(r.queue.front());
    r.queue.pop_front();
    const auto number = r.job->number;
    const auto post = uiPost();
    const bool started = runOnWorker([request = r.job->request, cancel = r.job->cancel, alive = alive_, post, number, make = recomp_services_] {
        // A few updates a second are enough for the eye; a new phase shows at once.
        auto phase = std::make_shared<std::optional<recomp::Phase>>();
        auto told = std::make_shared<uint64_t>(0);
        const auto progress = [=](const recomp::Progress& value) {
            const auto now = GetTickCount64();
            if (*phase == value.phase && now - *told < 120) return;
            *phase = value.phase; *told = now;
            post([number, value](Launcher& app) {
                auto& r = app.recomps_;
                if (!r.job || r.job->number != number) return;
                r.job->progress = value;
                app.recompsTiles();
                if (r.ui.open && r.ui.id == r.job->request.app.id && (r.ui.stage == Stage::running || (r.ui.stage == Stage::game && !r.confirm))) app.composeRecomp();
            });
        };
        const auto cancelled = [cancel, alive] { return cancel->load() || !alive->load(); };
        return recomp::install(request, make ? make(cancelled, progress) : recomp::systemServices(cancelled, progress));
    }, [number](Launcher& app, std::optional<recomp::Outcome> outcome) {
        if (!outcome) { outcome.emplace(); outcome->error = recomp::Error::storage; }
        app.recompFinished(number, std::move(*outcome));
    });
    if (!started) r.job.reset();
}

void Launcher::recompFinished(uint32_t number, recomp::Outcome outcome) {
    auto& r = recomps_;
    if (!r.job || r.job->number != number) return;
    const auto request = std::move(r.job->request);
    r.job.reset();
    const auto& id = request.app.id;
    const auto name = request.app.title();
    auto& state = recompState();
    // Files in place are remembered however the setup went; a download that failed changed nothing.
    const bool placed = !outcome.game.files.empty() && (outcome.ok() || !request.previous || outcome.game.tag != request.previous->tag || !request.download);
    if (placed) {
        auto* known = state.find(id);
        if (!known) { state.games.push_back({}); known = &state.games.back(); }
        *known = outcome.game;
        if (known->ready) recompRegister(*known);
        if (!recomp::saveState(state, recompsFolder())) showNotification(NotificationKind::error, name, tr(L"Nie udało się zapisać listy zainstalowanych recompów."));
        rebuildCustomLibrary(); applyCustomGames(); // Its environment.
    }
    if (outcome.error == recomp::Error::cancelled) r.last.erase(id); else r.last[id] = outcome;
    const auto* installed = state.find(id);
    const bool open = r.ui.open && r.ui.id == id;
    if (outcome.ok() && installed && installed->ready) downloadFinished(name, recompLibraryGame(*installed, installed->games.empty() ? std::string{} : std::get<0>(installed->games.front())));
    else if (outcome.ok() && !open) showNotification(NotificationKind::download, name, tr(L"Pobrane. Dokończ instalację w Recompach."));
    else if (!outcome.ok() && outcome.error != recomp::Error::cancelled && !open) showNotification(NotificationKind::error, name, errorText(outcome));
    if (open && r.ui.stage != Stage::files) {
        if (outcome.error == recomp::Error::cancelled) recompStage(Stage::game);
        else if (outcome.error == recomp::Error::input && r.manifest) { r.checked[outcome.input] = {recomp::Verdict::wrong_game, {}}; recompStage(Stage::files); }
        else recompStage(Stage::done);
    }
    storeHubRefresh();
    recompPump();
}

void Launcher::recompCancel(const std::string& id) {
    auto& r = recomps_;
    std::erase_if(r.queue, [&](const auto& job) { return job.request.app.id == id; });
    if (r.job && r.job->request.app.id == id) r.job->cancel->store(true);
    if (r.ui.open) composeRecomp();
    storeHubRefresh();
}

void Launcher::recompUninstall(const std::string& id) {
    auto& r = recomps_;
    const auto* installed = recompState().find(id);
    if (!installed || (r.job && r.job->request.app.id == id)) return;
    if (recompRunning(*installed)) { showNotification(NotificationKind::error, installed->name, tr(L"Najpierw zamknij grę.")); return; }
    r.confirm = false;
    if (!runOnWorker([game = *installed, folder = recompsFolder()] { return recomp::uninstall(game, folder, static_cast<int64_t>(unix_time::now())); },
                     [id](Launcher& app, std::optional<bool> done) {
            auto& r = app.recomps_;
            auto& state = app.recompState();
            const auto* game = state.find(id);
            if (!game) return;
            const auto name = game->name;
            if (!done || !*done) { app.showNotification(NotificationKind::error, name, tr(L"Nie udało się odinstalować.")); if (r.ui.open) app.composeRecomp(); return; }
            const auto library = game->library;
            std::erase_if(state.games, [&](const auto& item) { return item.id == id; });
            r.last.erase(id);
            recomp::saveState(state, recompsFolder());
            for (const auto& [pack, entry] : library) app.removeCustomGame(entry);
            app.showNotification(NotificationKind::download, tr(L"Odinstalowano"), name);
            if (r.ui.open && r.ui.id == id) app.recompStage(Stage::game);
            app.storeHubRefresh();
        })) return;
    composeRecomp();
}

// ---- Keys, pad and mouse ------------------------------------------------------------------------

void Launcher::recompAct(Act act, int index) {
    if (pluginOfferOpen()) { pluginOfferAct(act, index); return; }
    auto& r = recomps_;
    const auto id = r.ui.id;
    const auto app = recompApp(id);
    if (!app) return;
    const auto* installed = recompState().find(id);
    const auto open = [&](const GameAction& action, const wchar_t* problem) { if (execute_(hwnd_, action) <= 32) showNotification(NotificationKind::error, problem, action.target); };
    switch (act) {
    case Act::none: return;
    case Act::install: case Act::setup:
        if (r.job && r.job->request.app.id == id) recompStage(Stage::running); else recompSetup();
        return;
    case Act::update: { // The files are known already: straight on, unless the new version asks for more.
        const auto manifest = recomp::parseManifest(app->build(installed ? installed->system : recomp::hostSystem()).manifest, installed ? installed->system : recomp::hostSystem());
        if (installed && manifest && !recomp::complete(*manifest, installed->inputs)) recompSetup(); else recompStart(false);
        return;
    }
    case Act::start: recompStart(true); return;
    case Act::later: r.given.clear(); recompStart(false); return;
    case Act::retry: recompStart(true); return;
    case Act::play: recompPlay(id, installed && index >= 0 && r.ui.focus >= focus_rows && index < static_cast<int>(installed->games.size()) ? std::get<0>(installed->games[static_cast<size_t>(index)]) : std::string{}); return;
    case Act::cancel: recompCancel(id); return;
    case Act::hide: recompStage(Stage::game); return;
    case Act::page: openGlanceBrowser(recomp::projectUrl(*app)); return;
    case Act::folder: if (installed) open(GameAction{installed->folder.wstring(), {}, {}, ActionKind::open_client}, tr(L"Nie można otworzyć folderu")); return;
    case Act::settings:
        switchSettingsOpen();
        return;
    case Act::setting: switchSettingsMove(index, 1); return;
    case Act::defaults: for (auto& one : r.nx.settings) one.value = one.fallback; r.nx.settings_changed = true; composeRecomp(); return;
    case Act::need: {
        const auto needs = nxnative::needs(r.nx.machine);
        if (index < 0 || index >= static_cast<int>(needs.size())) return;
        using Kind = nxnative::Need::Kind;
        const auto kind = needs[static_cast<size_t>(index)].kind;
        openGlanceBrowser(kind == Kind::xcode ? nxnative::xcode_page : kind == Kind::brew ? nxnative::brew_page : kind == Kind::system ? nxnative::system_page : nxnative::project_page);
        return;
    }
    case Act::issue: if (index >= 0 && index < static_cast<int>(app->issues.size())) openGlanceBrowser(app->issues[static_cast<size_t>(index)].second); return;
    case Act::installer: { // The author's own setup program: only on the player's word.
        if (!installed) return;
        for (const auto& name : installed->files) {
            const auto lower = ascii_text::lower(name);
            if (lower.ends_with(".msi") || lower.ends_with(".exe")) { open(GameAction{(installed->folder / wideLenient(name)).wstring(), {}, installed->folder, ActionKind::open_client}, tr(L"Nie udało się uruchomić instalatora.")); return; }
        }
        return;
    }
    case Act::uninstall: r.confirm = true; r.ui.focus = 0; r.ui.buttons.clear(); composeRecomp(); return;
    case Act::uninstall_yes: recompUninstall(id); return;
    case Act::back: recompBack(); return;
    case Act::version: if (r.catalog && index >= 0 && index < static_cast<int>(r.catalog->apps.size())) openRecomp(r.catalog->apps[static_cast<size_t>(index)].id); return;
    case Act::input: recompPick(index); return;
    case Act::option:
        if (r.manifest && index >= 0 && index < static_cast<int>(r.manifest->options.size())) {
            const auto& option = r.manifest->options[static_cast<size_t>(index)].id;
            if (!r.options.erase(option)) r.options.insert(option);
            composeRecomp();
        }
        return;
    case Act::root: {
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = tr(L"Wybierz folder na recompy");
        request.initial = recompRoot();
        openFileBrowser(std::move(request), [this](const std::filesystem::path& folder) {
            if (folder.empty()) return;
            recompState().root = folder;
            recomp::saveState(recompState(), recompsFolder());
            composeRecomp();
        });
        return;
    }
    }
}

void Launcher::recompAccept() {
    auto& ui = recomps_.ui;
    if (ui.focus == focus_back) { recompBack(); return; }
    if (ui.focus >= focus_rows) {
        const auto at = static_cast<size_t>(ui.focus - focus_rows);
        if (at < ui.rows.size() && ui.rows[at].actionable()) { const auto row = ui.rows[at]; audio_.navigate(); recompAct(row.act, row.index); }
        return;
    }
    if (ui.focus < 0 || ui.focus >= static_cast<int>(ui.buttons.size())) return;
    const auto button = ui.buttons[static_cast<size_t>(ui.focus)];
    if (!button.enabled) { navigationBoundary(); return; }
    audio_.navigate();
    recompAct(button.act, -1);
}

void Launcher::recompBack() {
    auto& r = recomps_;
    audio_.navigate();
    if (r.confirm) { r.confirm = false; r.ui.focus = -2; composeRecomp(); return; }
    if (r.ui.stage == Stage::game) { closeRecomp(); return; }
    recompStage(Stage::game); // An installation under way goes on without its card.
}

void Launcher::recompKey(WPARAM key, bool repeated) {
    auto& r = recomps_;
    if (!r.ui.open) return;
    if (key == VK_F8 && !repeated) { togglePerformance(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    const int dx = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : 0, dy = key == VK_UP ? -1 : key == VK_DOWN || key == VK_TAB ? 1 : 0;
    if (dx && r.ui.stage == Stage::settings && r.ui.focus >= focus_rows) { // ◀ ▶ change the value.
        const auto& row = r.ui.rows[static_cast<size_t>(r.ui.focus - focus_rows)];
        if (row.act == Act::setting) { audio_.navigate(); switchSettingsMove(row.index, dx); }
        return;
    }
    if (dx || dy) {
        const auto layout = recompLayout();
        const int next = layout.step(r.ui, dx, dy);
        if (next == r.ui.focus) { if (!repeated) navigationBoundary(); else audio_.edge(); return; }
        r.ui.focus = next;
        layout.reveal(r.ui);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if ((key == VK_ESCAPE || key == VK_BACK) && !repeated) recompBack();
    else if ((key == VK_RETURN || key == VK_SPACE) && !repeated) recompAccept();
    else if (key == VK_DELETE && !repeated && r.ui.stage == Stage::files && r.manifest && r.ui.focus >= focus_rows && r.ui.focus - focus_rows < static_cast<int>(r.ui.rows.size())) {
        const auto& row = r.ui.rows[static_cast<size_t>(r.ui.focus - focus_rows)]; // Takes the file back out.
        if (row.act != Act::input) return;
        const auto& input = r.manifest->inputs[static_cast<size_t>(row.index)].id;
        r.given.erase(input); r.checked.erase(input);
        composeRecomp();
    }
}

void Launcher::recompClick(float x, float y) {
    auto& ui = recomps_.ui;
    const auto layout = recompLayout();
    const int hit = layout.hit(ui, x, y);
    if (hit == -2) { // The empty drive is a button too: it asks for the first missing file.
        if (ui.stage == Stage::files && layout.stage().contains(x, y))
            for (const auto& row : ui.rows) if (row.act == Act::input && (row.mark == Mark::empty || row.mark == Mark::bad)) { recompPick(row.index); return; }
        return;
    }
    ui.focus = hit;
    recompAccept();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::recompPointer(float x, float y) {
    auto& ui = recomps_.ui;
    const int hit = recompLayout().hit(ui, x, y);
    if (ui.hover != hit) { ui.hover = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
}

void Launcher::recompWheel(int rows) {
    auto& ui = recomps_.ui;
    const int first = std::clamp(ui.first + rows, 0, recompLayout().lastFirst(ui));
    if (first != ui.first) { ui.first = first; InvalidateRect(hwnd_, nullptr, FALSE); }
}
