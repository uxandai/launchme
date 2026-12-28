// Ustawienia → Pamięć masowa (src/library/storage.hpp):
// Drive cards with icons and 2-segment PS5-style bars, drill-down installed library sorted by size
// or last played (asc/desc) with square game covers, cross-store duplicates, cache cleanup, and
// 2-press confirmed uninstall / Trash deletion for Steam/Aurelia, Epic, GOG, Xbox, Amazon, DRM-free,
// ROMs and custom games.
#include "../model/counts.hpp"
#include "launcher.hpp"
#include "../i18n/size_text.hpp"
#include "../artwork/cover_cache.hpp"
#include "../library/versions.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cwctype>
#include <fstream>
#include <unordered_set>

using namespace settings_ui;

namespace {

constexpr std::array<const wchar_t*, 4> storage_sort_labels{
    trKey(L"Rozmiar: od największych"),
    trKey(L"Rozmiar: od najmniejszych"),
    trKey(L"Ostatnio grane: najdawniej"),
    trKey(L"Ostatnio grane: najnowsze"),
};

const wchar_t* cacheTitle(storage::CacheKind kind) {
    switch (kind) {
    case storage::CacheKind::artwork: return trKey(L"Pobrane grafiki");
    case storage::CacheKind::trailers: return trKey(L"Cache zwiastunów");
    case storage::CacheKind::mods: return trKey(L"Pobrane mody");
    case storage::CacheKind::logs: return trKey(L"Logi i raporty awarii");
    }
    return L"";
}

const wchar_t* cacheDescription(storage::CacheKind kind) {
    switch (kind) {
    case storage::CacheKind::artwork: return trKey(L"Automatycznie pobrane okładki, plakaty i tła. Ręcznie wybrane grafiki i kadry zostają.");
    case storage::CacheKind::trailers: return trKey(L"Zapisane na dysku zwiastuny Steam i Nintendo (pobiorą się ponownie przy odtwarzaniu).");
    case storage::CacheKind::mods: return trKey(L"Pobrane paczki modów (OptiScaler, DLSS, ReShade). Mody zainstalowane w grach zostają.");
    case storage::CacheKind::logs: return trKey(L"Dzienniki Launchme i raporty awarii.");
    }
    return L"";
}

const char* cacheSlug(storage::CacheKind kind) {
    switch (kind) {
    case storage::CacheKind::artwork: return "artwork";
    case storage::CacheKind::trailers: return "trailers";
    case storage::CacheKind::mods: return "mods";
    case storage::CacheKind::logs: return "logs";
    }
    return "";
}

std::optional<storage::CacheKind> cacheKindFromSlug(std::string_view slug) {
    if (slug == "artwork") return storage::CacheKind::artwork;
    if (slug == "trailers") return storage::CacheKind::trailers;
    if (slug == "mods") return storage::CacheKind::mods;
    if (slug == "logs") return storage::CacheKind::logs;
    return std::nullopt;
}

std::wstring gameStoreLabel(const Game& game) {
    if (game.kind == GameKind::nonsteam && !game.platform.empty() && game.platform != L"PC")
        return game.platform;
    return sourceName(game.source);
}

std::vector<uint8_t> readImageBytes(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto sz = in.tellg();
    if (sz <= 0 || sz > 16 * 1024 * 1024) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), sz)) return {};
    return bytes;
}

// "D:\\ (Gry)"; elsewhere a drive's name alone, its mount point says little.
std::wstring driveTitle(const storage::DriveInfo& drive) {
#ifdef _WIN32
    return drive.label.empty() ? drive.root : drive.root + L" (" + drive.label + L")";
#else
    return drive.label.empty() ? drive.root : drive.label;
#endif
}

std::wstring formatLastPlayedDate(uint64_t unix_sec) {
    if (!unix_sec) return tr(L"Nigdy nie grane");
    const auto t = static_cast<std::time_t>(unix_sec);
    std::tm tm_local{};
#ifdef _WIN32
    if (localtime_s(&tm_local, &t) != 0) return {};
#else
    if (!localtime_r(&t, &tm_local)) return {};
#endif
    wchar_t buf[32]{};
    swprintf(buf, std::size(buf), L"%02d.%02d.%04d", tm_local.tm_mday, tm_local.tm_mon + 1, tm_local.tm_year + 1900);
    return buf;
}

bool isDirectFileRemoval(const Game& game) {
    return game.source == GameSource::drmfree || game.source == GameSource::custom || !game.rom.empty() ||
           (game.kind == GameKind::nonsteam && game.source == GameSource::steam);
}

