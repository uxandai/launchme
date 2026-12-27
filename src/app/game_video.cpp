// Game videos: a game focused for a while (AppSettings::video_delay) plays its video behind the
// shelf in place of its background, with the music ducked: emulated games their ES-DE video, else
// ScreenScraper's; Steam games (steam_trailers) their store trailer, PC games from other stores
// the Steam trailer of the same game (steam_app_match.hpp), and Switch / Switch 2 games their
// nintendo.com trailer before ScreenScraper and Steam. Moving on, a menu, a launch,
// the screensaver or losing the foreground stops it at once.
#include "launcher.hpp"
#include "../artwork/esde_art.hpp"
#include "../artwork/screenscraper_art.hpp"
#include "../library/emulation_scan.hpp"
#include "../net/http.hpp"
#include "../store/nintendo_trailer.hpp"
#include "../store/steam_trailer.hpp"
#include "../store/steam_app_match.hpp"
#include "../artwork/cover_cache.hpp"
#include "../platform/video_manifest.hpp"
#include "../platform/dir_walk.hpp"

#include <algorithm>

const Game* Launcher::videoCandidate() const {
    if ((!settings_.game_videos && !settings_.steam_trailers) || !runtime_started_ || pending_launch_ || launchAnimationActive() ||
        screensaverActive() || gameOverlayOpen()) return nullptr;
    // Never under Ustawienia (Tryb TV and the desktop sheet) or a dialog over the library.
    if (settingsOpen() || customEditorOpen() || fileBrowserOpen() || bulkCoversOpen()) return nullptr;
    if (snitchActive() || stripsActive()) return nullptr; // Their pages have no background for a video.
    if (bladesActive() && placesFocused()) return nullptr; // Blades: video plays for the focused game, not place tiles.
    if (glassyActive() && !settings_.glassy_video) return nullptr;
    if (screen_ != ScreenMode::library && !glassyActive() && hideGameBackground()) return nullptr; // Library and Glassy previews are inside cards.
    // The library's views with a picture of the focused game: Kinowy (its focused tile) and Lista+ (its panel).
    const bool library = screen_ == ScreenMode::library && (libraryCinematic() || libraryListPlus());
    // Szukaj in Tryb TV: the focused result's video, dimmed behind the results (background_renderer.cpp).
    const bool search = screen_ == ScreenMode::search && !desktop_mode_;
    if (screen_ != ScreenMode::shelves && screen_ != ScreenMode::platform_games && screen_ != ScreenMode::details && !library && !search) return nullptr;
    // The desktop window: in its pane's picture, while nothing covers the library.
    if (desktop_mode_ && (screen_ != ScreenMode::shelves || desktop_menu_)) return nullptr;
    if (menu_open_ || cards_.empty() || IsIconic(hwnd_) || GetForegroundWindow() != hwnd_) return nullptr;
    const auto& game = cards_[screen_ == ScreenMode::details ? 0 : std::min(selected_, cards_.size() - 1)].game;
    if (settings_.steam_trailers && nintendoSwitchTrailer(game)) return &game;
    if (settings_.game_videos && game.kind == GameKind::nonsteam && game.platform != L"PC" && game.app_id) return &game;
    if (settings_.steam_trailers && steamArtwork(game) && game.kind == GameKind::steam && game.app_id) return &game;
    if (settings_.steam_trailers && trailerByTitle(game)) return &game;
    return nullptr;
}

// A PC game from another store (or added by hand): the Steam store trailer of the same game, found by
// a verified link or its title (src/store/steam_app_match.hpp). Hidden games' titles are never sent.
bool Launcher::trailerByTitle(const Game& game) const {
    if (steamArtwork(game) || !isGame(game) || game.visibility != GameVisibility::public_game || gameKey(game).empty()) return false;
    if (game.kind == GameKind::nonsteam && game.platform != L"PC") return false; // Emulated: its own videos.
    return game.source != GameSource::multimc && !placeholderGameName(game.name) && !game.name.empty();
}

