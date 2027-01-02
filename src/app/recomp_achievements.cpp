// Recomp Achievements in the running launcher (Recomp Achievements License v1.1 section 3):
// - identifies recomp games (installed via Stores → Recomps, or manually added folders holding
//   recomplauncher.json / default.xex),
// - serves the local RL_SESSION NDJSON pipe/socket while a recomp runs (hello, native_list,
//   native, event, unlock; answers with quiet and memory rules list),
// - watches ReXGlue's achievements/<TITLE_ID>.toml files for Xbox 360 recomps (including a final
//   look shortly after exit),
// - feeds Launchme's achievements screen, Details, Desktop pane, Game Index, lasting earned copy
//   and over-game achievement cards.
#include "launcher.hpp"
#include "../library/earned_achievements.hpp"
#include "../library/local_achievements.hpp"
#include "../library/recomp_achievements.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/recomp_channel.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>

namespace launcher_state {
struct RecompSession {
    std::string key;
    Game game;
    recomp_achievements::Target target;
    recomp_achievements::Resolved resolved;
    std::set<std::string> known_unlocked;
    // Reapply messages received while a worker was still reading its snapshot.
    std::map<std::string, recomp_achievements::Unlock> live_unlocks;
    std::unique_ptr<recomp_channel::Server> server;
    uint64_t generation = 0;
    uint64_t rex_next_at = 0;
    bool resolved_ready = false;
    bool hello_received = false;
    bool hello_memory = false;
    bool list_sent = false;
    bool rex_pending = false;
    bool ending = false;
};
} // namespace launcher_state

