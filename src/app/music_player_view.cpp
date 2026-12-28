#include "../ui/snitch_layout.hpp"
// Soundtrack artwork, visible catalog rows and shared playback controls.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/text_crop.hpp"
#include "../platform/file_io.hpp"
#include "../platform/unicode_text.hpp"

using namespace soundtrack_catalog;

int Launcher::musicImageSlot(const std::string& key, bool backdrop) {
    if (const auto it = music_.cover_slots.find(key); it != music_.cover_slots.end()) {
        music_.images[it->second].used = ++music_.image_clock;
        return it->second;
    }
    // Keep large backdrops in a separate budget. Never recycle an in-flight read,
    // a playing album, or either end of a backdrop transition.
    const int first = backdrop ? MusicPlayerState::cover_limit : 0;
    const int end = backdrop ? static_cast<int>(music_.images.size()) : MusicPlayerState::cover_limit;
    int slot = -1;
    for (int i = first; i < end; ++i) {
        const auto& image = music_.images[i];
        if (image.key.empty()) { slot = i; break; }
        if (image.loading || i == music_.cur_backdrop_slot || i == music_.prev_backdrop_slot ||
            (music_.active && image.key == music_.playing_album.id) ||
            (music_.in_album && image.key == music_.opened_album.id)) continue;
        if (slot < 0 || image.used < music_.images[slot].used) slot = i;
    }
    if (slot < 0) return -1;
    auto& image = music_.images[slot];
    if (!image.key.empty()) {
        music_.cover_slots.erase(image.key);
        renderer_.setMusicCover(static_cast<size_t>(slot), {});
    }
    image = {key, ++music_.image_clock};
    music_.cover_slots.emplace(key, slot);
    return slot;
}

int Launcher::musicCoverSlotFor(const std::string& key, const std::filesystem::path& cover_file, const std::string& game_key) {
    if (key.empty()) return -1;
    const int slot = musicImageSlot(key, false);
    if (slot < 0 || renderer_.hasMusicCover(static_cast<size_t>(slot))) return slot;

    // 1. Instant hit from in-memory cover cache when linked to a library game (preserving its CropFocus!).
    if (!game_key.empty()) {
        if (const auto* art = art_.find(game_key); art && art->cover) {
            renderer_.setMusicCover(static_cast<size_t>(slot), art->cover, art->focus);
            return slot;
        }
    }

    // 2. Async load from disk (Launchme cover cache + stored text-aware CropFocus first, then Steam cover file).
    auto& image = music_.images[slot];
    if (image.requested || music_.image_reads >= MusicPlayerState::read_limit) return slot;
    std::optional<Game> matched_game;
    if (!game_key.empty()) {
        for (const auto& g : public_library_) {
            if (gameKey(g) == game_key) { matched_game = g; break; }
        }
    }
    if (!matched_game && cover_file.empty()) {
        image.requested = true;
        return slot;
    }
    const auto cache_dir = coverCacheDirectory();
    const bool rom_first = settings_.emulation_rom_art;
    struct CoverResult {
        std::vector<uint8_t> bytes;
        CropFocus focus{};
    };
    image.requested = image.loading = true;
    ++music_.image_reads;
    runOnWorker([cover_file, matched_game = std::move(matched_game), cache_dir, rom_first]() -> CoverResult {
        CoverResult out;
        // Prefer the game's cached Launchme cover with its stored OCR/user square crop focus when available.
        if (matched_game) {
            if (const auto file = cachedArtworkFile(*matched_game, ArtworkKind::cover, cache_dir, rom_first); !file.empty()) {
                out.bytes = file_io::readBytes(file, 12 * 1024 * 1024);
                if (!out.bytes.empty()) {
                    auto meta = file; meta.replace_extension(L".focus");
                    if (const auto focus = storedTextCrop(file, meta, matched_game->name)) out.focus = *focus;
                    else out.focus = {0.5f, 0.36f}; // Portrait box art fallback: keep title/character framed.
                    return out;
                }
            }
        }
        if (!cover_file.empty()) {
            out.bytes = file_io::readBytes(cover_file, 12 * 1024 * 1024);
            if (!out.bytes.empty()) {
                // Steam 600x900 vertical library capsules look best framed slightly higher than geometric center.
                const auto fname = unicode_text::lower(cover_file.filename().wstring());
                if (fname.find(L"600x900") != std::wstring::npos || fname.find(L"capsule") != std::wstring::npos)
                    out.focus = {0.5f, 0.36f};
                return out;
            }
        }
        if (matched_game) {
            out.bytes = cachedArtwork(*matched_game, ArtworkKind::poster, cache_dir, rom_first);
            if (!out.bytes.empty()) { out.focus = {0.5f, 0.36f}; return out; }
        }
        return out;
    }, [slot](Launcher& app, std::optional<CoverResult> res) {
        if (res && !res->bytes.empty() && !app.renderer_.hasMusicCover(slot)) {
            app.renderer_.setMusicCover(static_cast<size_t>(slot),
                                        std::make_shared<std::vector<uint8_t>>(std::move(res->bytes)),
                                        res->focus);
        }
        app.music_.images[slot].loading = false;
        --app.music_.image_reads;
        InvalidateRect(app.hwnd_, nullptr, FALSE); // Admit the next visible read, even after a miss.
    });
    return slot;
}

