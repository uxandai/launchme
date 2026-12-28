// Zapisy's rows (Settings → Zapisy): the overview (automatic backups, the games' list, the emulators,
// Ludusavi, the cloud), the list of every game with its state of protection, one game's page (its
// cloud, its save files, every backup with Przywróć), the emulators and one emulator's page.
// What the rows do is in save_center.cpp.
#include "../model/counts.hpp"
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../library/emulators.hpp"
#include "../library/search.hpp"
#include "../platform/text_encoding.hpp"

#include <set>

using namespace settings_ui;
using save_center::emulatorGame;
using save_center::filesLabel;
using save_center::whenLabel;

namespace {
std::wstring backupsCount(size_t count) { return counts::backups(count); }
}

// The games of the list: installed PC games, emulated games, and any game with a backup of its own.
std::vector<const Game*> Launcher::saveListGames() const {
    std::vector<const Game*> games;
    std::set<std::string> seen;
    const auto take = [&](const Game& game) {
        if (!isGame(game) || game.visibility != GameVisibility::public_game) return;
        const auto key = gameKey(game);
        if (key.empty() || !seen.insert(key).second) return;
        games.push_back(&game);
    };
    for (const auto* list : {&public_library_, &installed_library_})
        for (const auto& game : *list) if (game.installed || ownSaves(game) || saves_.games.contains(gameKey(game))) take(game);
    std::sort(games.begin(), games.end(), [](const Game* a, const Game* b) { return foldGameTitle(a->name) < foldGameTitle(b->name); });
    return games;
}

std::wstring Launcher::saveStatusText(const SaveStatus& status) const {
    std::vector<std::wstring> parts;
    if (status.ludusavi) parts.push_back(L"Ludusavi: " + backupsCount(static_cast<size_t>(status.ludusavi)));
    if (status.own) parts.push_back(L"Launchme: " + backupsCount(static_cast<size_t>(status.own)));
    if (status.steam_cloud) parts.push_back(L"Steam Cloud");
    if (status.aurelia) parts.push_back(tr(L"Chmura Aurelii"));
    if (status.store_cloud) parts.push_back(tr(L"Chmura sklepu"));
    if (parts.empty()) return tr(L"Bez kopii i bez chmury");
    std::wstring text;
    for (const auto& part : parts) text += (text.empty() ? L"" : L" · ") + part;
    return text;
}

