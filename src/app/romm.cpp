// RomM (src/library/romm.hpp): a tab of the Stores with the player's own ROM server, once Ustawienia →
// Emulacja → Serwer RomM knows it. A game is brought into its console's folder of the ROM folder, one at a
// time, and joins the library with the next scan. The server is only ever read.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../i18n/size_text.hpp"
#include "../library/emulation_scan.hpp"
#include "../library/game_index.hpp"
#include "../model/counts.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

using namespace settings_ui;
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;

namespace {
constexpr const wchar_t* secret_file = L"romm_server.txt";
constexpr size_t most_shown = 480; // Tiles of one console or search; a longer list asks for a narrower search.
constexpr uint64_t fresh_ms = 10 * 60 * 1000;

std::filesystem::path cacheFile() { return userConfigDirectory() / L"cache" / L"romm-library.json"; }
plugin_ui::Row heading(std::wstring title, std::wstring meta = {}) {
    plugin_ui::Row row{std::move(title), {}, {}, {}, true};
    row.meta = std::move(meta);
    return row;
}
std::wstring problem(romm::Error error) {
    switch (error) {
    case romm::Error::none: case romm::Error::cancelled: return {};
    case romm::Error::unreachable: return tr(L"Serwer nie odpowiada. Sprawdź adres i czy jest włączony. Poza siecią domową potrzebny jest adres https.");
    case romm::Error::not_romm: return tr(L"Pod tym adresem nie ma serwera RomM.");
    case romm::Error::code: return tr(L"Serwer nie zna tego kodu. Kod działa przez minutę, utwórz nowy.");
    case romm::Error::refused: return tr(L"Serwer nie przyjmuje już tego połączenia. Połącz się ponownie w ustawieniach emulacji.");
    case romm::Error::missing: return tr(L"Tej gry nie ma już na serwerze.");
    case romm::Error::damaged: return tr(L"Odpowiedź serwera jest niepełna. Spróbuj ponownie.");
    case romm::Error::space: return tr(L"Za mało miejsca na dysku.");
    case romm::Error::storage: return tr(L"Nie udało się zapisać plików. Sprawdź folder i uprawnienia.");
    }
    return {};
}
std::vector<std::wstring> wordsOf(const std::wstring& query) {
    std::vector<std::wstring> words;
    for (size_t at = 0; at < query.size();) {
        const auto start = query.find_first_not_of(L" \t", at);
        if (start == query.npos) break;
        const auto end = std::min(query.find_first_of(L" \t", start), query.size());
        if (auto word = game_index::fold(std::wstring_view(query).substr(start, end - start)); !word.empty()) words.push_back(std::move(word));
        at = end;
    }
    return words;
}
}

// The connection kept from before, once.
void Launcher::rommRead() {
    if (std::exchange(romm_.read, true)) return;
    romm_.server = romm::unpack(userSecret(L"LAUNCHME_ROMM_SERVER", secret_file));
    romm_.address = romm_.server.address;
}

void Launcher::rommConnect(const std::wstring& address, const std::string& code) {
    auto& r = romm_;
    if (r.connecting) return;
    r.connecting = true; r.status.clear();
    const auto generation = ++r.generation;
    struct Paired { romm::Server server; romm::Error error = romm::Error::unreachable; };
    if (!runOnWorker([address, code, services = rommServices()] { Paired out; out.error = romm::pair(address, code, out.server, services); return out; },
                     [generation](Launcher& app, std::optional<Paired> result) {
            auto& r = app.romm_;
            if (generation != r.generation) return;
            r.connecting = false;
            auto error = result ? result->error : romm::Error::unreachable;
            if (error == romm::Error::none && !saveUserSecret(secret_file, romm::pack(result->server))) error = romm::Error::storage;
            if (error != romm::Error::none) {
                r.status = problem(error);
                app.showNotification(NotificationKind::error, tr(L"Nie połączono z serwerem RomM"), r.status);
            } else {
                r.server = std::move(result->server);
                r.library.reset(); r.here.clear(); r.filter = {}; r.loaded_at = 0; r.loading = false;
                app.showNotification(NotificationKind::launch, tr(L"Połączono z serwerem RomM"), tr(L"Gry znajdziesz w sklepach, w zakładce RomM."));
                app.rommLoad(true);
            }
            if (app.settingsOpen()) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        })) r.connecting = false;
}

