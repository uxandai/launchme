// Interfejs → Start → Wideo startowe: full-screen startup animation in Tryb TV, chosen from
// SteamDeckRepo (src/artwork/boot_video_sources.hpp) or from disk, with optional randomization
// across <config>\boot_videos (SDH-AnimationChanger style). Any pad button, key or click skips it.
#include "launcher.hpp"
#include "../artwork/boot_video_sources.hpp"
#include "../platform/file_io.hpp"
#include "../ui/boot_logo.hpp"

#include <algorithm>
#include <random>

namespace {
constexpr uint32_t boot_video_max_width = 1920;
constexpr float boot_video_fade_seconds = 0.26f;

double bootPlaybackVolume(const AppSettings& settings) {
    const int idx = std::clamp(settings.video_volume, 0, static_cast<int>(settings_ui::video_volume_levels.size()) - 1);
    return idx > 0 ? settings_ui::video_volume_levels[static_cast<size_t>(idx)] : 0.5;
}
} // namespace

double Launcher::bootVideoVolume() const { return bootPlaybackVolume(settings_); }

bool Launcher::hasStoredBootVideos() const {
    return file_io::isFile(settings_.boot_video_file) ||
           !boot_video_sources::storedVideos(userConfigDirectory() / L"boot_videos").empty();
}

std::wstring Launcher::bootVideoLabel(bool compact) const {
    if (settings_.boot_video_random && hasStoredBootVideos()) return tr(L"Losowe");
    if (!settings_.boot_video_file.empty() && file_io::isFile(settings_.boot_video_file)) {
        auto label = settings_.boot_video_title.empty() ? settings_.boot_video_file.stem().wstring() : settings_.boot_video_title;
        if (compact && label.size() > 18) label = label.substr(0, 17) + L"…";
        return label;
    }
    return tr(L"Brak");
}

std::wstring Launcher::bootVideoDescription() const {
    return tr(L"Animacja z dźwiękiem przy starcie trybu TV. Pominiesz ją dowolnym przyciskiem.");
}

void Launcher::openBootVideoBrowser() {
    if (pending_launch_ || desktop_mode_) return;
    artwork_return_ = screen_;
    artwork_return_selected_ = selected_;
    artwork_return_scroll_ = grid_scroll_;
    artwork_state_ = {};
    artwork_pages_.clear();
    artwork_page_key_.clear();
    artwork_state_.boot_video = true;
    artwork_state_.game.name = tr(L"Wideo startowe");
    artwork_state_.category = 0;
    artwork_state_.choices = artworkChoices(artwork_state_);
    artwork_state_.provider = artwork_state_.choices.front();
    artwork_state_.gallery = true;
    wallpaper_preview_id_ = 0;
    dismissMenu();
    screen_ = ScreenMode::artwork;
    loadArtworkPage();
    audio_.context();
}