const Game* Launcher::musicBackdropGame() const {
    if (music_.in_album) {
        if (const auto* g = musicFindAlbumGame(music_.opened_album)) return g;
    }
    if (music_.active) {
        if (const auto* g = musicFindAlbumGame(music_.playing_album)) return g;
    }
    if (!music_.in_album && !music_.showing_yt_results &&
        music_.catalog_selected >= 0 && music_.catalog_selected < static_cast<int>(music_.catalog_entries.size())) {
        const auto& e = music_.catalog_entries[static_cast<size_t>(music_.catalog_selected)];
        if (!e.game_key.empty()) {
            for (const auto& g : public_library_)
                if (gameKey(g) == e.game_key) return &g;
            for (const auto& g : uninstalled_library_)
                if (gameKey(g) == e.game_key) return &g;
        }
    }
    return nullptr;
}

int Launcher::musicBackdropSlotFor(const Game& game) {
    const auto gkey = gameKey(game);
    const std::string key = "bg:" + gkey;
    const int slot = musicImageSlot(key, true);
    if (slot < 0 || renderer_.hasMusicCover(static_cast<size_t>(slot))) return slot;

    if (const auto* art = art_.peek(gkey); art && art->hero) {
        renderer_.setMusicCover(static_cast<size_t>(slot), art->hero, art->hero_focus, 1080);
        return slot;
    }

    auto& image = music_.images[slot];
    if (image.requested || music_.image_reads >= MusicPlayerState::read_limit) return slot;
    const auto cache_dir = coverCacheDirectory();
    const bool rom_first = settings_.emulation_rom_art;
    image.requested = image.loading = true;
    ++music_.image_reads;
    runOnWorker([game, cache_dir, rom_first]() -> std::vector<uint8_t> {
        auto bytes = cachedArtwork(game, ArtworkKind::hero, cache_dir, rom_first);
        if (!bytes.empty()) return bytes;
        bytes = cachedArtwork(game, ArtworkKind::landscape, cache_dir, rom_first);
        if (!bytes.empty()) return bytes;
        return cachedArtwork(game, ArtworkKind::cover, cache_dir, rom_first);
    }, [slot](Launcher& app, std::optional<std::vector<uint8_t>> bytes) {
        if (bytes && !bytes->empty() && !app.renderer_.hasMusicCover(slot)) {
            app.renderer_.setMusicCover(static_cast<size_t>(slot),
                                        std::make_shared<std::vector<uint8_t>>(std::move(*bytes)),
                                        {0.5f, 0.42f}, 1080);
        }
        app.music_.images[slot].loading = false;
        --app.music_.image_reads;
        InvalidateRect(app.hwnd_, nullptr, FALSE); // Admit the next visible read, even after a miss.
    });
    return slot;
}

void Launcher::musicSyncBackdrop() {
    int next_slot = -1;
    if (const auto* g = musicBackdropGame()) next_slot = musicBackdropSlotFor(*g);
    if (next_slot != music_.cur_backdrop_slot) {
        music_.prev_backdrop_slot = music_.cur_backdrop_slot;
        music_.cur_backdrop_slot = next_slot;
        music_.backdrop_fade = runtime_started_ ? 0.0f : 1.0f;
    }
}

bool Launcher::musicDesktopBarShown() const {
    return desktop_mode_ && music_.active && !music_.bar_dismissed && !musicPlayerOpen(); // Soundtracki has the player's own controls.
}