namespace {
constexpr uint64_t rex_poll_ms = 2000;
constexpr auto rex_exit_settle = std::chrono::seconds(2);
std::mutex& storeMutex() { static std::mutex mutex; return mutex; }

std::filesystem::path recompConfigDir() { return userConfigDirectory() / L"recomps"; }
std::filesystem::path recompStoreFile(const std::filesystem::path& config_dir) { return config_dir / L"achievements-store.json"; }

bool pathInside(const std::filesystem::path& candidate, const std::filesystem::path& folder) {
    if (candidate.empty() || folder.empty()) return false;
    std::error_code ec;
    const auto rel = candidate.lexically_normal().lexically_relative(folder.lexically_normal());
    return !ec && !rel.empty() && *rel.begin() != L"..";
}

std::string sessionToken(uint64_t generation) {
#ifdef _WIN32
    return std::to_string(GetCurrentProcessId()) + "-" + std::to_string(generation);
#else
    return "s" + std::to_string(generation);
#endif
}

std::set<uint32_t> unlockedNumericIds(const std::set<std::string>& keys) {
    std::set<uint32_t> out;
    for (const auto& k : keys) {
        if (k.empty() || !std::all_of(k.begin(), k.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) continue;
        try { out.insert(static_cast<uint32_t>(std::stoul(k))); } catch (...) {}
    }
    return out;
}

void maybeSendMemoryList(launcher_state::RecompSession& session) {
    if (!session.server || !session.hello_received || !session.hello_memory || !session.resolved_ready || session.list_sent) return;
    session.list_sent = true;
    const auto msg = recomp_achievements::buildListMessage(
        session.resolved.definitions, unlockedNumericIds(session.known_unlocked), session.resolved.rich_presence);
    if (!msg.empty()) session.server->send(msg);
}
} // namespace

std::optional<recomp_achievements::Target> Launcher::recompAchievementTarget(const Game& game) const {
    if (!isGame(game) || appEntry(game) || !localFileGame(game.source)) return {};
    const auto config_dir = recompConfigDir();
    const auto language = text_encoding::utf8Lenient(i18n::steamLanguage());

    // 1. Installed port from Stores → Recomps.
    for (const auto& installed : recomps_.installed.games) {
        std::string matched_pack;
        bool matched = false;
        if (game.source == GameSource::custom && !game.source_id.empty()) {
            for (const auto& [pack, lib_id] : installed.library)
                if (lib_id == game.source_id) { matched = true; matched_pack = pack; break; }
        }
        if (!matched && !installed.folder.empty()) {
            const auto& exe = game.executable.get();
            const auto& dir = game.install_directory.get();
            matched = pathInside(exe, installed.folder) || pathInside(dir, installed.folder) ||
                      (!dir.empty() && dir.lexically_normal() == installed.folder.lexically_normal());
        }
        if (!matched) continue;
        recomp_achievements::Target target;
        target.game_id = installed.id;
        target.pack_id = matched_pack;
        target.origin = installed.origin;
        target.title_id = installed.title_id;
        target.achievements_folder = installed.achievements_folder;
        target.install_folder = installed.folder;
        target.manifest_json = installed.manifest;
        target.system = installed.system;
        target.config_dir = config_dir;
        target.language = language;
        for (const auto& [id, path] : installed.inputs) if (!path.empty()) target.input_paths.push_back(path);
        // Backfill metadata from the loaded catalogue for ports installed before these fields were saved.
        if (recomps_.catalog) {
            if (const auto* app = recomps_.catalog->find(installed.id)) {
                if (target.origin.empty()) target.origin = app->origin;
                if (target.title_id.empty()) target.title_id = app->title_id;
                if (target.achievements_folder.empty()) target.achievements_folder = app->achievements_folder;
            }
        }
        return target;
    }

    // 2. Manually added game folder containing a recomplauncher.json or Xbox 360 default.xex.
    const auto folder = localAchievementsFolder(game);
    if (folder.empty()) return {};
    const bool has_manifest = file_io::isFile(folder / L"recomplauncher.json");
    const bool has_xex = file_io::isFile(folder / L"default.xex") || file_io::isFile(folder / L"game" / L"default.xex");
    if (!has_manifest && !has_xex) return {};

    recomp_achievements::Target target;
    target.game_id = gameCacheKey(game);
    target.origin = has_xex ? "x360" : "";
    target.install_folder = folder;
    target.config_dir = config_dir;
    target.language = language;
    return target;
}

void Launcher::startRecompSession(const Game& game, GameAction& action) {
    if (!runtime_started_) return;
    const auto target = recompAchievementTarget(game);
    if (!target) return;
    const auto key = gameKey(game);
    if (key.empty()) return;
    stopRecompSession(key);

    auto session = std::make_shared<launcher_state::RecompSession>();
    session->key = key;
    session->game = game;
    session->target = *target;
    session->generation = ++recomps_.session_generation;

    auto server = std::make_unique<recomp_channel::Server>();
    const auto alive = alive_;
    const auto post = uiPost();
    const uint64_t gen = session->generation;
    if (server->start(sessionToken(gen), [alive, post, key, gen](std::string_view line) {
            if (!alive->load()) return;
            auto parsed = recomp_achievements::parseMessage(line);
            if (!parsed) return;
            post([key, gen, msg = std::move(*parsed)](Launcher& app) mutable {
                app.onRecompChannelMessage(key, gen, std::move(msg));
            });
        })) {
        std::erase_if(action.environment, [](const auto& pair) {
            return ascii_text::equalIgnoreCase(text_encoding::utf8Lenient(pair.first), "RL_SESSION");
        });
        action.environment.emplace_back(L"RL_SESSION", server->address());
        const bool has_rl = std::any_of(action.environment.begin(), action.environment.end(), [](const auto& pair) {
            return ascii_text::equalIgnoreCase(text_encoding::utf8Lenient(pair.first), "RECOMPLAUNCHER");
        });
        if (!has_rl) action.environment.emplace_back(L"RECOMPLAUNCHER", L"1");
        session->server = std::move(server);
    }

    recomps_.sessions[key] = session;

    // Pre-resolve definitions, Xbox 360 default.xex and existing ReXGlue unlocks off the UI thread.
    work_.start([target = *target, key, gen, alive, post] {
        recomp_achievements::Store store;
        {
            std::lock_guard lock(storeMutex());
            store = recomp_achievements::loadStore(recompStoreFile(target.config_dir));
        }
        auto resolved = recomp_achievements::resolve(target, &store);
        if (!alive->load()) return;
        post([key, gen, resolved = std::move(resolved)](Launcher& app) mutable {
            app.onRecompSessionResolved(key, gen, std::move(resolved));
        });
    });
}

void Launcher::stopRecompSession(const std::string& key) {
    const auto it = recomps_.sessions.find(key);
    if (it == recomps_.sessions.end()) return;
    if (it->second && it->second->server) it->second->server->stop();
    recomps_.sessions.erase(it);
}

void Launcher::stopAllRecompSessions() {
    for (auto& [key, session] : recomps_.sessions)
        if (session && session->server) session->server->stop();
    recomps_.sessions.clear();
}

void Launcher::endRecompSession(const std::string& key) {
    const auto it = recomps_.sessions.find(key);
    if (it == recomps_.sessions.end() || !it->second) return;
    auto session = it->second;
    if (session->ending) return;
    session->ending = true;
    const bool rex = !session->resolved.title_id.empty() || session->target.origin == "x360";
    if (!rex) {
        stopRecompSession(key);
        return;
    }
    // Xbox 360 ReXGlue ports may flush unlocks as they close: do one final check before tearing down.
    const auto target = session->target;
    const auto title_id = session->resolved.title_id.empty() ? session->target.title_id : session->resolved.title_id;
    const uint64_t gen = session->generation;
    const auto alive = alive_;
    const auto post = uiPost();
    work_.start([target, title_id, key, gen, alive, post] {
        for (auto waited = std::chrono::milliseconds(0); waited < rex_exit_settle && alive->load(); waited += std::chrono::milliseconds(100))
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!alive->load()) return;
        const auto files = recomp_achievements::findUnlockFiles(target.install_folder, target.achievements_folder, title_id, target.search_user_roots, target.extra_roots);
        auto unlocks = recomp_achievements::readRexUnlocks(files);
        post([key, gen, unlocks = std::move(unlocks)](Launcher& app) mutable {
            app.onRecompRexUnlocks(key, gen, std::move(unlocks), true);
        });
    });
}