uint64_t fnvMix(uint64_t h, std::string_view s) {
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    h ^= 0xffu;
    return h * 1099511628211ull;
}

void recomputeStorageTotals(launcher_state::StorageState& s) {
    uint64_t total = 0;
    std::unordered_map<std::wstring, std::pair<uint64_t, size_t>> by_drive;
    for (const auto& g : s.games) {
        total += g.bytes;
        if (!g.drive.empty()) {
            auto& entry = by_drive[g.drive];
            entry.first += g.bytes;
            ++entry.second;
        }
    }
    s.total_games_bytes = total;
    for (auto& d : s.drives) {
        if (const auto it = by_drive.find(d.root); it != by_drive.end()) {
            d.games_bytes = it->second.first;
            d.game_count = it->second.second;
        } else {
            d.games_bytes = 0;
            d.game_count = 0;
        }
    }
}

void removeKeyFromStorageState(launcher_state::StorageState& s, const std::string& key) {
    std::erase_if(s.games, [&](const storage::GameSizeEntry& e) { return e.key == key; });
    std::erase_if(s.duplicates, [&](const launcher_state::StorageDuplicate& d) { return d.primary_key == key; });
    if (s.confirm_delete_key == key) s.confirm_delete_key.clear();
    recomputeStorageTotals(s);
}

// What takes space as a game. A program of Aplikacje and the Stores' own tile are none: a store's client stands in one
// folder with every game of that store, which are all counted by themselves.
bool sizedGame(const Game& game) { return isGame(game) && game.installed && !appEntry(game) && !launcherTile(game); }

std::filesystem::path userHome() {
#ifdef _WIN32
    return system_info::environment(L"USERPROFILE").value_or(L"");
#else
    return system_info::environment(L"HOME").value_or(L"");
#endif
}

} // namespace

// What "Usuń pliki" moves to the bin; empty: nothing that is this game's alone.
std::filesystem::path Launcher::storageTrashTarget(const Game& game) const {
    std::vector<std::filesystem::path> others;
    for (const auto* list : {&installed_library_, &store_library_, &custom_library_, &drm_library_, &rom_library_})
        for (const auto& other : *list) if (other.installed && gameKey(other) != gameKey(game)) if (auto path = storage::gameFile(other); !path.empty()) others.push_back(std::move(path));
    return storage::trashTarget(game, userHome(), others);
}

void Launcher::storageEnsureCacheLoaded() {
    if (storage_.cache.loaded) return;
    storage_.cache = storage::loadCache(userConfigDirectory() / L"storage-cache.tsv");
}

uint64_t Launcher::gameSizeBytes(const Game& game) const {
    if (!sizedGame(game)) return 0;
    if (game.size_bytes > 0) return game.size_bytes;
    if (!storage_.cache.loaded) {
        auto& self = const_cast<Launcher&>(*this);
        self.storageEnsureCacheLoaded();
    }
    return storage::fastGameSize(game, storage_.cache);
}

bool Launcher::storagePage() const {
    return settings_state_.at(Page::storage) || settings_state_.at(Page::storage_games);
}

void Launcher::storageCancel() {
    if (storage_.cancel) storage_.cancel->store(true, std::memory_order_relaxed);
    ++storage_.generation;
    ++storage_.cover_generation;
    storage_.scanning = false;
}

void Launcher::storageLoadCovers() {
    if (storage_.games.empty()) {
        storage_.cover_slots.clear();
        renderer_.resetStorageCovers(0);
        return;
    }
    const size_t limit = std::min<size_t>(storage_.games.size(), 250);
    storage_.cover_slots.clear();
    storage_.cover_slots.reserve(limit);
    std::vector<std::pair<int, Game>> jobs;
    jobs.reserve(limit);

    const auto findByKey = [&](const std::string& key) -> const Game* {
        for (const auto* list : {&public_library_, &store_private_library_, &installed_library_})
            for (const auto& g : *list) if (gameKey(g) == key) return &g;
        return nullptr;
    };

    for (size_t i = 0; i < limit; ++i) {
        const auto& entry = storage_.games[i];
        const int slot = static_cast<int>(i);
        storage_.cover_slots[entry.key] = slot;
        if (const auto* game = findByKey(entry.key)) jobs.emplace_back(slot, *game);
    }
    renderer_.resetStorageCovers(limit);

    const uint64_t cgen = ++storage_.cover_generation;
    const auto cache_dir = coverCacheDirectory();
    const auto hwnd = hwnd_;
    const auto alive = alive_;
    work_.start([hwnd, alive, cgen, cache_dir, jobs = std::move(jobs)]() mutable {
        std::vector<std::pair<int, ImageBytes>> batch;
        batch.reserve(12);
        const auto flush = [&] {
            if (batch.empty()) return;
            auto ready = std::move(batch);
            batch.clear();
            UiPost{hwnd, alive}([cgen, ready = std::move(ready)](Launcher& app) mutable {
                if (app.storage_.cover_generation != cgen) return;
                for (auto& [slot, img] : ready)
                    app.renderer_.setStorageCover(static_cast<size_t>(slot), std::move(img));
                if (app.settingsOpen() && app.storagePage()) InvalidateRect(app.hwnd_, nullptr, FALSE);
            });
        };
        for (const auto& [slot, game] : jobs) {
            if (!alive->load()) return;
            std::filesystem::path file = cachedArtworkFile(game, ArtworkKind::cover, cache_dir);
            if (file.empty()) file = cachedArtworkFile(game, ArtworkKind::poster, cache_dir);
            if (file.empty()) file = cachedArtworkFile(game, ArtworkKind::hero, cache_dir);
            if (file.empty()) continue;
            auto bytes = readImageBytes(file);
            if (bytes.empty()) continue;
            batch.emplace_back(slot, shareImage(std::move(bytes)));
            if (batch.size() >= 12) flush();
        }
        flush();
    });
}