music_ui::DesktopBarLayout Launcher::musicDesktopBarLayout() const {
    const auto view = renderer_.desktopViewport();
    const float w = view.width, h = view.height;
    return {{0.0f, h - 68.0f, w, h}};
}

void Launcher::musicFillView(music_ui::View& out, bool desktop) {
    out = {};
    out.open = musicPlayerOpen();
    out.desktop = desktop;
    musicSyncBackdrop();
    out.backdrop_slot = music_.cur_backdrop_slot;
    out.prev_backdrop_slot = music_.prev_backdrop_slot;
    out.backdrop_fade = music_.backdrop_fade;
    out.view_fade = music_.view_fade;
    out.filter = music_.filter;
    out.sort_mode = music_.sort_mode;
    out.steam_ost_count = static_cast<int>(music_.steam_albums.size());
    out.focus = music_.focus;
    out.query = music_.query;
    out.caret = music_.caret;
    out.search_focused = music_.search_focused;
    const auto caret_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - music_.caret_since).count();
    out.caret_on = (caret_ms / 500) % 2 == 0;
    out.searching_yt = music_.searching_yt;
    out.showing_yt_results = music_.showing_yt_results;
    out.ytdlp_downloading = ytdlp_busy_ && (music_.pending_ytdlp_kind != MusicPlayerState::PendingYtDlp::none ||
                                            music_.album_loading || music_.searching_yt);
    out.status = music_.status;
    out.status_error = music_.status_error;

    out.in_album = music_.in_album;
    out.album_title = music_.opened_album.title;
    out.album_subtitle = music_.opened_album.subtitle;
    if (music_.in_album) {
        const auto& album = music_.opened_album;
        musicCoverSlotFor(album.id, album.cover_file, album.game_key);
    }
    out.album_cover_slot = musicAlbumSlot(music_.opened_album);
    out.album_favorite = musicIsFavorite(music_.opened_album.id);
    out.album_has_game = music_.in_album && musicFindAlbumGame(music_.opened_album) != nullptr;
    out.album_steam_installable = music_.opened_album.source == "steam" && !music_.opened_album.steam_installed && music_.opened_album.steam_appid != 0;
    out.album_can_switch_yt = music_.opened_album.source != "steam";
    out.album_loading = music_.album_loading;
    out.album_action = music_.album_action;

    out.catalog_count = music_.catalog_entries.size();
    size_t end = music_.in_album || music_.searching_yt ? 0 : out.catalog_count;
    if (end && !music_.showing_yt_results) {
        const auto layout = musicScreenLayout();
        const auto area = layout.gridArea();
        const float pitch = std::max(1.0f, layout.catalogCardH() + layout.catalogCellGap());
        const float scroll = std::max(0.0f, music_.catalog_scroll);
        const size_t cols = layout.catalogCols();
        const auto first_row = static_cast<size_t>(std::max(0.0f, scroll - 14.0f) / pitch);
        const auto last_row = static_cast<size_t>((scroll + std::max(0.0f, area.bottom - area.top)) / pitch);
        out.catalog_first = std::min(end, first_row * cols);
        end = std::min(end, (last_row + 1) * cols);
    }
    out.catalog.reserve(end - out.catalog_first);
    for (size_t i = out.catalog_first; i < end; ++i) {
        const auto& e = music_.catalog_entries[i];
        music_ui::CatalogRow row;
        row.id = e.id;
        row.title = e.title;
        row.subtitle = e.subtitle;
        if (!music_.showing_yt_results)
            row.cover_slot = musicCoverSlotFor(e.id, e.cover_file, e.game_key);
        row.steam_ost = e.steam_ost;
        row.steam_installed = e.steam_installed;
        row.favorite = musicIsFavorite(e.id);
        row.is_playlist = e.is_playlist;
        row.playing_now = music_.active && music_.playing_album.id == e.id;
        out.catalog.push_back(std::move(row));
    }
    out.catalog_selected = music_.catalog_selected;
    out.catalog_scroll = music_.catalog_scroll;

    musicFillNow(out.now);

    out.hover_part = music_.hover_part;
    out.hover_index = music_.hover_index;
    out.control_index = music_.control_index;
    if (!music_.in_album) return;
    out.tracks.reserve(music_.opened_album.tracks.size());
    for (size_t i = 0; i < music_.opened_album.tracks.size(); ++i) {
        const auto& t = music_.opened_album.tracks[i];
        music_ui::TrackRow r;
        r.id = t.id;
        r.title = t.title;
        r.artist = t.artist;
        r.duration = t.duration;
        r.duration_text = t.duration > 0.0 ? music_ui::formatTime(t.duration) : std::wstring{};
        const bool same_track = music_.active && music_.playing_album.id == music_.opened_album.id &&
                                music_.playing_index == static_cast<int>(i);
        r.playing = same_track && out.now.playing;
        r.loading = same_track && music_.buffering;
        out.tracks.push_back(std::move(r));
    }
    out.track_selected = music_.track_selected;
    out.track_scroll = music_.track_scroll;
}