bool Launcher::nintendoSwitchTrailer(const Game& game) const {
    return nintendoSwitchGame(game) && game.visibility == GameVisibility::public_game &&
           !gameKey(game).empty() && !placeholderGameName(game.name) && !game.name.empty();
}

void Launcher::stopVideo() {
    ++video_generation_; // A lookup still running answers for nothing.
    if (video_player_.active()) video_player_.stop();
    video_file_.clear();
    video_has_audio_track_ = false;
    trailer_fullscreen_ = false;
    trailer_fullscreen_loading_audio_ = false;
    renderer_.clearVideo();
    audio_.duckMusic(false);
    audio_.muteUiForVideo(false);
    tickGameMusic();
}

void Launcher::requestVideoLookup(const Game& game, const std::string& key, bool force_audio) {
    const auto generation = ++video_generation_;
    const auto folder = videoFolder();
    const uint64_t space = uint64_t(std::max(100, settings_.trailer_space_mb)) * 1024 * 1024;
    const bool by_title = trailerByTitle(game);
    const bool switch_trailer = settings_.steam_trailers && nintendoSwitchTrailer(game);
    const bool game_videos = settings_.game_videos;
    const bool trailer_sound = force_audio || settings_.trailer_sound;
    // A verified Steam link of another store's game: RAWG's store link ("Zidentyfikuj grę").
    uint32_t linked = 0;
    if (by_title || switch_trailer)
        if (const auto found = rawg_metadata_.find(key); found != rawg_metadata_.end()) linked = found->second.steam_app_id;
    work_.start([alive = alive_, hwnd = hwnd_, generation, key, game, folder, space, by_title, switch_trailer, game_videos, trailer_sound, linked] {
        auto message = std::make_unique<VideoMessage>();
        message->generation = generation;
        message->key = key;
        message->with_audio = trailer_sound;
        const auto root = userConfigDirectory();
        // No HttpBudget here: a first video download may take minutes (downloadVideo).
        if (switch_trailer) {
            // Local ES-DE video on disk first; among online sources nintendo.com leads before ScreenScraper and Steam.
            if (game_videos && !game.rom.empty()) message->file = esdeVideoFile(game.platform, game.name, game.rom);
            if (message->file.empty()) {
                message->file = nintendoTrailerFile(game, root, folder, space, httpGet, {}, trailer_sound);
                if (!message->file.empty()) message->silent = true;
            }
            if (message->file.empty() && game_videos) message->file = gameVideoFile(game, root, folder);
            if (message->file.empty()) {
                uint32_t app = linked;
                if (!app) if (const auto source = selectedArtworkSource(game, coverCacheDirectory()); source.steam) app = source.id;
                if (!app) {
                    auto title = emulation_scan::displayTitle(artworkTitle(game));
                    if (title.empty()) title = artworkTitle(game);
                    app = steamAppForTitle(title, root / L"metadata", gameCacheKey(game));
                }
                if (app) message->file = steamTrailerFile(app, root, folder, space, {}, trailer_sound);
                message->silent = true;
            }
        } else if (by_title) {
            uint32_t app = linked;
            if (!app) if (const auto source = selectedArtworkSource(game, coverCacheDirectory()); source.steam) app = source.id;
            if (!app) app = steamAppForTitle(artworkTitle(game), root / L"metadata", gameCacheKey(game));
            if (app) message->file = steamTrailerFile(app, root, folder, space, {}, trailer_sound);
            message->silent = true; // Store trailer: silent unless trailer_sound is enabled.
        } else {
            message->file = game.kind == GameKind::nonsteam ? gameVideoFile(game, root, folder)
                                                            : steamTrailerFile(game.app_id, root, folder, space, {}, trailer_sound);
            message->silent = game.kind != GameKind::nonsteam;
        }
        if (alive->load() && PostMessageW(hwnd, video_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

bool Launcher::trailerFullscreenSupported() const {
    if (screen_ != ScreenMode::library && !glassyActive() && hideGameBackground()) return false;
    if (desktop_mode_ || (!settings_.game_videos && !settings_.steam_trailers)) return false;
    if (snitchActive() || stripsActive() || (glassyActive() && !settings_.glassy_video)) return false;
    if (topModal() != Modal::none || friends_open_ || quick_open_ || category_menu_open_ || menu_open_) return false;
    if (screen_ == ScreenMode::library) return libraryCinematic() || libraryListPlus();
    return screen_ == ScreenMode::shelves || screen_ == ScreenMode::platform_games ||
           screen_ == ScreenMode::details || screen_ == ScreenMode::search;
}

bool Launcher::trailerFullscreenReady() const {
    return trailerFullscreenSupported() && video_player_.active() && !video_file_.empty() && videoCandidate() != nullptr;
}

void Launcher::openTrailerFullscreen() {
    if (trailer_fullscreen_ || !trailerFullscreenReady()) return;
    trailer_fullscreen_ = true;
    trailer_fullscreen_since_ = std::chrono::steady_clock::now();
    audio_.duckMusic(true);
    audio_.muteUiForVideo(true);
    tickGameMusic();
    const double audible_vol = video_silent_
        ? (settings_.trailer_volume > 0.05f ? std::clamp<double>(settings_.trailer_volume, 0.0, 1.0) : 0.7)
        : [&] {
            const double cur = settings_ui::video_volume_levels[std::clamp<size_t>(settings_.video_volume, 0, settings_ui::video_volume_levels.size() - 1)];
            return cur > 0.05 ? cur : 0.7;
        }();
    if (video_has_audio_track_) {
        video_player_.setVolume(audible_vol);
        trailer_fullscreen_loading_audio_ = false;
    } else if (const auto* game = videoCandidate()) {
        trailer_fullscreen_loading_audio_ = true;
        requestVideoLookup(*game, video_key_, true);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeTrailerFullscreen() {
    if (!trailer_fullscreen_) return;
    trailer_fullscreen_ = false;
    trailer_fullscreen_loading_audio_ = false;
    if (video_player_.active()) {
        const double normal_vol = video_silent_
            ? (settings_.trailer_sound ? std::clamp<double>(settings_.trailer_volume, 0.0, 1.0) : 0.0)
            : settings_ui::video_volume_levels[std::clamp<size_t>(settings_.video_volume, 0, settings_ui::video_volume_levels.size() - 1)];
        video_player_.setVolume(normal_vol);
        audio_.duckMusic(normal_vol > 0.001);
        audio_.muteUiForVideo(normal_vol > 0.001 && (video_silent_ || settings_.trailer_sound));
    } else {
        audio_.duckMusic(false);
        audio_.muteUiForVideo(false);
    }
    tickGameMusic();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::tickVideo(bool& needs_paint) {
    const auto* game = videoCandidate();
    const auto key = game ? gameKey(*game) : std::string{};
    const auto now = std::chrono::steady_clock::now();
    if (trailer_fullscreen_) last_input_ = now;
    if (key != video_key_) {
        stopVideo();
        video_key_ = key;
        video_since_ = now;
        video_requested_ = false;
    }
    if (key.empty()) return;
    if (!video_requested_ && now - video_since_ >= std::chrono::seconds(settings_.video_delay)) {
        video_requested_ = true;
        requestVideoLookup(*game, key, false);
    }
    if (!video_player_.active()) return;
    if (video_player_.failed()) { // Unplayable file: the picture stays, no retry for this focus.
        video_player_.stop();
        video_file_.clear();
        video_has_audio_track_ = false;
        trailer_fullscreen_ = false;
        trailer_fullscreen_loading_audio_ = false;
        renderer_.clearVideo();
        audio_.duckMusic(false);
        audio_.muteUiForVideo(false);
        tickGameMusic();
        return;
    }
    uint32_t width = 0, height = 0;
    bool fresh = false;
    if (void* device = video_player_.device()) {
        // Decoded on the window's GPU and drawn into a texture there (Windows). A new device (lost,
        // or given back behind a game) cannot show its frames: the video starts again on it.
        if (device != renderer_.videoDevice()) { stopVideo(); video_requested_ = false; return; }
        if (video_player_.nextFrame(width, height, 1920))
            if (void* texture = renderer_.videoTexture(width, height); texture && video_player_.transfer(texture, width, height)) {
                renderer_.showVideoTexture();
                fresh = true;
            }
    } else if (video_player_.frame(video_frame_, width, height)) {
        renderer_.setVideoFrame(video_frame_.data(), width, height);
        fresh = true;
    }
    // A new frame, or the fade-in under way: a 30 fps video is not drawn at the screen's 144 or 240 Hz.
    const float fade = renderer_.videoFade();
    if (fresh || (fade > 0.0f && fade < 1.0f)) needs_paint = true;
}

void Launcher::onVideo(std::unique_ptr<VideoMessage> message) {
    if (message->generation != video_generation_ || message->key != video_key_) return;
    if (message->file.empty()) {
        if (trailer_fullscreen_loading_audio_) {
            trailer_fullscreen_loading_audio_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    video_silent_ = message->silent;
    video_file_ = message->file;
    video_has_audio_track_ = !message->silent || message->with_audio;
    // On the window's GPU where the renderer has its own device (null: frames through memory).
    void* device = renderer_.videoDevice();
    if (trailer_fullscreen_) {
        trailer_fullscreen_loading_audio_ = false;
        const double vol = message->silent
            ? (settings_.trailer_volume > 0.05f ? std::clamp<double>(settings_.trailer_volume, 0.0, 1.0) : 0.7)
            : [&] {
                const double cur = settings_ui::video_volume_levels[std::clamp<size_t>(settings_.video_volume, 0, settings_ui::video_volume_levels.size() - 1)];
                return cur > 0.05 ? cur : 0.7;
            }();
        video_player_.open(message->file, vol, device);
        audio_.duckMusic(true);
        audio_.muteUiForVideo(true);
        tickGameMusic();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (message->silent) {
        // Store trailer (Steam / Nintendo): silent by default; plays with audio and mutes menu music + UI when enabled.
        const double vol = settings_.trailer_sound ? std::clamp<double>(settings_.trailer_volume, 0.0, 1.0) : 0.0;
        if (vol <= 0.001) {
            video_player_.open(message->file, 0.0, device);
            return;
        }
        if (video_player_.open(message->file, vol, device)) {
            audio_.duckMusic(true);
            audio_.muteUiForVideo(true);
            tickGameMusic();
        }
        return;
    }
    // Emulated game video (ES-DE / ScreenScraper): Dźwięk filmów; music fades out meanwhile.
    const double volume = settings_ui::video_volume_levels[std::clamp<size_t>(settings_.video_volume, 0, settings_ui::video_volume_levels.size() - 1)];
    if (volume <= 0) { video_player_.open(message->file, 0.0, device); return; }
    if (video_player_.open(message->file, volume, device)) {
        audio_.duckMusic(true);
        if (settings_.trailer_sound) audio_.muteUiForVideo(true);
        tickGameMusic();
    }
}

std::filesystem::path Launcher::videoFolder() const {
    return settings_.video_folder.empty() ? userConfigDirectory() / L"media" : settings_.video_folder;
}

namespace {
// Launchme's own videos in a folder: its manifest; the default folder (Launchme's alone)
// also counts what was downloaded before the manifest existed.
std::vector<std::filesystem::path> ownVideos(const std::filesystem::path& folder, bool whole_folder) {
    auto entries = video_manifest::read(folder);
    if (whole_folder)
        for (const auto& item : dir_walk::Tree(folder)) {
            std::error_code file;
            if (!item.is_regular_file(file) || item.path().filename() == video_manifest::file_name) continue;
            auto relative = item.path().lexically_relative(folder);
            if (std::none_of(entries.begin(), entries.end(), [&](const auto& entry) { return _wcsicmp(entry.wstring().c_str(), relative.wstring().c_str()) == 0; }))
                entries.push_back(std::move(relative));
        }
    // Each video''s ".none"/".part" companions go with it.
    const auto count = entries.size();
    for (size_t i = 0; i < count; ++i)
        for (const auto* suffix : {L".none", L".part"}) {
            auto companion = entries[i]; companion += suffix;
            std::error_code file;
            if (std::filesystem::exists(folder / companion, file) &&
                std::none_of(entries.begin(), entries.end(), [&](const auto& entry) { return entry == companion; })) entries.push_back(companion);
        }
    std::erase_if(entries, [&](const auto& entry) { std::error_code file; return !std::filesystem::is_regular_file(folder / entry, file); });
    return entries;
}
bool samePath(const std::filesystem::path& a, const std::filesystem::path& b) {
    return _wcsicmp(a.lexically_normal().wstring().c_str(), b.lexically_normal().wstring().c_str()) == 0;
}
}

void Launcher::changeVideoFolder(const std::filesystem::path& folder) {
    const auto from = videoFolder();
    const auto to = folder.empty() ? userConfigDirectory() / L"media" : folder;
    if (samePath(from, to)) return;
    uint64_t bytes = 0;
    for (const auto& entry : ownVideos(from, samePath(from, userConfigDirectory() / L"media"))) {
        std::error_code ec;
        bytes += std::filesystem::file_size(from / entry, ec);
    }
    if (!bytes) { // Nothing to move: the new folder applies at once.
        settings_.video_folder = folder;
        settingsChanged(); audio_.context();
        return;
    }
    video_move_from_ = from; video_move_to_ = to; video_move_bytes_ = bytes;
    prompt_kind_ = PromptKind::move_videos;
    exit_prompt_ = 0;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::moveVideoFolder(const std::filesystem::path& from, const std::filesystem::path& to) {
    stopVideo(); // A playing file cannot move.
    video_key_.clear();
    const bool whole = samePath(from, userConfigDirectory() / L"media");
    work_.start([alive = alive_, hwnd = hwnd_, from, to, whole] {
        auto message = std::make_unique<VideoMoveMessage>();
        std::vector<std::filesystem::path> moved;
        {
            std::lock_guard lock(video_manifest::guard());
            for (const auto& entry : ownVideos(from, whole)) {
                const auto source = from / entry, target = to / entry;
                std::error_code ec;
                if (std::filesystem::exists(target, ec)) { ++message->kept; continue; } // Never overwrite what is there.
                std::filesystem::create_directories(target.parent_path(), ec);
                std::filesystem::rename(source, target, ec);
                if (ec) { // Another drive: copy, then remove.
                    ec.clear();
                    if (std::filesystem::copy_file(source, target, ec) && !ec) std::filesystem::remove(source, ec);
                    else { std::error_code cleanup; std::filesystem::remove(target, cleanup); }
                }
                if (ec) ++message->failed; else { ++message->moved; moved.push_back(entry); }
            }
            // Manifests follow: the new folder lists them, the old one forgets them.
            auto destination = video_manifest::read(to);
            for (const auto& entry : moved)
                if (entry.extension() != L".none" && entry.extension() != L".part") destination.push_back(entry);
            video_manifest::write(to, destination);
            auto rest = video_manifest::read(from);
            std::erase_if(rest, [&](const auto& entry) { return std::find(moved.begin(), moved.end(), entry) != moved.end(); });
            video_manifest::write(from, rest);
        }
        // Empty "videos" and system folders left behind go too.
        for (const auto& entry : moved)
            for (auto folder = (from / entry).parent_path(); folder.wstring().size() > from.wstring().size(); folder = folder.parent_path()) {
                std::error_code ec;
                if (!std::filesystem::is_empty(folder, ec) || ec || !std::filesystem::remove(folder, ec)) break;
            }
        if (alive->load() && PostMessageW(hwnd, video_move_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::onVideoMove(std::unique_ptr<VideoMoveMessage> message) {
    auto text = tr(L"Przeniesiono: ") + std::to_wstring(message->moved);
    if (message->kept) text += tr(L" · już były w nowym folderze: ") + std::to_wstring(message->kept);
    if (message->failed) text += tr(L" · nie udało się: ") + std::to_wstring(message->failed);
    showNotification(message->failed ? NotificationKind::error : NotificationKind::launch, tr(L"Filmy"), text);
}