void Launcher::onRecompSessionResolved(const std::string& key, uint64_t generation, recomp_achievements::Resolved resolved) {
    const auto it = recomps_.sessions.find(key);
    if (it == recomps_.sessions.end() || !it->second || it->second->generation != generation) return;
    auto& session = *it->second;
    session.resolved = std::move(resolved);
    session.resolved_ready = true;
    auto& list = session.resolved.achievements;
    for (const auto& [key_raw, unlock] : session.live_unlocks) {
        const auto id = recomp_achievements::schemaKey(session.resolved.definitions, key_raw, unlock.source);
        auto it_item = std::find_if(list.items.begin(), list.items.end(), [&](const auto& item) { return item.id == id; });
        if (it_item == list.items.end()) {
            auto& item = list.items.emplace_back();
            item.id = id;
            item.name = local_achievements::readableId(id);
            it_item = list.items.end() - 1;
        }
        if (!it_item->achieved) {
            it_item->achieved = true;
            it_item->unlocked_at = unlock.at;
            ++list.unlocked;
        }
        list.total = static_cast<uint32_t>(list.items.size());
        session.resolved.found = true;
    }
    session.known_unlocked.clear();
    for (const auto& item : session.resolved.achievements.items)
        if (item.achieved) session.known_unlocked.insert(item.id);
    if (session.resolved.found) applyRecompListToUi(key, session.game, session.resolved.achievements);
    maybeSendMemoryList(session);
}