std::vector<Row> Launcher::saveCenterRows() {
    saveCenterLoad(saves_.loaded && !saves_.emulators_known && emulation_setup_); // Read before the ROM scan: again with the emulators.
    std::vector<Row> rows;
    std::wstring section;
    const auto add = [&](Row row) -> Row& {
        if (!section.empty()) { row.section = std::move(section); section.clear(); }
        if (row.id == Id::save_info && row.value.empty()) row.locked = true; // A line to read: no button.
        rows.push_back(std::move(row));
        return rows.back();
    };
    const auto& s = saves_;
    const auto* frame = settings_state_.top();
    const std::wstring loading = s.loaded ? std::wstring{} : std::wstring(tr(L"Wczytywanie…"));

    // ---- One game: its cloud, a backup now, its save files, its backups ----
    if (settings_state_.at(Page::save_game) && frame) {
        const auto key = frame->key;
        const auto* game = saveGame(key);
        const bool busy = s.busy.contains(key);
        const bool running = game && sessionState(*game) != SessionState::none;
        if (game) {
            const auto status = saveStatus(*game);
            if (status.steam_cloud || status.aurelia || storeCloudGame(*game)) section = tr(L"Chmura");
            if (status.steam_cloud)
                add({Id::save_info, Control::action, L"Steam Cloud", tr(L"Steam synchronizuje zapisy tej gry dla zalogowanego konta."), tr(L"Aktywne")});
            if (status.aurelia) {
                const auto cloud = aurelia_cloud_.find(game->app_id);
                Row row{Id::save_aurelia, Control::action, tr(L"Chmura Aurelii"), tr(L"Synchronizacja i historia zapisów w chmurze Aurelii."),
                        cloud != aurelia_cloud_.end() ? std::wstring(aurelia::cloudShort(cloud->second.state)) : std::wstring(tr(L"Otwórz"))};
                row.key = key;
                add(std::move(row));
            }
            if (storeCloudGame(*game)) {
                const std::wstring store = sourceName(game->source);
                if (settings_.store_cloud) {
                    Row own{Id::save_store_cloud_game, Control::toggle, tr(L"Synchronizuj tę grę"), tr(L"Przed uruchomieniem i po zamknięciu gry."), {}, !settings_.store_cloud_skip.contains(key)};
                    own.key = key;
                    add(std::move(own));
                }
                Row sync{Id::save_store_cloud_now, Control::action, tr(L"Zapisy w chmurze ") + store, tr(L"Pobiera nowsze albo wysyła Twoje. Gdy zmieniły się oba, zapyta."), storeCloudLabel(*game)};
                sync.key = key;
                add(std::move(sync));
            }
            const bool emulated = ownSaves(*game);
            const auto* folders = saveFolders(key);
            const auto& check = s.check;
            const bool asking = !emulated && check.key == key && (check.running || check.done) && !saveConfirmed(*game);
            if (asking) {
                // The first backup: which game Ludusavi took it for and what it would copy, before anything is copied.
                section = tr(L"Czy to ta gra?");
                if (check.running) add({Id::save_info, Control::action, tr(L"Ludusavi szuka zapisów tej gry…"), {}, {}});
                else if (check.title.empty()) {
                    Row look{Id::save_ludusavi_title, Control::page, tr(L"Ludusavi nie zna tej gry"), tr(L"Poszukaj jej pod inną nazwą albo dodaj folder zapisów."), tr(L"Szukaj")};
                    look.page = Page::save_ludusavi_title;
                    look.key = key;
                    add(std::move(look));
                } else {
                    std::wstring found = check.preview.files ? filesLabel(check.preview.files, check.preview.bytes) : std::wstring(tr(L"Nie ma jeszcze plików zapisów na tym komputerze."));
                    for (size_t i = 0; i < std::min<size_t>(check.preview.paths.size(), 2); ++i) found += L"\n" + check.preview.paths[i];
                    Row yes{Id::save_confirm, Control::action, check.title, std::move(found), tr(L"Tak, zrób kopię")};
                    yes.key = key;
                    yes.lines = 3;
                    add(std::move(yes));
                }
            }
            section = tr(L"Kopia");
            std::wstring help;
            if (emulated) {
                const auto query = saveQuery(*game);
                help = query && query->emulator == L"nxnative" ? std::wstring(tr(L"Launchme kopiuje zapisy tej gry Switch z folderu nxnative."))
                     : query ? tr(L"Launchme kopiuje pliki zapisów z emulatora ") + save_center::emulatorName(query->emulator, query->program) + L"."
                     : std::wstring(tr(L"Nie wiadomo, który emulator uruchamia tę grę."));
            } else if (ludusaviProgram().empty()) help = tr(L"Gry PC kopiuje Ludusavi: pobierz go niżej w Zapisy.");
            else help = status.ludusavi_title.empty() ? std::wstring(tr(L"Ludusavi szuka gry po ID Steam lub GOG, a potem po nazwie."))
                                                      : L"Ludusavi: " + status.ludusavi_title;
            Row now{Id::save_backup_now, Control::action, tr(L"Zrób kopię teraz"), std::move(help), busy ? tr(L"Kopiowanie…") : tr(L"Zrób kopię")};
            now.key = key;
            now.locked = busy;
            if (!asking) add(std::move(now));
            if (emulated || !ludusaviProgram().empty()) {
                Row automatic{Id::save_auto_game, Control::toggle, tr(L"Kopia po zamknięciu tej gry"),
                              settings_.save_backup_games.contains(key) ? tr(L"Ustawione tylko dla tej gry.") : tr(L"Tak jak dla wszystkich gier w Zapisy."), {},
                              saveAutomatic(*game, settings_.save_backup_after_game)};
                automatic.key = key;
                add(std::move(automatic));
            }
            if (!emulated && !ludusaviProgram().empty() && !(asking && check.done && check.title.empty())) {
                // Nazwa w Ludusavi: the game Ludusavi backs up for it, picked by hand when it found none or another.
                Row title{Id::save_ludusavi_title, Control::page, tr(L"Nazwa w Ludusavi"),
                          tr(L"Zmień, gdy Ludusavi nie znalazł gry albo znalazł inną."),
                          status.ludusavi_title.empty() ? std::wstring(tr(L"Szukaj")) : status.ludusavi_title};
                title.page = Page::save_ludusavi_title;
                title.key = key;
                title.locked = busy;
                add(std::move(title));
            }
            section = tr(L"Twoje foldery zapisów");
            if (folders)
                for (const auto& folder : *folders) {
                    Row row{Id::save_folder_remove, Control::action, folder.filename().wstring(), folder.wstring(), tr(L"Usuń")};
                    row.key = text_encoding::utf8Lenient(folder.wstring());
                    row.locked = busy;
                    add(std::move(row));
                }
            if (emulated || !ludusaviProgram().empty()) {
                Row row{Id::save_folder_add, Control::action, tr(L"Dodaj folder zapisów"),
                        emulated ? tr(L"Kopiowany zamiast folderów znalezionych w emulatorze.") : tr(L"Kopiowany zamiast tego, co podaje baza Ludusavi."), tr(L"Wybierz")};
                row.key = key;
                row.locked = busy;
                add(std::move(row));
            }
            if (emulated && !folders) {
                saveGameLocate(*game);
                section = tr(L"Pliki zapisów");
                if (s.located_key == key && s.locating) add({Id::save_info, Control::action, tr(L"Szukanie zapisów…"), {}, {}});
                else if (s.located_key == key) {
                    for (const auto& item : s.located.items) {
                        Row row{Id::save_open_folder, Control::action, item.filename().wstring(), item.wstring(), tr(L"Otwórz folder")};
                        row.key = text_encoding::utf8Lenient(item.wstring());
                        add(std::move(row));
                    }
                    if (s.located.items.empty())
                        add({Id::save_info, Control::action, tr(L"Nie znaleziono plików zapisów"),
                             s.located.id.empty() ? std::wstring(tr(L"Nie udało się odczytać ID gry z jej pliku.")) + L" " + tr(L"Dopisz je na końcu nazwy pliku w nawiasie kwadratowym albo pokaż grę na liście emulatora.")
                                                  : tr(L"ID gry: ") + s.located.id + L". " + tr(L"Zapisy pojawią się po pierwszej grze."), {}});
                    if (s.located.shared)
                        add({Id::save_info, Control::action, tr(L"Wspólny plik emulatora"),
                             tr(L"Część zapisów jest w pliku wspólnym dla wszystkich gier (karta pamięci, dysk). Kopię całego emulatora zrobisz w Zapisy → Emulatory."), {}});
                }
            }
        }
        // Launchme's own backups (emulated games), newest first, then the copy made before the last restore.
        if (const auto own = s.games.find(key); own != s.games.end() && !own->second.empty()) {
            section = tr(L"Kopie Launchme");
            for (const auto& snapshot : own->second) {
                Row row{Id::save_restore_entry, Control::action,
                        snapshot.undo ? tr(L"Przed ostatnim przywróceniem · ") + whenLabel(snapshot.when) : whenLabel(snapshot.when),
                        filesLabel(snapshot.files, snapshot.bytes), tr(L"Przywróć")};
                row.key = saveEntryKey('S', key, snapshot.name);
                row.locked = busy || running;
                add(std::move(row));
            }
            Row folder{Id::save_open_folder, Control::action, tr(L"Folder kopii"), save_snapshots::bucketFor(save_center::gamesRoot(), key).wstring(), tr(L"Otwórz")};
            folder.key = text_encoding::utf8Lenient(folder.description);
            add(std::move(folder));
        }
        // Ludusavi's backups of it.
        if (game && !ownSaves(*game)) {
            const auto title = saveLudusaviTitle(*game);
            if (const auto found = s.ludusavi.find(title); found != s.ludusavi.end()) {
                section = tr(L"Kopie Ludusavi");
                for (const auto& backup : found->second.backups) {
                    std::wstring detail = backup.name == L"." ? std::wstring(tr(L"Pełna kopia")) : backup.name;
                    if (!backup.comment.empty()) detail += L" · " + backup.comment;
                    if (backup.locked) detail += L" · " + std::wstring(tr(L"zablokowana"));
                    Row row{Id::save_restore_entry, Control::action, backup.seconds ? whenLabel(backup.seconds) : backup.when, std::move(detail), tr(L"Przywróć")};
                    row.key = saveEntryKey('L', key, backup.name);
                    row.locked = busy || running;
                    add(std::move(row));
                }
                if (!found->second.folder.empty()) {
                    Row folder{Id::save_open_folder, Control::action, tr(L"Folder kopii"), found->second.folder.wstring(), tr(L"Otwórz")};
                    folder.key = text_encoding::utf8Lenient(folder.description);
                    add(std::move(folder));
                }
            }
            // The copy made before the last restore (Launchme's own folder, outside Ludusavi's limit).
            if (const auto undo = s.ludusavi_undo.find(title); undo != s.ludusavi_undo.end() && !undo->second.backups.empty()) {
                if (section.empty() && s.ludusavi.find(title) == s.ludusavi.end()) section = tr(L"Kopie Ludusavi");
                const auto& backup = undo->second.backups.front();
                Row row{Id::save_restore_entry, Control::action, tr(L"Przed ostatnim przywróceniem · ") + (backup.seconds ? whenLabel(backup.seconds) : backup.when),
                        tr(L"Stan zapisów sprzed ostatniego przywrócenia kopii."), tr(L"Przywróć")};
                row.key = saveEntryKey('U', key, {});
                row.locked = busy || running;
                add(std::move(row));
            }
        }
        if (!s.loaded) add({Id::save_info, Control::action, tr(L"Wczytywanie kopii…"), {}, {}});
        else if (rows.empty()) add({Id::save_info, Control::action, tr(L"Brak kopii"), {}, {}});
        if (running) add({Id::save_info, Control::action, tr(L"Gra jest uruchomiona"), tr(L"Zamknij grę przed przywróceniem zapisów."), {}});
        return rows;
    }

    // ---- Nazwa w Ludusavi: the game of Ludusavi's data set this game's saves are ----
    if (settings_state_.at(Page::save_ludusavi_title) && frame) {
        const auto key = frame->key;
        const auto* game = saveGame(key);
        if (s.title_for != key && game) saveTitleSearch(key, game->name);
        const auto current = game ? saveLudusaviTitle(*game) : std::wstring{};
        add({Id::save_title_query, Control::text, tr(L"Szukaj w Ludusavi"), tr(L"Nazwa gry, jak w PCGamingWiki."), s.title_query});
        section = tr(L"Gry Ludusavi");
        if (s.title_searching) add({Id::save_info, Control::action, tr(L"Szukanie…"), {}, {}});
        std::vector<std::wstring> titles = s.title_found;
        // Titles with backups already (Ludusavi's own list) like the text: also a game of a custom entry.
        const auto query = foldGameTitle(s.title_query);
        for (const auto& [title, backups] : s.ludusavi)
            if (!query.empty() && foldGameTitle(title).find(query) != std::wstring::npos && std::find(titles.begin(), titles.end(), title) == titles.end())
                titles.push_back(title);
        for (const auto& title : titles) {
            const auto backups = s.ludusavi.find(title);
            Row row{Id::save_title_pick, Control::action, title,
                    backups != s.ludusavi.end() ? tr(L"Ma kopie: ") + std::to_wstring(backups->second.backups.size()) : std::wstring{},
                    title == current ? tr(L"Wybrana") : tr(L"Wybierz")};
            row.key = text_encoding::utf8Lenient(title);
            add(std::move(row));
        }
        if (!s.title_searching && titles.empty() && s.title_searched)
            add({Id::save_info, Control::action, tr(L"Brak wyników"), tr(L"Spróbuj krótszej nazwy albo innej pisowni."), {}});
        section = tr(L"Inne");
        add({Id::save_title_auto, Control::action, tr(L"Automatycznie"), tr(L"Ludusavi szuka gry po ID Steam lub GOG, a potem po nazwie."),
             current.empty() ? tr(L"Wybrane") : tr(L"Przywróć")});
        return rows;
    }

    // ---- Every game with its state: the latest ones first, a search, the rest on request ----
    if (settings_state_.at(Page::saves_list)) {
        static constexpr size_t first_ones = 20;
        Row search{Id::save_search, Control::text, tr(L"Szukaj gry"), tr(L"Fragment nazwy; pusty pokazuje wszystkie."), s.query};
        add(std::move(search));
        {
            static constexpr const wchar_t* sorts[] = {trKey(L"Ostatnio grane"), trKey(L"Ostatnia kopia"), trKey(L"Nazwa")};
            Row sort{Id::save_sort, Control::choice, tr(L"Kolejność"), {}};
            for (const auto* label : sorts) sort.choices.push_back({tr(label)});
            sort.choice = std::clamp(s.sort, 0, 2);
            sort.value = sort.choices[static_cast<size_t>(sort.choice)].label;
            add(std::move(sort));
        }
        static constexpr const wchar_t* filters[] = {trKey(L"Wszystkie gry"), trKey(L"Z kopią"), trKey(L"Bez ochrony")};
        Row filter{Id::save_filter, Control::choice, tr(L"Pokaż"), tr(L"Bez ochrony: gry bez kopii, Steam Cloud i chmury Aurelii.")};
        for (const auto* label : filters) filter.choices.push_back({tr(label)});
        filter.choice = std::clamp(s.filter, 0, 2);
        filter.value = filter.choices[static_cast<size_t>(filter.choice)].label;
        add(std::move(filter));
        if (!s.loaded) { add({Id::save_info, Control::action, tr(L"Wczytywanie…"), {}, {}}); return rows; }
        struct Entry { const Game* game; SaveStatus status; };
        std::vector<Entry> entries;
        const auto query = foldGameTitle(s.query);
        for (const auto* game : saveListGames()) {
            if (!query.empty() && foldGameTitle(game->name).find(query) == std::wstring::npos) continue;
            auto status = saveStatus(*game);
            const bool backed_up = status.ludusavi || status.own;
            const bool safe = backed_up || status.steam_cloud || status.aurelia;
            if ((s.filter == 1 && !backed_up) || (s.filter == 2 && safe)) continue;
            entries.push_back({game, std::move(status)});
        }
        // saveListGames is by name already: a stable sort keeps it among equals.
        if (s.sort == 0) std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.game->last_played > b.game->last_played; });
        if (s.sort == 1) std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.status.last > b.status.last; });
        const size_t shown = s.all || !query.empty() ? entries.size() : std::min(entries.size(), first_ones);
        section = entries.empty() ? std::wstring(tr(L"Brak gier")) :
                  shown < entries.size() ? std::to_wstring(shown) + L" / " + counts::games(entries.size())
                                         : counts::games(entries.size());
        for (size_t i = 0; i < shown; ++i) {
            const auto& [game, status] = entries[i];
            const bool safe = status.ludusavi || status.own || status.steam_cloud || status.aurelia;
            Row row{Id::save_game_entry, Control::page, game->name,
                    (emulatorGame(*game) ? game->platform + L" · " : std::wstring{}) + saveStatusText(status),
                    status.last ? whenLabel(status.last) : std::wstring(safe ? tr(L"W chmurze") : tr(L"Brak kopii"))};
            row.page = Page::save_game;
            row.key = gameKey(*game);
            add(std::move(row));
        }
        if (shown < entries.size())
            add({Id::save_show_all, Control::action, tr(L"Pokaż wszystkie"), tr(L"Albo wpisz nazwę w Szukaj gry."),
                 counts::games(entries.size())});
        return rows;
    }

    // ---- One emulator: a backup now, its folders, its backups ----
    if (settings_state_.at(Page::save_emulator) && frame) {
        const auto id = text_encoding::wideLenient(frame->key);
        const auto found = std::find_if(s.found.begin(), s.found.end(), [&](const auto& emulator) { return emulator.id == id; });
        const bool busy = s.busy.contains("emu:" + frame->key);
        if (found != s.found.end()) {
            Row now{Id::save_backup_now, Control::action, tr(L"Zrób kopię wszystkich zapisów"),
                    filesLabel(found->files, found->bytes) + L" · " + counts::folders(found->folders.size()),
                    busy ? tr(L"Kopiowanie…") : tr(L"Zrób kopię")};
            now.key = "emu:" + frame->key;
            now.locked = busy || found->folders.empty();
            add(std::move(now));
            section = tr(L"Foldery zapisów");
            for (const auto& folder : found->folders) {
                Row row{Id::save_open_folder, Control::action, folder.filename().wstring(), folder.wstring(), tr(L"Otwórz folder")};
                row.key = text_encoding::utf8Lenient(folder.wstring());
                add(std::move(row));
            }
            section = tr(L"Folder danych emulatora");
            {
                Row row{Id::save_emulator_folder, Control::action, found->chosen ? tr(L"Wybrany folder") : tr(L"Wykryty folder"),
                        found->data.empty() ? std::wstring(tr(L"Nie znaleziono: wskaż folder emulatora (np. fork pod inną nazwą).")) : found->data.wstring(),
                        s.loading ? tr(L"Odświeżanie…") : tr(L"Zmień…")};
                row.key = frame->key;
                row.locked = busy;
                add(std::move(row));
            }
            if (!found->data.empty()) {
                Row row{Id::save_open_folder, Control::action, tr(L"Otwórz folder danych"), {}, tr(L"Otwórz folder")};
                row.key = text_encoding::utf8Lenient(found->data.wstring());
                add(std::move(row));
            }
            if (found->chosen) {
                Row row{Id::save_emulator_auto, Control::action, tr(L"Wykrywaj automatycznie"), tr(L"Launchme znowu sam szuka folderu emulatora."), tr(L"Przywróć")};
                row.key = frame->key;
                row.locked = busy;
                add(std::move(row));
            }
        }
        if (const auto own = s.emulators.find(frame->key); own != s.emulators.end() && !own->second.empty()) {
            section = tr(L"Kopie");
            for (const auto& snapshot : own->second) {
                Row row{Id::save_restore_entry, Control::action,
                        snapshot.undo ? tr(L"Przed ostatnim przywróceniem · ") + whenLabel(snapshot.when) : whenLabel(snapshot.when),
                        filesLabel(snapshot.files, snapshot.bytes), tr(L"Przywróć")};
                row.key = saveEntryKey('E', frame->key, snapshot.name);
                row.locked = busy;
                add(std::move(row));
            }
            Row folder{Id::save_open_folder, Control::action, tr(L"Folder kopii"),
                       save_snapshots::bucketFor(save_center::emulatorsRoot(), frame->key).wstring(), tr(L"Otwórz")};
            folder.key = text_encoding::utf8Lenient(folder.description);
            add(std::move(folder));
        }
        if (rows.empty()) add({Id::save_info, Control::action, s.loaded ? tr(L"Brak zapisów") : tr(L"Wczytywanie…"), {}, {}});
        return rows;
    }

    // ---- The emulators found on this PC ----
    if (settings_state_.at(Page::save_emulators)) {
        if (!s.loaded) { add({Id::save_info, Control::action, tr(L"Wczytywanie…"), {}, {}}); return rows; }
        for (const auto& emulator : s.found) {
            const auto key = text_encoding::utf8Lenient(emulator.id);
            uint64_t last = 0;
            if (const auto own = s.emulators.find(key); own != s.emulators.end())
                for (const auto& snapshot : own->second) if (!snapshot.undo) last = std::max(last, snapshot.when);
            Row row{Id::save_emulator_entry, Control::page, emulator.name,
                    emulator.folders.empty() ? std::wstring(tr(L"Nie znaleziono folderów zapisów"))
                                             : filesLabel(emulator.files, emulator.bytes) + L" · " + counts::folders(emulator.folders.size()),
                    last ? whenLabel(last) : std::wstring(tr(L"Brak kopii"))};
            row.page = Page::save_emulator;
            row.key = key;
            add(std::move(row));
        }
        if (s.found.empty())
            add({Id::save_info, Control::action, tr(L"Nie znaleziono emulatorów"), tr(L"Emulatory i folder ROM-ów ustawisz w Ustawienia → Emulacja."), {}});
        section = tr(L"Folder");
        Row folder{Id::save_open_folder, Control::action, tr(L"Kopie zapisów Launchme"), save_center::root().wstring(), tr(L"Otwórz")};
        folder.key = text_encoding::utf8Lenient(folder.description);
        add(std::move(folder));
        return rows;
    }

    // ---- The overview ----
    saves_.all = false; // Back from the list: next time it opens with the latest games again.
    section = tr(L"Automatyczne kopie");
    add({Id::save_backups, Control::toggle, tr(L"Kopia po każdej grze"),
         tr(L"Po zamknięciu gry: gry PC przez Ludusavi, emulowane przez Launchme."), {}, settings_.save_backup_after_game});
    add({Id::save_before_game, Control::toggle, tr(L"Kopia przy uruchomieniu gry"),
         tr(L"Punkt przywracania zaraz po starcie gry. Kopia bez zmian nie powstaje drugi raz."), {}, settings_.save_backup_before_game});
    {
        Row keep{Id::save_keep, Control::choice, tr(L"Kopie każdej gry"), tr(L"Najstarsze ponad tę liczbę są usuwane (Ludusavi i Launchme).")};
        static constexpr int counts[] = {1, 3, 5, 10};
        for (const int count : counts) keep.choices.push_back({std::to_wstring(count)});
        keep.choice = static_cast<int>(std::find(std::begin(counts), std::end(counts), save_center::keepCount(settings_)) - std::begin(counts));
        if (keep.choice > 3) keep.choice = 2;
        keep.value = keep.choices[static_cast<size_t>(keep.choice)].label;
        add(std::move(keep));
    }
    {
        Row limit{Id::save_limit, Control::choice, tr(L"Miejsce na kopie Launchme"),
                  tr(L"Zajęte: ") + size_text::of(s.own_bytes) + L". " + tr(L"Ponad limit najstarsze kopie są usuwane; najnowsza kopia każdej gry i emulatora zostaje.")};
        for (const int gb : save_center::limit_choices) limit.choices.push_back({gb ? std::to_wstring(gb) + L" GB" : std::wstring(tr(L"Bez limitu"))});
        limit.choice = 0;
        for (size_t i = 0; i < std::size(save_center::limit_choices); ++i)
            if (save_center::limit_choices[i] == settings_.save_backup_limit_gb) limit.choice = static_cast<int>(i);
        limit.value = limit.choices[static_cast<size_t>(limit.choice)].label;
        add(std::move(limit));
    }
    section = tr(L"Chmura GOG i Epic");
    add({Id::save_store_cloud, Control::toggle, tr(L"Zapisy w chmurze GOG i Epic"),
         tr(L"Pobierane przed grą, wysyłane po niej, bez GOG Galaxy i Epic Games Launchera. Nowość: warto mieć też kopię."), {}, settings_.store_cloud});
    section = tr(L"Gry");
    {
        std::wstring summary = loading;
        if (s.loaded) {
            size_t backed_up = 0, unsafe = 0;
            for (const auto* game : saveListGames()) {
                const auto status = saveStatus(*game);
                if (status.ludusavi || status.own) ++backed_up;
                else if (!status.steam_cloud && !status.aurelia && !status.store_cloud) ++unsafe;
            }
            summary = tr(L"Z kopią: ") + std::to_wstring(backed_up) + L" · " + tr(L"bez ochrony: ") + std::to_wstring(unsafe);
        }
        Row row{Id::page, Control::page, tr(L"Gry i ich kopie"),
                tr(L"Kopie i chmura każdej gry; tu przywrócisz wybraną kopię."), std::move(summary)};
        row.page = Page::saves_list;
        row.key = std::to_string(static_cast<int>(Page::saves_list));
        add(std::move(row));
    }
    {
        Row row{Id::page, Control::page, tr(L"Emulatory"),
                tr(L"Kopie całych folderów zapisów."),
                s.loaded ? counts::emulators(s.found.size()) : loading};
        row.page = Page::save_emulators;
        row.key = std::to_string(static_cast<int>(Page::save_emulators));
        add(std::move(row));
    }
    section = L"Ludusavi";
    {
        const auto program = ludusaviProgram();
        Row row{Id::ludusavi, Control::action, L"Ludusavi",
                program.empty() ? std::wstring(tr(L"Kopie zapisów gier PC (baza PCGamingWiki), pobierany z GitHuba."))
                                : tr(L"Zainstalowany: ") + program.wstring(),
                ludusavi_busy_ ? tr(L"Pobieranie…") : program.empty() ? tr(L"Pobierz") : tr(L"Otwórz")};
        row.locked = ludusavi_busy_;
        add(std::move(row));
        if (!program.empty() && !s.ludusavi_folder.empty())
            add({Id::save_ludusavi_folder, Control::action, tr(L"Folder kopii Ludusavi"),
                 s.ludusavi_folder.wstring() + L"\n" + tr(L"Folder i chmurę (rclone) zmienisz w oknie Ludusavi."),
                 s.ludusavi_bytes ? size_text::of(s.ludusavi_bytes) : std::wstring(tr(L"Otwórz"))});
    }
    if (settings_.aurelia) {
        section = tr(L"Chmura");
        size_t conflicts = 0, pending = settings_.aurelia_cloud_pending.size();
        for (const auto& [app, cloud] : aurelia_cloud_) if (cloud.state == aurelia::CloudState::conflicts) ++conflicts;
        std::wstring value = settings_.aurelia_cloud ? std::wstring(tr(L"Włączone")) : std::wstring(tr(L"Wyłączone"));
        if (conflicts) value += L" · " + std::wstring(tr(L"konflikty: ")) + std::to_wstring(conflicts);
        if (pending) value += L" · " + std::wstring(tr(L"czeka: ")) + std::to_wstring(pending);
        add({Id::save_aurelia, Control::action, tr(L"Zapisy w chmurze Aurelii"),
             tr(L"Gry Steam uruchamiane przez Aurelię. Włączenie, wyjątki i konflikty w oknie Aurelii."), std::move(value)});
    }
    section = tr(L"Inne");
    {
        Row folder{Id::save_open_folder, Control::action, tr(L"Kopie zapisów Launchme"),
                   save_center::root().wstring() + L"\n" + tr(L"Kopie gier emulowanych i całych emulatorów."), tr(L"Otwórz")};
        folder.key = text_encoding::utf8Lenient(save_center::root().wstring());
        add(std::move(folder));
    }
    add({Id::save_refresh, Control::action, tr(L"Odśwież listy kopii"), L"",
         refreshLabel(Id::save_refresh, GameSource::steam)});
    return rows;
}
