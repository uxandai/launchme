// Background game music: while AppSettings::game_music is enabled, Launchme's own menu music
// stays silenced over a game soundtrack and plays everywhere game music does not apply (Settings,
// non-game tiles/screens, or games confirmed to have no soundtrack). Focusing a game plays its
// soundtrack (YouTube via yt-dlp, cached once as .m4a, with Apple iTunes official OST previews as
// zero-dependency fallback). Menus, editors, artwork and crop screens opened from a game keep that
// game's soundtrack running; the same screens opened from Settings keep Launchme's menu theme.
#include "launcher.hpp"
#include "../library/emulation_scan.hpp"
#include "../platform/flac.hpp"
#include "../platform/music_themes.hpp"
#include "../store/game_music.hpp"

#ifdef _WIN32
#include <mfapi.h>
#endif

#include <algorithm>
#include <thread>
#include <unordered_set>

namespace {
constexpr size_t game_music_prefetch_limit = 16;

std::wstring musicTitleForGame(const Game& game) {
    std::wstring title = artworkTitle(game);
    if (game.kind == GameKind::nonsteam && game.platform != L"PC") {
        if (auto clean = emulation_scan::displayTitle(title); !clean.empty()) title = std::move(clean);
    }
    return title;
}

bool musicEligibleGame(const Game& game) {
    return isGame(game) && game.visibility == GameVisibility::public_game &&
           !gameKey(game).empty() && !placeholderGameName(game.name) && !game.name.empty();
}
} // namespace

std::wstring Launcher::gameMusicTitle(const Game& game) const { return musicTitleForGame(game); }
bool Launcher::gameMusicEligible(const Game& game) const { return musicEligibleGame(game); }

bool Launcher::gameMusicScreen(ScreenMode screen) const {
    const bool library = screen == ScreenMode::library && (libraryCinematic() || libraryListPlus());
    return screen == ScreenMode::shelves || screen == ScreenMode::platform_games ||
           screen == ScreenMode::details || screen == ScreenMode::search || library;
}

const Game* Launcher::gameMusicCandidate() const {
    // TV mode only (like Launchme's own menu music): silent in the desktop window.
    if (!settings_.game_music || desktop_mode_ || !runtime_started_) return nullptr;
    if (profileOpen() || bulkCoversOpen()) return nullptr;
    // Game artwork browser and crop editor inherit the music context of the screen that opened
    // them: from a game screen (Details, Shelves, Search, Cinematic/List+ Library, or Game
    // Properties over one) the game's soundtrack keeps playing; from Settings, Devices, Library
    // Grid or wallpaper/boot-video pickers it does not.
    if (screen_ == ScreenMode::artwork) {
        if (artwork_state_.picker() || !gameMusicScreen(artwork_return_)) return nullptr;
        return musicEligibleGame(artwork_state_.game) ? &artwork_state_.game : nullptr;
    }
    if (screen_ == ScreenMode::crop) {
        const ScreenMode origin = crop_return_ == ScreenMode::artwork ? artwork_return_ : crop_return_;
        if ((crop_return_ == ScreenMode::artwork && artwork_state_.picker()) || !gameMusicScreen(origin)) return nullptr;
        return musicEligibleGame(crop_state_.game) ? &crop_state_.game : nullptr;
    }
    if (!gameMusicScreen(screen_)) return nullptr;
    if (cards_.empty()) return nullptr;
    const auto& game = cards_[screen_ == ScreenMode::details ? 0 : std::min(selected_, cards_.size() - 1)].game;
    if (!musicEligibleGame(game)) return nullptr;
    return &game;
}

// The game's other copies (Zmień wersję: another store or console): a soundtrack one of them has cached plays for all.
std::vector<std::string> Launcher::gameMusicSharedKeys(const Game& game) const {
    std::vector<std::string> keys;
    if (const auto* copies = versions_.find(game))
        for (const auto& copy : *copies)
            if (auto other = gameCacheKey(copy); !other.empty() && other != gameCacheKey(game)) keys.push_back(std::move(other));
    return keys;
}

void Launcher::stopGameMusic(bool immediate) {
    game_music_generation_->fetch_add(1);
    game_music_key_.clear();
    game_music_requested_ = false;
    game_music_missing_ = false;
    audio_.pauseGameMusic(false);
    audio_.cancelPendingGameMusic();
    audio_.clearGameMusic(immediate);
}

void Launcher::cancelGameMusicPrefetch() {
    game_music_prefetch_generation_->fetch_add(1);
    game_music_prefetch_signature_.clear();
}