int Launcher::musicAlbumSlot(const Album& a) const {
    if (const auto it = music_.cover_slots.find(a.id); it != music_.cover_slots.end()) return it->second;
    if (!a.game_key.empty()) {
        if (const auto it = music_.cover_slots.find("game:" + a.game_key); it != music_.cover_slots.end()) return it->second;
    }
    return -1;
}

void Launcher::musicFillNow(music_ui::NowPlaying& np) const {
    const bool effectively_playing = music_.active && !music_.buffering &&
                                     !audio_.soundtrackUserPaused() && !audio_.soundtrackSystemPaused() &&
                                     (!runtime_started_ || audio_.soundtrackPlaying());
    np.active = music_.active;
    np.playing = effectively_playing;
    np.buffering = music_.buffering;
    np.ytdlp_downloading = ytdlp_busy_ && music_.buffering;
    np.volume = settings_.music_player_volume;
    np.shuffle = music_.session.shuffle;
    np.repeat = music_.session.repeat;
    np.spectrum = music_.spectrum;
    if (music_.active && music_.playing_index >= 0 && music_.playing_index < static_cast<int>(music_.playing_album.tracks.size())) {
        const auto& cur = music_.playing_album.tracks[static_cast<size_t>(music_.playing_index)];
        np.title = cur.title;
        np.album = music_.playing_album.title;
        np.source_label = music_.playing_album.source == "steam" ? std::wstring(tr(L"Steam OST")) : std::wstring(L"YouTube");
        np.cover_slot = musicAlbumSlot(music_.playing_album);
        if (cur.end_sec > cur.start_sec) {
            np.position = std::max(0.0, music_.last_known_pos - cur.start_sec);
            np.duration = cur.end_sec - cur.start_sec;
            if (cur.isLocal() || audio_.soundtrackLastPushed()) {
                np.buffered = np.duration;
            } else if (audio_.soundtrackActive()) {
                np.buffered = std::clamp(audio_.soundtrackBufferedPosition() - cur.start_sec, np.position, np.duration);
            } else {
                np.buffered = np.position;
            }
        } else {
            np.position = std::max(0.0, music_.last_known_pos);
            np.duration = music_.track_duration > 0.0 ? music_.track_duration : cur.duration;
            if (cur.isLocal() || audio_.soundtrackLastPushed()) {
                np.buffered = np.duration;
            } else if (audio_.soundtrackActive()) {
                const double raw_buf = audio_.soundtrackBufferedPosition();
                np.buffered = np.duration > 0.0 ? std::clamp(raw_buf, np.position, np.duration) : std::max(raw_buf, np.position);
            } else {
                np.buffered = np.position;
            }
        }
    }
}

void Launcher::musicFillPopup(music_ui::PopupView& out) const {
    out = {};
    out.open = music_.popup_open;
    if (!out.open) return;
    const auto view = renderer_.viewport();
    const bool glass = overlayGlass() && !desktop_mode_;
    out.anchor_x = snitchActive() ? snitch_layout::dockX(view.width, quick_selected_, quick_menu::store_slots, settings_.screenshots_bar, quickBarMask()) :
        quick_menu::center(view.width, quick_selected_, quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask(), glass);
    out.bottom_y = device_popup::bottom(view.height, quick_progress_, false, glass);
    out.row = music_.popup_row;
    out.button = music_.popup_button;
    out.has_resume = !music_.active && !music_.session.current_album.tracks.empty();
    if (out.has_resume) out.resume_title = music_.session.current_album.title;

    musicFillNow(out.now);
}

void Launcher::musicFillDesktopBar(music_ui::DesktopBarView& out) const {
    out = {};
    out.shown = musicDesktopBarShown();
    if (!out.shown) return;
    out.hover_button = music_.bar_hover;
    musicFillNow(out.now);
}
