// Podsumowanie (src/ui/recap_view.hpp, drawn by src/ui/recap_renderer.cpp): a month or a year of play as a short upright
// film, always one press away in the profile. The journal gives the numbers (library/play_recap.hpp); private and hidden
// games count for nothing. It lives over the profile, within its modal: the profile hands it the keys and the pointer.
#include "launcher.hpp"
#include "../library/play_recap.hpp"
#include "../platform/unix_time.hpp"
#include "../platform/film_writer.hpp"
#include "../library/screenshots.hpp"
#include "../platform/diagnostics.hpp"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <mutex>

namespace {
std::wstring dateText(int date, const wchar_t* format) {
    SYSTEMTIME day{};
    day.wYear = static_cast<WORD>(date / 10000); day.wMonth = static_cast<WORD>(date / 100 % 100); day.wDay = static_cast<WORD>(date % 100);
    wchar_t text[64]{};
    if (!GetDateFormatEx(i18n::localeName(), 0, &day, format, text, static_cast<int>(std::size(text)), nullptr)) return {};
    return text;
}
std::wstring capital(std::wstring text) {
    if (!text.empty()) text[0] = static_cast<wchar_t>(std::towupper(text[0]));
    return text;
}
std::wstring hoursOf(uint64_t ms) {
    const auto minutes = ms / 60000, hours = minutes / 60;
    if (!hours) return std::to_wstring(minutes) + L" min";
    return std::to_wstring(hours) + tr(L" godz.") + (minutes % 60 && hours < 100 ? L" " + std::to_wstring(minutes % 60) + L" min" : std::wstring{});
}
std::wstring labelOf(play_recap::Period period) {
    return period.month ? capital(dateText(play_recap::firstDay(period), L"MMMM yyyy")) : std::wstring(tr(L"Cały rok ")) + std::to_wstring(period.year);
}
}

struct Launcher::FilmQueue {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::vector<uint8_t>> frames;
    bool ended = false, cancelled = false, failed = false;
    size_t waiting() { const std::lock_guard lock(mutex); return failed ? 0 : frames.size(); }
};

const Game* Launcher::recapGame(const std::string& key) const {
    const auto found = std::find_if(public_library_.begin(), public_library_.end(), [&](const Game& game) { return gameKey(game) == key; });
    return found == public_library_.end() ? nullptr : &*found;
}

