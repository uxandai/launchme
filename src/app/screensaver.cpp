// Screensaver: after the idle period (or "Uruchom teraz" in Settings) the cached artwork
// of the public library plays as a shuffled slideshow above the launcher screen, which
// stays exactly as it was. Only files already on disk are shown; a worker scans and
// reads them, the renderer decodes off the UI thread. Drawing: src/ui/screensaver_renderer.cpp.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/text_crop.hpp"
#include "../platform/flac.hpp"
#include "../platform/music_themes.hpp"
#include "../store/game_music.hpp"

#ifdef _WIN32
#include <mfapi.h>
#endif

#include <windowsx.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <unordered_set>

using screensaver::Verdict;

namespace {
ArtworkKind fileKind(screensaver::Image image) {
    return image == screensaver::Image::hero ? ArtworkKind::hero : ArtworkKind::cover;
}
uint32_t mix(uint32_t value) { // Finalizer of MurmurHash3: spreads a seed over every bit.
    value ^= value >> 16; value *= 0x85EBCA6Bu; value ^= value >> 13; value *= 0xC2B2AE35u; value ^= value >> 16;
    return value;
}
}

bool Launcher::textEntry() const { return editingSecret() || customEditorOpen() || editingArtworkSearch() || identifyOpen(); }

void Launcher::startScreensaver(std::optional<AppSettings::ScreensaverStyle> forced_style, std::optional<Game> priority_game) {
    if (saver_.active) return;
    cancelEnterHold(); cancelTabHold();
    const auto prev_gen = saver_.music_generation;
    saver_ = ScreensaverState{};
    if (prev_gen) saver_.music_generation = prev_gen;
    saver_.music_generation->fetch_add(1);
    saver_.active = true;
    saver_.style = forced_style.value_or(settings_.screensaver_style);
    if (priority_game && isGame(*priority_game) && !appEntry(*priority_game) && !gameKey(*priority_game).empty())
        saver_.priority_key = gameKey(*priority_game);
    if (saver_.style == screensaver::Style::visualizer && !saver_.priority_key.empty() &&
        game_music_key_ == saver_.priority_key && audio_.gameMusicActive()) {
        // Keep the active game's soundtrack playing seamlessly when launched from Glassy.
        saver_.active_music_key = saver_.priority_key;
    }
    std::optional<std::pair<float, float>> cursor;
    POINT screen{};
    const bool pointer = GetCursorPos(&screen) != FALSE;
    if (POINT client = screen; pointer && ScreenToClient(hwnd_, &client))
        cursor = std::pair{static_cast<float>(client.x), static_cast<float>(client.y)};
    saver_gate_.activate(cursor);
    renderer_.clearScreensaver();
    // A snapshot of the public library (never private or hidden games); the worker checks the disk.
    std::vector<Game> games;
    std::unordered_set<std::string> seen;
    if (priority_game && isGame(*priority_game) && !appEntry(*priority_game) && !gameKey(*priority_game).empty() && !priority_game->name.empty() &&
        seen.insert(gameKey(*priority_game)).second)
        games.push_back(*priority_game);
    for (const auto& game : public_library_)
        if (isGame(game) && !appEntry(game) && game.visibility == GameVisibility::public_game && !gameKey(game).empty() && !game.name.empty() && !placeholderGameName(game.name) &&
            seen.insert(gameKey(game)).second) games.push_back(game);
    // Nothing downloads while it runs (music visualizer reads cached tracks on disk only).
    {
        std::lock_guard lock(jobs_->mutex);
        jobs_->quiet = true;
    }
    const auto queue = saver_jobs_;
    uint32_t generation = 0;
    {
        std::lock_guard lock(queue->mutex);
        generation = queue->generation.fetch_add(1) + 1;
        queue->requests.clear();
    }
    queue->wake.notify_all();
    const auto config_root = userConfigDirectory();
    const std::string running_music_key = saver_.active_music_key;
    const bool rom_first = settings_.emulation_rom_art;
    work_.start([queue, generation, alive = alive_, hwnd = hwnd_, games = std::move(games), style = saver_.style, config_root, running_music_key, rom_first] {
        const auto current = [&] { return alive->load() && queue->generation.load() == generation; };
        const auto cache = coverCacheDirectory();
        const auto music_dir = game_music::musicFolder(config_root);
        const auto needed = screensaver::needed(style);
        auto scan = std::make_unique<ScreensaverMessage>();
        scan->generation = generation;
        scan->scan = true;
        for (const auto& game : games) {
            if (!current()) return;
            screensaver::Artwork art;
            if (needed.hero) art.hero = cachedArtworkAvailable(game, ArtworkKind::hero, cache, rom_first);
            if (needed.cover) art.cover = cachedArtworkAvailable(game, ArtworkKind::cover, cache, rom_first);
            if (needed.music && art.cover) {
                art.music = (!running_music_key.empty() && gameKey(game) == running_music_key) ||
                            !game_music::findCachedFile(music_dir, game_music::sanitizeCacheKey(gameCacheKey(game))).empty();
            }
            if (screensaver::imageFor(style, art) != screensaver::Image::none) scan->games.emplace_back(game, art);
        }
        if (!current() || !PostMessageW(hwnd, screensaver_message, 0, reinterpret_cast<LPARAM>(scan.get()))) return;
        scan.release();
        while (true) {
            ScreensaverRequest request;
            {
                std::unique_lock lock(queue->mutex);
                queue->wake.wait(lock, [&] { return !current() || !queue->requests.empty(); });
                if (!current()) return;
                request = std::move(queue->requests.front());
                queue->requests.pop_front();
            }
            auto image = std::make_unique<ScreensaverMessage>();
            image->generation = generation;
            image->sequence = request.sequence;
            const auto file = cachedArtworkFile(request.game, request.kind, cache, rom_first);
            image->bytes = cachedArtwork(request.game, request.kind, cache, rom_first);
            if (request.kind == ArtworkKind::cover && !file.empty() && !image->bytes.empty()) {
                image->focus = cachedTextCrop(file, std::filesystem::path(file).replace_extension(L".focus"), request.game.name);
            }
            if (!current()) return;
            if (PostMessageW(hwnd, screensaver_message, 0, reinterpret_cast<LPARAM>(image.get()))) image.release();
        }
    });
    // Console-like: no pointer over the artwork. The next WM_SETCURSOR after it ends restores it.
    if (pointer && WindowFromPoint(screen) == hwnd_) SetCursor(nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::stopScreensaver(bool woken) {
    if (!saver_.active) return;
    const bool owned_audio = saver_.owned_audio;
    if (saver_.music_generation) saver_.music_generation->fetch_add(1);
    if (!woken) saver_gate_.deactivate();
    {
        std::lock_guard lock(saver_jobs_->mutex);
        saver_jobs_->generation.fetch_add(1);
        saver_jobs_->requests.clear();
    }
    saver_jobs_->wake.notify_all();
    {
        std::lock_guard lock(jobs_->mutex);
        jobs_->quiet = false;
    }
    jobs_->wake.notify_all(); // Held artwork downloads resume.
    const auto keep_gen = saver_.music_generation;
    saver_ = ScreensaverState{};
    if (keep_gen) saver_.music_generation = keep_gen;
    renderer_.clearScreensaver();
    if (owned_audio) {
        stopGameMusic(false);
        game_music_key_.clear();
        game_music_requested_ = false;
    }
    tickGameMusic();
    POINT cursor{};
    if (GetCursorPos(&cursor) && WindowFromPoint(cursor) == hwnd_) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::screensaverVerdict(Verdict verdict) {
    switch (verdict) {
    case Verdict::pass: return false;
    case Verdict::swallow: return true;
    case Verdict::wake: stopScreensaver(true); noteUserInput(); return true;
    case Verdict::next: case Verdict::previous: screensaverStep(verdict == Verdict::next); return true;
    case Verdict::open: {
        // The live library's copy (a refresh may have replaced it), else the slideshow's snapshot.
        std::optional<Game> game;
        if (const auto& key = saver_.current.key; !key.empty()) {
            const auto it = std::find_if(public_library_.begin(), public_library_.end(), [&](const Game& g) { return gameKey(g) == key; });
            if (it != public_library_.end()) game = *it;
            else if (const auto found = saver_.games.find(key); found != saver_.games.end()) game = found->second.first;
        }
        stopScreensaver(true); noteUserInput();
        if (game) openDetails(*game);
        return true;
    }
    }
    return true;
}

bool Launcher::screensaverCanOpen() const {
    return saver_.active && !saver_.current.key.empty() && saver_.current.shown_at >= 0 &&
           saver_.time - saver_.current.shown_at >= screensaver::fade_seconds && topModal() == Modal::none && !settingsOpen();
}

bool Launcher::screensaverCanStep() const {
    return saver_.active && saver_.playlist.size() > 1 && !saver_.current.key.empty() && saver_.current.shown_at >= 0;
}

screensaver::PadActions Launcher::screensaverPadActions() const {
    screensaver::PadActions actions;
    if (screensaverCanOpen()) actions.open = XINPUT_GAMEPAD_A;
    if (screensaverCanStep()) {
        actions.next = XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_RIGHT;
        actions.previous = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_LEFT;
    }
    return actions;
}

void Launcher::screensaverStep(bool forward) {
    if (!screensaverCanStep()) return;
    auto& s = saver_;
    if (!forward) {
        if (s.history.empty()) return; // Nothing shown before this one.
        const auto key = s.history.back();
        s.history.pop_back();
        screensaverAssign(s.upcoming, key); // Replaces a preloaded game; its late answer is stale by sequence.
        s.stepping_back = true;
    }
    s.skip = true; // updateScreensaver advances as soon as the upcoming image is ready.
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::screensaverInput(UINT message, WPARAM wparam, LPARAM lparam) {
    using screensaver::Button;
    const auto button = [&](Button which) { return screensaverVerdict(saver_gate_.button(which, GetTickCount64(), GetDoubleClickTime())); };
    switch (message) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        using screensaver::Action;
        auto action = Action::none;
        if (message == WM_KEYDOWN) {
            if (wparam == VK_RETURN && screensaverCanOpen()) action = Action::open;
            else if ((wparam == VK_RIGHT || wparam == VK_NEXT) && screensaverCanStep()) action = Action::next;
            else if ((wparam == VK_LEFT || wparam == VK_PRIOR) && screensaverCanStep()) action = Action::previous;
        }
        return screensaverVerdict(saver_gate_.keyDown(static_cast<unsigned>(wparam), (lparam & (1LL << 30)) != 0, action));
    }
    case WM_KEYUP: case WM_SYSKEYUP: return screensaverVerdict(saver_gate_.keyUp(static_cast<unsigned>(wparam)));
    case WM_CHAR: case WM_SYSCHAR: case WM_DEADCHAR: case WM_SYSDEADCHAR: return screensaverVerdict(saver_gate_.character());
    case WM_LBUTTONDOWN: return button(Button::left);
    case WM_LBUTTONDBLCLK: return button(Button::left_double);
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return button(Button::right);
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return button(Button::middle);
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: return button(Button::extra);
    case WM_RBUTTONUP: return screensaverVerdict(saver_gate_.buttonUp(Button::right));
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: return screensaverVerdict(saver_gate_.wheel());
    case WM_MOUSEMOVE: {
        const std::pair position{static_cast<float>(GET_X_LPARAM(lparam)), static_cast<float>(GET_Y_LPARAM(lparam))};
        const auto verdict = saver_gate_.mouseMove(position.first, position.second);
        // Windows also sends WM_MOUSEMOVE without movement; only a real move restarts the idle period.
        if (verdict == Verdict::pass && saver_mouse_ && *saver_mouse_ != position) last_input_ = std::chrono::steady_clock::now();
        saver_mouse_ = position;
        return screensaverVerdict(verdict);
    }
    default: return false;
    }
}

void Launcher::updateScreensaver(std::chrono::steady_clock::time_point now, float dt) {
    const bool watched = windowWatched();
    if (watched && !saver_watched_) last_input_ = now; // Back in front: the idle period starts over.
    saver_watched_ = watched;
    if (!saver_.active) {
        const screensaver::Conditions conditions{settings_.screensaver, watched, anyActiveSession() || pending_launch_ || launchAnimationActive(),
                                                 textEntry() || tour_.open || profiles_.sign_in.open || libraryDialogOpen(), now - last_input_, settings_.screensaver_minutes};
        if (screensaver::shouldStart(conditions)) startScreensaver();
        return;
    }
    // Only while someone can see it: another window in front (a game, Alt+Tab) ends it.
    if (!watched || anyActiveSession()) { stopScreensaver(false); return; }
    saver_.time += dt;
    if (saver_.style == screensaver::Style::visualizer) {
        std::array<float, 20> raw{};
        if (audio_.soundtrackPlaying() || audio_.gameMusicActive()) audio_.activeMusicSpectrum(raw);
        const float rise = std::min(1.0f, dt * 18.0f);
        const float fall = std::min(1.0f, dt * 5.5f);
        for (size_t i = 0; i < saver_.spectrum.size(); ++i) {
            const float target = std::clamp(raw[i], 0.0f, 1.0f);
            const float k = target > saver_.spectrum[i] ? rise : fall;
            saver_.spectrum[i] += (target - saver_.spectrum[i]) * k;
        }
    }
    if (!saver_.scanned) return;
    auto& s = saver_;
    using Slot = Renderer::SlotState;
    const auto state = [&](const ScreensaverItem& item) {
        return item.key.empty() ? Slot::empty : item.loaded ? renderer_.screensaverSlot(item.slot) : Slot::pending;
    };
    const float hold_seconds = s.style == screensaver::Style::visualizer ? screensaver::visualizer_item_seconds : screensaver::item_seconds;
    // A game whose image cannot be read or decoded leaves the rotation.
    const auto drop = [&](ScreensaverItem& item) { s.playlist.remove(item.key); item.clear(); };
    if (s.current.key.empty() && !s.playlist.empty()) screensaverAssign(s.current);
    if (!s.current.key.empty() && s.current.shown_at < 0) {
        const auto current = state(s.current);
        if (current == Slot::ready) {
            s.current.shown_at = s.time;
            if (s.style == screensaver::Style::visualizer) screensaverPlayCachedMusic(s.current.key);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        else if (current == Slot::failed) drop(s.current);
    }
    if (s.current.shown_at < 0) return;
    const float age = s.time - s.current.shown_at;
    // Preload the next game while this one is on screen.
    if (s.upcoming.key.empty() && s.playlist.size() > 1) screensaverAssign(s.upcoming);
    if (!s.upcoming.key.empty()) {
        const auto upcoming = state(s.upcoming);
        if (upcoming == Slot::failed) drop(s.upcoming);
        else if (upcoming == Slot::ready && (age >= hold_seconds || s.skip)) {
            if (!s.stepping_back) {
                s.history.push_back(s.current.key);
                if (s.history.size() > 32) s.history.erase(s.history.begin());
            }
            s.skip = s.stepping_back = false;
            std::swap(s.previous, s.current); // The shown game fades out,
            std::swap(s.current, s.upcoming); // the preloaded one fades in,
            s.upcoming.clear();               // and the slot faded out long ago takes the next.
            s.current.shown_at = s.time;
            InvalidateRect(hwnd_, nullptr, FALSE);
            if (s.style == screensaver::Style::visualizer) screensaverPlayCachedMusic(s.current.key);
        }
    } else if (s.playlist.size() == 1 && age >= hold_seconds) {
        if (s.style != screensaver::Style::visualizer) {
            // A single game: crossfade into itself with a new motion instead of freezing.
            s.previous = s.current;
            s.current.shown_at = s.time;
            s.current.seed = mix(s.current.seed + 1);
        }
    }
}

void Launcher::screensaverPlayCachedMusic(const std::string& key) {
    if (!saver_.active || saver_.style != screensaver::Style::visualizer || key.empty()) return;
    if (audio_.soundtrackHoldsFloor()) return;
    if (saver_.active_music_key == key) return;
    const auto found = saver_.games.find(key);
    if (found == saver_.games.end()) return;
    saver_.active_music_key = key;
    const uint64_t generation = saver_.music_generation->fetch_add(1) + 1;
    const auto cache_key = gameCacheKey(found->second.first);
    const auto music_dir = game_music::musicFolder(userConfigDirectory());
    work_.start([alive = alive_, hwnd = hwnd_, gen = saver_.music_generation, generation, key, cache_key, music_dir,
                 normalize = settings_.game_music_normalize] {
        auto cancelled = [&] { return !alive->load() || gen->load() != generation; };
        if (cancelled()) return;
        const auto file = game_music::findCachedFile(music_dir, game_music::sanitizeCacheKey(cache_key));
        if (file.empty() || cancelled()) return;
        AudioClip clip;
#ifdef _WIN32
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (com && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
            clip = decodeFlac(file, music_pcm_limit, cancelled);
            MFShutdown();
        }
        if (com) CoUninitialize();
#else
        clip = decodeFlac(file, music_pcm_limit, cancelled);
#endif
        if (cancelled() || clip.samples.empty()) return;
        if (normalize) game_music::normalizeLoudness(clip);
        game_music::shapeLoopEnvelope(clip);
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, key, clip = std::move(clip)](Launcher& app) mutable {
            if (!app.saver_.active || app.saver_.style != screensaver::Style::visualizer ||
                app.saver_.music_generation->load() != generation || app.saver_.current.key != key) return;
            app.audio_.setGameMusicLevel(app.settings_.game_music_volume);
            app.audio_.pauseGameMusic(false);
            app.audio_.suppressMusic(true);
            app.audio_.setGameMusic(std::move(clip));
            app.saver_.owned_audio = true;
        };
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::screensaverAssign(ScreensaverItem& item, const std::string& wanted) {
    for (size_t attempt = 0; attempt <= saver_.playlist.size() + 1 && !saver_.playlist.empty(); ++attempt) {
        const auto key = !wanted.empty() && attempt == 0 ? wanted : saver_.playlist.next();
        // After a dropped game a new pass may repeat the one on screen; skip it.
        if (&item == &saver_.upcoming && key == saver_.current.key && saver_.playlist.size() > 1) continue;
        const auto found = saver_.games.find(key);
        if (found == saver_.games.end()) { saver_.playlist.remove(key); continue; }
        const auto image = screensaver::imageFor(saver_.style, found->second.second);
        item.clear();
        item.key = key;
        item.title = found->second.first.name;
        item.poster = false;
        item.hero = image == screensaver::Image::hero;
        item.sequence = ++saver_.next_sequence;
        item.seed = mix(static_cast<uint32_t>(std::hash<std::string>{}(key)) ^ (item.sequence * 0x9E3779B9u));
        {
            std::lock_guard lock(saver_jobs_->mutex);
            saver_jobs_->requests.push_back({item.sequence, found->second.first, fileKind(image)});
        }
        saver_jobs_->wake.notify_one();
        return;
    }
}

void Launcher::onScreensaver(std::unique_ptr<ScreensaverMessage> message) {
    if (!saver_.active || message->generation != saver_jobs_->generation.load()) return;
    if (message->scan) {
        std::vector<std::string> keys;
        for (auto& [game, art] : message->games) {
            auto key = gameKey(game);
            if (saver_.games.emplace(key, std::pair{std::move(game), art}).second) keys.push_back(std::move(key));
        }
        const auto seed = saver_seed_ ? saver_seed_ : mix(static_cast<uint32_t>(GetTickCount64()) | 1u);
        saver_.playlist.reset(std::move(keys), seed, saver_.priority_key);
        saver_.scanned = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    for (auto* item : {&saver_.current, &saver_.upcoming}) {
        if (item->key.empty() || item->loaded || item->sequence != message->sequence) continue;
        if (message->bytes.empty()) { saver_.playlist.remove(item->key); item->clear(); }
        else {
            renderer_.setScreensaverImage(item->slot, std::move(message->bytes), item->hero, message->focus);
            item->loaded = true;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
}

screensaver::View Launcher::screensaverView() const {
    screensaver::View view;
    view.style = saver_.style;
    view.time = saver_.time;
    view.opacity = std::clamp(saver_.time / screensaver::intro_seconds, 0.0f, 1.0f);
    view.empty = saver_.scanned && saver_.playlist.empty() && saver_.current.key.empty();
    view.spectrum = saver_.spectrum;
    view.can_open = screensaverCanOpen();
    view.can_step = screensaverCanStep();
    const auto& current = saver_.current;
    if (current.key.empty() || current.shown_at < 0) return view;
    const auto describe = [&](const ScreensaverItem& item, float alpha) {
        return screensaver::View::Item{item.slot, saver_.time - item.shown_at, alpha, item.seed, item.poster, item.title};
    };
    const float fade = screensaver::fade(saver_.time - current.shown_at);
    view.current = describe(current, fade);
    if (!saver_.previous.key.empty() && saver_.previous.shown_at >= 0 && fade < 1)
        view.previous = describe(saver_.previous, 1 - fade);
    return view;
}