// The key is forgotten here; what was already brought from the server stays on the disk.
void Launcher::rommDisconnect() {
    auto& r = romm_;
    r.queue.clear();
    if (r.job) r.job->cancel->store(true);
    saveUserSecret(secret_file, L"");
    std::error_code ec;
    std::filesystem::remove(cacheFile(), ec);
    ++r.generation;
    r.server = {}; r.library.reset(); r.here.clear(); r.filter = {}; r.status.clear();
    r.loading = r.failed = r.connecting = false; r.loaded_at = 0;
}

// The list as it was kept, then as the server has it now.
void Launcher::rommLoad(bool refresh) {
    auto& r = romm_;
    if (!r.server.connected()) return;
    if (r.loading) { r.again = r.again || refresh; return; }
    if (!refresh && r.library && r.loaded_at && GetTickCount64() - r.loaded_at < fresh_ms) { rommLook(); return; }
    r.loading = true;
    const auto generation = r.generation;
    struct Loaded { std::shared_ptr<const romm::Library> library; romm::Error error = romm::Error::unreachable; };
    const auto post = uiPost();
    if (!runOnWorker([server = r.server, services = rommServices(), kept = cacheFile(), first = !r.library, post, generation, alive = alive_] {
            if (first) if (auto old = romm::parse(file_io::readText(kept, 64 * 1024 * 1024), server))
                post([generation, library = std::make_shared<const romm::Library>(std::move(*old))](Launcher& app) {
                    if (generation != app.romm_.generation || app.romm_.library) return;
                    app.romm_.library = library;
                    app.rommLook();
                    app.storeHubRefresh();
                });
            Loaded out;
            romm::Library library;
            out.error = romm::fetch(server, library, services, [alive] { return !alive->load(); });
            if (out.error != romm::Error::none) return out;
            std::error_code ec;
            std::filesystem::create_directories(kept.parent_path(), ec);
            atomic_file::write(kept, romm::serialize(library, server));
            out.library = std::make_shared<const romm::Library>(std::move(library));
            return out;
        }, [generation](Launcher& app, std::optional<Loaded> result) {
            auto& r = app.romm_;
            if (generation != r.generation) return;
            r.loading = false;
            r.error = result ? result->error : romm::Error::unreachable;
            r.failed = r.error != romm::Error::none;
            r.loaded_at = GetTickCount64();
            if (!r.failed) r.library = std::move(result->library);
            if (r.filter.platform && r.library && !r.library->platform(r.filter.platform)) r.filter.platform = 0;
            app.recomps_.picture_failed.clear();
            app.rommLook();
            app.storeHubRefresh();
            if (app.settingsOpen()) app.buildSettingsRows();
            if (std::exchange(r.again, false)) app.rommLoad(true);
        })) r.loading = false;
}

std::filesystem::path Launcher::rommFolder(const romm::Platform& platform) const {
    if (!emulation_setup_) return {};
    std::filesystem::path first;
    for (const auto& name : romm::systemNames(platform))
        if (const auto* rule = emulation_setup_->forSystem(name); rule && !rule->folder.empty()) {
            if (rule->present) return rule->folder;
            if (first.empty()) first = rule->folder;
        }
    return first;
}

// Which of the server's games the ROM folder already has, by their names there.
void Launcher::rommLook() {
    auto& r = romm_;
    if (!r.library || !emulation_setup_) return;
    if (r.looking) { r.look_again = true; return; }
    std::map<int, std::filesystem::path> folders;
    for (const auto& platform : r.library->platforms) if (auto folder = rommFolder(platform); !folder.empty()) folders.emplace(platform.id, std::move(folder));
    r.looking = true;
    if (!runOnWorker([library = r.library, folders = std::move(folders)] {
            std::map<int, std::set<std::wstring>> names;
            const auto lower = [](std::wstring text) { for (auto& c : text) c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c))); return text; };
            for (const auto& [id, folder] : folders) {
                std::error_code ec;
                auto& found = names[id];
                for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) found.insert(lower(it->path().filename().wstring()));
            }
            std::set<int64_t> here;
            for (const auto& rom : library->roms) if (const auto at = names.find(rom.platform); at != names.end() && at->second.contains(lower(rom.file))) here.insert(rom.id);
            return here;
        }, [](Launcher& app, std::optional<std::set<int64_t>> here) {
            auto& r = app.romm_;
            r.looking = false;
            const bool changed = here && *here != r.here;
            if (changed) r.here = std::move(*here);
            if (std::exchange(r.look_again, false)) app.rommLook();
            if (changed) app.storeHubRefresh();
        })) r.looking = false;
}