void Launcher::openRecap() {
    if (!profile_.open || recap_.open) return;
    const float alpha = recap_.alpha;
    recap_ = {};
    recap_.open = true; recap_.alpha = alpha;
    recap_shown_.clear();
    for (const auto& game : public_library_)
        if (isGame(game) && game.visibility == GameVisibility::public_game && !locallyHidden(game)) recap_shown_.insert(gameKey(game));
    for (const auto& [key, record] : past_games_) { (void)record; recap_shown_.insert(key); } // Played, no longer here; private ones never get there.
    const int today = play_journal::dateOf(unix_time::now());
    recap_periods_ = play_recap::periods(journal_, today, [&](const std::string& key) { return recap_shown_.contains(key); });
    for (const auto& period : recap_periods_) recap_.choices.push_back(labelOf(period));
    // The last month that has something to tell; in the first week of a new one, the month that has just ended.
    const auto month = std::find_if(recap_periods_.begin(), recap_periods_.end(), [&](const auto& period) {
        return period.month && !(period.year == today / 10000 && period.month == today / 100 % 100 && today % 100 < 7); });
    recap_.choice = month == recap_periods_.end() ? 0 : static_cast<int>(month - recap_periods_.begin());
    buildRecap();
    audio_.drawer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeRecap() {
    if (!recap_.open) return;
    recapFilmStop();
    recap_.open = false;
    if (desktop_mode_ || !settings_.screen_transitions) { recap_ = {}; renderer_.resetRecapImages(0); recap_images_.clear(); }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::buildRecap() {
    using recap_ui::Kind;
    auto& r = recap_;
    r.scenes.clear(); r.time = 0; r.paused = false;
    recap_images_.clear();
    if (r.choice < 0 || r.choice >= static_cast<int>(recap_periods_.size())) { renderer_.resetRecapImages(0); return; }
    const auto period = recap_periods_[static_cast<size_t>(r.choice)];
    const auto recap = play_recap::of(journal_, period, play_journal::dateOf(unix_time::now()), [&](const std::string& key) { return recap_shown_.contains(key); });
    const auto lineOf = [&](size_t index) {
        const auto& [key, ms] = recap.top[index];
        recap_ui::Line line;
        if (const auto* game = recapGame(key)) line.title = game->name;
        else if (const auto name = journal_.names.find(key); name != journal_.names.end()) line.title = name->second;
        line.value = hoursOf(ms);
        line.share = static_cast<float>(static_cast<double>(ms) / static_cast<double>(recap.top.front().second));
        line.poster = recap_images_.size(); recap_images_.push_back({key, true});
        line.cover = recap_images_.size(); recap_images_.push_back({key, false});
        return line;
    };
    int paint = 0;
    const auto add = [&](Kind kind, const wchar_t* card) -> recap_ui::Scene& {
        auto& scene = r.scenes.emplace_back();
        scene.kind = kind;
        if (card) { scene.card = card; scene.paint = paint++; }
        return scene;
    };
    const bool month = period.month != 0;
    {
        auto& scene = add(Kind::opening, nullptr);
        scene.title = month ? capital(dateText(play_recap::firstDay(period), L"MMMM")) : std::wstring(tr(L"Rok"));
        scene.text = std::to_wstring(period.year);
        scene.note = tr(L"Moje granie");
    }
    {
        auto& scene = add(Kind::hours, tr(L"Ile tego było?"));
        scene.number = static_cast<int>(recap.total_ms / 3'600'000);
        scene.text = tr(L"godz. grania");
        scene.note = tr(L"Dni z grą: ") + std::to_wstring(recap.active_days) + L" / " + std::to_wstring(recap.days);
    }
    {
        auto& scene = add(Kind::first, tr(L"Numer jeden."));
        scene.lines.push_back(lineOf(0));
        const auto share = static_cast<int>(std::lround(100.0 * static_cast<double>(recap.top.front().second) / static_cast<double>(recap.total_ms)));
        scene.note = std::to_wstring(share) + tr(L"% całego grania");
    }
    if (recap.top.size() > 1) {
        auto& scene = add(Kind::top, tr(L"Reszta ekipy."));
        scene.title = tr(L"Też było grane");
        for (size_t i = 1; i < recap.top.size() && scene.lines.size() < recap_ui::max_top; ++i)
            if (recap.top[i].second >= 60000) scene.lines.push_back(lineOf(i));
        if (scene.lines.empty()) { r.scenes.pop_back(); --paint; }
    }
    if (recap.active_days > 1) {
        const auto top = std::max_element(recap.bars.begin(), recap.bars.end());
        auto& scene = add(Kind::days, month ? tr(L"Dzień po dniu.") : tr(L"Miesiąc po miesiącu."));
        scene.title = r.choices[static_cast<size_t>(r.choice)];
        scene.best = static_cast<int>(top - recap.bars.begin());
        for (const auto ms : recap.bars) scene.bars.push_back(static_cast<float>(static_cast<double>(ms) / static_cast<double>(std::max<uint64_t>(1, *top))));
        scene.text = tr(L"Rekord: ") + (month ? dateText(recap.best_day, L"d MMMM") : dateText(period.year * 10000 + (scene.best + 1) * 100 + 1, L"MMMM")) + L", " +
                     hoursOf(month ? recap.best_day_ms : *top);
    }
    {
        auto& scene = add(Kind::facts, tr(L"I jeszcze liczby."));
        const auto fact = [&](std::wstring value, const wchar_t* title) { if (scene.lines.size() < 4) scene.lines.push_back({title, std::move(value)}); };
        const int from = play_recap::firstDay(period), to = play_recap::lastDay(period);
        const auto unlocks = std::count_if(history_.unlocks.begin(), history_.unlocks.end(), [&](const auto& unlock) {
            const int date = play_journal::dateOf(unlock.at);
            return date >= from && date <= to && recap_shown_.contains(unlock.game); });
        if (recap.compared && recap.previous_ms >= 3'600'000) {
            const auto change = static_cast<int>(std::lround((static_cast<double>(recap.total_ms) / static_cast<double>(recap.previous_ms) - 1) * 100));
            fact((change > 0 ? L"+" : L"") + std::to_wstring(change) + L"%", month ? tr(L"Wobec poprzedniego miesiąca") : tr(L"Wobec poprzedniego roku"));
        }
        if (recap.longest_run > 1) fact(std::to_wstring(recap.longest_run), tr(L"Dni z rzędu"));
        if (unlocks) fact(std::to_wstring(unlocks), tr(L"Osiągnięcia"));
        if (recap.fresh) fact(std::to_wstring(recap.fresh), tr(L"Nowe gry"));
        if (recap.launches) fact(std::to_wstring(recap.launches), tr(L"Uruchomienia"));
        fact(std::to_wstring(recap.top.size()), tr(L"Zagrane gry"));
    }
    {
        auto& scene = add(Kind::closing, nullptr);
        scene.title = r.choices[static_cast<size_t>(r.choice)];
        scene.text = month ? tr(L"Do zobaczenia za miesiąc.") : tr(L"Do zobaczenia za rok.");
    }
    bindRecapArt();
}

void Launcher::bindRecapArt() {
    renderer_.resetRecapImages(recap_images_.size());
    for (size_t i = 0; i < recap_images_.size(); ++i) {
        const auto& [key, upright] = recap_images_[i];
        const auto* art = art_.find(key);
        if (const auto& picture = art ? upright ? art->poster : art->cover : ImageBytes{}; picture) { renderer_.setRecapImage(i, picture); continue; }
        const auto kind = upright ? CoverMessage::Kind::poster : CoverMessage::Kind::cover;
        if (const auto* game = recapGame(key)) requestArt(*game, kind);
        else if (const auto past = past_games_.find(key); past != past_games_.end()) requestArt(past_games::game(past->second), kind);
    }
}
void Launcher::recapArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image) {
    if (!recap_.open || !image || (kind != CoverMessage::Kind::cover && kind != CoverMessage::Kind::poster)) return;
    for (size_t i = 0; i < recap_images_.size(); ++i)
        if (recap_images_[i].key == key && recap_images_[i].upright == (kind == CoverMessage::Kind::poster)) { renderer_.setRecapImage(i, image); InvalidateRect(hwnd_, nullptr, FALSE); }
}

bool Launcher::tickRecap(float dt) {
    auto& r = recap_;
    if (!r.open && r.alpha <= 0) return false;
    const float target = r.open ? 1.0f : 0.0f;
    bool moving = false;
    if (r.alpha != target) {
        r.alpha = settings_.screen_transitions ? std::clamp(r.alpha + (r.open ? dt : -dt) / 0.28f, 0.0f, 1.0f) : target;
        moving = true;
        if (r.alpha <= 0) { r = {}; renderer_.resetRecapImages(0); recap_images_.clear(); return true; }
    }
    const float whole = recap_ui::total(r.scenes);
    if (r.open && !r.paused && r.time < whole) { r.time = std::min(whole, r.time + dt); moving = true; }
    if (recap_film_ && r.film.empty()) {
        // As many frames as the file keeps up with, a few with each paint.
        moving = true;
        if (recap_film_->waiting() < 4)
            for (int i = 0; i < 2 && recap_film_next_ < recap_film_count_; ++i) r.film.push_back(static_cast<float>(recap_film_next_++) / recap_ui::film_fps);
    }
    return moving;
}

// ---- The film's file ----------------------------------------------------------------------------

// Drawn with the page's own paints, a frame or two at a time, and encoded on a worker: the page goes on.
void Launcher::recapSave() {
    auto& r = recap_;
    if (!r.open || r.scenes.empty() || recap_film_) { navigationBoundary(); return; }
    recap_film_ = std::make_shared<FilmQueue>();
    recap_film_next_ = 0;
    recap_film_count_ = static_cast<int>(std::ceil(recap_ui::total(r.scenes) * recap_ui::film_fps));
    r.saving = 0;
    audio_.context();
    screenshots::GameInfo about;
    about.name = L"launchme " + r.choices[static_cast<size_t>(r.choice)];
    runOnWorker([queue = recap_film_, about, folder = settings_.screenshots_folder]() -> std::optional<screenshots::Entry> {
        const auto root = screenshots::effectiveFolder(folder);
        std::error_code ec;
        std::filesystem::create_directories(root, ec);
        const auto file = root / (L"launchme-film-" + std::to_wstring(GetTickCount64()) + L".mp4");
        std::string trouble;
        const auto finish = [&](bool fine) {
            if (!fine) { const std::lock_guard lock(queue->mutex); queue->failed = true; queue->frames.clear(); }
            return fine;
        };
        auto writer = film_writer::open(file, {static_cast<uint32_t>(recap_ui::canvas_w), static_cast<uint32_t>(recap_ui::canvas_h), recap_ui::film_fps}, trouble);
        bool fine = finish(writer != nullptr);
        while (fine) {
            std::vector<uint8_t> frame;
            {
                std::unique_lock lock(queue->mutex);
                queue->changed.wait(lock, [&] { return queue->cancelled || queue->ended || !queue->frames.empty(); });
                if (queue->cancelled) return std::nullopt; // The writer takes its file away.
                if (queue->frames.empty()) break;
                frame = std::move(queue->frames.front()); queue->frames.pop_front();
            }
            fine = finish(writer->write(frame));
        }
        if (fine) fine = finish(writer->finish());
        if (!fine) { diagnostics::log("warning", "The recap's film was not saved: " + (writer ? writer->trouble() : trouble)); return std::nullopt; }
        writer.reset();
        auto entry = screenshots::adoptClip(folder, about, file, unix_time::now());
        if (!entry) std::filesystem::remove(file, ec);
        return entry;
    }, [queue = recap_film_](Launcher& app, std::optional<std::optional<screenshots::Entry>> done) {
        if (queue->cancelled) return;
        if (app.recap_film_ == queue) { app.recap_film_.reset(); app.recap_.saving = -1; app.recap_.film.clear(); }
        InvalidateRect(app.hwnd_, nullptr, FALSE);
        if (!done || !*done) { app.showNotification(NotificationKind::error, tr(L"Nie udało się zapisać filmu"), L""); return; }
        app.audio_.context();
        app.showNotification(NotificationKind::launch, tr(L"Film zapisany"), (**done).path.filename().wstring(), 0, {NoticeTarget::Action::screenshots, (**done).game_key});
        app.addToGallery(**done);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::recapFilmPainted() {
    auto& r = recap_;
    if (r.film.empty()) return;
    r.film.clear();
    auto frames = renderer_.takeRecapFilm();
    const std::lock_guard lock(recap_film_->mutex);
    if (!frames) { recap_film_->failed = true; recap_film_->ended = true; recap_film_->cancelled = true; }
    else for (auto& frame : *frames) recap_film_->frames.push_back(std::move(frame));
    if (recap_film_next_ >= recap_film_count_) recap_film_->ended = true;
    recap_film_->changed.notify_all();
    r.saving = static_cast<float>(recap_film_next_) / static_cast<float>(std::max(1, recap_film_count_));
    if (frames) return;
    recap_film_.reset(); r.saving = -1;
    showNotification(NotificationKind::error, tr(L"Nie udało się zapisać filmu"), L"");
}

void Launcher::recapFilmStop() {
    if (!recap_film_) return;
    { const std::lock_guard lock(recap_film_->mutex); recap_film_->cancelled = true; }
    recap_film_->changed.notify_all();
    recap_film_.reset();
    recap_.saving = -1; recap_.film.clear();
}

void Launcher::recapStep(int amount) {
    auto& r = recap_;
    if (r.scenes.empty()) { navigationBoundary(); return; }
    const auto now = recap_ui::place(r.scenes, r.time);
    // Back within a scene that has begun: its own beginning, as stories do.
    const int next = static_cast<int>(now.scene) + (amount > 0 ? 1 : now.time > 1.2f ? 0 : -1);
    if (next >= static_cast<int>(r.scenes.size())) { navigationBoundary(); return; }
    r.time = recap_ui::starts(r.scenes, static_cast<size_t>(std::max(0, next)));
    r.paused = false;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::recapChoose(int choice) {
    auto& r = recap_;
    if (recap_film_) { navigationBoundary(); return; } // The film being written is of this one.
    if (choice < 0 || choice >= static_cast<int>(r.choices.size()) || choice == r.choice) { navigationBoundary(); return; }
    r.choice = choice;
    buildRecap();
    audio_.drawer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::recapPause() {
    auto& r = recap_;
    if (r.time >= recap_ui::total(r.scenes)) { r.time = 0; r.paused = false; } // Seen to the end: from the beginning.
    else r.paused = !r.paused;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::recapKey(WPARAM key, bool repeated) {
    if (key == VK_ESCAPE || key == VK_BACK) { if (!repeated) closeRecap(); }
    else if (key == VK_RETURN || key == VK_SPACE) { if (!repeated) recapPause(); }
    else if (key == 'F') { if (!repeated) recapSave(); }
    else if (key == VK_LEFT || key == 'A') recapStep(-1);
    else if (key == VK_RIGHT || key == 'D') recapStep(1);
    else if (key == VK_UP || key == 'W' || key == VK_PRIOR) recapChoose(recap_.choice - 1);
    else if (key == VK_DOWN || key == 'S' || key == VK_NEXT) recapChoose(recap_.choice + 1);
}

// `x`, `y` in the window's own viewport, not in a docked page's.
void Launcher::recapClick(float x, float y) {
    const auto view = renderer_.viewport();
    const recap_ui::Layout layout{view.width, view.height};
    if (layout.close().contains(x, y)) { closeRecap(); return; }
    if (layout.sides()) {
        const int count = static_cast<int>(recap_.choices.size()), first = layout.first(recap_.choice, count);
        for (int row = 0; row < static_cast<int>(recap_ui::Layout::choices_shown) && first + row < count; ++row)
            if (layout.choice(row).contains(x, y)) { if (first + row != recap_.choice) recapChoose(first + row); return; }
    }
    if (layout.sides() && layout.button(0).contains(x, y)) { recapSave(); return; }
    const auto stage = layout.stage();
    if (!stage.contains(x, y) || recap_.scenes.empty()) return;
    // As stories: its left third back, its right one on, the middle stops it.
    const float at = (x - stage.left) / (stage.right - stage.left);
    if (at < 0.33f) recapStep(-1); else if (at > 0.67f) recapStep(1); else recapPause();
}