void Launcher::onRecompChannelMessage(const std::string& key, uint64_t generation, recomp_achievements::Message message) {
    const auto it = recomps_.sessions.find(key);
    if (it == recomps_.sessions.end() || !it->second || it->second->generation != generation) return;
    auto& session = *it->second;
    using Type = recomp_achievements::Message::Type;

    if (message.type == Type::hello) {
        session.hello_received = true;
        session.hello_memory = message.memory;
        if (session.server && achievementCardsFor(achievement_watch::Source::recomp))
            session.server->send(recomp_achievements::buildQuietMessage());
        maybeSendMemoryList(session);
        return;
    }

    if (message.type == Type::native_list && !message.native_list.empty()) {
        const auto target = session.target;
        const auto alive = alive_;
        const auto post = uiPost();
        work_.start([target, entries = std::move(message.native_list), key, generation, alive, post]() mutable {
            recomp_achievements::Store store;
            {
                std::lock_guard lock(storeMutex());
                const auto file = recompStoreFile(target.config_dir);
                store = recomp_achievements::loadStore(file);
                if (recomp_achievements::setNativeList(store, target.storeKey(), std::move(entries)))
                    recomp_achievements::saveStore(store, file);
            }
            auto resolved = recomp_achievements::resolve(target, &store);
            if (!alive->load()) return;
            post([key, generation, resolved = std::move(resolved)](Launcher& app) mutable {
                app.onRecompSessionResolved(key, generation, std::move(resolved));
            });
        });
        return;
    }

    if (message.type == Type::native || message.type == Type::unlock) {
        if (!message.id) return;
        const std::string ach_key = (message.type == Type::native ? "native:" : "") + std::to_string(message.id);
        const auto id = recomp_achievements::schemaKey(session.resolved.definitions, ach_key, {});
        std::wstring title = L"#" + std::to_wstring(message.id);
        std::wstring description;
        for (const auto& def : session.resolved.definitions) {
            if (std::to_string(def.id) == id) {
                if (!def.title.empty()) title = def.title;
                description = def.description;
                break;
            }
        }
        const std::string_view src = message.type == Type::native ? "native" : "memory";
        recordRecompUnlock(session, ach_key, title, description, unix_time::now(), src, !message.earlier);
        return;
    }

    if (message.type == Type::event && !message.name.empty()) {
        std::string ach_key = "event:" + message.name;
        std::wstring title = local_achievements::readableId(message.name);
        std::wstring description;
        for (const auto& def : session.resolved.definitions) {
            if (def.event == message.name) {
                ach_key = std::to_string(def.id);
                if (!def.title.empty()) title = def.title;
                description = def.description;
                break;
            }
        }
        recordRecompUnlock(session, ach_key, title, description, unix_time::now(), "event", !message.earlier);
    }
}

void Launcher::pollRecompSessions(const std::vector<std::pair<std::string, Game>>& running) {
    // Adopt externally started recomp games into watch-only sessions so ReXGlue .toml unlocks still toast.
    for (const auto& [key, game] : running) {
        if (recomps_.sessions.contains(key)) continue;
        const auto target = recompAchievementTarget(game);
        if (!target) continue;
        auto session = std::make_shared<launcher_state::RecompSession>();
        session->key = key;
        session->game = game;
        session->target = *target;
        session->generation = ++recomps_.session_generation;
        recomps_.sessions[key] = session;
        const uint64_t gen = session->generation;
        const auto alive = alive_;
        const auto post = uiPost();
        work_.start([target = *target, key, gen, alive, post] {
            recomp_achievements::Store store;
            {
                std::lock_guard lock(storeMutex());
                store = recomp_achievements::loadStore(recompStoreFile(target.config_dir));
            }
            auto resolved = recomp_achievements::resolve(target, &store);
            if (!alive->load()) return;
            post([key, gen, resolved = std::move(resolved)](Launcher& app) mutable {
                app.onRecompSessionResolved(key, gen, std::move(resolved));
            });
        });
    }

    const auto now = GetTickCount64();
    for (auto& [key, session] : recomps_.sessions) {
        if (!session || session->ending || !session->resolved_ready || session->rex_pending || now < session->rex_next_at) continue;
        const std::string title_id = session->resolved.title_id.empty() ? session->target.title_id : session->resolved.title_id;
        if (title_id.empty()) continue;
        session->rex_pending = true;
        session->rex_next_at = now + rex_poll_ms;
        const auto target = session->target;
        const uint64_t gen = session->generation;
        const auto alive = alive_;
        const auto post = uiPost();
        work_.start([target, title_id, key, gen, alive, post] {
            const auto files = recomp_achievements::findUnlockFiles(target.install_folder, target.achievements_folder, title_id, target.search_user_roots, target.extra_roots);
            auto unlocks = recomp_achievements::readRexUnlocks(files);
            if (!alive->load()) return;
            post([key, gen, unlocks = std::move(unlocks)](Launcher& app) mutable {
                app.onRecompRexUnlocks(key, gen, std::move(unlocks), false);
            });
        }, workFailed([key, gen](Launcher& app) {
            if (const auto found = app.recomps_.sessions.find(key); found != app.recomps_.sessions.end() && found->second && found->second->generation == gen)
                found->second->rex_pending = false;
        }));
    }
}