void Launcher::storageSyncLibrary() {
    std::vector<std::string> sig_parts;
    std::unordered_set<std::string> installed_keys;
    const auto scan = [&](const std::vector<Game>& list) {
        for (const auto& g : list) {
            if (!sizedGame(g)) continue;
            const auto key = gameKey(g);
            if (key.empty() || !installed_keys.insert(key).second) continue;
            sig_parts.push_back(key + "|" + std::to_string(g.size_bytes));
        }
    };
    scan(public_library_);
    scan(store_private_library_);
    scan(installed_library_);
    std::sort(sig_parts.begin(), sig_parts.end());
    uint64_t sig = 14695981039346656037ull;
    for (const auto& p : sig_parts) sig = fnvMix(sig, p);

    if (!storage_.measured && !storage_.scanning && storage_.games.empty()) {
        storage_.installed_signature = sig;
        return;
    }
    if (sig == storage_.installed_signature) return;
    storage_.installed_signature = sig;

    // Immediately drop uninstalled games from the cached list so the UI reflects removal on the same frame.
    std::erase_if(storage_.games, [&](const storage::GameSizeEntry& e) { return !installed_keys.contains(e.key); });
    std::erase_if(storage_.duplicates, [&](const launcher_state::StorageDuplicate& d) { return !installed_keys.contains(d.primary_key); });
    if (!storage_.confirm_delete_key.empty() && !installed_keys.contains(storage_.confirm_delete_key))
        storage_.confirm_delete_key.clear();
    recomputeStorageTotals(storage_);
    storage_.measured = false;
    if (settingsOpen() && storagePage()) storageMeasure(false);
}