void Launcher::prefetchGameMusic(bool force) {
    if (!settings_.game_music || !runtime_started_) {
        cancelGameMusicPrefetch();
        return;
    }
    struct PrefetchItem {
        std::string cache_key;
        std::vector<std::string> shared_keys;
        std::wstring title;
    };
    std::vector<PrefetchItem> queue;
    queue.reserve(game_music_prefetch_limit);
    std::unordered_set<std::string> seen;

    const auto addGame = [&](const Game& game) {
        if (queue.size() >= game_music_prefetch_limit || !musicEligibleGame(game)) return;
        const auto cache_key = gameCacheKey(game);
        if (cache_key.empty() || !seen.insert(cache_key).second) return;
        auto title = musicTitleForGame(game);
        if (title.empty()) return;
        queue.push_back({cache_key, gameMusicSharedKeys(game), std::move(title)});
    };

    // Displayed "Ostatnio grane" row first, then the remaining most recently played / installed games up to 16.
    if (!categories_.empty() && categories_[0].id == "recent") {
        for (const auto& game : categories_[0].games) addGame(game);
    }
    if (queue.size() < game_music_prefetch_limit) {
        std::vector<const Game*> played;
        played.reserve(grouped_library_.size());
        for (const auto& game : grouped_library_) played.push_back(&game);
        std::stable_sort(played.begin(), played.end(), [](const Game* a, const Game* b) {
            if (a->last_played != b->last_played) return a->last_played > b->last_played;
            return a->installed && !b->installed;
        });
        for (const auto* game : played) addGame(*game);
    }
    if (queue.empty()) return;

    std::string signature;
    for (const auto& item : queue) { signature += item.cache_key; signature += '|'; }
    if (!force && signature == game_music_prefetch_signature_) return;
    game_music_prefetch_signature_ = signature;

    const uint64_t generation = game_music_prefetch_generation_->fetch_add(1) + 1;
    const auto root = userConfigDirectory();
    const uint64_t limit_bytes = uint64_t(std::max(100, settings_.game_music_space_mb)) * 1024 * 1024;
    auto resolver = game_music_resolve_;

    work_.start([alive = alive_, gen = game_music_prefetch_generation_, fg_busy = game_music_foreground_busy_,
                 generation, queue = std::move(queue), root, limit_bytes, resolver = std::move(resolver)] {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
        struct EndBg { ~EndBg() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END); } } end_bg;
#endif
        const auto cancelled = [&] { return !alive->load() || gen->load() != generation; };
        const auto folder = game_music::musicFolder(root);

        for (const auto& item : queue) {
            if (cancelled()) return;
            // Already cached on disk: skip with zero network traffic.
            const auto stem = game_music::sanitizeCacheKey(item.cache_key);
            if (!resolver && !game_music::findCachedFile(folder, stem).empty()) continue;

            // Always yield while a foreground focused-game lookup is active.
            while (!cancelled() && fg_busy->load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (cancelled()) return;

            game_music::ResolveOptions opts;
            opts.config_root = root;
            opts.cache_key = item.cache_key;
            opts.shared_keys = item.shared_keys;
            opts.title = item.title;
            opts.limit_bytes = limit_bytes;
            opts.cancel = cancelled;

            const auto res = resolver ? resolver(opts) : game_music::resolveGameMusic(opts);
            if (cancelled()) return;
            if (!resolver && res.source != game_music::ResolveResult::Source::cache &&
                res.source != game_music::ResolveResult::Source::none) {
                for (int step = 0; step < 5 && !cancelled(); ++step)
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    });
}

bool Launcher::videoHasAudibleSound() const {
    if (trailer_fullscreen_) return true;
    if (!video_player_.active()) return false;
    if (video_silent_) return settings_.trailer_sound && settings_.trailer_volume > 0.001f;
    return settings_.video_volume > 0;
}

void Launcher::tickGameMusic() {
    // Launchme's own background music stays silenced while a game soundtrack is active or being
    // looked up, and plays smoothly everywhere game music doesn't apply: Settings / device panels,
    // non-game tiles and screens (Library, Store, consoles, Downloads, Profile, Glance…),
    // or a game confirmed to have no soundtrack of its own (neither cached nor remote).
    // Visualizer screensaver drives cached game soundtracks directly (even if downloading is off);
    // keep Launchme's menu music quiet and never trigger remote lookups while it runs.
    // Właściwości gry → Muzyka plays a track to listen to: the game music is its for that while.
    if (music_preview_) {
        if (!custom_editor_.open || !custom_editor_.music()) musicTabStop();
        else { audio_.pauseGameMusic(false); audio_.suppressMusic(true); return; }
    }
    // Dedicated soundtrack player holds the audio floor (playing or user-paused): keep Launchme's
    // menu music and per-game background music completely silent and avoid background lookups.
    if (audio_.soundtrackHoldsFloor()) {
        audio_.suppressMusic(true);
        if (!game_music_key_.empty() || audio_.gameMusicActive() || audio_.gameMusicPaused()) {
            stopGameMusic(false);
            game_music_key_.clear();
            game_music_requested_ = false;
        }
        return;
    }
    if (screensaverActive() && saver_.style == screensaver::Style::visualizer) {
        audio_.pauseGameMusic(false);
        audio_.suppressMusic(true);
        return;
    }
    if (!settings_.game_music || desktop_mode_ || !runtime_started_) {
        game_music_missing_ = false;
        audio_.suppressMusic(settings_.game_music);
        if (!game_music_key_.empty() || audio_.gameMusicActive() || audio_.gameMusicPaused()) {
            stopGameMusic(false);
            game_music_key_.clear();
            game_music_requested_ = false;
        }
        return;
    }
    // Losing focus, minimizing, launching a game, emulation intros, overlays, screensaver, or a
    // video playing WITH sound pause game music in place and keep Launchme's theme quiet so
    // returning resumes cleanly. Muted videos/trailers let game music keep playing underneath!
    const auto foreground = overlay_backend_.foreground();
    bool in_app = foreground == hwnd_;
#ifdef _WIN32
    if (!in_app && foreground) in_app = GetAncestor(foreground, GA_ROOTOWNER) == hwnd_;
#endif
    const bool silenced = IsIconic(hwnd_) || !in_app ||
                          pending_launch_ || launchAnimationActive() || emulationIntroActive() ||
                          screensaverActive() || gameOverlayOpen() || videoHasAudibleSound();
    if (silenced) {
        audio_.pauseGameMusic(true);
        audio_.suppressMusic(true);
        return;
    }
    // Settings, device panels, Theme Studio, wallpaper/boot-video pickers, bulk cover scans and
    // artwork/crop screens opened from Settings have no per-game soundtrack: pause any active game
    // track in place and let Launchme's menu theme play. Context menus and editors opened over a
    // game (…, Game Properties, Metadata, Identify, File Browser, Collections…) keep the game's
    // soundtrack running; the same modals opened over Settings stay in Settings via settingsOpen().
    const bool from_settings_screen =
        (artworkOpen() && (artwork_state_.picker() || artwork_return_ == ScreenMode::settings ||
                           artwork_return_ == ScreenMode::devices)) ||
        (cropOpen() && (crop_return_ == ScreenMode::settings || crop_return_ == ScreenMode::devices ||
                        (crop_return_ == ScreenMode::artwork &&
                         (artwork_state_.picker() || artwork_return_ == ScreenMode::settings ||
                          artwork_return_ == ScreenMode::devices))));
    const bool in_settings_ui = settingsOpen() || devicesOpen() || themeStudioOpen() ||
                                bulkCoversOpen() || from_settings_screen;
    if (in_settings_ui) {
        audio_.pauseGameMusic(true);
        audio_.suppressMusic(false);
        return;
    }
    audio_.pauseGameMusic(false);

    const auto* game = gameMusicCandidate();
    const auto key = game ? gameKey(*game) : std::string{};
    const auto now = std::chrono::steady_clock::now();
    if (key != game_music_key_) {
        stopGameMusic(false);
        game_music_key_ = key;
        game_music_since_ = now;
        game_music_requested_ = false;
        game_music_missing_ = false;
    }
    if (key.empty()) {
        // Non-game tile or screen (Library, Store, consoles, Downloads, Profile, Glance…):
        // fade in Launchme's theme once focus settles so quick scrolling past a tile stays smooth.
        const bool settled = now - game_music_since_ >= std::chrono::milliseconds(350);
        audio_.suppressMusic(!settled);
        return;
    }
    audio_.suppressMusic(!game_music_missing_);
    if (game_music_requested_ || now - game_music_since_ < std::chrono::milliseconds(350)) return;
    game_music_requested_ = true;

    const uint64_t generation = game_music_generation_->fetch_add(1) + 1;
    const auto cache_key = gameCacheKey(*game);
    auto shared_keys = gameMusicSharedKeys(*game);
    const auto title = musicTitleForGame(*game);
    const auto root = userConfigDirectory();
    const uint64_t limit_bytes = uint64_t(std::max(100, settings_.game_music_space_mb)) * 1024 * 1024;
    auto resolver = game_music_resolve_;
    const bool normalize = settings_.game_music_normalize;

    work_.start([alive = alive_, hwnd = hwnd_, gen = game_music_generation_, fg_busy = game_music_foreground_busy_,
                 generation, key, cache_key, shared_keys = std::move(shared_keys), title, root, limit_bytes, resolver = std::move(resolver), normalize] {
        auto cancelled = [&] { return !alive->load() || gen->load() != generation; };
        if (cancelled()) return;

        fg_busy->store(true);
        struct ClearBusy { std::shared_ptr<std::atomic_bool> flag; ~ClearBusy() { flag->store(false); } } clear_busy{fg_busy};

        const auto notifyMissing = [&] {
            if (cancelled()) return;
            auto message = std::make_unique<RemoteMessage>();
            message->run = [generation, key](Launcher& app) {
                if (!app.settings_.game_music || app.desktop_mode_ || app.game_music_generation_->load() != generation || app.game_music_key_ != key) return;
                app.game_music_missing_ = true;
                app.tickGameMusic();
            };
            if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
        };

        game_music::ResolveOptions opts;
        opts.config_root = root;
        opts.cache_key = cache_key;
        opts.shared_keys = shared_keys;
        opts.title = title;
        opts.limit_bytes = limit_bytes;
        opts.cancel = cancelled;

        const auto resolved = resolver ? resolver(opts) : game_music::resolveGameMusic(opts);
        if (cancelled()) return;
        if (resolved.file.empty()) { notifyMissing(); return; }

        AudioClip clip = decodeGameMusicFile(resolved.file, cancelled);
        if (cancelled()) return;
        if (clip.samples.empty()) { notifyMissing(); return; }
        if (normalize) game_music::normalizeLoudness(clip);
        game_music::shapeLoopEnvelope(clip);

        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, key, clip = std::move(clip)](Launcher& app) mutable {
            if (!app.settings_.game_music || app.desktop_mode_ || app.game_music_generation_->load() != generation || app.game_music_key_ != key) return;
            app.game_music_missing_ = false;
            app.audio_.setGameMusicLevel(app.settings_.game_music_volume);
            app.audio_.setGameMusic(std::move(clip));
            app.tickGameMusic();
        };
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

std::filesystem::path Launcher::gameMusicYtDlpProgram() const {
    return game_music::findYtDlp(userConfigDirectory());
}

void Launcher::checkYtDlpVersion() {
#ifndef LAUNCHME_UI_TEST // Tests never ask GitHub.
    if (ytdlp_checked_ || ytdlp_busy_) return;
    const auto program = gameMusicYtDlpProgram();
    if (program.empty()) return;
    ytdlp_checked_ = true;
    ytdlp_check_done_ = false;
    const auto root = userConfigDirectory();
    work_.start([alive = alive_, hwnd = hwnd_, root, program] {
        auto installed = game_music::installedYtDlpVersion(root, program);
        auto latest = game_music::latestYtDlpVersion();
        auto message = std::make_unique<RemoteMessage>();
        message->run = [installed = std::move(installed), latest = std::move(latest)](Launcher& app) {
            app.ytdlp_version_ = installed;
            if (!latest.empty()) app.ytdlp_latest_ = latest;
            app.ytdlp_check_done_ = true;
            if (app.settingsOpen()) { app.buildSettingsRows(); InvalidateRect(app.hwnd_, nullptr, FALSE); }
        };
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
#endif
}

void Launcher::installGameMusicYtDlp(bool quiet) {
    if (ytdlp_busy_) return;
    ytdlp_busy_ = true;
    if (!quiet) showNotification(NotificationKind::download, L"yt-dlp", tr(L"Pobieranie yt-dlp z GitHuba…"));
    if (settingsOpen()) { buildSettingsRows(); InvalidateRect(hwnd_, nullptr, FALSE); }
    const auto root = userConfigDirectory();
    work_.start([alive = alive_, hwnd = hwnd_, root, quiet] {
        const auto error = game_music::installYtDlp(root);
        auto message = std::make_unique<RemoteMessage>();
        message->run = [error, quiet](Launcher& app) {
            app.ytdlp_busy_ = false;
            if (!error.empty()) {
                if (!quiet) app.showNotification(NotificationKind::error, L"yt-dlp", error);
                app.musicOnYtDlpReady(error);
            } else {
                const bool music_waiting = app.music_.pending_ytdlp_kind != MusicPlayerState::PendingYtDlp::none;
                app.showNotification(NotificationKind::download, L"yt-dlp",
                                     music_waiting ? tr(L"Gotowe — wznawianie soundtracku…")
                                                   : tr(L"Gotowe — muzyka z gier używa teraz YouTube."));
                app.ytdlp_checked_ = app.ytdlp_check_done_ = false; // The row reads the new version again.
                app.ytdlp_version_.clear();
                app.game_music_key_.clear();
                app.game_music_requested_ = false;
                app.game_music_missing_ = false;
                if (app.settings_.game_music) app.prefetchGameMusic(true);
                app.musicOnYtDlpReady({});
            }
            if (app.settingsOpen()) { app.buildSettingsRows(); InvalidateRect(app.hwnd_, nullptr, FALSE); }
        };
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    }, workFailed([](Launcher& app) {
        app.ytdlp_busy_ = false;
        app.musicOnYtDlpReady(tr(L"Nie udało się pobrać yt-dlp."));
        if (app.settingsOpen()) app.buildSettingsRows();
    }));
}
