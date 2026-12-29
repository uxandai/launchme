// Interfejs → Tapeta: a picture or a looping video behind the screens that had a plain or black
// backdrop (snitch, Settings and the menu screens, "Zmień grafikę", home tiles without a picture
// such as XMB's categories). Chosen online in the wallpaper picker (artwork_browser.cpp in its
// wallpaper mode, sources in src/artwork/wallpaper_sources.hpp) or from disk; without one the
// launcher's own animated backdrop (orbiting lights) stays where it was. A video plays muted and
// only while the launcher is in front; the picker plays the focused animated one's preview.
#include "launcher.hpp"
#include "../platform/file_io.hpp"

#include <algorithm>

namespace {
// What a wallpaper video is decoded to (enough for a backdrop that is mostly dimmed or blurred).
constexpr uint32_t wallpaper_video_width = 1600;
}

AppSettings::ShowcaseGround Launcher::showcaseGround() const {
    using Ground = AppSettings::ShowcaseGround;
    return settings_.showcase_ground == Ground::game && settings_.hide_home_game_background ? Ground::wallpaper : settings_.showcase_ground;
}

bool Launcher::hideGameBackground() const {
    if (desktop_mode_) return false;
    if (screen_ == ScreenMode::library) return settings_.hide_home_game_background;
    if (screen_ == ScreenMode::details || psfiveDetailsShown()) return settings_.hide_details_game_background;
    if (showcaseActive()) return showcaseGround() != AppSettings::ShowcaseGround::game;
    return settings_.hide_home_game_background && (screen_ == ScreenMode::shelves || screen_ == ScreenMode::platform_games) &&
           !cards_.empty() && isGame(cards_[std::min(selected_, cards_.size() - 1)].game);
}

std::wstring Launcher::wallpaperLabel() const {
    switch (settings_.wallpaper) {
    case AppSettings::WallpaperKind::picture: return tr(L"Zdjęcie");
    case AppSettings::WallpaperKind::video: return tr(L"Animowana");
    default: return tr(L"Brak");
    }
}

std::wstring Launcher::wallpaperDescription() const {
    return tr(L"Zdjęcia i animowane tła z sieci albo z dysku, z podglądem przed wyborem.");
}

// The wallpaper from the settings, shown again: a picture to the renderer, a video to the player.
void Launcher::applyWallpaper() {
    renderer_.setWallpaperPlaces(settings_.wallpaper_menus, settings_.wallpaper_artwork, settings_.wallpaper_tiles);
    if (settings_.wallpaper == AppSettings::WallpaperKind::picture && file_io::isFile(settings_.wallpaper_file)) {
        stopWallpaperVideo();
        auto bytes = file_io::readBytes(settings_.wallpaper_file, 40 * 1024 * 1024);
        renderer_.setWallpaperImage(bytes.empty() ? ImageBytes{} : shareImage(std::move(bytes)));
        return;
    }
    renderer_.setWallpaperImage({});
    if (settings_.wallpaper == AppSettings::WallpaperKind::video && file_io::isFile(settings_.wallpaper_file)) {
        if (wallpaper_background_.playing != settings_.wallpaper_file) stopWallpaperVideo(); // Opened by tickWallpaper while watched.
        return;
    }
    stopWallpaperVideo();
}

void Launcher::stopWallpaperVideo(bool preview) {
    auto& video = preview ? wallpaper_tile_ : wallpaper_background_;
    if (video.player.active()) video.player.stop();
    video.playing.clear();
    renderer_.clearWallpaperVideo(preview);
}

void Launcher::showWallpaperPreview(const std::filesystem::path& file, double volume, uint32_t asset_id) {
    if (file.empty()) return;
    wallpaper_preview_ = file;
    wallpaper_preview_active_id_ = asset_id;
    wallpaper_preview_volume_ = std::clamp(volume, 0.0, 1.0);
    if (wallpaper_preview_volume_ > 0.0) audio_.duckMusic(true);
    stopWallpaperVideo(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::stopWallpaperPreview() {
    wallpaper_preview_id_ = 0;
    wallpaper_preview_active_id_ = 0;
    const bool had_sound = wallpaper_preview_volume_ > 0.0;
    wallpaper_preview_volume_ = 0.0;
    if (had_sound) audio_.duckMusic(video_player_.active() && settings_.video_volume > 0);
    if (wallpaper_preview_.empty()) return;
    wallpaper_preview_.clear();
    stopWallpaperVideo(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The applied wallpaper and the gallery preview have independent players and textures.
// Keep the wallpaper frame in place while the smaller, focused tile plays.
void Launcher::tickWallpaper(bool& needs_paint) {
    if (artworkOpen() && artwork_state_.videoWallpapers() && !profiles_.sign_in.open) syncArtworkPreview();
    const bool background = settings_.wallpaper == AppSettings::WallpaperKind::video && !settings_.wallpaper_file.empty();
    const bool seen = (background || !wallpaper_preview_.empty()) && windowWatched() && !IsIconic(hwnd_) &&
                      !background_mode_ && !screensaverActive();
    const auto tick = [&](WallpaperPlayback& video, const std::filesystem::path& wanted, bool preview) {
        auto& player = video.player;
        if (!seen || wanted.empty() || (!preview && !background)) {
            if (player.active()) stopWallpaperVideo(preview);
            return;
        }
        void* device = renderer_.videoDevice();
        if (video.playing == wanted && player.active() &&
            (video.device != device || (device && video.generation != renderer_.deviceGeneration()))) stopWallpaperVideo(preview);
        if (video.playing != wanted) {
            if (video.failed == wanted) return;
            stopWallpaperVideo(preview);
            if (!player.open(wanted, preview ? wallpaper_preview_volume_ : 0.0, device)) { video.failed = wanted; return; }
            video.playing = wanted;
            video.device = device;
            video.generation = renderer_.deviceGeneration();
        }
        if (player.failed()) { video.failed = wanted; stopWallpaperVideo(preview); return; }
        const bool still = !preview && renderer_.hasWallpaperVideo() &&
                           (!wallpaper_preview_.empty() || settingsOpen() || !renderer_.wallpaperVisible());
        player.setPaused(still);
        if (still) return;
        const auto limit = preview && !profiles_.sign_in.open ? 640u :
            !preview && (artworkOpen() || glanceOpen()) ? 960u : wallpaper_video_width; // "Kto gra?" fills the screen with it.
        uint32_t width = 0, height = 0;
        if (player.device()) {
            const auto slot = preview ? Renderer::VideoSlot::preview : Renderer::VideoSlot::wallpaper;
            if (player.nextFrame(width, height, limit))
                if (void* texture = renderer_.videoTexture(width, height, slot);
                    texture && player.transfer(texture, width, height)) {
                    renderer_.showVideoTexture(slot);
                    needs_paint = true;
                }
        } else if (player.frame(wallpaper_frame_, width, height, limit)) {
            renderer_.setWallpaperFrame(wallpaper_frame_.data(), width, height, preview);
            needs_paint = true;
        }
    };
    tick(wallpaper_background_, settings_.wallpaper_file, false);
    tick(wallpaper_tile_, wallpaper_preview_, true);
}