void Launcher::storageMeasure(bool force) {
    storageEnsureCacheLoaded();
    if (storage_.scanning && !force) return;
    if (storage_.measured && !force) return;
    if (storage_.cancel) storage_.cancel->store(true, std::memory_order_relaxed);

    const uint64_t generation = ++storage_.generation;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    storage_.cancel = cancel;
    storage_.scanning = true;
    storage_.scan_done = 0;
    storage_.confirm_delete_key.clear();

    // Collect deduplicated installed games with their effective last_played timestamps.
    std::vector<Game> installed;
    std::vector<std::string> sig_parts;
    std::unordered_set<std::string> seen;
    const auto collect = [&](const std::vector<Game>& list) {
        for (const auto& game : list) {
            if (!sizedGame(game)) continue;
            const auto key = gameKey(game);
            if (key.empty() || !seen.insert(key).second) continue;
            sig_parts.push_back(key + "|" + std::to_string(game.size_bytes));
            Game copy = game;
            const auto hkey = recent_games::historyKey(game, account_, gog_state_.account);
            if (const auto found = library_state_.last_played.find(hkey); found != library_state_.last_played.end())
                copy.last_played = std::max(copy.last_played, found->second);
            installed.push_back(std::move(copy));
        }
    };
    collect(public_library_);
    collect(store_private_library_);
    collect(installed_library_);
    std::sort(sig_parts.begin(), sig_parts.end());
    uint64_t sig = 14695981039346656037ull;
    for (const auto& p : sig_parts) sig = fnvMix(sig, p);
    storage_.installed_signature = sig;
    storage_.scan_total = installed.size();

    const auto config_dir = userConfigDirectory();
    const auto video_dir = settings_.video_folder;
    auto cache_copy = storage_.cache;
    const auto hwnd = hwnd_;
    const auto alive = alive_;

    work_.start([hwnd, alive, generation, cancel, force, config_dir, video_dir,
                 installed = std::move(installed), cache = std::move(cache_copy)]() mutable {
        std::vector<storage::GameSizeEntry> entries;
        entries.reserve(installed.size());
        std::unordered_map<std::string, uint64_t> bytes_by_key;
        bytes_by_key.reserve(installed.size());
        uint64_t total_games = 0;

        auto last_progress = std::chrono::steady_clock::now();
        for (size_t i = 0; i < installed.size(); ++i) {
            if (cancel->load(std::memory_order_relaxed)) return;
            const auto& game = installed[i];
            const uint64_t bytes = storage::resolveGameSize(game, cache, force, *cancel);
            if (cancel->load(std::memory_order_relaxed)) return;

            const auto key = gameKey(game);
            const auto path = storage::gamePath(game);
            storage::GameSizeEntry entry;
            entry.key = key;
            entry.name = game.name;
            entry.source = game.source;
            entry.platform = gameStoreLabel(game);
            entry.drive = storage::driveRoot(path);
            entry.bytes = bytes;
            entry.last_played = game.last_played;
            entry.from_manifest = game.size_bytes > 0;
            if (bytes > 0) {
                total_games += bytes;
                bytes_by_key[key] = bytes;
            }
            entries.push_back(std::move(entry));

            const auto now = std::chrono::steady_clock::now();
            if (now - last_progress >= std::chrono::milliseconds(200)) {
                last_progress = now;
                const size_t done = i + 1;
                const size_t total = installed.size();
                UiPost{hwnd, alive}([generation, done, total](Launcher& app) {
                    if (app.storage_.generation != generation) return;
                    app.storage_.scan_done = done;
                    app.storage_.scan_total = total;
                    if (app.settingsOpen() && app.storagePage()) { app.buildSettingsRows(); InvalidateRect(app.hwnd_, nullptr, FALSE); }
                });
            }
        }

        if (cancel->load(std::memory_order_relaxed)) return;

        std::sort(entries.begin(), entries.end(), [](const storage::GameSizeEntry& a, const storage::GameSizeEntry& b) {
            if (a.bytes != b.bytes) return a.bytes > b.bytes;
            return a.name < b.name;
        });

        auto drives = storage::buildDrives(entries, config_dir);

        std::vector<launcher_state::StorageDuplicate> duplicates;
        const versions::Index version_index(installed, true);
        for (const auto& [group_id, copies] : version_index.groups) {
            if (copies.size() < 2) continue;
            launcher_state::StorageDuplicate dup;
            dup.group_id = group_id;
            dup.primary_key = gameKey(copies.front());
            dup.name = copies.front().name;
            dup.installed_copies = copies.size();
            for (size_t i = 0; i < copies.size(); ++i) {
                if (i) dup.platforms += L" · ";
                dup.platforms += gameStoreLabel(copies[i]);
                if (const auto found = bytes_by_key.find(gameKey(copies[i])); found != bytes_by_key.end())
                    dup.total_bytes += found->second;
            }
            duplicates.push_back(std::move(dup));
        }
        std::sort(duplicates.begin(), duplicates.end(), [](const auto& a, const auto& b) {
            if (a.total_bytes != b.total_bytes) return a.total_bytes > b.total_bytes;
            return a.name < b.name;
        });

        auto caches = storage::measureCaches(config_dir, video_dir, *cancel);
        if (cancel->load(std::memory_order_relaxed)) return;
        uint64_t total_cache = 0;
        for (const auto& b : caches) total_cache += b.bytes;

        if (cache.dirty) {
            storage::saveCache(cache, config_dir / L"storage-cache.tsv");
            cache.dirty = false;
        }

        UiPost{hwnd, alive}([generation, total_games, total_cache,
                             cache = std::move(cache),
                             drives = std::move(drives),
                             entries = std::move(entries),
                             duplicates = std::move(duplicates),
                             caches = std::move(caches)](Launcher& app) mutable {
            if (app.storage_.generation != generation) return;
            app.storage_.cache = std::move(cache);
            app.storage_.drives = std::move(drives);
            app.storage_.games = std::move(entries);
            app.storage_.duplicates = std::move(duplicates);
            app.storage_.caches = std::move(caches);
            app.storage_.total_games_bytes = total_games;
            app.storage_.total_cache_bytes = total_cache;
            app.storage_.scanning = false;
            app.storage_.measured = true;
            app.storageLoadCovers();
            if (app.settingsOpen()) {
                app.buildSettingsRows();
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            }
        });
    });
}