const Game* Launcher::rommLocal(const romm::Rom& rom) const {
    const auto* platform = romm_.library ? romm_.library->platform(rom.platform) : nullptr;
    const auto folder = platform ? rommFolder(*platform) : std::filesystem::path{};
    if (folder.empty()) return nullptr;
    const auto wanted = emulation_scan::romKey(romm::target(folder, rom));
    for (const auto& game : rom_library_) {
        const auto key = emulation_scan::romKey(game.rom);
        if (key == wanted || (key.size() > wanted.size() && key.starts_with(wanted) && key[wanted.size()] == L'\\')) return &game;
    }
    return nullptr;
}

void Launcher::rommTile(plugin_ui::Row& row, const romm::Rom& rom) const {
    const auto& r = romm_;
    row.badge.clear(); row.badge_strong = row.busy = false; row.progress = -1;
    if (r.job && r.job->rom.id == rom.id) {
        const auto& progress = r.job->progress;
        row.busy = true;
        row.progress = progress.unpacking ? -2.0f : progress.total ? static_cast<float>(static_cast<double>(progress.done) / static_cast<double>(progress.total)) : 0.0f;
        row.badge = progress.unpacking ? std::wstring(tr(L"Rozpakowywanie")) : std::wstring(tr(L"Pobieranie")) + L" " + std::to_wstring(std::min(99, static_cast<int>(row.progress * 100))) + L"%";
    } else if (std::any_of(r.queue.begin(), r.queue.end(), [&](const auto& job) { return job.rom.id == rom.id; })) row.badge = tr(L"W kolejce");
    else if (r.here.contains(rom.id)) { row.badge = tr(L"Na dysku"); row.badge_strong = true; }
}

