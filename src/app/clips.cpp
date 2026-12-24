// Clips: the last 30 seconds of the game in play (platform/clip_recorder.hpp), saved from the widgets or by holding the
// screenshot's shortcut. Off until asked for in Settings → Zrzuty ekranu.
#include "launcher.hpp"
#include "../platform/unix_time.hpp"

namespace {
constexpr uint64_t hold_ms = 700;       // The screenshot's shortcut held this long saves a clip.
constexpr uint64_t gone_ms = 10'000;    // Between two windows of a game, as after its splash screen.
}

// Whether this computer can: asked once, on a worker.
void Launcher::askClipSupport() {
    if (clips_.asked) return;
    clips_.asked = true;
    runOnWorker([ask = clips_.support_fn] { return ask(); }, [](Launcher& app, std::optional<clip_recorder::Support> found) {
        app.clips_.support = found.value_or(clip_recorder::Support::not_offered);
        app.clips_.next = 0;
        if (app.settingsOpen()) app.buildSettingsRows();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
}

bool Launcher::clipReady() const {
    return clips_.recorder && clips_.recorder->state() == clip_recorder::State::recording && profileAllows(profiles::Action::screenshots);
}

void Launcher::stopClips() {
    clips_.key.clear();
    clips_.target = {};
    if (!clips_.recorder) return;
    // It waits for its thread or program; one being saved ends after that.
    runOnWorker([ending = std::move(clips_.recorder)]() mutable { ending.reset(); return true; }, [](Launcher&, std::optional<bool>) {});
    clips_.recorder.reset();
    invalidateGameOverlay();
}

void Launcher::tickClips() {
    const uint64_t now = GetTickCount64();
    if (clips_.held && now - clips_.held >= hold_ms) { clips_.held = 0; saveClip(); }
    else if (clips_.held && clips_.held_key && !(GetAsyncKeyState(static_cast<int>(clips_.held_key)) & 0x8000)) { clips_.held = 0; captureScreenshot(false); }
    if (now < clips_.next) return;
    clips_.next = now + 500;
    if (!settings_.clips || !profileAllows(profiles::Action::screenshots)) { stopClips(); return; }
    askClipSupport();
    if (clips_.support != clip_recorder::Support::ready) return;
    const auto snapshot = overlay_backend_.read ? overlay_backend_.read() : overlay_monitor_.snapshot();
    if (!snapshot.target) {
        if (!clips_.key.empty() && now - clips_.seen >= gone_ms) stopClips();
        return;
    }
    clips_.seen = now;
    clip_recorder::Target target;
#ifdef _WIN32
    target.window = snapshot.target->window;
#endif
    if (clips_.key != snapshot.target->key || !(clips_.target == target)) {
        stopClips();
        clips_.key = snapshot.target->key;
        clips_.target = target;
        clips_.told = false;
        clips_.recorder = clips_.start_fn(target);
    }
    const auto state = clips_.recorder ? clips_.recorder->state() : clip_recorder::State::failed;
    if (state == clip_recorder::State::failed && !clips_.told) { // Once a game: the next one is tried again.
        clips_.told = true;
        diagnostics::log("warning", "The game is not recorded: " + (clips_.recorder ? clips_.recorder->trouble() : std::string("no recorder")));
        showNotification(NotificationKind::error, tr(L"Nie udało się nagrywać gry"), tr(L"Klipy z tej gry nie będą zapisywane."));
    }
    if (state != clips_.state) { clips_.state = state; invalidateGameOverlay(); }
}

// The shortcut was pressed: a screenshot, unless a clip is there to be saved by holding it. True: it waits.
bool Launcher::shotOrClip(uint32_t key) {
    if (!clipReady()) return false;
    clips_.held = GetTickCount64();
    clips_.held_key = key;
    return true;
}
// The pad's is let go of.
void Launcher::shotLetGo() {
    if (!clips_.held || clips_.held_key) return;
    clips_.held = 0;
    captureScreenshot(false);
}

void Launcher::saveClip() {
    if (!clipReady() || clips_.saving) { navigationBoundary(); return; }
    clips_.saving = true;
    audio_.context();
    invalidateGameOverlay();
    const auto game = shotGame(clips_.key);
    const auto folder = settings_.screenshots_folder;
    runOnWorker([recorder = clips_.recorder, game, folder]() -> std::optional<screenshots::Entry> {
        const auto made = recorder->save(screenshots::effectiveFolder(folder));
        if (!made) { diagnostics::log("warning", "The clip was not saved: " + recorder->trouble()); return std::nullopt; }
        auto entry = screenshots::adoptClip(folder, game, *made, unix_time::now());
        if (!entry) { std::error_code ec; std::filesystem::remove(*made, ec); }
        return entry;
    }, [](Launcher& app, std::optional<std::optional<screenshots::Entry>> done) {
        app.clips_.saving = false;
        app.invalidateGameOverlay();
        if (!done || !*done) { app.showNotification(NotificationKind::error, tr(L"Nie udało się zapisać klipu"), L""); return; }
        const auto& saved = **done;
        app.audio_.context();
        app.showNotification(NotificationKind::launch, tr(L"Zapisano klip"), saved.game_name, 0, {NoticeTarget::Action::screenshots, saved.game_key});
        app.addToGallery(saved);
    });
}