// System → Pamięć masowa: the free space at a glance. Measured drives when the page has been open, else the one
// Launchme's data is on (one question to the system, no scan).
Row Launcher::storageSummaryRow() const {
    uint64_t free = 0, capacity = 0;
    for (const auto& drive : storage_.drives) { free += drive.free; capacity += drive.capacity; }
    if (!capacity) {
        std::error_code ec;
        if (const auto space = std::filesystem::space(userConfigDirectory(), ec); !ec) { free = space.available; capacity = space.capacity; }
    }
    Row row{Id::page, Control::page, tr(L"Dyski i rozmiary gier"), tr(L"Co zajmuje miejsce, duplikaty i czyszczenie cache."),
            capacity ? size_text::of(free) + L" " + std::wstring(tr(L"wolne")) : std::wstring{}};
    row.page = Page::storage;
    row.key = std::to_string(static_cast<int>(Page::storage));
    row.icon = 0xEDA2;
    if (capacity) row.progress = static_cast<float>(static_cast<double>(capacity - std::min(free, capacity)) / static_cast<double>(capacity));
    return row;
}

std::vector<Row> Launcher::storageSettingsRows() const {
    const auto& s = storage_;
    std::vector<Row> rows;
    std::wstring section;
    const auto add = [&](Row row) {
        if (!section.empty()) { row.section = std::move(section); section.clear(); }
        rows.push_back(std::move(row));
    };

    const auto findByKey = [&](const std::string& key) -> const Game* {
        for (const auto* list : {&public_library_, &store_private_library_, &installed_library_})
            for (const auto& g : *list) if (gameKey(g) == key) return &g;
        return nullptr;
    };

    const auto makeGameRow = [&](const storage::GameSizeEntry& g) {
        std::wstring desc = g.platform;
        if (const auto drive = std::find_if(s.drives.begin(), s.drives.end(), [&](const auto& d) { return d.root == g.drive; }); drive != s.drives.end()) desc += L" · " + driveTitle(*drive);
        const std::wstring played = formatLastPlayedDate(g.last_played);
        if (!played.empty()) desc += L" · " + played;
        Row row{Id::storage_game, Control::action, g.name, std::move(desc),
                g.bytes > 0 ? size_text::of(g.bytes) : std::wstring(L"—")};
        row.key = g.key;
        if (const auto it = s.cover_slots.find(g.key); it != s.cover_slots.end()) row.cover_slot = it->second;
        if (const auto* game = findByKey(g.key)) {
            const bool direct_files = isDirectFileRemoval(*game);
            if (canUninstall(*game) || (direct_files && !storage::trashTarget(*game, userHome(), {}).empty())) {
                const bool confirming = s.confirm_delete_key == g.key;
                if (confirming && direct_files) row.description = tr(L"Do Kosza trafi: ") + storageTrashTarget(*game).wstring();
                row.badge = confirming ? std::wstring(tr(L"Potwierdź")) : L"\uE74D";
                row.reset = "storage-delete:" + g.key;
                row.badge_danger = true; row.to_trash = direct_files;
            }
        }
        return row;
    };

    // ---- Drill-down page: Installed games library (all or per drive) with sorting & delete ----
    if (settings_state_.at(Page::storage_games)) {
        const auto* frame = settings_state_.top();
        const std::wstring active_drive = frame && !frame->key.empty() ? text_encoding::wideLenient(frame->key) : s.drive_filter;

        section = tr(L"Sortowanie i filtr");
        {
            Row sort_row{Id::storage_sort, Control::choice, tr(L"Sortuj według"),
                         L""};
            for (const auto* label : storage_sort_labels) sort_row.choices.push_back({tr(label)});
            sort_row.choice = std::clamp(s.sort_mode, 0, static_cast<int>(storage_sort_labels.size()) - 1);
            sort_row.value = sort_row.choices[static_cast<size_t>(sort_row.choice)].label;
            add(std::move(sort_row));
        }
        if (s.drives.size() > 1 && (!frame || frame->key.empty())) {
            Row drv{Id::storage_drive_filter, Control::choice, tr(L"Dysk"),
                    tr(L"Pokaż gry ze wszystkich dysków lub tylko z jednego.")};
            drv.choices.push_back({tr(L"Wszystkie dyski")});
            int selected = 0;
            for (size_t i = 0; i < s.drives.size(); ++i) {
                std::wstring label = driveTitle(s.drives[i]);
                drv.choices.push_back({std::move(label)});
                if (s.drives[i].root == active_drive) selected = static_cast<int>(i) + 1;
            }
            drv.choice = selected;
            drv.value = drv.choices[static_cast<size_t>(selected)].label;
            add(std::move(drv));
        }

        std::vector<const storage::GameSizeEntry*> list;
        list.reserve(s.games.size());
        uint64_t subset_bytes = 0;
        for (const auto& g : s.games) {
            if (!active_drive.empty() && g.drive != active_drive) continue;
            list.push_back(&g);
            subset_bytes += g.bytes;
        }
        std::sort(list.begin(), list.end(), [&](const storage::GameSizeEntry* a, const storage::GameSizeEntry* b) {
            switch (s.sort_mode) {
            case 1: // Size ascending
                if (a->bytes != b->bytes) return a->bytes < b->bytes;
                return a->name < b->name;
            case 2: // Oldest / never played first (ideal for cleanup!)
                if (a->last_played != b->last_played) return a->last_played < b->last_played;
                if (a->bytes != b->bytes) return a->bytes > b->bytes;
                return a->name < b->name;
            case 3: // Most recently played first
                if (a->last_played != b->last_played) return a->last_played > b->last_played;
                if (a->bytes != b->bytes) return a->bytes > b->bytes;
                return a->name < b->name;
            default: // Size descending
                if (a->bytes != b->bytes) return a->bytes > b->bytes;
                return a->name < b->name;
            }
        });

        section = (active_drive.empty() ? std::wstring(tr(L"Zainstalowane gry")) : active_drive) +
                  L" · " + counts::games(list.size()) + L" · " + size_text::of(subset_bytes);
        for (const auto* g : list) add(makeGameRow(*g));
        return rows;
    }

    // ---- Main Storage overview page ----
    if (s.scanning) {
        Row status{Id::storage_refresh, Control::action, tr(L"Obliczanie miejsca na dysku…"),
                   (s.scan_total ? std::to_wstring(s.scan_done) + L" / " + std::to_wstring(s.scan_total) + L" · " : std::wstring{}) +
                       tr(L"Następnym razem pójdzie szybciej."),
                   tr(L"Anuluj")};
        status.progress = s.scan_total ? static_cast<float>(s.scan_done) / static_cast<float>(s.scan_total) : 0.0f;
        add(std::move(status));
    } else {
        std::wstring summary = tr(L"Zainstalowane gry: ") + size_text::of(s.total_games_bytes) +
                               L" · " + tr(L"Cache Launchme: ") + size_text::of(s.total_cache_bytes);
        add({Id::storage_refresh, Control::action, tr(L"Odśwież pomiar dysku"),
             std::move(summary), tr(L"Odśwież")});
    }

    if (!s.drives.empty()) {
        section = tr(L"Dyski");
        for (const auto& d : s.drives) {
            std::wstring title = driveTitle(d);
            const uint64_t used = d.capacity >= d.free ? d.capacity - d.free : 0;
            const uint64_t other = used >= d.games_bytes ? used - d.games_bytes : 0;
            std::wstring desc;
            if (d.game_count > 0)
                desc = tr(L"Gry: ") + size_text::of(d.games_bytes) + L" (" + counts::games(d.game_count) + L") · " +
                       tr(L"Inne: ") + size_text::of(other) + L" · ";
            desc += tr(L"Wolne: ") + size_text::of(d.free) + L" / " + size_text::of(d.capacity);
            Row row{Id::storage_drive, Control::page, std::move(title), std::move(desc),
                    size_text::of(d.free) + L" " + std::wstring(tr(L"wolne"))};
            row.page = Page::storage_games;
            row.key = text_encoding::utf8Lenient(d.root);
            row.icon = 0xEDA2; // Drive/SSD icon badge.
            row.progress = d.capacity ? static_cast<float>(static_cast<double>(used) / static_cast<double>(d.capacity)) : 0.0f;
            row.progress_secondary = d.capacity ? static_cast<float>(static_cast<double>(std::min(d.games_bytes, used)) / static_cast<double>(d.capacity)) : 0.0f;
            add(std::move(row));
        }
    }

    if (!s.games.empty()) {
        section = tr(L"Biblioteka na dysku");
        Row all_games{Id::page, Control::page, tr(L"Wszystkie zainstalowane gry"),
                      tr(L"Wszystkie gry według rozmiaru lub ostatniego grania; tu je odinstalujesz."),
                      counts::games(s.games.size()) + L" · " + size_text::of(s.total_games_bytes)};
        all_games.page = Page::storage_games;
        all_games.key.clear();
        all_games.icon = 0xE8F1; // Library icon badge.
        add(std::move(all_games));
    }

    if (!s.duplicates.empty()) {
        section = tr(L"Duplikaty między sklepami");
        for (const auto& dup : s.duplicates) {
            std::wstring desc = dup.platforms;
            if (dup.total_bytes > 0) desc += L" · " + std::wstring(tr(L"Łącznie: ")) + size_text::of(dup.total_bytes);
            Row row{Id::storage_duplicate, Control::action, dup.name, std::move(desc), tr(L"Właściwości")};
            row.key = dup.primary_key;
            if (const auto it = s.cover_slots.find(dup.primary_key); it != s.cover_slots.end()) row.cover_slot = it->second;
            add(std::move(row));
        }
    }

    if (!s.games.empty()) {
        section = tr(L"Największe gry");
        const size_t limit = std::min<size_t>(s.games.size(), 6);
        for (size_t i = 0; i < limit; ++i) {
            if (s.games[i].bytes == 0) continue;
            add(makeGameRow(s.games[i]));
        }
    }

    if (!s.caches.empty()) {
        section = tr(L"Cache Launchme");
        for (const auto& bucket : s.caches) {
            std::wstring desc = tr(cacheDescription(bucket.kind));
            if (bucket.files > 0)
                desc += L" · " + std::wstring(tr(L"Pliki: ")) + std::to_wstring(bucket.files) + L" (" + size_text::of(bucket.bytes) + L")";
            Row row{Id::storage_clear_cache, Control::action, tr(cacheTitle(bucket.kind)), std::move(desc),
                    bucket.bytes > 0 ? size_text::of(bucket.bytes) + L" · " + std::wstring(tr(L"Wyczyść")) : std::wstring(tr(L"Pusty"))};
            row.key = cacheSlug(bucket.kind);
            row.icon = 0xE8B7; // Cache cleanup icon badge.
            const bool clearing = s.clearing.contains(row.key);
            if (clearing) row.value = tr(L"Czyszczenie…");
            row.locked = clearing || s.scanning || bucket.bytes == 0;
            add(std::move(row));
        }
    }

    return rows;
}