plugin_ui::Page Launcher::rommPage() {
    auto& r = romm_;
    plugin_ui::Page page;
    page.plugin = store_hub::romm_id;
    page.title = L"RomM";
    page.tiled = page.posters = true;
    page.refresh_command = "refresh";
    page.loading = r.loading;
    plugin_ui::Row search;
    search.input = true; search.command = "search"; search.extent = 0.001f;
    search.title = tr(L"Szukaj gry…");
    page.rows.push_back(std::move(search));
    page.query = r.filter.query;
    page.search_open = !page.query.empty();
    if (!r.library) {
        page.rows.push_back(heading(r.loading || !r.failed ? std::wstring(tr(L"Czytam bibliotekę z serwera…")) : problem(r.error)));
        page.focus = page.next(1);
        return page;
    }
    const auto& library = *r.library;
    if (r.failed && !r.loading) page.status = std::wstring(tr(L"Lista z ostatniego połączenia.")) + L" " + problem(r.error);

    std::map<int, std::vector<const romm::Rom*>> consoles;
    const auto words = wordsOf(r.filter.query);
    std::map<int, size_t> totals;
    size_t fitting = 0;
    for (const auto& rom : library.roms) {
        ++totals[rom.platform];
        if (r.filter.platform && rom.platform != r.filter.platform) continue;
        if (r.filter.here && !r.here.contains(rom.id)) continue;
        if (!words.empty()) {
            const auto name = game_index::fold(rom.name);
            if (!std::all_of(words.begin(), words.end(), [&](const auto& word) { return name.find(word) != name.npos; })) continue;
        }
        consoles[rom.platform].push_back(&rom);
        ++fitting;
    }
    using Sort = launcher_state::Romm::Sort;
    if (r.filter.sort != Sort::name) for (auto& [id, list] : consoles)
        std::stable_sort(list.begin(), list.end(), [&](const auto* a, const auto* b) { return r.filter.sort == Sort::size ? a->size > b->size : a->updated > b->updated; });
    std::vector<const romm::Platform*> order;
    for (const auto& platform : library.platforms) if (totals.contains(platform.id)) order.push_back(&platform);
    std::sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->name < b->name; });

    const auto [width, minimum] = storeHubRoom(desktop_mode_, true);
    const size_t columns = static_cast<size_t>(plugin_ui::Page::columnsFor(width, minimum));
    // The front shows a line or two of each console; one console or a search shows its games.
    const bool front = !r.filter.platform && words.empty() && !r.filter.here && order.size() > 1;
    size_t room = most_shown;
    for (const auto* platform : order) {
        const auto found = consoles.find(platform->id);
        if (found == consoles.end()) continue;
        const auto& list = found->second;
        std::wstring system;
        if (emulation_setup_) for (const auto& name : romm::systemNames(*platform)) if (const auto* rule = emulation_setup_->forSystem(name)) { system = rule->platform; break; }
        const size_t lines = front ? columns * (order.size() < 4 ? 2 : 1) : room;
        const bool more = front && list.size() > lines;
        const size_t shown = std::min(list.size(), more ? lines - 1 : lines);
        if (!shown) continue;
        page.rows.push_back(heading(platform->name, size_text::grouped(list.size())));
        for (size_t i = 0; i < shown; ++i) {
            const auto& rom = *list[i];
            plugin_ui::Row row;
            row.tile = true; row.id = std::to_string(rom.id); row.command = "rom";
            row.title = rom.name;
            row.subtitle = rom.size ? size_text::of(rom.size) : platform->name;
            row.image = rom.cover;
            row.tone = romm_ui::tone(system);
            rommTile(row, rom);
            page.rows.push_back(std::move(row));
        }
        if (more) {
            plugin_ui::Row rest;
            rest.tile = rest.more = true; rest.command = "console-" + std::to_string(platform->id); rest.title = tr(L"Pokaż wszystkie");
            page.rows.push_back(std::move(rest));
        }
        if (!front) room -= shown;
    }
    if (!front && fitting > most_shown) {
        plugin_ui::Row rest{std::wstring(tr(L"Nie widać wszystkich gier: ")) + size_text::grouped(fitting - most_shown), tr(L"Wpisz część nazwy, żeby zawęzić listę."), {}, {}};
        rest.enabled = false;
        page.rows.push_back(std::move(rest));
    }
    if (!fitting) {
        plugin_ui::Row none{library.roms.empty() ? tr(L"Na serwerze nie ma jeszcze gier.") : tr(L"Nic nie pasuje. Zmień filtry albo wpisz inny tytuł."), {}, {}, {}};
        none.enabled = false;
        page.rows.push_back(std::move(none));
    }

    const auto item = [](std::wstring title, std::string command, bool checked) { plugin_ui::FilterItem one; one.title = std::move(title); one.command = std::move(command); one.checked = checked; return one; };
    plugin_ui::FilterGroup systems{tr(L"Konsola"), {item(tr(L"Wszystkie"), "console-0", !r.filter.platform)}};
    for (const auto* platform : order) systems.items.push_back(item(platform->name, "console-" + std::to_string(platform->id), r.filter.platform == platform->id));
    plugin_ui::FilterGroup view{tr(L"Kolejność i widok"), {item(tr(L"Alfabetycznie"), "sort-name", r.filter.sort == Sort::name), item(tr(L"Ostatnio zmienione"), "sort-added", r.filter.sort == Sort::added),
        item(tr(L"Największe"), "sort-size", r.filter.sort == Sort::size), item(tr(L"Tylko na dysku"), "here", r.filter.here), item(tr(L"Wyczyść filtry"), "clear", false)}};
    page.filter_label = tr(L"Filtry");
    page.filter_count = r.filter.active();
    page.filter_groups = {std::move(systems), std::move(view)};
    page.focus = page.firstTile();
    return page;
}

