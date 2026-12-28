#include "launcher.hpp"
#include "../artwork/bulk_covers.hpp"

void Launcher::openBulkCovers(std::vector<Game> games, bool start) {
    if (!profileMay(profiles::Action::settings)) return;
    if (bulk_control_ && !bulk_ui_.progress.terminal()) { bulk_ui_.open = true; return; }
    bulk_ui_ = {}; bulk_ui_.open = true;
    bulk_control_ = std::make_shared<bulk_covers::Control>();
    if (start) { bulk_ui_.started = true; bulk_control_->start = true; }
    if (games.empty()) std::copy_if(public_library_.begin(), public_library_.end(), std::back_inserter(games), [](const Game& game) { return !appEntry(game); });
    bulk_games_ = std::move(games);
    const auto generation = ++bulk_generation_;
    const auto control = bulk_control_; const auto alive = alive_; const auto hwnd = hwnd_; const auto jobs = jobs_;
    { std::lock_guard lock(jobs->mutex); jobs->bulk = true; }
    jobs->wake.notify_all();
    const auto ops = bulk_ops_ ? *bulk_ops_ : bulk_covers::operations(coverCacheDirectory(), findSteamRoot(), settings_.emulation_rom_art);
    work_.start([games = bulk_games_, generation, control, alive, hwnd, jobs, ops] {
        bulk_covers::run(games, *control, ops, [&](const bulk_covers::Progress& progress) {
            if (progress.terminal()) {
                { std::lock_guard lock(jobs->mutex); jobs->bulk = false; }
                jobs->wake.notify_all();
            }
            if (!alive->load()) { control->cancel = true; return; }
            auto message = std::make_unique<BulkCoversMessage>(); message->generation = generation; message->progress = progress;
            if (PostMessageW(hwnd, bulk_covers_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
            else control->cancel = true;
        });
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::onBulkCovers(std::unique_ptr<BulkCoversMessage> message) {
    if (message->generation != bulk_generation_) return;
    bulk_ui_.progress = std::move(message->progress);
    if (bulk_ui_.progress.terminal()) {
        bulk_ui_.cancelling = false;
        bulk_ui_.focus = 0;
        for (const auto& game : bulk_games_) for (const auto kind : {CoverMessage::Kind::cover, CoverMessage::Kind::poster, CoverMessage::Kind::landscape})
            invalidateArtwork(game, kind);
        bulk_games_.clear(); requestVisibleArt();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::bulkCoversKey(WPARAM key, bool repeated) {
    if (!bulk_ui_.open) return;
    if (key == VK_ESCAPE || key == VK_BACK) { bulkCoversClose(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    if (key == VK_LEFT || key == VK_UP) bulk_ui_.focus = 0;
    if (key == VK_RIGHT || key == VK_DOWN || key == VK_TAB) bulk_ui_.focus = (bulk_ui_.focus + 1) % bulk_ui_.buttons();
    if ((key == VK_RETURN || key == VK_SPACE) && !repeated) {
        if (bulk_ui_.focus == 1 || bulk_ui_.progress.terminal()) { bulkCoversClose(); return; }
        if (bulk_ui_.progress.phase == bulk_covers::Phase::scanning || bulk_ui_.cancelling || !bulk_control_) return;
        if (!bulk_ui_.started) { bulk_ui_.started = true; bulk_control_->start = true; }
        else { bulk_ui_.paused = !bulk_ui_.paused; bulk_control_->pause = bulk_ui_.paused; }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::bulkCoversClose() {
    if (!bulk_ui_.progress.terminal() && bulk_control_) {
        bulk_control_->cancel = true; bulk_ui_.cancelling = true;
    } else bulk_ui_.open = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A single game's three cover formats, with no modal and no replacement of existing art.
void Launcher::searchGameCovers(const Game& game) {
    if (!isGame(game) || !profileMay(profiles::Action::game_properties)) return;
#ifdef LAUNCHME_UI_TEST
    if (!bulk_ops_) return;
#endif
    const auto key = gameKey(game);
    if (key.empty() || !cover_searches_.insert(key).second) return;
    const auto ops = bulk_ops_ ? *bulk_ops_ : bulk_covers::operations(coverCacheDirectory(), findSteamRoot(), settings_.emulation_rom_art);
    if (showNotification(NotificationKind::launch, tr(L"Szukam okładek…"), game.name))
        notifications_.back().age = notificationLifetime(notifications_.back()) - 1.15f;
    struct Result { int saved = 0, existing = 0, failed = 0; };
    runOnWorker([game, ops, alive = alive_] {
        Result result;
        for (auto kind : bulk_covers::kinds) {
            if (!alive->load()) break;
            if (ops.exists(game, kind)) { ++result.existing; continue; }
            const auto outcome = ops.fetch(game, kind).result;
            if (outcome == bulk_covers::Result::saved) ++result.saved;
            else if (outcome != bulk_covers::Result::missing) ++result.failed;
        }
        return result;
    }, [game, key](Launcher& app, std::optional<Result> result) {
        app.cover_searches_.erase(key);
        if (result && result->saved) {
            for (auto kind : {CoverMessage::Kind::cover, CoverMessage::Kind::poster, CoverMessage::Kind::landscape})
                app.invalidateArtwork(game, kind);
            app.requestVisibleArt();
        }
        const bool error = !result || (result->failed && !result->saved);
        const auto title = error ? std::wstring(tr(L"Nie udało się pobrać okładek")) :
            result->saved ? std::wstring(tr(L"Pobrano okładki")) + L" · " + std::to_wstring(result->saved) :
            std::wstring(result->existing == 3 ? tr(L"Wszystkie okładki są dostępne") : tr(L"Nie znaleziono nowych okładek"));
        app.showNotification(error ? NotificationKind::error : NotificationKind::launch, title, game.name);
    });
}