bool Launcher::storageChoose(const settings_ui::Row& row) {
    if (row.id == Id::storage_sort) {
        storage_.sort_mode = std::clamp(settings_state_.choice, 0, static_cast<int>(storage_sort_labels.size()) - 1);
        settings_state_.editing = false;
        buildSettingsRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (row.id == Id::storage_drive_filter) {
        const int idx = settings_state_.choice;
        storage_.drive_filter = (idx > 0 && static_cast<size_t>(idx - 1) < storage_.drives.size())
            ? storage_.drives[static_cast<size_t>(idx - 1)].root
            : std::wstring{};
        settings_state_.editing = false;
        buildSettingsRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    return false;
}

bool Launcher::storageDeleteGame(const std::string& key) {
    if (!profileMay(profiles::Action::uninstall)) return false;
    const auto findByKey = [&](const std::string& k) -> const Game* {
        for (const auto* list : {&public_library_, &store_private_library_, &installed_library_})
            for (const auto& g : *list) if (gameKey(g) == k) return &g;
        return nullptr;
    };
    const Game* found = findByKey(key);
    if (!found) { audio_.navigate(); return false; }
    if (sessionState(*found) != SessionState::none) {
        showNotification(NotificationKind::error, found->name, tr(L"Zamknij grę przed jej usunięciem."), 0, {NoticeTarget::Action::temporary});
        return true;
    }
    // Two-press confirmation directly on the red trash button.
    if (storage_.confirm_delete_key != key) {
        storage_.confirm_delete_key = key;
        settings_state_.editing = true;
        buildSettingsRows();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    storage_.confirm_delete_key.clear();
    settings_state_.editing = false;
    const Game game = *found;

    // Store games (Steam/Aurelia, Epic, GOG, Xbox, Amazon, EA, Ubisoft, Battle.net): use the native uninstall path.
    // Once the store finishes uninstalling, buildShelves() -> storageSyncLibrary() prunes the game and re-measures drives.
    if (!isDirectFileRemoval(game) && canUninstall(game)) {
        buildSettingsRows();
        uninstallGame(game);
        return true;
    }

    // DRM-free, emulated ROMs and custom games: move files safely to Recycle Bin / FreeDesktop Trash.
    const auto target = storageTrashTarget(game);
    if (target.empty()) {
        showNotification(NotificationKind::error, game.name, tr(L"Nie znaleziono plików gry do usunięcia."));
        buildSettingsRows();
        return true;
    }
    const auto hwnd = hwnd_;
    const auto alive = alive_;
    const auto cache_key = storage::pathKey(storage::gamePath(game));
    work_.start([hwnd, alive, game, key, target, cache_key] {
        const bool ok = storage::movePathToTrash(target);
        UiPost{hwnd, alive}([game, key, ok, cache_key](Launcher& app) {
            if (!ok) {
                app.showNotification(NotificationKind::error, game.name, tr(L"Nie udało się przenieść plików do Kosza."));
                if (app.settingsOpen()) { app.buildSettingsRows(); InvalidateRect(app.hwnd_, nullptr, FALSE); }
                return;
            }
            removeKeyFromStorageState(app.storage_, key);
            if (!cache_key.empty()) {
                app.storage_.cache.entries.erase(cache_key);
                storage::saveCache(app.storage_.cache, userConfigDirectory() / L"storage-cache.tsv");
            }
            if (game.source == GameSource::drmfree && !game.source_id.empty()) {
                auto& list = app.drm_catalog_.games;
                list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& e) { return e.id == game.source_id; }), list.end());
                app.saveDrmFree();
                app.applyDrmFree();
            } else if (app.canRemoveFromLibrary(game)) {
                app.removeCustomGame(game.source_id);
            } else if (!game.rom.empty()) {
                // Async ROM rescan will call buildShelves() -> storageSyncLibrary() once done;
                // meanwhile the game is already removed from storage_.games above.
                app.startRomScan();
            }
            app.showNotification(NotificationKind::launch, game.name, tr(L"Przeniesiono do Kosza."));
            if (app.settingsOpen()) { app.buildSettingsRows(); InvalidateRect(app.hwnd_, nullptr, FALSE); }
        });
    });
    showNotification(NotificationKind::launch, game.name, tr(L"Przenoszenie do Kosza…"));
    audio_.context();
    buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool Launcher::storageSettingsActivate(const settings_ui::Row& row) {
    if (!storage_.confirm_delete_key.empty()) { storage_.confirm_delete_key.clear(); buildSettingsRows(); }
    if (row.id == Id::storage_refresh) {
        if (storage_.scanning) {
            storageCancel();
            buildSettingsRows();
            audio_.context();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            storageMeasure(true);
            buildSettingsRows();
            audio_.context();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    if (row.id == Id::storage_clear_cache) {
        const auto kind = cacheKindFromSlug(row.key);
        if (!kind) return true;
        const auto config_dir = userConfigDirectory();
        const auto video_dir = settings_.video_folder;
        const auto hwnd = hwnd_;
        const auto alive = alive_;
        const auto title = std::wstring(tr(cacheTitle(*kind)));
        if (!storage_.clearing.insert(row.key).second) return true; // Being cleared already.
        // Only the caches and the free space are measured again: the games on the disks are the same.
        work_.start([hwnd, alive, kind = *kind, slug = row.key, config_dir, video_dir, title, entries = storage_.games] {
            storage::clearCache(kind, config_dir, video_dir);
            const std::atomic_bool cancel{false};
            auto caches = storage::measureCaches(config_dir, video_dir, cancel);
            auto drives = storage::buildDrives(entries, config_dir);
            UiPost{hwnd, alive}([title, slug, caches = std::move(caches), drives = std::move(drives)](Launcher& app) mutable {
                app.storage_.clearing.erase(slug);
                app.storage_.caches = std::move(caches);
                app.storage_.total_cache_bytes = 0;
                for (const auto& bucket : app.storage_.caches) app.storage_.total_cache_bytes += bucket.bytes;
                app.storage_.drives = std::move(drives);
                recomputeStorageTotals(app.storage_); // A game may have gone meanwhile.
                app.showNotification(NotificationKind::launch, title, tr(L"Cache wyczyszczony."));
                if (app.settingsOpen()) { app.buildSettingsRows(); InvalidateRect(app.hwnd_, nullptr, FALSE); }
            });
        });
        audio_.context();
        buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (row.id == Id::storage_game) {
        // Size readout is non-clickable on purpose; uninstall/trash happens via the red danger badge.
        return true;
    }
    if (row.id == Id::storage_duplicate) {
        const auto findGame = [&](const std::vector<Game>& list) -> const Game* {
            for (const auto& g : list) if (gameKey(g) == row.key) return &g;
            return nullptr;
        };
        const Game* game = findGame(public_library_);
        if (!game) game = findGame(store_private_library_);
        if (!game) game = findGame(installed_library_);
        if (game && launchEditable(*game)) {
            openLaunchEditor(*game);
            return true;
        }
        audio_.navigate();
        return true;
    }
    return false;
}