// Only the tile whose game is on its way changes.
void Launcher::rommTiles() {
    if (!storeHubPage() || plugin_page_.plugin != store_hub::romm_id || !romm_.job) return;
    const auto id = std::to_string(romm_.job->rom.id);
    for (auto& row : plugin_page_.rows) if (row.tile && row.id == id) rommTile(row, romm_.job->rom);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::rommCommand(const std::string& command, const std::wstring* query) {
    auto& r = romm_;
    using Sort = launcher_state::Romm::Sort;
    if (command == "refresh") { rommLoad(true); storeHubRefresh(); return; }
    if (command == "search") r.filter.query = query ? *query : plugin_page_.query;
    else if (command.starts_with("console-")) r.filter.platform = std::atoi(command.c_str() + 8);
    else if (command == "sort-name") r.filter.sort = Sort::name;
    else if (command == "sort-added") r.filter.sort = Sort::added;
    else if (command == "sort-size") r.filter.sort = Sort::size;
    else if (command == "here") r.filter.here = !r.filter.here;
    else if (command == "clear") { auto typed = std::move(r.filter.query); r.filter = {}; r.filter.query = std::move(typed); }
    else return;
    r.query_at = 0;
    const int focus = plugin_page_.focus;
    const bool from_tile = focus >= 0 && focus < static_cast<int>(plugin_page_.rows.size()) && plugin_page_.rows[static_cast<size_t>(focus)].tile;
    plugin_page_.scroll = 0; desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    openStoreHub(store_hub::tab_count, true);
    if (focus < 0) plugin_page_.focus = focus; // The filter button keeps it.
    else if (from_tile) { plugin_page_.focus = plugin_page_.firstTile(); selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus)); }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::rommAccept(const plugin_ui::Row& row) {
    if (row.input) {
        closeKeyboard();
        const auto query = plugin_page_.query;
        rommCommand("search", &query);
        plugin_page_.focus = plugin_page_.firstTile(); // On to the results.
        selected_ = static_cast<size_t>(std::max(0, plugin_page_.focus));
        return;
    }
    if (row.more) { rommCommand(row.command, nullptr); audio_.navigate(); return; }
    const auto* rom = row.tile && romm_.library ? romm_.library->rom(std::atoll(row.id.c_str())) : nullptr;
    if (!rom) return;
    if (romm_.job && romm_.job->rom.id == rom->id) { openDownloads(); return; }
    if (std::any_of(romm_.queue.begin(), romm_.queue.end(), [&](const auto& job) { return job.rom.id == rom->id; })) { rommCancel(rom->id); audio_.context(); return; }
    if (romm_.here.contains(rom->id)) {
        if (const auto* local = rommLocal(*rom)) { const auto game = *local; openDetails(game); return; }
        const auto* platform = romm_.library->platform(rom->platform);
        showNotification(NotificationKind::launch, rom->name, std::wstring(tr(L"Gra jest już w folderze:")) + L" " + (platform ? rommFolder(*platform).wstring() : std::wstring{}));
        return;
    }
    rommDownload(rom->id);
}

void Launcher::rommDownload(int64_t id) {
    auto& r = romm_;
    const auto* rom = r.library ? r.library->rom(id) : nullptr;
    const auto* platform = rom ? r.library->platform(rom->platform) : nullptr;
    if (!platform) return;
    const auto folder = rommFolder(*platform);
    if (folder.empty()) {
        navigationBoundary();
        const bool roms = emulation_setup_ && !emulation_setup_->paths.roms.empty();
        showNotification(NotificationKind::error, rom->name, roms ? std::wstring(tr(L"Launchme nie zna jeszcze tej konsoli:")) + L" " + platform->name :
                                                                    std::wstring(tr(L"Najpierw wskaż folder ROM-ów: Ustawienia, Emulacja.")));
        return;
    }
    launcher_state::Romm::Job job;
    job.rom = *rom; job.folder = folder; job.number = ++r.next_number;
    for (const auto& name : romm::systemNames(*platform)) if (const auto* rule = emulation_setup_->forSystem(name)) { job.platform = rule->platform; break; }
    const auto title = rom->name;
    r.queue.push_back(std::move(job));
    audio_.context();
    rommPump();
    showUndo(tr(L"Dodano do kolejki pobierania"), title, [this, id] { rommCancel(id); });
    storeHubRefresh();
    requestRecompArt();
}

void Launcher::rommCancel(int64_t id) {
    auto& r = romm_;
    std::erase_if(r.queue, [&](const auto& job) { return job.rom.id == id; });
    if (r.job && r.job->rom.id == id) r.job->cancel->store(true);
    storeHubRefresh();
}

// The next waiting game, once none is on its way.
void Launcher::rommPump() {
    auto& r = romm_;
    if (r.job || r.queue.empty() || closing_ || !r.server.connected()) return;
    r.job = std::move(r.queue.front());
    r.queue.pop_front();
    const auto number = r.job->number;
    const auto post = uiPost();
    if (!runOnWorker([server = r.server, rom = r.job->rom, folder = r.job->folder, cancel = r.job->cancel, alive = alive_, services = rommServices(), post, number] {
            auto told = std::make_shared<uint64_t>(0);
            return romm::download(server, rom, folder, services, [cancel, alive] { return cancel->load() || !alive->load(); }, [=](const romm::Progress& value) {
                const auto now = GetTickCount64(); // A few updates a second are enough for the eye.
                if (!value.unpacking && value.done && now - *told < 120) return;
                *told = now;
                post([number, value](Launcher& app) {
                    if (!app.romm_.job || app.romm_.job->number != number) return;
                    app.romm_.job->progress = value;
                    app.rommTiles();
                });
            });
        }, [number](Launcher& app, std::optional<romm::Error> error) { app.rommFinished(number, error.value_or(romm::Error::storage)); })) r.job.reset();
}

