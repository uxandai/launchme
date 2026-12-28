// Built-in Soundtrack Player (TV & Desktop, Windows & Linux):
// - Streams YouTube OST playlists, Full OST videos (with clickable chapter tracklists) and single tracks via yt-dlp
// - Scans installed and owned Steam soundtracks (appinfo.vdf type == "music") with offline playback & steam://install
// - Dedicated Audio streaming channel (higher priority than TV menu music and background game music)
// - Independent of AppSettings::game_music; persists last session, favorites and recents in music_player_state.json
#include "../model/counts.hpp"
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/text_crop.hpp"
#include "../library/steam.hpp"
#include "../library/steam_appinfo.hpp"
#include "../library/steam_owned.hpp"
#include "../library/steam_soundtracks.hpp"
#include "../platform/audio_stream.hpp"
#include "../platform/file_io.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/launch.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <thread>

using namespace soundtrack_catalog;

namespace {

constexpr uint32_t stream_target_queued = 48;  // Keep ~12 s of 0.25 s PCM chunks buffered ahead.
constexpr uint32_t stream_prebuffer_chunks = 2; // Pre-buffer ~0.50 s on cold starts for fast first audio.
constexpr uint32_t stream_standby_chunks = 8;   // Pre-decode ~2.0 s of next track in RAM for gapless transitions.

std::string trackStreamKey(const Track& t) {
    if (t.isLocal()) return "file:" + text_encoding::utf8(t.local_file.wstring());
    return "yt:" + t.youtube_id;
}

template <typename CancelFn, typename OnSeekFn, typename OnChunkFn>
void streamRemainingLoop(audio_stream::Decoder& decoder,
                         size_t chunk_bytes,
                         const std::shared_ptr<std::atomic<uint32_t>>& queued_hint,
                         const std::shared_ptr<std::atomic<int64_t>>& seek_ms,
                         const CancelFn& cancelled,
                         const OnSeekFn& onSeek,
                         const OnChunkFn& onChunk) {
    for (;;) {
        if (cancelled()) break;
        const int64_t req_ms = seek_ms->exchange(-1);
        if (req_ms >= 0) {
            const double target_sec = static_cast<double>(req_ms) / 1000.0;
            if (decoder.seek(target_sec)) {
                queued_hint->store(0);
                onSeek(target_sec);
            }
        }
        while (!cancelled() && seek_ms->load() < 0 && queued_hint->load() >= stream_target_queued) {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        if (cancelled()) break;
        if (seek_ms->load() >= 0) continue;

        audio_stream::Chunk chunk;
        const auto st = decoder.readChunk(chunk, chunk_bytes, cancelled);
        if (st == audio_stream::ReadStatus::cancelled || cancelled()) break;
        if (st == audio_stream::ReadStatus::error) break;
        const bool is_eof = (st == audio_stream::ReadStatus::eof);
        queued_hint->fetch_add(1);
        onChunk(std::move(chunk.pcm), chunk.start_seconds, is_eof);
        if (is_eof) break;
    }
}

bool matchesFilter(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty()) return true;
    const auto h = unicode_text::lower(haystack);
    const auto n = unicode_text::lower(needle);
    return h.find(n) != std::wstring::npos;
}

std::wstring normalizeOstTitle(std::wstring title) {
    title = unicode_text::lower(title);
    const wchar_t* suffixes[] = {
        L" original game soundtrack",
        L" official soundtrack",
        L" original soundtrack",
        L" digital soundtrack",
        L" digital mini artbook & soundtrack",
        L" bonus content",
        L" soundtrack",
        L" ost",
    };
    bool stripped = true;
    while (stripped) {
        stripped = false;
        while (!title.empty() && (title.back() == L' ' || title.back() == L'-' || title.back() == L':' || title.back() == L')'))
            title.pop_back();
        for (const auto* s : suffixes) {
            const std::wstring_view sv(s);
            if (title.size() > sv.size() && title.ends_with(sv)) {
                title.resize(title.size() - sv.size());
                stripped = true;
                break;
            }
        }
    }
    while (!title.empty() && std::iswspace(title.front())) title.erase(title.begin());
    while (!title.empty() && std::iswspace(title.back())) title.pop_back();
    return title;
}

} // namespace

void Launcher::initMusicPlayer() {
    if (!music_.session_loaded) {
        music_.session = loadSession(userConfigDirectory());
        music_.session_loaded = true;
    }
    audio_.setSoundtrackLevel(settings_.music_player_volume);
#ifndef LAUNCHME_UI_TEST
    if (runtime_started_ && !music_.media_publisher) {
        music_.media_publisher = std::make_unique<media_publisher::Publisher>();
        music_.media_publisher->start(hwnd_, [alive = alive_, hwnd = hwnd_](media_session::Command cmd) {
            if (!alive->load()) return;
            auto msg = std::make_unique<RemoteMessage>();
            msg->run = [cmd](Launcher& app) { app.musicMediaCommand(cmd); };
            if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(msg.get()))) msg.release();
        });
    }
#endif
    if (runtime_started_ && !music_.steam_scanning &&
        (!music_.steam_scanned || music_.steam_scanned_account != account_)) {
        music_.steam_scanned_account = account_;
        musicScanSteamSoundtracks();
    }

    const bool want_resume = desktop_mode_ ? settings_.music_resume_desktop : settings_.music_resume_tv;
    if (want_resume && !music_.startup_resumed && !music_.active &&
        !music_.session.current_album.tracks.empty()) {
        music_.startup_resumed = true;
        const int idx = std::clamp(music_.session.track_index, 0,
                                   static_cast<int>(music_.session.current_album.tracks.size()) - 1);
        musicPlayAlbum(music_.session.current_album, idx, music_.session.shuffle, music_.session.position_sec);
    }
}

void Launcher::shutdownMusicPlayer() {
    music_.stream_generation->fetch_add(1);
    musicCancelPrebuffer();
    if (music_.media_publisher) { music_.media_publisher->stop(); music_.media_publisher.reset(); }
    musicSaveSession(true);
    audio_.stopSoundtrack(true);
}