void Launcher::onRecompRexUnlocks(const std::string& key, uint64_t generation, std::map<uint32_t, uint64_t> unlocks, bool final_check) {
    const auto it = recomps_.sessions.find(key);
    if (it == recomps_.sessions.end() || !it->second || it->second->generation != generation) return;
    auto& session = *it->second;
    session.rex_pending = false;
    for (const auto& [id, at] : unlocks) {
        const std::string ach_key = "native:" + std::to_string(id);
        const auto schema_id = recomp_achievements::schemaKey(session.resolved.definitions, ach_key, "rexglue");
        if (session.known_unlocked.contains(schema_id)) continue;
        std::wstring title = L"#" + std::to_wstring(id);
        std::wstring description;
        for (const auto& def : session.resolved.definitions) {
            if (std::to_string(def.id) == schema_id) {
                if (!def.title.empty()) title = def.title;
                description = def.description;
                break;
            }
        }
        recordRecompUnlock(session, ach_key, title, description, at ? at : unix_time::now(), "rexglue", true);
    }
    if (final_check) stopRecompSession(key);
}

void Launcher::recordRecompUnlock(launcher_state::RecompSession& session, const std::string& raw_key, const std::wstring& title,
                                  const std::wstring& description, uint64_t at, std::string_view source, bool toast) {
    const auto ach_key = recomp_achievements::schemaKey(session.resolved.definitions, raw_key, source);
    if (!session.known_unlocked.insert(ach_key).second) return;
    session.live_unlocks[raw_key] = {at, std::string(source)};

    // Persist in <config>/recomps/achievements-store.json on a worker.
    work_.start([config_dir = session.target.config_dir, game_id = session.target.storeKey(), raw_key, at, src = std::string(source)] {
        std::lock_guard lock(storeMutex());
        const auto file = recompStoreFile(config_dir);
        auto store = recomp_achievements::loadStore(file);
        if (recomp_achievements::recordUnlock(store, game_id, raw_key, at, src))
            recomp_achievements::saveStore(store, file);
    });

    // Update the in-memory achievement list and UI.
    bool updated = false;
    for (auto& item : session.resolved.achievements.items) {
        if (item.id != ach_key) continue;
        item.achieved = true;
        item.unlocked_at = at;
        updated = true;
        break;
    }
    if (!updated) {
        SteamAchievement item;
        item.id = ach_key;
        item.name = title;
        item.description = description;
        item.achieved = true;
        item.unlocked_at = at;
        session.resolved.achievements.items.push_back(std::move(item));
    }
    session.resolved.achievements.total = static_cast<uint32_t>(session.resolved.achievements.items.size());
    session.resolved.achievements.unlocked = static_cast<uint32_t>(std::count_if(
        session.resolved.achievements.items.begin(), session.resolved.achievements.items.end(),
        [](const SteamAchievement& item) { return item.achieved; }));
    session.resolved.found = true;

    if (session.resolved_ready) applyRecompListToUi(session.key, session.game, session.resolved.achievements);

    if (toast && achievementCardsFor(achievement_watch::Source::recomp)) {
        queueAchievementToast({title, description, {}, -1.0f,
                               session.resolved.achievements.unlocked, session.resolved.achievements.total});
    }
}

void Launcher::applyRecompListToUi(const std::string& key, const Game& game, SteamAchievements list) {
    keepEarned(key, key, {}, list);
    auto& cache = local_achievements_[key];
    cache.pending = false;
    cache.answered = true;
    cache.found = true;
    cache.recomp = true;
    cache.checked_at = GetTickCount64();
    cache.list = std::move(list);
    if (cache.list.total) {
        game_index::Patch counts;
        counts.achievements_unlocked = cache.list.unlocked;
        counts.achievements_total = cache.list.total;
        gameIndexMerge(key, game_index::Source::achievements, std::move(counts));
        recordAchievements(key, game.name, cache.list);
    }
    desktopTableDataArrived(key);
    const bool shown = screen_ == ScreenMode::details && !detail_games_.empty() && gameKey(detail_games_[0]) == key;
    if (shown) {
        details_.achievements_unlocked = cache.list.unlocked;
        details_.achievements_total = cache.list.total;
        desktop_details_key_.clear();
    }
    if (shown && achievementsOpen() && achievements_.key == key) {
        achievements_.source = L"Recomp Achievements";
        if (cache.list.total) showAchievementList(cache.list, true);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