void Launcher::pickLocalBootVideo() {
    auto& state = artwork_state_;
    state.local_focus = true;
    state.gallery = state.search_focus = false;
    const auto apply = [this](const std::filesystem::path& picked) {
        auto& browser = artwork_state_;
        if (!artworkOpen() || !browser.boot_video || browser.applying || picked.empty()) return;
        browser.applying = true;
        browser.status = tr(L"Wczytywanie wideo…");
        ArtworkBrowserJob job;
        job.type = ArtworkBrowserMessage::Type::local;
        job.boot_video = true;
        job.query = picked.wstring();
        {
            std::lock_guard lock(artwork_jobs_->mutex);
            job.generation = artwork_jobs_->generation.load();
            artwork_jobs_->jobs.push_front(std::move(job));
        }
        artwork_jobs_->wake.notify_one();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    if (pick_image_) {
        const auto picked = pick_image_(hwnd_);
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        apply(picked);
        return;
    }
    file_browser::Request request;
    request.title = tr(L"Wybierz wideo startowe");
    request.extensions = {L".webm", L".mp4", L".m4v", L".mkv", L".mov", L".wmv"};
    openFileBrowser(std::move(request), apply);
}

void Launcher::clearBootVideo() {
    settings_.boot_video_file.clear();
    settings_.boot_video_id = 0;
    settings_.boot_video_title.clear();
    settings_.boot_video_random = false;
    settingsChanged();
    audio_.context();
}

std::filesystem::path Launcher::chooseBootVideoFile() const {
    if (settings_.boot_video_random) {
        const auto all = boot_video_sources::storedVideos(userConfigDirectory() / L"boot_videos");
        if (!all.empty()) {
            std::random_device rd;
            std::uniform_int_distribution<size_t> pick(0, all.size() - 1);
            return all[pick(rd)].file;
        }
    }
    if (!settings_.boot_video_file.empty() && file_io::isFile(settings_.boot_video_file))
        return settings_.boot_video_file;
    return {};
}

// The boxes' and consoles' shaders take most of a second to make: on a worker while the start is shown, not in the first frame that has one.
void Launcher::prepareSolids() {
#ifdef _WIN32
    if (!work_.start([ready = solids_ready_] { (void)Box3D::compiled(); (void)Console3D::compiled(); ready->store(true); }, [ready = solids_ready_](auto&&...) { ready->store(true); })) solids_ready_->store(true);
#else
    solids_ready_->store(true);
#endif
}

// Gablota behind the logo is still without what stands in it.
bool Launcher::showcaseDue() const {
    if (!showcaseActive() || cards_.empty()) return false;
    const auto console = showcaseConsole();
    return !solids_ready_->load() || (!console.empty() && !console_pack_.models.contains(std::string(console)));
}

void Launcher::prepareBootVideo() {
#ifdef LAUNCHME_UI_TEST
    return;
#else
    prepareSolids();
    if (desktop_mode_) return;
    if (settings_.boot_logo) { startBootLogo(); return; }
    const auto chosen = chooseBootVideoFile();
    if (chosen.empty()) return;
    boot_video_pending_ = chosen;
    boot_video_from_preview_ = false;
    boot_video_alpha_ = 1.0f;
#endif
}

void Launcher::previewBootVideo() {
    const auto chosen = chooseBootVideoFile();
    if (chosen.empty()) return;
    if (boot_video_player_.active()) boot_video_player_.stop();
    renderer_.clearBootVideo();
    audio_.duckMusic(true);
    if (!boot_video_player_.open(chosen, bootVideoVolume(), renderer_.videoDevice(), false)) {
        audio_.duckMusic(video_player_.active() && settings_.video_volume > 0);
        return;
    }
    boot_video_pending_.clear();
    boot_video_playing_ = true;
    boot_video_from_preview_ = true;
    boot_video_alpha_ = 1.0f;
    boot_video_started_ = std::chrono::steady_clock::now();
    last_input_ = boot_video_started_;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::cancelBootVideo() {
    if (boot_logo_seconds_ >= 0) { boot_logo_seconds_ = -1; if (!boot_logo_preview_) audio_.skipBoot(); }
    if (!bootVideoActive() && boot_video_alpha_ <= 0.0f) return;
    const bool preview = boot_video_from_preview_;
    boot_video_pending_.clear();
    boot_video_playing_ = false;
    boot_video_from_preview_ = false;
    boot_video_alpha_ = 0.0f;
    if (boot_video_player_.active()) boot_video_player_.stop();
    renderer_.clearBootVideo();
    if (preview) audio_.duckMusic(video_player_.active() && settings_.video_volume > 0);
    else audio_.skipBoot();
}

// The logo instead of a video: its clock starts with the first frame that is seen.
void Launcher::startBootLogo(bool preview) {
    if (desktop_mode_ || closing_) return;
    cancelBootVideo();
    boot_logo_seconds_ = boot_logo_held_ = 0;
    boot_logo_preview_ = preview;
    boot_logo_running_ = boot_logo_opened_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::tickBootLogo() {
    if (boot_logo_seconds_ < 0) return;
    if (closing_ || desktop_mode_ || IsIconic(hwnd_)) { cancelBootVideo(); return; }
    const auto now = std::chrono::steady_clock::now();
    if (!boot_logo_running_) {
        if (!IsWindowVisible(hwnd_)) return;
        boot_logo_running_ = true;
        boot_logo_frame_ = now;
        if (boot_logo_preview_ || settings_.boot_file.empty()) audio_.jingle(jingles::Tune::logo); // The player's own start sound plays instead.
    }
    last_input_ = now;
    // A frame that took long (the library is being read meanwhile) slows it down, never cuts a piece out.
    const float passed = std::clamp(std::chrono::duration<float>(now - boot_logo_frame_).count(), 0.0f, boot_logo::longest_frame);
    boot_logo_frame_ = now;
    boot_logo_seconds_ += passed;
    // It goes once the home screen behind has its first cover; one that takes too long is not waited for.
    if (!boot_logo_opened_ && !boot_logo_preview_ && profiles_.sign_in.alpha <= 0.003f && boot_logo_seconds_ >= boot_logo::leaves && boot_logo_held_ < boot_logo::longest_hold &&
        (cards_.empty() || showcaseDue() || (isGame(cards_[std::min(selected_, cards_.size() - 1)].game) && !renderer_.hasCover(selected_)))) {
        boot_logo_held_ += passed;
        boot_logo_seconds_ = boot_logo::leaves;
        return;
    }
    if (boot_logo_seconds_ >= boot_logo::opens && !boot_logo_opened_) { // All black: the home screen comes out of it, its tiles at once.
        boot_logo_opened_ = true;
        if (!boot_logo_preview_) {
            if (settings_.boot_file.empty()) audio_.skipBoot();
            arrived_ = 0.0f;
            entrance_lead_ = false;
            if (settings_.home_layout == AppSettings::HomeLayout::psfive) psfive_intro_ = true;
        }
    }
    if (boot_logo_seconds_ >= boot_logo::total) boot_logo_seconds_ = -1;
}

void Launcher::dismissBootVideo() {
    if (!bootVideoActive()) return;
    if (boot_logo_seconds_ >= 0) { // Straight to its end.
        if (boot_logo_running_ && boot_logo_seconds_ > 0.12f && !boot_logo_opened_) {
            boot_logo_seconds_ = std::max(boot_logo_seconds_, boot_logo::leaves);
            boot_logo_held_ = boot_logo::longest_hold;
        }
        return;
    }
    if (boot_video_playing_ && std::chrono::steady_clock::now() - boot_video_started_ < std::chrono::milliseconds(120)) return;
    finishBootVideo();
}

void Launcher::finishBootVideo() {
    const bool was_active = bootVideoActive();
    const bool preview = boot_video_from_preview_;
    boot_video_pending_.clear();
    boot_video_playing_ = false;
    boot_video_from_preview_ = false;
    if (boot_video_player_.active()) boot_video_player_.stop();
    if (!was_active) return;
    last_input_ = std::chrono::steady_clock::now();
    if (preview) {
        audio_.duckMusic(video_player_.active() && settings_.video_volume > 0);
    } else {
        audio_.skipBoot();
        arrived_ = 0.0f;
        entrance_lead_ = true;
        if (settings_.home_layout == AppSettings::HomeLayout::psfive) psfive_intro_ = true;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::tickBootVideo(float dt, bool& needs_paint) {
    if (boot_logo_seconds_ >= 0) { tickBootLogo(); needs_paint = true; return; }
    if (!boot_video_pending_.empty()) {
        if (closing_ || desktop_mode_ || IsIconic(hwnd_)) {
            cancelBootVideo();
            return;
        }
        if (!IsWindowVisible(hwnd_)) return;
        const auto file = std::move(boot_video_pending_);
        boot_video_pending_.clear();
        if (!boot_video_player_.open(file, bootVideoVolume(), renderer_.videoDevice(), false)) {
            boot_video_alpha_ = 0.0f;
            audio_.skipBoot();
            needs_paint = true;
            return;
        }
        boot_video_playing_ = true;
        boot_video_started_ = std::chrono::steady_clock::now();
        last_input_ = boot_video_started_;
    }

    if (boot_video_playing_) {
        // On the window's GPU (as the game videos) when it was opened there; its device gone, it ends.
        void* device = boot_video_player_.device();
        if (closing_ || IsIconic(hwnd_) || boot_video_player_.failed() || boot_video_player_.ended() ||
            (device && device != renderer_.videoDevice()) ||
            std::chrono::steady_clock::now() - boot_video_started_ > std::chrono::seconds(45)) {
            finishBootVideo();
            needs_paint = true;
        } else {
            uint32_t width = 0, height = 0;
            if (device) {
                if (boot_video_player_.nextFrame(width, height, boot_video_max_width))
                    if (void* texture = renderer_.videoTexture(width, height, Renderer::VideoSlot::boot);
                        texture && boot_video_player_.transfer(texture, width, height))
                        renderer_.showVideoTexture(Renderer::VideoSlot::boot);
            } else if (boot_video_player_.frame(boot_video_frame_, width, height, boot_video_max_width))
                renderer_.setBootVideoFrame(boot_video_frame_.data(), width, height);
            needs_paint = true;
            return;
        }
    }

    if (boot_video_alpha_ > 0.0f) {
        boot_video_alpha_ = std::max(0.0f, boot_video_alpha_ - std::min(dt, boot_logo::longest_frame) / boot_video_fade_seconds);
        if (boot_video_alpha_ <= 0.001f) {
            boot_video_alpha_ = 0.0f;
            renderer_.clearBootVideo();
        }
        needs_paint = true;
    }
}