void Launcher::openMusicPlayer() {
    if (!music_.session_loaded) initMusicPlayer();
    closeMusicPopup();
    if (quick_open_) closeQuick();
    if (desktop_mode_) {
        desktopLeaveLibrary();
        if (profile_.open) closeProfile();
        if (friends_open_) { friends_open_ = false; friends_docked_ = false; }
        if (screen_ != ScreenMode::music) {
            screen_ = ScreenMode::music;
            desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
        }
    } else {
        rememberPlace();
        cancelEnterHold();
        screen_ = ScreenMode::music;
        beginScreenTransition();
    }
    music_.search_focused = false;
    music_.caret_since = std::chrono::steady_clock::now();
    if (runtime_started_ && !music_.steam_scanning &&
        (!music_.steam_scanned || music_.steam_scanned_account != account_)) {
        music_.steam_scanned_account = account_;
        musicScanSteamSoundtracks();
    }
    musicBuildCatalog();
    musicSyncBackdrop();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeMusicPlayer() {
    music_.search_focused = false;
    music_.dragging_seek = music_.dragging_volume = false;
    if (desktop_mode_) {
        screen_ = ScreenMode::shelves;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    screen_ = ScreenMode::shelves;
    beginScreenTransition();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openMusicPopup() {
    if (!music_.session_loaded) initMusicPlayer();
    if (device_popup_ && !device_popup_->overlay) closeDevicePopup();
    music_.popup_open = true;
    music_.popup_row = music_.active ? 0 : 2;
    music_.popup_button = 1;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeMusicPopup() {
    if (!music_.popup_open) return;
    music_.popup_open = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicScanSteamSoundtracks() {
    if (music_.steam_scanning) return;
    music_.steam_scanning = true;
    const uint64_t gen = ++music_.steam_generation;
    const uint64_t account = account_;
    const auto cache_dir = userConfigDirectory() / L"steam-owned";
    std::unordered_set<uint32_t> owned_game_ids;
    for (const auto& g : public_library_)
        if (g.source == GameSource::steam && g.app_id) owned_game_ids.insert(g.app_id);
    for (const auto& g : uninstalled_library_)
        if (g.source == GameSource::steam && g.app_id) owned_game_ids.insert(g.app_id);

    runOnWorker([owned_game_ids = std::move(owned_game_ids), account, cache_dir]() {
        const auto root = findSteamRoot();
        if (root.empty()) return std::vector<Album>{};
        std::unordered_set<uint32_t> music_ids;
        // 1. Ask the running Steam client for the active account's subscribed "music" apps (installed + "Do instalacji").
        if (auto live = clientSteamOwnedMusic(root, account)) {
            saveCachedSteamOwnedMusic(cache_dir, account, *live);
            music_ids = std::move(*live);
        } else {
            // 2. Steam is closed/offline: reuse the last account snapshot, or fall back to appinfo music apps
            //    linked to games in the user's Steam library.
            music_ids = loadCachedSteamOwnedMusic(cache_dir, account);
            if (music_ids.empty()) {
                if (const auto info = steam_appinfo::read(root, [](uint32_t) { return true; })) {
                    for (const auto& info_app : *info) {
                        if (info_app.type == L"music" &&
                            (owned_game_ids.contains(info_app.app_id) ||
                             (info_app.parent_app_id && owned_game_ids.contains(info_app.parent_app_id)))) {
                            music_ids.insert(info_app.app_id);
                        }
                    }
                }
            }
        }
        return steam_soundtracks::scan(root, music_ids);
    }, [gen, account](Launcher& app, std::optional<std::vector<Album>> scanned) {
        if (app.music_.steam_generation != gen) return;
        app.music_.steam_scanning = false;
        if (app.account_ != account) {
            app.music_.steam_scanned = false;
            if (app.musicPlayerOpen()) app.musicScanSteamSoundtracks();
            return;
        }
        app.music_.steam_scanned_account = account;
        app.music_.steam_scanned = scanned.has_value();
        if (scanned) {
            app.music_.steam_albums = std::move(*scanned);
            // Link Steam OST albums to matching library games by parent_steam_appid, or by normalized base title.
            auto matchIn = [](const std::vector<Game>& list, const Album& album, const std::wstring& norm) -> std::string {
                if (album.parent_steam_appid) {
                    for (const auto& g : list)
                        if (g.source == GameSource::steam && g.app_id == album.parent_steam_appid) return gameKey(g);
                }
                if (!norm.empty()) {
                    for (const auto& g : list) {
                        if (!g.name.empty() && unicode_text::lower(g.name) == norm) return gameKey(g);
                    }
                }
                return {};
            };
            for (auto& album : app.music_.steam_albums) {
                const auto norm = normalizeOstTitle(album.title);
                album.game_key = matchIn(app.public_library_, album, norm);
                if (album.game_key.empty()) album.game_key = matchIn(app.uninstalled_library_, album, norm);
            }
        }
        if (app.musicPlayerOpen()) {
            app.musicBuildCatalog();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        }
    });
}

void Launcher::musicBuildCatalog() {
    music_.catalog_entries.clear();
    const auto query = trimmedQuery(music_.query);

    if (music_.showing_yt_results) {
        for (size_t i = 0; i < music_.yt_results.size(); ++i) {
            const auto& r = music_.yt_results[i];
            MusicPlayerState::CatalogEntry e;
            e.id = (r.is_playlist ? "ytpl:" : "ytvid:") + r.id;
            e.title = r.title;
            std::wstring sub = r.channel;
            if (r.is_playlist) {
                if (!sub.empty()) sub += L" · ";
                sub += r.track_count > 0 ? counts::tracks(static_cast<size_t>(r.track_count))
                                         : std::wstring(tr(L"Playlista YouTube"));
            } else if (r.duration > 0.0) {
                if (!sub.empty()) sub += L" · ";
                sub += music_ui::formatTime(r.duration);
            }
            e.subtitle = std::move(sub);
            e.yt_idx = static_cast<int>(i);
            e.is_playlist = r.is_playlist;
            music_.catalog_entries.push_back(std::move(e));
        }
        music_.catalog_selected = std::clamp(music_.catalog_selected, 0, std::max(0, static_cast<int>(music_.catalog_entries.size()) - 1));
        return;
    }

    auto steamForGame = [&](const Game& g, const std::string& key) -> int {
        for (size_t i = 0; i < music_.steam_albums.size(); ++i) {
            const auto& s = music_.steam_albums[i];
            if (g.source == GameSource::steam && g.app_id && s.parent_steam_appid == g.app_id)
                return static_cast<int>(i);
            if (!s.game_key.empty() && s.game_key == key)
                return static_cast<int>(i);
        }
        return -1;
    };

    std::unordered_map<std::string, int> listened_rank;
    for (size_t i = 0; i < music_.session.recent.size(); ++i) {
        const auto& r = music_.session.recent[i];
        listened_rank.try_emplace(r.id, static_cast<int>(i));
        if (!r.game_key.empty()) listened_rank.try_emplace(r.game_key, static_cast<int>(i));
        if (r.id.starts_with("game:")) listened_rank.try_emplace(r.id.substr(5), static_cast<int>(i));
    }
    std::unordered_map<std::string, uint64_t> game_last_played;
    for (const auto& g : grouped_library_)
        if (!g.name.empty()) game_last_played.try_emplace(gameKey(g), g.last_played);

    if (music_.filter == music_ui::Filter::all) {
        struct RankedEntry {
            MusicPlayerState::CatalogEntry entry;
            int listen_idx = 1000000;
            uint64_t played = 0;
            bool steam_installed_boost = false;
        };
        std::vector<RankedEntry> items;
        std::unordered_set<int> linked_steam;

        for (const auto& g : grouped_library_) {
            if (!isGame(g) || g.visibility != GameVisibility::public_game || g.name.empty()) continue;
            const auto key = gameKey(g);
            const int s_idx = steamForGame(g, key);
            if (s_idx >= 0) linked_steam.insert(s_idx);
            const bool title_hit = matchesFilter(g.name, query) ||
                                   (s_idx >= 0 && matchesFilter(music_.steam_albums[static_cast<size_t>(s_idx)].title, query));
            if (!title_hit) continue;

            MusicPlayerState::CatalogEntry e;
            e.game_key = key;
            e.id = "game:" + key;
            e.title = g.name;
            e.steam_idx = s_idx;
            if (s_idx >= 0) {
                const auto& sa = music_.steam_albums[static_cast<size_t>(s_idx)];
                e.steam_ost = true;
                e.steam_installed = sa.steam_installed;
                e.cover_file = sa.cover_file;
                e.subtitle = sa.steam_installed
                                 ? (sa.subtitle + L" · " + counts::tracks(sa.tracks.size()))
                                 : (std::wstring(tr(L"Steam OST")) + L" · " + tr(L"Do instalacji"));
            } else {
                e.subtitle = g.platform.empty() ? sourceName(g.source) : g.platform;
            }
            int l_idx = 1000000;
            if (const auto it = listened_rank.find(key); it != listened_rank.end()) l_idx = it->second;
            if (s_idx >= 0) {
                if (const auto it = listened_rank.find(music_.steam_albums[static_cast<size_t>(s_idx)].id); it != listened_rank.end())
                    l_idx = std::min(l_idx, it->second);
            }
            items.push_back({std::move(e), l_idx, g.last_played, s_idx >= 0 && music_.steam_albums[static_cast<size_t>(s_idx)].steam_installed});
        }

        // Also include standalone Steam OSTs whose base game is not in grouped_library_ (e.g. uninstalled game
        // with installed OST on another drive, like WUCHANG OST on K:).
        for (size_t i = 0; i < music_.steam_albums.size(); ++i) {
            if (linked_steam.contains(static_cast<int>(i))) continue;
            const auto& a = music_.steam_albums[i];
            if (!matchesFilter(a.title, query)) continue;
            MusicPlayerState::CatalogEntry e;
            e.id = a.id;
            e.game_key = a.game_key;
            e.title = a.title;
            e.subtitle = a.steam_installed
                             ? (a.subtitle + L" · " + counts::tracks(a.tracks.size()))
                             : (std::wstring(tr(L"Steam OST")) + L" · " + tr(L"Do instalacji"));
            e.cover_file = a.cover_file;
            e.steam_idx = static_cast<int>(i);
            e.steam_ost = true;
            e.steam_installed = a.steam_installed;
            int l_idx = 1000000;
            if (const auto it = listened_rank.find(a.id); it != listened_rank.end()) l_idx = it->second;
            uint64_t played = 0;
            if (!a.game_key.empty()) {
                if (const auto it = game_last_played.find(a.game_key); it != game_last_played.end()) played = it->second;
            }
            items.push_back({std::move(e), l_idx, played, a.steam_installed});
        }

        std::sort(items.begin(), items.end(), [&](const RankedEntry& a, const RankedEntry& b) {
            if (music_.sort_mode == music_ui::SortMode::recent_listened) {
                if (a.listen_idx != b.listen_idx) return a.listen_idx < b.listen_idx;
                if (a.played != b.played) return a.played > b.played;
            } else if (music_.sort_mode == music_ui::SortMode::recent_played) {
                if (a.played != b.played) return a.played > b.played;
                if (a.steam_installed_boost != b.steam_installed_boost) return a.steam_installed_boost > b.steam_installed_boost;
                if (a.listen_idx != b.listen_idx) return a.listen_idx < b.listen_idx;
            }
            return unicode_text::compareNatural(a.entry.title, b.entry.title) < 0;
        });

        for (auto& item : items) {
            music_.catalog_entries.push_back(std::move(item.entry));
        }
    } else if (music_.filter == music_ui::Filter::steam_ost) {
        struct RankedOst {
            MusicPlayerState::CatalogEntry entry;
            int listen_idx = 1000000;
            uint64_t played = 0;
        };
        std::vector<RankedOst> osts;
        for (size_t i = 0; i < music_.steam_albums.size(); ++i) {
            const auto& a = music_.steam_albums[i];
            if (!matchesFilter(a.title, query)) continue;
            MusicPlayerState::CatalogEntry e;
            e.id = a.id;
            e.game_key = a.game_key;
            e.title = a.title;
            e.subtitle = a.steam_installed
                             ? (a.subtitle + L" · " + counts::tracks(a.tracks.size()))
                             : std::wstring(tr(L"Do instalacji"));
            e.cover_file = a.cover_file;
            e.steam_idx = static_cast<int>(i);
            e.steam_ost = true;
            e.steam_installed = a.steam_installed;
            int l_idx = 1000000;
            if (const auto it = listened_rank.find(a.id); it != listened_rank.end()) l_idx = it->second;
            uint64_t played = 0;
            if (!a.game_key.empty()) {
                if (const auto it = game_last_played.find(a.game_key); it != game_last_played.end()) played = it->second;
            }
            osts.push_back({std::move(e), l_idx, played});
        }
        std::sort(osts.begin(), osts.end(), [&](const RankedOst& a, const RankedOst& b) {
            if (a.entry.steam_installed != b.entry.steam_installed) return a.entry.steam_installed > b.entry.steam_installed;
            if (music_.sort_mode == music_ui::SortMode::recent_listened && a.listen_idx != b.listen_idx)
                return a.listen_idx < b.listen_idx;
            if (music_.sort_mode == music_ui::SortMode::recent_played && a.played != b.played)
                return a.played > b.played;
            return unicode_text::compareNatural(a.entry.title, b.entry.title) < 0;
        });
        for (auto& o : osts) {
            music_.catalog_entries.push_back(std::move(o.entry));
        }
    } else if (music_.filter == music_ui::Filter::favorites) {
        std::unordered_set<std::string> added;
        for (const auto& fav : music_.session.favorites) {
            if (!added.insert(fav).second) continue;
            bool matched = false;
            for (size_t i = 0; i < music_.steam_albums.size(); ++i) {
                const auto& a = music_.steam_albums[i];
                if (a.id != fav && ("game:" + a.game_key) != fav) continue;
                if (!matchesFilter(a.title, query)) { matched = true; break; }
                MusicPlayerState::CatalogEntry e;
                e.id = a.id; e.game_key = a.game_key; e.title = a.title; e.subtitle = a.subtitle;
                e.cover_file = a.cover_file; e.steam_idx = static_cast<int>(i); e.steam_ost = true; e.steam_installed = a.steam_installed;
                music_.catalog_entries.push_back(std::move(e));
                matched = true;
                break;
            }
            if (matched) continue;
            for (const auto& g : grouped_library_) {
                const auto key = "game:" + gameKey(g);
                if (key != fav && gameKey(g) != fav) continue;
                if (!matchesFilter(g.name, query)) { matched = true; break; }
                MusicPlayerState::CatalogEntry e;
                e.id = key; e.game_key = gameKey(g); e.title = g.name; e.subtitle = sourceName(g.source);
                music_.catalog_entries.push_back(std::move(e));
                matched = true;
                break;
            }
            if (matched) continue;
            for (size_t i = 0; i < music_.session.recent.size(); ++i) {
                const auto& r = music_.session.recent[i];
                if (r.id != fav || !matchesFilter(r.title, query)) continue;
                MusicPlayerState::CatalogEntry e;
                e.id = r.id; e.game_key = r.game_key; e.title = r.title; e.subtitle = r.subtitle;
                e.cover_file = r.cover_file; e.recent_idx = static_cast<int>(i);
                music_.catalog_entries.push_back(std::move(e));
                break;
            }
        }
    } else if (music_.filter == music_ui::Filter::recent_listened) {
        for (size_t i = 0; i < music_.session.recent.size(); ++i) {
            const auto& r = music_.session.recent[i];
            if (!matchesFilter(r.title, query)) continue;
            MusicPlayerState::CatalogEntry e;
            e.id = r.id;
            e.game_key = r.game_key;
            e.title = r.title;
            e.subtitle = r.subtitle;
            e.cover_file = r.cover_file;
            e.recent_idx = static_cast<int>(i);
            e.steam_ost = r.source == "steam";
            e.steam_installed = r.steam_installed;
            music_.catalog_entries.push_back(std::move(e));
        }
    }

    music_.catalog_selected = std::clamp(music_.catalog_selected, 0, std::max(0, static_cast<int>(music_.catalog_entries.size()) - 1));
}

void Launcher::musicOpenCatalogIndex(int index) {
    if (index < 0 || index >= static_cast<int>(music_.catalog_entries.size())) return;
    const auto entry = music_.catalog_entries[static_cast<size_t>(index)];

    // 1. Steam OST entry.
    if (entry.steam_idx >= 0 && entry.steam_idx < static_cast<int>(music_.steam_albums.size())) {
        music_.source_switch_target.reset();
        const auto& album = music_.steam_albums[static_cast<size_t>(entry.steam_idx)];
        if (album.steam_installed && !album.tracks.empty()) {
            music_.opened_album = album;
            music_.in_album = true;
            music_.album_loading = false;
            music_.track_selected = 0;
            music_.track_scroll = music_.track_scroll_target = 0;
            music_.focus = music_ui::FocusZone::tracks;
            music_.game_yt_alternatives.clear();
            music_.status.clear();
            musicCoverSlotFor(album.id, album.cover_file, album.game_key);
            musicSyncBackdrop();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        // Owned Steam OST not installed yet: show its page with "Zainstaluj ze Steam" + "Słuchaj z YouTube".
        music_.opened_album = album;
        music_.in_album = true;
        music_.album_loading = false;
        music_.track_selected = 0;
        music_.focus = music_ui::FocusZone::album_actions;
        music_.album_action = 0;
        music_.status = tr(L"Ten Steam OST jest do instalacji — możesz zainstalować go ze Steam albo od razu posłuchać z YouTube.");
        music_.status_error = false;
        musicCoverSlotFor(album.id, album.cover_file, album.game_key);
        musicSyncBackdrop();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    // 2. YouTube search result entry.
    if (entry.yt_idx >= 0 && entry.yt_idx < static_cast<int>(music_.yt_results.size())) {
        const auto item = music_.yt_results[static_cast<size_t>(entry.yt_idx)];
        const auto switch_target = music_.source_switch_target;
        const bool replacing_source = switch_target.has_value();
        music_.source_switch_target.reset();

        Album album;
        album.id = (item.is_playlist ? "ytpl:" : "ytvid:") + item.id;
        album.title = item.title;
        album.subtitle = item.channel.empty() ? std::wstring(L"YouTube") : item.channel;
        album.source = item.is_playlist ? "youtube_playlist" : "youtube_video";
        album.youtube_url = item.url;
        if (replacing_source) {
            if (!switch_target->album_id.empty()) album.id = switch_target->album_id;
            album.game_key = switch_target->game_key;
            album.cover_file = switch_target->cover_file;
            if (!switch_target->title.empty()) album.title = switch_target->title;
            musicCoverSlotFor(album.id, album.cover_file, album.game_key);
        }

        music_.opened_album = album;
        music_.in_album = true;
        music_.album_loading = true;
        music_.track_selected = 0;
        music_.track_scroll = music_.track_scroll_target = 0;
        music_.focus = music_ui::FocusZone::tracks;
        music_.status_error = false;
        const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
        if (ytdlp.empty()) {
            music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::open_yt_entry;
            music_.pending_ytdlp_yt_item = item;
            music_.pending_ytdlp_source_switch = switch_target;
            music_.status = tr(L"Pobieranie yt-dlp…");
            musicBeginYtDlpDownload();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        music_.status = tr(L"Wczytywanie listy utworów…");
        const uint64_t gen = ++music_.catalog_generation;
        const auto folder = game_music::musicFolder(userConfigDirectory());
        const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();
        const auto root = userConfigDirectory();
        runOnWorker([ytdlp, folder, root, album, is_pl = item.is_playlist, replacing_source, run, alive = alive_]() {
            if (!replacing_source) {
                if (auto cached = loadAlbumCache(root, album.id)) return cached->tracks;
            }
            auto tracks = loadAlbumTracks(ytdlp, folder, album.youtube_url, is_pl, album.subtitle, run, [alive] { return !alive->load(); });
            if (!tracks.empty()) {
                Album to_save = album;
                to_save.tracks = tracks;
                saveAlbumCache(root, album.id, to_save);
            }
            return tracks;
        }, [gen](Launcher& app, std::optional<std::vector<Track>> tracks) {
            if (app.music_.catalog_generation != gen) return;
            app.music_.album_loading = false;
            if (tracks && !tracks->empty()) {
                app.music_.opened_album.tracks = std::move(*tracks);
                app.music_.status.clear();
            } else {
                app.music_.status = tr(L"Nie udało się wczytać listy utworów z YouTube.");
                app.music_.status_error = true;
            }
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    // 3. Recent album entry (if cached or local).
    if (entry.recent_idx >= 0 && entry.recent_idx < static_cast<int>(music_.session.recent.size())) {
        music_.source_switch_target.reset();
        const auto rec = music_.session.recent[static_cast<size_t>(entry.recent_idx)];
        if (rec.source == "steam") {
            for (const auto& s : music_.steam_albums) {
                if (s.id == rec.id && s.steam_installed) {
                    music_.opened_album = s;
                    music_.in_album = true;
                    music_.album_loading = false;
                    music_.track_selected = 0;
                    music_.focus = music_ui::FocusZone::tracks;
                    musicCoverSlotFor(s.id, s.cover_file, s.game_key);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    return;
                }
            }
        }
        if (auto cached = loadAlbumCache(userConfigDirectory(), rec.id)) {
            music_.opened_album = std::move(*cached);
            music_.in_album = true;
            music_.album_loading = false;
            music_.track_selected = 0;
            music_.focus = music_ui::FocusZone::tracks;
            musicCoverSlotFor(music_.opened_album.id, music_.opened_album.cover_file, music_.opened_album.game_key);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }

    // 4. Library game entry: look up its OST on YouTube (checking cache first).
    for (const auto& g : grouped_library_) {
        if (gameKey(g) == entry.game_key) {
            musicOpenGame(g);
            return;
        }
    }
}

void Launcher::musicOpenGame(const Game& game) {
    const auto gkey = gameKey(game);
    const auto cache_id = "game:" + gkey;
    const auto clean_title = gameMusicTitle(game);

    Album album;
    album.id = cache_id;
    album.title = game.name;
    album.subtitle = L"YouTube OST";
    album.game_key = gkey;
    album.source = "youtube_playlist";
    musicCoverSlotFor(album.id, {}, gkey);

    music_.opened_album = album;
    music_.in_album = true;
    music_.track_selected = 0;
    music_.track_scroll = music_.track_scroll_target = 0;
    music_.focus = music_ui::FocusZone::tracks;
    music_.game_yt_alternatives.clear();
    music_.game_yt_alt_index = 0;
    music_.source_switch_target.reset();
    musicSyncBackdrop();

    // Instant open if we already cached this game's soundtrack tracklist.
    if (auto cached = loadAlbumCache(userConfigDirectory(), cache_id)) {
        music_.opened_album = std::move(*cached);
        if (music_.opened_album.game_key.empty()) music_.opened_album.game_key = gkey;
        musicCoverSlotFor(music_.opened_album.id, music_.opened_album.cover_file, music_.opened_album.game_key);
        music_.album_loading = false;
        music_.status.clear();
        if (runtime_started_ && music_.opened_album.source != "steam" && !music_.opened_album.tracks.empty()) {
            std::vector<std::string> warm;
            for (size_t i = 0; i < music_.opened_album.tracks.size() && warm.size() < 3; ++i)
                if (!music_.opened_album.tracks[i].isLocal() && !music_.opened_album.tracks[i].youtube_id.empty())
                    warm.push_back(music_.opened_album.tracks[i].youtube_id);
            musicWarmAlbumUrls(warm);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
    if (ytdlp.empty()) {
        music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::open_game;
        music_.pending_ytdlp_game_key = gkey;
        music_.album_loading = true;
        music_.status = tr(L"Pobieranie yt-dlp…");
        music_.status_error = false;
        musicBeginYtDlpDownload();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    music_.album_loading = true;
    music_.status = tr(L"Szukanie soundtracku na YouTube…");
    music_.status_error = false;
    const uint64_t gen = ++music_.catalog_generation;
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();
    const auto root = userConfigDirectory();

    struct LookupResult {
        std::vector<SearchItem> alternatives;
        Album resolved;
    };

    runOnWorker([ytdlp, folder, root, album, clean_title, run, alive = alive_]() {
        LookupResult out;
        out.resolved = album;
        const auto cancel = [alive] { return !alive->load(); };
        out.alternatives = searchGameSoundtracks(ytdlp, folder, clean_title, run, cancel);
        if (cancel() || out.alternatives.empty()) return out;
        const auto& best = out.alternatives.front();
        out.resolved.subtitle = best.channel.empty() ? std::wstring(L"YouTube OST") : best.channel;
        out.resolved.source = best.is_playlist ? "youtube_playlist" : "youtube_video";
        out.resolved.youtube_url = best.url;
        out.resolved.tracks = loadAlbumTracks(ytdlp, folder, best.url, best.is_playlist, out.resolved.subtitle, run, cancel);
        if (!out.resolved.tracks.empty()) saveAlbumCache(root, album.id, out.resolved);
        return out;
    }, [gen](Launcher& app, std::optional<LookupResult> res) {
        if (app.music_.catalog_generation != gen) return;
        app.music_.album_loading = false;
        if (!res || res->resolved.tracks.empty()) {
            app.music_.status = tr(L"Nie znaleziono soundtracku na YouTube. Spróbuj wyszukać ręcznie.");
            app.music_.status_error = true;
        } else {
            app.music_.game_yt_alternatives = std::move(res->alternatives);
            app.music_.game_yt_alt_index = 0;
            app.music_.opened_album = std::move(res->resolved);
            app.music_.status.clear();
            if (app.runtime_started_ && !app.music_.opened_album.tracks.empty()) {
                std::vector<std::string> warm;
                for (size_t i = 0; i < app.music_.opened_album.tracks.size() && warm.size() < 3; ++i)
                    if (!app.music_.opened_album.tracks[i].isLocal() && !app.music_.opened_album.tracks[i].youtube_id.empty())
                        warm.push_back(app.music_.opened_album.tracks[i].youtube_id);
                app.musicWarmAlbumUrls(warm);
            }
        }
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicCheckInstalls() {
    if (music_.pending_installs.empty()) return;
    if (music_.install_account != account_) {
        music_.pending_installs.clear();
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!musicPlayerOpen() || music_.checking_installs || music_.steam_scanning || now < music_.next_install_check) return;
    // Steam also lets the user cancel its confirmation dialog. Back off for old requests.
    music_.next_install_check = now + (now - music_.last_install_request < std::chrono::minutes(10)
        ? std::chrono::seconds(5) : std::chrono::seconds(60));
    std::vector<Album> pending;
    for (const auto& album : music_.steam_albums)
        if (music_.pending_installs.contains(album.steam_appid)) pending.push_back(album);
    if (pending.empty()) return;
    music_.checking_installs = true;
    runOnWorker([pending = std::move(pending)]() mutable {
        return steam_soundtracks::installedAlbums(findSteamRoot(), std::move(pending));
    }, [account = account_](Launcher& app, std::optional<std::vector<Album>> ready) {
        app.music_.checking_installs = false;
        if (account != app.account_ || !ready || ready->empty()) return;
        for (const auto& album : *ready) app.musicInstallFinished(album);
        app.musicBuildCatalog();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

void Launcher::musicInstallFinished(const Album& album) {
    if (!album.steam_installed || album.tracks.empty() || !music_.pending_installs.erase(album.steam_appid)) return;
    for (auto& entry : music_.steam_albums)
        if (entry.id == album.id) entry = album;
    if (music_.in_album && music_.opened_album.id == album.id && music_.opened_album.source == "steam") {
        music_.opened_album = album;
        music_.status.clear();
        music_.status_error = false;
        music_.album_action = music_.track_selected = 0;
        music_.track_scroll = music_.track_scroll_target = 0;
        if (music_.focus == music_ui::FocusZone::album_actions) music_.focus = music_ui::FocusZone::tracks;
    }
}

void Launcher::musicSwitchGameAlternative() {
    if (!music_.in_album) return;
    if (music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid) {
        const auto id = music_.opened_album.steam_appid;
        if (!execute_ || execute_(hwnd_, GameAction{steam_soundtracks::installUri(id), {}, {}, ActionKind::install}) <= 32) {
            showNotification(NotificationKind::error, tr(L"Steam OST"), tr(L"Nie można otworzyć Steama."));
            return;
        }
        if (music_.install_account != account_) music_.pending_installs.clear();
        music_.install_account = account_;
        music_.pending_installs.insert(id);
        music_.last_install_request = std::chrono::steady_clock::now();
        music_.next_install_check = music_.last_install_request + std::chrono::seconds(5);
        showNotification(NotificationKind::download, tr(L"Steam OST"), tr(L"Przekazano prośbę o instalację soundtracku do Steama."));
        return;
    }
    if (music_.game_yt_alternatives.size() < 2) {
        // Trigger a fresh YouTube search for this album's title so user can pick another version,
        // preserving the game's cover, identity and cache slot when a result is chosen.
        if (!music_.opened_album.game_key.empty() || !music_.opened_album.cover_file.empty() ||
            music_.opened_album.id.starts_with("game:")) {
            const std::string target_id =
                music_.opened_album.source == "steam"
                    ? (!music_.opened_album.game_key.empty() ? ("game:" + music_.opened_album.game_key) : ("yt:" + music_.opened_album.id))
                    : music_.opened_album.id;
            music_.source_switch_target = MusicPlayerState::SourceSwitchContext{
                target_id,
                music_.opened_album.game_key,
                music_.opened_album.title,
                music_.opened_album.cover_file,
            };
        }
        music_.in_album = false;
        music_.query = music_.opened_album.title + L" ost";
        music_.caret = music_.query.size();
        musicSearchYoutube(music_.query);
        return;
    }
    const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
    if (ytdlp.empty()) {
        music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::switch_alt;
        music_.album_loading = true;
        music_.status = tr(L"Pobieranie yt-dlp…");
        music_.status_error = false;
        musicBeginYtDlpDownload();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    music_.game_yt_alt_index = (music_.game_yt_alt_index + 1) % static_cast<int>(music_.game_yt_alternatives.size());
    const auto item = music_.game_yt_alternatives[static_cast<size_t>(music_.game_yt_alt_index)];
    music_.album_loading = true;
    music_.opened_album.tracks.clear();
    music_.opened_album.subtitle = item.channel.empty() ? std::wstring(L"YouTube OST") : item.channel;
    music_.opened_album.source = item.is_playlist ? "youtube_playlist" : "youtube_video";
    music_.opened_album.youtube_url = item.url;
    musicCoverSlotFor(music_.opened_album.id, music_.opened_album.cover_file, music_.opened_album.game_key);
    music_.status = tr(L"Wczytywanie innej wersji OST…");
    music_.status_error = false;
    const uint64_t gen = ++music_.catalog_generation;
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();
    const auto root = userConfigDirectory();
    const auto album_copy = music_.opened_album;
    runOnWorker([ytdlp, folder, root, album_copy, is_pl = item.is_playlist, run, alive = alive_]() {
        auto tracks = loadAlbumTracks(ytdlp, folder, album_copy.youtube_url, is_pl, album_copy.subtitle, run, [alive] { return !alive->load(); });
        if (!tracks.empty()) {
            Album to_save = album_copy;
            to_save.tracks = tracks;
            saveAlbumCache(root, album_copy.id, to_save);
        }
        return tracks;
    }, [gen](Launcher& app, std::optional<std::vector<Track>> tracks) {
        if (app.music_.catalog_generation != gen) return;
        app.music_.album_loading = false;
        if (tracks && !tracks->empty()) {
            app.music_.opened_album.tracks = std::move(*tracks);
            app.music_.status.clear();
        } else {
            app.music_.status = tr(L"Nie udało się wczytać tej wersji OST.");
            app.music_.status_error = true;
        }
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

const Game* Launcher::musicFindAlbumGame(const Album& album) const {
    auto findIn = [&](const std::vector<Game>& list) -> const Game* {
        if (!album.game_key.empty()) {
            for (const auto& g : list)
                if (isGame(g) && gameKey(g) == album.game_key) return &g;
        }
        if (album.parent_steam_appid) {
            for (const auto& g : list)
                if (isGame(g) && g.source == GameSource::steam && g.app_id == album.parent_steam_appid) return &g;
        }
        if (album.id.starts_with("game:")) {
            const auto key = album.id.substr(5);
            for (const auto& g : list)
                if (isGame(g) && gameKey(g) == key) return &g;
        }
        return nullptr;
    };
    if (const auto* g = findIn(public_library_)) return g;
    return findIn(uninstalled_library_);
}

void Launcher::musicOpenAlbumGame() {
    if (!music_.in_album) return;
    if (const auto* g = musicFindAlbumGame(music_.opened_album)) {
        const Game copy = *g;
        music_.search_focused = false;
        openDetails(copy);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::musicOpenPlayingAlbum() {
    if (!music_.active || music_.playing_album.tracks.empty()) return;
    music_.opened_album = music_.playing_album;
    music_.in_album = true;
    music_.album_loading = false;
    music_.showing_yt_results = false;
    music_.track_selected = std::clamp(music_.playing_index, 0,
                                       std::max(0, static_cast<int>(music_.opened_album.tracks.size()) - 1));
    music_.track_scroll = music_.track_scroll_target =
        std::max(0.0f, static_cast<float>(music_.track_selected) * (music_ui::ScreenLayout::track_row_h + music_ui::ScreenLayout::track_row_gap) - 96.0f);
    music_.focus = music_ui::FocusZone::tracks;
    musicCoverSlotFor(music_.opened_album.id, music_.opened_album.cover_file, music_.opened_album.game_key);
    musicSyncBackdrop();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicSearchYoutube(const std::wstring& query) {
    const auto q = trimmedQuery(query);
    if (q.empty()) {
        music_.showing_yt_results = false;
        music_.yt_results.clear();
        musicBuildCatalog();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
    if (ytdlp.empty()) {
        music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::search_youtube;
        music_.pending_ytdlp_query = q;
        music_.pending_ytdlp_source_switch = music_.source_switch_target;
        music_.in_album = false;
        music_.searching_yt = true;
        music_.showing_yt_results = true;
        music_.yt_results.clear();
        music_.catalog_entries.clear();
        music_.status = tr(L"Pobieranie yt-dlp…");
        music_.status_error = false;
        musicBeginYtDlpDownload();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    music_.in_album = false;
    music_.searching_yt = true;
    music_.showing_yt_results = true;
    music_.yt_results.clear();
    music_.catalog_entries.clear();
    music_.catalog_selected = 0;
    music_.catalog_scroll = music_.catalog_scroll_target = 0;
    music_.status = tr(L"Szukanie na YouTube…");
    music_.status_error = false;
    const uint64_t gen = ++music_.catalog_generation;
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();

    runOnWorker([ytdlp, folder, q, run, alive = alive_]() {
        return searchQuery(ytdlp, folder, q, 14, run, [alive] { return !alive->load(); });
    }, [gen](Launcher& app, std::optional<std::vector<SearchItem>> items) {
        if (app.music_.catalog_generation != gen) return;
        app.music_.searching_yt = false;
        if (items && !items->empty()) {
            app.music_.yt_results = std::move(*items);
            app.music_.status.clear();
        } else {
            app.music_.yt_results.clear();
            app.music_.status = tr(L"YouTube nic nie znalazł. Spróbuj innych słów lub wklej link.");
            app.music_.status_error = true;
        }
        app.musicBuildCatalog();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicPlayAlbum(const Album& album, int track_index, bool shuffle, double start_pos) {
    if (album.tracks.empty()) return;
    music_.consecutive_stream_errors = 0;
    const bool same_album = music_.active && music_.playing_album.id == album.id;
    music_.playing_album = album;
    if (!same_album) music_.playing_index = -1;
    music_.session.shuffle = shuffle;
    music_.bar_dismissed = false;
    musicCoverSlotFor(album.id, album.cover_file, album.game_key);
    musicSyncBackdrop();

    // Build playback order.
    music_.play_order.resize(album.tracks.size());
    std::iota(music_.play_order.begin(), music_.play_order.end(), 0);
    const int safe_idx = std::clamp(track_index, 0, static_cast<int>(album.tracks.size()) - 1);
    if (shuffle && music_.play_order.size() > 1) {
        std::mt19937 rng(static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::shuffle(music_.play_order.begin(), music_.play_order.end(), rng);
        const auto it = std::find(music_.play_order.begin(), music_.play_order.end(), safe_idx);
        if (it != music_.play_order.end()) std::iter_swap(music_.play_order.begin(), it);
    }

    // Push into recent history (front, deduped by album.id, max 20).
    std::erase_if(music_.session.recent, [&](const Album& a) { return a.id == album.id; });
    Album compact = album;
    compact.tracks.clear();
    music_.session.recent.insert(music_.session.recent.begin(), std::move(compact));
    if (music_.session.recent.size() > 20) music_.session.recent.resize(20);

    musicPlayTrackIndex(safe_idx, start_pos);
}

void Launcher::musicPlayTrackIndex(int index, double start_pos) {
    if (index < 0 || index >= static_cast<int>(music_.playing_album.tracks.size())) return;
    const auto& next_track = music_.playing_album.tracks[static_cast<size_t>(index)];

    const bool game_running = anyActiveSession() || pending_launch_ || launchAnimationActive();
    if (game_running) music_.manual_override_game_mute = true;

    // Fast path: switching chapters inside the SAME Full OST video that is actually streaming right now!
    // Check active_stream_yt_id (not playing_album[playing_index], which may already hold a newly opened album).
    if (music_.active && !next_track.isLocal() && !next_track.youtube_id.empty() &&
        !music_.active_stream_yt_id.empty() &&
        music_.active_stream_yt_id == next_track.youtube_id &&
        audio_.soundtrackActive() && !music_.buffering) {
        music_.playing_index = index;
        if (drawer_page_.page == drawer_page::Page::music) drawerPageRepaint();
        const double target = start_pos > 0.0 ? start_pos : next_track.start_sec;
        music_.track_duration = next_track.duration > 0.0 ? next_track.duration : music_.track_duration;
        audio_.setSoundtrackUserPaused(false);
        musicSeek(target);
        musicSaveSession(true);
        musicSyncMediaPublisher();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    music_.playing_index = index;
    music_.active_stream_yt_id.clear();
    music_.active = true;
    if (drawer_page_.page == drawer_page::Page::music) drawerPageRepaint();
    music_.buffering = true;
    music_.bar_dismissed = false;
    music_.track_duration = next_track.duration;
    const double initial_pos = start_pos > 0.0 ? start_pos : next_track.start_sec;
    music_.last_known_pos = initial_pos;
    audio_.setSoundtrackUserPaused(false);
    audio_.setSoundtrackLevel(settings_.music_player_volume);

    // Smoothly fade out the previous track immediately so the old audio never lingers under the new title.
    if (audio_.soundtrackActive()) audio_.stopSoundtrack(false);

    // Silence TV menu music and background game music immediately.
    stopGameMusic(false);
    audio_.suppressMusic(true);

    musicStartStreamWorker(next_track, initial_pos);
    musicSaveSession(true);
    musicSyncMediaPublisher();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicStartStreamWorker(const Track& track, double start_pos) {
    const uint64_t gen = music_.stream_generation->fetch_add(1) + 1;
    music_.seek_request_ms->store(-1);
    music_.queued_chunks_hint->store(0);

    // UI tests: keep state deterministic without spawning external yt-dlp or decoding real audio.
    if (!runtime_started_) {
        music_.buffering = false;
        return;
    }

    // Fast gapless promotion: if this exact track is already pre-buffered (or mid-prepare) on a standby worker,
    // promote it directly — 0 ms audio gap when ready, zero wasted yt-dlp/WinHTTP work when still opening!
    const std::string want_key = trackStreamKey(track);
    if (music_.prebuffered_next &&
        !music_.prebuffered_next->cancelled.load() &&
        music_.prebuffered_next->track_key == want_key &&
        std::abs(music_.prebuffered_next->start_pos - start_pos) < 0.5) {
        auto slot = std::move(music_.prebuffered_next);
        std::vector<uint8_t> fmt;
        double resolved_duration = track.duration;
        std::vector<audio_stream::Chunk> initial_chunks;
        bool initial_eof = false;
        bool was_ready = false;
        {
            std::lock_guard lock(slot->mtx);
            was_ready = slot->ready.load();
            if (was_ready) {
                fmt = slot->format;
                if (slot->duration > 0.0 && track.end_sec <= 0.0) resolved_duration = slot->duration;
                initial_chunks = std::move(slot->initial_chunks);
                initial_eof = slot->initial_eof;
                if (!fmt.empty() && !initial_chunks.empty()) {
                    slot->promoted_gen.store(gen);
                    slot->ui_started.store(true);
                    slot->promoted.store(true);
                } else {
                    slot->cancelled.store(true);
                }
            } else {
                slot->promoted_gen.store(gen);
                slot->ui_started.store(false);
                slot->promoted.store(true);
            }
        }
        slot->cv.notify_all();
        if (was_ready) {
            if (!fmt.empty() && !initial_chunks.empty()) {
                music_.consecutive_stream_errors = 0;
                music_.active_stream_yt_id = track.youtube_id;
                audio_.beginSoundtrack(fmt, start_pos);
                for (size_t i = 0; i < initial_chunks.size(); ++i) {
                    const bool last = initial_eof && (i + 1 == initial_chunks.size());
                    audio_.pushSoundtrackChunk(std::move(initial_chunks[i].pcm), initial_chunks[i].start_seconds, last);
                }
                music_.queued_chunks_hint->store(audio_.soundtrackQueuedChunks());
                music_.buffering = false;
                if (resolved_duration > 0.0) music_.track_duration = resolved_duration;
                music_.status.clear();
                musicSyncMediaPublisher();
                musicPrefetchNext();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
        } else {
            return;
        }
    }
    musicCancelPrebuffer();

    const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
    if (!track.isLocal() && ytdlp.empty()) {
        music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::play_track;
        music_.pending_ytdlp_track_index = music_.playing_index;
        music_.pending_ytdlp_start_pos = start_pos;
        music_.buffering = true;
        music_.status = tr(L"Pobieranie yt-dlp…");
        music_.status_error = false;
        musicBeginYtDlpDownload();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();
    std::optional<StreamInfo> cached_stream;
    if (!track.isLocal()) {
        const auto now = std::chrono::steady_clock::now();
        if (const auto it = music_.stream_url_cache.find(track.youtube_id);
            it != music_.stream_url_cache.end() && now - it->second.fetched_at < std::chrono::hours(3)) {
            cached_stream = it->second.info;
        } else if (music_.prefetched_yt_id == track.youtube_id && music_.prefetched_stream) {
            cached_stream = music_.prefetched_stream;
        }
    }

    work_.start([alive = alive_, hwnd = hwnd_, gen_atom = music_.stream_generation,
                 queued_hint = music_.queued_chunks_hint, seek_ms = music_.seek_request_ms,
                 gen, track, start_pos, ytdlp, folder, run, cached_stream]() mutable {
        const auto cancelled = [&] { return !alive->load() || gen_atom->load() != gen; };
        if (cancelled()) return;

        auto postUi = [&](std::function<void(Launcher&)> fn) {
            if (!alive->load()) return;
            auto msg = std::make_unique<RemoteMessage>();
            msg->run = std::move(fn);
            if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(msg.get()))) msg.release();
        };

        std::wstring source;
        std::wstring headers;
        double resolved_duration = track.duration;
        std::optional<StreamInfo> freshly_resolved;
        audio_stream::Decoder decoder;
        std::vector<uint8_t> fmt;
        size_t chunk_bytes = 0;
        std::vector<audio_stream::Chunk> initial_chunks;
        bool initial_eof = false;
        bool opened_and_buffered = false;

        const int max_attempts = track.isLocal() ? 1 : 2;
        for (int attempt = 0; attempt < max_attempts && !cancelled(); ++attempt) {
            source.clear();
            headers.clear();
            freshly_resolved.reset();
            initial_chunks.clear();
            initial_eof = false;
            decoder.close();

            if (track.isLocal()) {
                source = track.local_file.wstring();
            } else {
                const bool use_cache = (attempt == 0 && cached_stream.has_value());
                auto info = use_cache ? cached_stream : resolveStreamUrl(ytdlp, folder, track.youtube_id, run, cancelled);
                if (cancelled()) return;
                if (!info || info->url.empty()) {
                    if (use_cache) { cached_stream.reset(); continue; }
                    continue;
                }
                if (!use_cache) freshly_resolved = *info;
                source = info->url;
                headers = info->headers;
                if (info->duration > 0.0 && track.end_sec <= 0.0) resolved_duration = info->duration;
            }

            if (!decoder.open(source, headers, cancelled) || cancelled()) {
                if (cancelled()) return;
                cached_stream.reset();
                continue;
            }

            if (start_pos > 0.5) decoder.seek(start_pos);
            fmt = decoder.format();
            if (fmt.size() < sizeof(WAVEFORMATEX)) {
                cached_stream.reset();
                continue;
            }
            const auto* wave = reinterpret_cast<const WAVEFORMATEX*>(fmt.data());
            chunk_bytes = std::max<size_t>(wave->nBlockAlign * 1024, wave->nAvgBytesPerSec / 4);
            if (decoder.duration() > 0.0 && track.end_sec <= 0.0) resolved_duration = decoder.duration();

            // Pre-buffer the first ~0.75 s on the worker BEFORE opening the audio voice so playback starts glitch-free.
            bool read_failed = false;
            initial_chunks.reserve(stream_prebuffer_chunks);
            for (uint32_t k = 0; k < stream_prebuffer_chunks; ++k) {
                if (cancelled()) return;
                audio_stream::Chunk c;
                const auto st = decoder.readChunk(c, chunk_bytes, cancelled);
                if (st == audio_stream::ReadStatus::cancelled || cancelled()) return;
                if (st == audio_stream::ReadStatus::error) { read_failed = true; break; }
                const bool is_eof = (st == audio_stream::ReadStatus::eof);
                if (!c.pcm.empty() || is_eof) initial_chunks.push_back(std::move(c));
                if (is_eof) { initial_eof = true; break; }
            }
            if (cancelled()) return;

            // Never hand an empty voice to the UI on a transient first-read failure: retry with a fresh stream URL!
            bool has_pcm = false;
            for (const auto& c : initial_chunks) if (!c.pcm.empty()) { has_pcm = true; break; }
            if (has_pcm && (!read_failed || initial_chunks.size() >= 1)) {
                opened_and_buffered = true;
                break;
            }
            cached_stream.reset();
        }

        if (cancelled()) return;
        if (!opened_and_buffered) {
            postUi([gen, yt_id = track.youtube_id](Launcher& app) {
                if (!yt_id.empty()) app.music_.stream_url_cache.erase(yt_id);
                if (app.music_.stream_generation->load() != gen) return;
                // Auto-skip unavailable / region-blocked playlist entries (capped at 3 consecutive errors).
                if (app.music_.playing_album.tracks.size() > 1 && app.music_.consecutive_stream_errors < 3) {
                    ++app.music_.consecutive_stream_errors;
                    app.music_.status = tr(L"Pominięto niedostępny utwór…");
                    app.music_.status_error = false;
                    app.musicNext(false);
                    return;
                }
                app.music_.buffering = false;
                app.music_.status = tr(L"Nie udało się zdekodować strumienia audio.");
                app.music_.status_error = true;
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            });
            return;
        }

        queued_hint->store(static_cast<uint32_t>(initial_chunks.size()));
        postUi([gen, fmt, start_pos, resolved_duration, yt_id = track.youtube_id,
                freshly_resolved = std::move(freshly_resolved),
                initial_chunks = std::move(initial_chunks), initial_eof](Launcher& app) mutable {
            if (freshly_resolved && !yt_id.empty()) {
                app.music_.stream_url_cache[yt_id] = {std::move(*freshly_resolved), std::chrono::steady_clock::now()};
            }
            if (app.music_.stream_generation->load() != gen) return;
            app.music_.consecutive_stream_errors = 0;
            app.music_.active_stream_yt_id = yt_id;
            app.audio_.beginSoundtrack(fmt, start_pos);
            for (size_t i = 0; i < initial_chunks.size(); ++i) {
                const bool last = initial_eof && (i + 1 == initial_chunks.size());
                app.audio_.pushSoundtrackChunk(std::move(initial_chunks[i].pcm), initial_chunks[i].start_seconds, last);
            }
            app.music_.queued_chunks_hint->store(app.audio_.soundtrackQueuedChunks());
            app.music_.buffering = false;
            if (resolved_duration > 0.0) app.music_.track_duration = resolved_duration;
            app.music_.status.clear();
            app.musicSyncMediaPublisher();
            app.musicPrefetchNext(); // Immediately resolve the next track URL in background for instant Next!
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
        if (initial_eof) return;
        streamRemainingLoop(
            decoder, chunk_bytes, queued_hint, seek_ms, cancelled,
            [&](double target_sec) {
                postUi([gen, fmt, target_sec](Launcher& app) {
                    if (app.music_.stream_generation->load() != gen) return;
                    app.audio_.beginSoundtrack(fmt, target_sec);
                    app.music_.queued_chunks_hint->store(0);
                });
            },
            [&](std::vector<uint8_t> pcm, double start, bool is_eof) {
                postUi([gen, pcm = std::move(pcm), start, is_eof](Launcher& app) mutable {
                    if (app.music_.stream_generation->load() != gen) return;
                    app.audio_.pushSoundtrackChunk(std::move(pcm), start, is_eof);
                    app.music_.queued_chunks_hint->store(app.audio_.soundtrackQueuedChunks());
                });
            });
    });
}

void Launcher::musicTogglePlayPause() {
    if (!music_.active) {
        // Resume last saved session if available, else play opened album.
        if (music_.in_album && !music_.opened_album.tracks.empty()) {
            musicPlayAlbum(music_.opened_album, std::max(0, music_.track_selected), music_.session.shuffle);
            return;
        }
        if (!music_.session.current_album.tracks.empty()) {
            const int idx = std::clamp(music_.session.track_index, 0, static_cast<int>(music_.session.current_album.tracks.size()) - 1);
            musicPlayAlbum(music_.session.current_album, idx, music_.session.shuffle, music_.session.position_sec);
            return;
        }
        return;
    }
    // If muted by a running game, clicking Play explicitly overrides the game-mute for this session!
    const bool game_running = anyActiveSession() || pending_launch_ || launchAnimationActive();
    if (game_running && audio_.soundtrackSystemPaused() && !music_.manual_override_game_mute) {
        music_.manual_override_game_mute = true;
        audio_.setSoundtrackUserPaused(false);
        audio_.setSoundtrackSystemPaused(false);
        musicSyncMediaPublisher();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const bool next_paused = !audio_.soundtrackUserPaused();
    audio_.setSoundtrackUserPaused(next_paused);
    if (!next_paused && game_running) music_.manual_override_game_mute = true;
    if (next_paused) musicSaveSession(true);
    musicSyncMediaPublisher();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicBeginYtDlpDownload() {
    if (ytdlp_busy_) {
        showNotification(NotificationKind::download, L"yt-dlp", tr(L"Pobieranie yt-dlp z GitHuba…"));
        return;
    }
    installGameMusicYtDlp(false);
}

void Launcher::musicOnYtDlpReady(const std::wstring& error) {
    const auto kind = music_.pending_ytdlp_kind;
    const auto game_key = std::move(music_.pending_ytdlp_game_key);
    const auto query = std::move(music_.pending_ytdlp_query);
    const int track_index = music_.pending_ytdlp_track_index;
    const double start_pos = music_.pending_ytdlp_start_pos;
    const auto yt_item = std::move(music_.pending_ytdlp_yt_item);
    const auto switch_ctx = std::move(music_.pending_ytdlp_source_switch);

    music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::none;
    music_.pending_ytdlp_game_key.clear();
    music_.pending_ytdlp_query.clear();
    music_.pending_ytdlp_track_index = -1;
    music_.pending_ytdlp_start_pos = 0.0;
    music_.pending_ytdlp_source_switch.reset();

    if (kind == MusicPlayerState::PendingYtDlp::none) return;

    if (!error.empty()) {
        music_.album_loading = false;
        music_.searching_yt = false;
        music_.buffering = false;
        music_.status = error;
        music_.status_error = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    switch (kind) {
    case MusicPlayerState::PendingYtDlp::none:
        break;
    case MusicPlayerState::PendingYtDlp::open_game: {
        const Game* found = nullptr;
        for (const auto& g : grouped_library_)
            if (gameKey(g) == game_key) { found = &g; break; }
        if (!found) {
            for (const auto& g : public_library_)
                if (gameKey(g) == game_key) { found = &g; break; }
        }
        if (found) {
            const Game copy = *found;
            musicOpenGame(copy);
        } else {
            music_.album_loading = false;
            music_.status.clear();
        }
        break;
    }
    case MusicPlayerState::PendingYtDlp::search_youtube:
        music_.source_switch_target = switch_ctx;
        musicSearchYoutube(query);
        break;
    case MusicPlayerState::PendingYtDlp::open_yt_entry: {
        music_.yt_results = {yt_item};
        music_.showing_yt_results = true;
        music_.source_switch_target = switch_ctx;
        musicBuildCatalog();
        if (!music_.catalog_entries.empty()) musicOpenCatalogIndex(0);
        break;
    }
    case MusicPlayerState::PendingYtDlp::play_track:
        if (music_.active && track_index >= 0 && track_index < static_cast<int>(music_.playing_album.tracks.size())) {
            musicPlayTrackIndex(track_index, start_pos);
        } else {
            music_.buffering = false;
        }
        break;
    case MusicPlayerState::PendingYtDlp::switch_alt:
        if (music_.in_album) musicSwitchGameAlternative();
        else music_.album_loading = false;
        break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicStop() {
    music_.stream_generation->fetch_add(1);
    musicCancelPrebuffer();
    if (music_.pending_ytdlp_kind == MusicPlayerState::PendingYtDlp::play_track)
        music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::none;
    music_.active = false;
    music_.buffering = false;
    music_.playing_index = -1;
    if (drawer_page_.page == drawer_page::Page::music) drawerPageRepaint();
    music_.active_stream_yt_id.clear();
    music_.spectrum.fill(0.0f);
    audio_.setSoundtrackUserPaused(false);
    audio_.stopSoundtrack(false);
    musicSaveSession(true);
    musicSyncMediaPublisher();
    // Restore TV background music / game music cleanly once floor is released.
    tickGameMusic();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicNext(bool from_eof) {
    if (music_.playing_album.tracks.empty()) return;
    if (from_eof && music_.session.repeat == 2 && music_.playing_index >= 0) {
        musicPlayTrackIndex(music_.playing_index, 0.0);
        return;
    }
    if (music_.play_order.size() != music_.playing_album.tracks.size()) {
        music_.play_order.resize(music_.playing_album.tracks.size());
        std::iota(music_.play_order.begin(), music_.play_order.end(), 0);
    }
    const auto it = std::find(music_.play_order.begin(), music_.play_order.end(), music_.playing_index);
    size_t pos = it == music_.play_order.end() ? 0 : static_cast<size_t>(it - music_.play_order.begin()) + 1;
    if (pos >= music_.play_order.size()) {
        if (music_.session.repeat == 1 || !from_eof) pos = 0;
        else { musicStop(); return; }
    }
    musicPlayTrackIndex(music_.play_order[pos], 0.0);
}

void Launcher::musicPrevious() {
    if (music_.playing_album.tracks.empty()) return;
    // If more than 4 seconds into the track, restart the current track first (standard player UX).
    double track_start = 0.0;
    if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size()))
        track_start = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)].start_sec;
    if (music_.last_known_pos - track_start > 4.0) {
        musicSeek(track_start);
        return;
    }
    if (music_.play_order.size() != music_.playing_album.tracks.size()) {
        music_.play_order.resize(music_.playing_album.tracks.size());
        std::iota(music_.play_order.begin(), music_.play_order.end(), 0);
    }
    const auto it = std::find(music_.play_order.begin(), music_.play_order.end(), music_.playing_index);
    size_t pos = it == music_.play_order.end() ? 0 : static_cast<size_t>(it - music_.play_order.begin());
    pos = pos == 0 ? music_.play_order.size() - 1 : pos - 1;
    musicPlayTrackIndex(music_.play_order[pos], 0.0);
}

void Launcher::musicSeek(double seconds) {
    if (!music_.active) return;
    double target = std::max(0.0, seconds);
    if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
        const auto& t = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
        if (t.end_sec > t.start_sec) target = std::clamp(target, t.start_sec, t.end_sec - 0.5);
        else if (music_.track_duration > 0.0) target = std::min(target, std::max(0.0, music_.track_duration - 0.5));
    }
    music_.last_known_pos = target;
    music_.seek_request_ms->store(static_cast<int64_t>(std::llround(target * 1000.0)));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicSetVolume(float volume) {
    settings_.music_player_volume = std::clamp(std::round(volume * 20.0f) / 20.0f, 0.0f, 1.0f);
    audio_.setSoundtrackLevel(settings_.music_player_volume);
    settingsChanged();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicToggleShuffle() {
    music_.session.shuffle = !music_.session.shuffle;
    if (!music_.playing_album.tracks.empty()) {
        music_.play_order.resize(music_.playing_album.tracks.size());
        std::iota(music_.play_order.begin(), music_.play_order.end(), 0);
        if (music_.session.shuffle && music_.play_order.size() > 1) {
            std::mt19937 rng(static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
            std::shuffle(music_.play_order.begin(), music_.play_order.end(), rng);
            const auto it = std::find(music_.play_order.begin(), music_.play_order.end(), music_.playing_index);
            if (it != music_.play_order.end()) std::iter_swap(music_.play_order.begin(), it);
        }
    }
    if (drawer_page_.page == drawer_page::Page::music) drawerPageRepaint();
    musicCancelPrebuffer();
    if (music_.active && !music_.buffering) musicPrefetchNext();
    musicSaveSession(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicCycleRepeat() {
    music_.session.repeat = (music_.session.repeat + 1) % 3;
    musicSaveSession(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::musicIsFavorite(const std::string& id) const {
    return !id.empty() && std::find(music_.session.favorites.begin(), music_.session.favorites.end(), id) != music_.session.favorites.end();
}

void Launcher::musicToggleFavorite(const std::string& id) {
    if (id.empty()) return;
    const auto it = std::find(music_.session.favorites.begin(), music_.session.favorites.end(), id);
    if (it != music_.session.favorites.end()) music_.session.favorites.erase(it);
    else music_.session.favorites.push_back(id);
    musicSaveSession(true);
    if (music_.filter == music_ui::Filter::favorites) musicBuildCatalog();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicSaveSession(bool force) {
    if (!runtime_started_) return;
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - music_.last_session_save < std::chrono::seconds(15)) return;
    music_.last_session_save = now;
    if (!music_.playing_album.id.empty() && !music_.playing_album.tracks.empty()) {
        music_.session.current_album = music_.playing_album;
        music_.session.track_index = std::max(0, music_.playing_index);
        music_.session.position_sec = std::max(0.0, music_.last_known_pos);
    }
    const auto root = userConfigDirectory();
    const auto writes = music_.writes;
    if (!writes->enqueue(music_.session)) return;
    const auto drain = [root, writes] {
        while (auto snapshot = writes->take()) {
            try {
                if (!saveSession(root, *snapshot)) diagnostics::log("error", "Could not save music session");
            } catch (...) {
                diagnostics::log("error", "Music session write failed");
            }
        }
    };
    if (!work_.start(drain)) drain();
}

void Launcher::musicCancelPrebuffer() {
    if (!music_.prebuffered_next) return;
    auto slot = std::move(music_.prebuffered_next);
    slot->cancelled.store(true);
    slot->cv.notify_all();
}

void Launcher::musicWarmAlbumUrls(const std::vector<std::string>& youtube_ids) {
    if (music_.warming_urls || youtube_ids.empty() || !runtime_started_) return;
    const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
    if (ytdlp.empty()) return;

    const auto now = std::chrono::steady_clock::now();
    std::vector<std::string> missing;
    for (const auto& id : youtube_ids) {
        if (id.empty()) continue;
        if (const auto it = music_.stream_url_cache.find(id);
            it != music_.stream_url_cache.end() && now - it->second.fetched_at < std::chrono::hours(3))
            continue;
        missing.push_back(id);
        if (missing.size() >= 4) break;
    }
    if (missing.empty()) return;

    music_.warming_urls = true;
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();
    runOnWorker([ytdlp, folder, missing = std::move(missing), run, alive = alive_]() {
        return resolveStreamUrls(ytdlp, folder, missing, run, [alive] { return !alive->load(); });
    }, [](Launcher& app, std::optional<std::vector<std::pair<std::string, StreamInfo>>> res) {
        app.music_.warming_urls = false;
        if (res) {
            const auto t = std::chrono::steady_clock::now();
            for (auto& [id, info] : *res) {
                app.music_.stream_url_cache[id] = {std::move(info), t};
            }
        }
    });
}

void Launcher::musicPrepareNextTrack(const Track& track) {
    if (!runtime_started_) return;
    const std::string key = trackStreamKey(track);
    if (key.empty() || key == "yt:" || key == "file:") return;
    const double start_pos = track.start_sec;
    if (music_.prebuffered_next && !music_.prebuffered_next->cancelled.load() &&
        music_.prebuffered_next->track_key == key && std::abs(music_.prebuffered_next->start_pos - start_pos) < 0.5)
        return;

    const auto ytdlp = music_player_run_ ? std::filesystem::path(L"yt-dlp-test") : gameMusicYtDlpProgram();
    if (!track.isLocal() && ytdlp.empty()) return;

    musicCancelPrebuffer();
    auto slot = std::make_shared<MusicPlayerState::PrebufferedNext>();
    slot->track_key = key;
    slot->youtube_id = track.youtube_id;
    slot->start_pos = start_pos;
    music_.prebuffered_next = slot;

    std::optional<StreamInfo> cached_stream;
    if (!track.isLocal()) {
        const auto now = std::chrono::steady_clock::now();
        if (const auto it = music_.stream_url_cache.find(track.youtube_id);
            it != music_.stream_url_cache.end() && now - it->second.fetched_at < std::chrono::hours(3)) {
            cached_stream = it->second.info;
        }
    }

    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto run = music_player_run_ ? music_player_run_ : musicTabRunner();

    work_.start([alive = alive_, hwnd = hwnd_, gen_atom = music_.stream_generation,
                 queued_hint = music_.queued_chunks_hint, seek_ms = music_.seek_request_ms,
                 slot, track, start_pos, ytdlp, folder, run, cached_stream]() mutable {
        const auto pre_cancelled = [&] {
            if (!alive->load() || slot->cancelled.load()) return true;
            if (slot->promoted.load() && gen_atom->load() != slot->promoted_gen.load()) return true;
            return false;
        };
        if (pre_cancelled()) return;

        auto postUi = [&](std::function<void(Launcher&)> fn) {
            if (!alive->load()) return;
            auto msg = std::make_unique<RemoteMessage>();
            msg->run = std::move(fn);
            if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(msg.get()))) msg.release();
        };

        audio_stream::Decoder decoder;
        std::vector<uint8_t> fmt;
        size_t chunk_bytes = 0;
        double resolved_duration = track.duration;
        std::vector<audio_stream::Chunk> initial_chunks;
        bool initial_eof = false;
        bool opened_and_buffered = false;
        std::optional<StreamInfo> freshly_resolved;

        const int max_attempts = track.isLocal() ? 1 : 2;
        for (int attempt = 0; attempt < max_attempts && !pre_cancelled(); ++attempt) {
            std::wstring source;
            std::wstring headers;
            freshly_resolved.reset();
            initial_chunks.clear();
            initial_eof = false;
            decoder.close();

            if (track.isLocal()) {
                source = track.local_file.wstring();
            } else {
                const bool use_cache = (attempt == 0 && cached_stream.has_value());
                auto info = use_cache ? cached_stream : resolveStreamUrl(ytdlp, folder, track.youtube_id, run, pre_cancelled);
                if (pre_cancelled()) return;
                if (!info || info->url.empty()) {
                    if (use_cache) { cached_stream.reset(); continue; }
                    continue;
                }
                if (!use_cache) freshly_resolved = *info;
                source = info->url;
                headers = info->headers;
                if (info->duration > 0.0 && track.end_sec <= 0.0) resolved_duration = info->duration;
            }

            if (!decoder.open(source, headers, pre_cancelled) || pre_cancelled()) {
                if (pre_cancelled()) return;
                cached_stream.reset();
                continue;
            }
            if (start_pos > 0.5) decoder.seek(start_pos);
            fmt = decoder.format();
            if (fmt.size() < sizeof(WAVEFORMATEX)) {
                cached_stream.reset();
                continue;
            }
            const auto* wave = reinterpret_cast<const WAVEFORMATEX*>(fmt.data());
            chunk_bytes = std::max<size_t>(wave->nBlockAlign * 1024, wave->nAvgBytesPerSec / 4);
            if (decoder.duration() > 0.0 && track.end_sec <= 0.0) resolved_duration = decoder.duration();

            // Pre-decode up to ~2.0 s while parked in background; stop at 0.5 s if the user already promoted us!
            bool read_failed = false;
            initial_chunks.reserve(stream_standby_chunks);
            for (uint32_t k = 0; k < stream_standby_chunks; ++k) {
                if (pre_cancelled()) return;
                if (slot->promoted.load() && k >= stream_prebuffer_chunks) break;
                audio_stream::Chunk c;
                const auto st = decoder.readChunk(c, chunk_bytes, pre_cancelled);
                if (st == audio_stream::ReadStatus::cancelled || pre_cancelled()) return;
                if (st == audio_stream::ReadStatus::error) { read_failed = true; break; }
                const bool is_eof = (st == audio_stream::ReadStatus::eof);
                if (!c.pcm.empty() || is_eof) initial_chunks.push_back(std::move(c));
                if (is_eof) { initial_eof = true; break; }
            }
            if (pre_cancelled()) return;

            bool has_pcm = false;
            for (const auto& c : initial_chunks) if (!c.pcm.empty()) { has_pcm = true; break; }
            if (has_pcm && (!read_failed || initial_chunks.size() >= 1)) {
                opened_and_buffered = true;
                break;
            }
            cached_stream.reset();
        }

        if (freshly_resolved && !track.youtube_id.empty()) {
            postUi([yt_id = track.youtube_id, info = std::move(*freshly_resolved)](Launcher& app) mutable {
                app.music_.stream_url_cache[yt_id] = {std::move(info), std::chrono::steady_clock::now()};
            });
        }

        if (pre_cancelled()) return;
        if (!opened_and_buffered) {
            slot->cancelled.store(true);
            if (slot->promoted.load()) {
                const uint64_t gen = slot->promoted_gen.load();
                postUi([gen, yt_id = track.youtube_id](Launcher& app) {
                    if (!yt_id.empty()) app.music_.stream_url_cache.erase(yt_id);
                    if (app.music_.stream_generation->load() != gen) return;
                    if (app.music_.playing_album.tracks.size() > 1 && app.music_.consecutive_stream_errors < 3) {
                        ++app.music_.consecutive_stream_errors;
                        app.music_.status = tr(L"Pominięto niedostępny utwór…");
                        app.music_.status_error = false;
                        app.musicNext(false);
                        return;
                    }
                    app.music_.buffering = false;
                    app.music_.status = tr(L"Nie udało się zdekodować strumienia audio.");
                    app.music_.status_error = true;
                    InvalidateRect(app.hwnd_, nullptr, FALSE);
                });
            }
            return;
        }

        // Store the pre-decoded PCM in the slot and park until promoted (instant < 5 ms start!) or cancelled.
        {
            std::unique_lock lock(slot->mtx);
            slot->format = fmt;
            slot->chunk_bytes = chunk_bytes;
            slot->duration = resolved_duration;
            slot->initial_chunks = std::move(initial_chunks);
            slot->initial_eof = initial_eof;
            slot->ready.store(true);

            const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(20);
            while (!slot->promoted.load() && !slot->cancelled.load() && alive->load()) {
                if (std::chrono::steady_clock::now() >= deadline) {
                    slot->cancelled.store(true);
                    return;
                }
                slot->cv.wait_for(lock, std::chrono::milliseconds(100));
            }
        }

        if (!slot->promoted.load() || slot->cancelled.load() || !alive->load()) return;

        const uint64_t active_gen = slot->promoted_gen.load();
        const auto active_cancelled = [&] { return !alive->load() || gen_atom->load() != active_gen; };
        if (active_cancelled()) return;

        // If the user promoted us while we were still opening (!ui_started), hand initial_chunks to UI now.
        if (!slot->ui_started.load()) {
            std::vector<audio_stream::Chunk> to_push;
            {
                std::lock_guard lock(slot->mtx);
                to_push = std::move(slot->initial_chunks);
            }
            queued_hint->store(static_cast<uint32_t>(to_push.size()));
            postUi([gen = active_gen, fmt, start_pos, resolved_duration, yt_id = track.youtube_id,
                    to_push = std::move(to_push), initial_eof](Launcher& app) mutable {
                if (app.music_.stream_generation->load() != gen) return;
                app.music_.consecutive_stream_errors = 0;
                app.music_.active_stream_yt_id = yt_id;
                app.audio_.beginSoundtrack(fmt, start_pos);
                for (size_t i = 0; i < to_push.size(); ++i) {
                    const bool last = initial_eof && (i + 1 == to_push.size());
                    app.audio_.pushSoundtrackChunk(std::move(to_push[i].pcm), to_push[i].start_seconds, last);
                }
                app.music_.queued_chunks_hint->store(app.audio_.soundtrackQueuedChunks());
                app.music_.buffering = false;
                if (resolved_duration > 0.0) app.music_.track_duration = resolved_duration;
                app.music_.status.clear();
                app.musicSyncMediaPublisher();
                app.musicPrefetchNext();
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            });
        }

        if (initial_eof) return;
        streamRemainingLoop(
            decoder, chunk_bytes, queued_hint, seek_ms, active_cancelled,
            [&](double target_sec) {
                postUi([gen = active_gen, fmt, target_sec](Launcher& app) {
                    if (app.music_.stream_generation->load() != gen) return;
                    app.audio_.beginSoundtrack(fmt, target_sec);
                    app.music_.queued_chunks_hint->store(0);
                });
            },
            [&](std::vector<uint8_t> pcm, double start, bool is_eof) {
                postUi([gen = active_gen, pcm = std::move(pcm), start, is_eof](Launcher& app) mutable {
                    if (app.music_.stream_generation->load() != gen) return;
                    app.audio_.pushSoundtrackChunk(std::move(pcm), start, is_eof);
                    app.music_.queued_chunks_hint->store(app.audio_.soundtrackQueuedChunks());
                });
            });
    });
}

void Launcher::musicPrefetchNext() {
    if (music_.playing_album.tracks.empty() || !runtime_started_) return;
    if (music_.play_order.size() != music_.playing_album.tracks.size()) return;
    const auto it = std::find(music_.play_order.begin(), music_.play_order.end(), music_.playing_index);
    if (it == music_.play_order.end()) return;
    size_t next_pos = static_cast<size_t>(it - music_.play_order.begin()) + 1;
    if (next_pos >= music_.play_order.size()) {
        if (music_.session.repeat == 1 && music_.play_order.size() > 1) next_pos = 0;
        else return;
    }

    const auto& next_t = music_.playing_album.tracks[static_cast<size_t>(music_.play_order[next_pos])];
    const bool same_video_chapter = !next_t.isLocal() && !next_t.youtube_id.empty() &&
                                    music_.playing_index >= 0 &&
                                    music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)].youtube_id == next_t.youtube_id;
    // 1. Pre-open & pre-decode the very next track (N+1) so the transition is gapless (< 5 ms)!
    if (!same_video_chapter) {
        musicPrepareNextTrack(next_t);
    }

    // 2. Batch-warm stream URLs for upcoming tracks (N+2..N+4) in ONE yt-dlp process!
    std::vector<std::string> upcoming;
    for (size_t k = 1; k <= 4 && next_pos + k < music_.play_order.size(); ++k) {
        const auto& t = music_.playing_album.tracks[static_cast<size_t>(music_.play_order[next_pos + k])];
        if (!t.isLocal() && !t.youtube_id.empty() && t.youtube_id != next_t.youtube_id)
            upcoming.push_back(t.youtube_id);
    }
    if (!upcoming.empty()) musicWarmAlbumUrls(upcoming);
}

void Launcher::tickMusicPlayer(float dt, bool& needs_paint, bool& decorative) {
    if (runtime_started_) musicCheckInstalls();
    // 1. Keep system pause synced with audible trailers, boot videos, game music preview, and running games.
    //    Auto-mute triggers when a game starts; if the user explicitly presses Play while a game is already running,
    //    manual_override_game_mute lets playback continue for the rest of that game session.
    const bool game_running = anyActiveSession() || pending_launch_ || launchAnimationActive();
    if (game_running != music_.was_game_running) {
        music_.was_game_running = game_running;
        music_.manual_override_game_mute = false;
    }
    const bool mute_for_game = settings_.music_mute_on_game && game_running && !music_.manual_override_game_mute;
    const bool sys_paused = music_preview_ || emulationIntroActive() || videoHasAudibleSound() ||
                            bootVideoActive() || mute_for_game;
    audio_.setSoundtrackSystemPaused(sys_paused);

    // 2. Feed buffer queue depth hint to the streaming decoder worker.
    music_.queued_chunks_hint->store(audio_.soundtrackQueuedChunks());

    // 3. Track playback progress, chapter boundaries, EOF auto-advance, and prefetch (runs even while hidden/in-game!).
    if (music_.active && !music_.buffering && audio_.soundtrackActive()) {
        music_.last_known_pos = audio_.soundtrackPosition();
        if (music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
            const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
            const double end_boundary = cur.end_sec > cur.start_sec ? cur.end_sec : music_.track_duration;
            if (cur.end_sec > cur.start_sec && music_.last_known_pos >= cur.end_sec - 0.15) {
                musicNext(true);
            } else if (audio_.soundtrackFinished()) {
                musicNext(true);
            } else if (end_boundary > 30.0 && (end_boundary - music_.last_known_pos) < 28.0) {
                musicPrefetchNext();
            }
        }
        if (audio_.soundtrackPlaying()) musicSaveSession(false);
    }

    // Never request GPU repaints when the launcher window is hidden behind a game or minimized.
    const bool overlay_open = gameOverlayOpen();
    const bool window_visible = !overlay_open && !background_mode_ && !memory_released_ && !IsIconic(hwnd_);
    if (!window_visible && !overlay_open) return;

    // 4. Smooth 20-band spectrum animation for visualizers.
    std::array<float, 20> raw{};
    const bool audible = audio_.soundtrackSpectrum(raw);
    float max_bar = 0.0f;
    for (size_t i = 0; i < music_.spectrum.size(); ++i) {
        const float target = audible ? std::clamp(raw[i], 0.0f, 1.0f) : 0.0f;
        const float speed = target > music_.spectrum[i] ? 22.0f : 7.5f;
        music_.spectrum[i] += (target - music_.spectrum[i]) * (1.0f - std::exp(-dt * speed));
        if (music_.spectrum[i] < 0.002f) music_.spectrum[i] = 0.0f;
        max_bar = std::max(max_bar, music_.spectrum[i]);
    }

    // 5. Smooth scroll & fast screen/backdrop fade transitions (only on the main window).
    if (window_visible && musicPlayerOpen()) {
        auto easeScroll = [&](float& val, float target) {
            const float d = target - val;
            if (std::abs(d) > 0.4f) { val += d * ui_motion::share(dt, 18.0f); needs_paint = true; }
            else val = target;
        };
        easeScroll(music_.catalog_scroll, music_.catalog_scroll_target);
        easeScroll(music_.track_scroll, music_.track_scroll_target);

        const std::string tag = music_.in_album
                                    ? ("A:" + music_.opened_album.id)
                                    : music_.showing_yt_results
                                          ? std::string("YT")
                                          : ("CAT:" + std::to_string(static_cast<int>(music_.filter)));
        if (music_.last_view_tag.empty()) {
            music_.last_view_tag = tag;
            music_.view_fade = 1.0f;
        } else if (tag != music_.last_view_tag) {
            music_.last_view_tag = tag;
            music_.view_fade = runtime_started_ ? 0.0f : 1.0f;
            needs_paint = true;
        }
        if (music_.view_fade < 1.0f) {
            music_.view_fade = std::min(1.0f, music_.view_fade + ui_motion::part(dt, 0.16f));
            needs_paint = true;
        }
        if (music_.backdrop_fade < 1.0f) {
            music_.backdrop_fade = std::min(1.0f, music_.backdrop_fade + ui_motion::part(dt, 0.26f));
            if (music_.backdrop_fade >= 1.0f) music_.prev_backdrop_slot = -1;
            needs_paint = true;
        }
    }

    const bool visual_active = audible || max_bar > 0.004f || music_.buffering || music_.album_loading || music_.searching_yt;
    if (!visual_active) return;

    if (overlay_open) {
        // In-game Guide overlay: only refresh when a media panel (Dashboard / Quick bar) is actually open,
        // throttled to ~15 Hz so UpdateLayeredWindow never flickers or steals frames over DirectX games.
        if (friends_open_ || quick_open_ || musicPopupOpen()) {
            const auto now = std::chrono::steady_clock::now();
            if (now - music_.last_overlay_paint >= std::chrono::milliseconds(65)) {
                music_.last_overlay_paint = now;
                decorative = true;
            }
        }
        return;
    }

    // Main window visible: mark visualizer/spinner as decorative (capped at 60 Hz instead of 240 Hz spin).
    if (musicPlayerOpen() || musicPopupOpen() || musicDesktopBarShown() || friends_open_ || quick_open_) {
        decorative = true;
    }
}

void Launcher::musicMediaCommand(media_session::Command cmd) {
    switch (cmd) {
    case media_session::Command::play_pause: musicTogglePlayPause(); break;
    case media_session::Command::next: musicNext(false); break;
    case media_session::Command::previous: musicPrevious(); break;
    }
}

void Launcher::musicSyncMediaPublisher() {
    if (!music_.media_publisher) return;
    media_publisher::Metadata meta;
    meta.active = music_.active;
    meta.playing = music_.active && audio_.soundtrackPlaying();
    meta.can_next = music_.playing_album.tracks.size() > 1;
    meta.can_previous = music_.active;
    if (music_.active && music_.playing_index >= 0 &&
        music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
        const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
        meta.title = cur.title;
        meta.album = music_.playing_album.title;
        meta.artist = cur.artist.empty() ? music_.playing_album.title : cur.artist;
        if (!music_.playing_album.cover_file.empty()) {
            meta.cover_file = music_.playing_album.cover_file;
        } else if (!music_.playing_album.game_key.empty()) {
            const auto cache = coverCacheDirectory();
            for (const auto& g : public_library_) {
                if (gameKey(g) == music_.playing_album.game_key) {
                    meta.cover_file = cachedArtworkFile(g, ArtworkKind::cover, cache, settings_.emulation_rom_art);
                    break;
                }
            }
        }
    }
    music_.media_publisher->update(meta);
}