void Launcher::rommFinished(uint32_t number, romm::Error error) {
    auto& r = romm_;
    if (!r.job || r.job->number != number) return;
    const auto job = std::move(*r.job);
    r.job.reset();
    if (error == romm::Error::none) {
        r.here.insert(job.rom.id);
        const bool scanned = settings_.emulation_source == AppSettings::EmulationSource::roms;
        showNotification(NotificationKind::launch, job.rom.name, scanned ? std::wstring(tr(L"Pobrana. Jest już w Twojej bibliotece.")) : std::wstring(tr(L"Gra jest już w folderze:")) + L" " + job.folder.wstring());
        if (scanned) startRomScan();
    } else if (error != romm::Error::cancelled) showNotification(NotificationKind::error, job.rom.name, problem(error));
    rommPump();
    storeHubRefresh();
    if (downloadsOpen()) refreshDownloads();
}

void Launcher::pollRomm() {
    auto& r = romm_;
    if (r.query_at && GetTickCount64() >= r.query_at) {
        r.query_at = 0;
        if (storeHubPage() && plugin_page_.plugin == store_hub::romm_id && plugin_page_.query != r.filter.query) rommCommand("search", nullptr);
    }
    rommPump();
}

// ---- Ustawienia → Emulacja → Serwer RomM ----------------------------------------------------------
void Launcher::rommSettingsRows() {
    rommRead();
    const auto& r = romm_;
    if (!r.server.connected()) {
        settings_rows_.push_back({Id::romm_address, Control::text, tr(L"Adres serwera"),
            tr(L"Np. http://nas:8080. Poza siecią domową potrzebny jest adres https."), r.address.empty() ? std::wstring(tr(L"Brak")) : r.address});
        Row code{Id::romm_code, Control::text, tr(L"Kod parowania"),
            r.connecting ? std::wstring(tr(L"Łączenie z serwerem…")) : !r.status.empty() ? r.status :
                std::wstring(tr(L"W RomM utwórz token API z prawem odczytu gier i konsol, wybierz parowanie i przepisz kod. Działa przez minutę.")), tr(L"Wpisz")};
        code.lines = 3;
        code.locked = r.address.empty() || r.connecting;
        settings_rows_.push_back(std::move(code));
        return;
    }
    std::wstring about = r.loading ? std::wstring(tr(L"Czytam bibliotekę z serwera…")) : r.failed ? problem(r.error) : std::wstring{};
    if (r.library) about = (about.empty() ? L"" : about + L" · ") + counts::games(r.library->roms.size()) + (r.library->version.empty() ? L"" : L" · RomM " + wideLenient(r.library->version));
    settings_rows_.push_back({Id::romm_refresh, Control::action, tr(L"Biblioteka"), about.empty() ? std::wstring(tr(L"Gry znajdziesz w sklepach, w zakładce RomM.")) : about, tr(L"Odśwież")});
    settings_rows_.push_back({Id::romm_logout, Control::action, tr(L"Połączenie z serwerem"),
        r.server.address + L" · " + tr(L"Pobrane gry zostaną na dysku."), tr(L"Rozłącz")});
}

bool Launcher::rommSettingsActivate(const Row& row) {
    if (row.id == Id::romm_address) {
        settingsTextRow(romm_.address, [this](const std::wstring& value) {
            const auto address = romm::normalizedAddress(value);
            if (address.empty() && !value.empty()) {
                showNotification(NotificationKind::error, tr(L"Adres serwera"), tr(L"To nie wygląda na adres serwera."));
                return false;
            }
            romm_.address = address; romm_.status.clear();
            return true;
        }, true);
        return true;
    }
    if (row.id == Id::romm_code) {
        if (row.locked) { navigationBoundary(); return true; }
        settingsTextRow({}, [this](const std::wstring& value) {
            if (value.empty()) return true;
            const auto code = romm::normalizedCode(value);
            if (code.empty()) {
                showNotification(NotificationKind::error, tr(L"Kod parowania"), tr(L"Kod to same litery i cyfry, np. JS7ZAWZW."));
                return false;
            }
            rommConnect(romm_.address, code);
            return true;
        }, true);
        return true;
    }
    if (row.id == Id::romm_refresh) {
        rommLoad(true);
        buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (row.id == Id::romm_logout) {
        rommDisconnect();
        settings_state_.selected[settings_state_.category] = 0;
        buildSettingsRows(); audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    return false;
}
