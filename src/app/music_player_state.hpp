#pragma once
// Runtime state of the built-in Soundtrack Player held by Launcher (src/app/music_player*.cpp).
#include "../platform/audio_stream.hpp"
#include "../platform/media_publisher.hpp"
#include "../store/soundtrack_catalog.hpp"
#include "../ui/music_player_view.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct MusicPlayerState {
    // Persistent catalog & session data.
    soundtrack_catalog::SessionState session;
    // At most one writer owns the file. While it flushes, replace its pending snapshot.
    struct SessionWrites {
        std::mutex mutex;
        std::optional<soundtrack_catalog::SessionState> pending;
        bool running = false;

        bool enqueue(soundtrack_catalog::SessionState snapshot) {
            std::lock_guard lock(mutex);
            pending = std::move(snapshot);
            if (running) return false;
            running = true;
            return true;
        }
        std::optional<soundtrack_catalog::SessionState> take() {
            std::lock_guard lock(mutex);
            if (!pending) running = false;
            return std::exchange(pending, std::nullopt);
        }
    };
    std::shared_ptr<SessionWrites> writes = std::make_shared<SessionWrites>();
    bool session_loaded = false;
    bool startup_resumed = false;

    // Scanned Steam OSTs (installed + owned) and cached cover paths.
    std::vector<soundtrack_catalog::Album> steam_albums;
    bool steam_scanned = false;
    bool steam_scanning = false;
    uint64_t steam_scanned_account = 0;
    std::unordered_set<uint32_t> pending_installs;
    uint64_t install_account = 0;
    bool checking_installs = false;
    std::chrono::steady_clock::time_point next_install_check{}, last_install_request{};

    // Currently browsed UI view state.
    music_ui::Filter filter = music_ui::Filter::all;
    music_ui::SortMode sort_mode = music_ui::SortMode::recent_played;
    music_ui::FocusZone focus = music_ui::FocusZone::list;
    std::wstring query;
    size_t caret = 0;
    bool search_focused = false;
    bool searching_yt = false;
    bool showing_yt_results = false;
    std::wstring status;
    bool status_error = false;

    std::vector<soundtrack_catalog::SearchItem> yt_results;
    std::vector<soundtrack_catalog::SearchItem> game_yt_alternatives;
    int game_yt_alt_index = 0;

    // Preserved album identity & cover when choosing an alternate YouTube source ("Źródło" / "Słuchaj z YouTube").
    struct SourceSwitchContext {
        std::string album_id;
        std::string game_key;
        std::wstring title;
        std::filesystem::path cover_file;
    };
    std::optional<SourceSwitchContext> source_switch_target;

    // Deferred action automatically retried once yt-dlp finishes downloading.
    enum class PendingYtDlp { none, open_game, search_youtube, play_track, open_yt_entry, switch_alt };
    PendingYtDlp pending_ytdlp_kind = PendingYtDlp::none;
    std::string pending_ytdlp_game_key;
    std::wstring pending_ytdlp_query;
    int pending_ytdlp_track_index = -1;
    double pending_ytdlp_start_pos = 0.0;
    soundtrack_catalog::SearchItem pending_ytdlp_yt_item;
    std::optional<SourceSwitchContext> pending_ytdlp_source_switch;

    // Currently opened album in the left pane (may differ from the currently playing album!).
    bool in_album = false;
    bool album_loading = false;
    soundtrack_catalog::Album opened_album;
    int album_action = 0;
    int catalog_selected = 0;
    float catalog_scroll = 0.0f;
    float catalog_scroll_target = 0.0f;
    int track_selected = 0;
    float track_scroll = 0.0f;
    float track_scroll_target = 0.0f;
    int control_index = 2; // Play/Pause

    // Currently playing album / track / queue.
    soundtrack_catalog::Album playing_album;
    int playing_index = -1;
    std::string active_stream_yt_id; // YouTube video ID actually loaded in the active stream worker.
    std::vector<int> play_order; // Track indices in playback order (supports shuffle).
    bool active = false;         // Track is loaded (playing, buffering, or user-paused).
    bool buffering = false;
    bool was_game_running = false;          // Tracks rising edge of game launch for music_mute_on_game.
    bool manual_override_game_mute = false; // User explicitly pressed Play while a game was already running.
    std::chrono::steady_clock::time_point last_overlay_paint{}; // Throttles Guide overlay visualizer repaints.
    int consecutive_stream_errors = 0; // Caps auto-skip across broken YouTube playlist entries.
    double track_duration = 0.0;
    double last_known_pos = 0.0;
    double seek_pending = -1.0;  // Non-negative when user requested a seek.
    bool bar_dismissed = false;  // Desktop Spotify bottom bar manually hidden until next play.
    bool dragging_seek = false;
    bool dragging_volume = false;
    bool dragging_bar_seek = false;
    bool dragging_bar_volume = false;

    // Smooth visualizer bars (20-band) driven by Audio::soundtrackSpectrum.
    std::array<float, 20> spectrum{};

    // Compact mini-player popup anchored over Tryb TV's bottom bar Muzyka icon.
    bool popup_open = false;
    int popup_row = 0;
    int popup_button = 1; // Play/Pause

    // Cover image slot mapping in Renderer (cover_key -> slot index).
    std::unordered_map<std::string, int> cover_slots;
    struct ImageSlot {
        std::string key;
        uint64_t used = 0;
        bool requested = false;
        bool loading = false;
    };
    static constexpr int cover_limit = 64, backdrop_limit = 6, read_limit = 4;
    std::array<ImageSlot, cover_limit + backdrop_limit> images{};
    uint64_t image_clock = 0;
    int image_reads = 0;

    // Prefetched + cached resolved YouTube stream URLs (googlevideo URLs stay valid ~4-6 hours).
    struct CachedStream {
        soundtrack_catalog::StreamInfo info;
        std::chrono::steady_clock::time_point fetched_at{};
    };
    std::unordered_map<std::string, CachedStream> stream_url_cache;
    std::string prefetched_yt_id;
    std::optional<soundtrack_catalog::StreamInfo> prefetched_stream;
    bool prefetching = false;
    bool warming_urls = false;

    // Standby pre-buffered next track: keeps its Decoder open on its own worker thread (COM/FFmpeg-safe)
    // with ~2.0 s of PCM already decoded, so track-to-track transitions start in < 5 ms (gapless).
    struct PrebufferedNext {
        std::string track_key;
        std::string youtube_id;
        double start_pos = 0.0;
        std::mutex mtx;
        std::condition_variable cv;
        std::atomic<bool> ready{false};
        std::atomic<bool> promoted{false};
        std::atomic<bool> ui_started{false};
        std::atomic<bool> cancelled{false};
        std::atomic<uint64_t> promoted_gen{0};

        std::vector<uint8_t> format;
        size_t chunk_bytes = 0;
        double duration = 0.0;
        std::vector<audio_stream::Chunk> initial_chunks;
        bool initial_eof = false;
    };
    std::shared_ptr<PrebufferedNext> prebuffered_next;

    // Worker generation counters (cancel stale async jobs cleanly).
    std::shared_ptr<std::atomic<uint64_t>> stream_generation = std::make_shared<std::atomic<uint64_t>>(0);
    std::shared_ptr<std::atomic<uint32_t>> queued_chunks_hint = std::make_shared<std::atomic<uint32_t>>(0);
    std::shared_ptr<std::atomic<int64_t>> seek_request_ms = std::make_shared<std::atomic<int64_t>>(-1);
    uint64_t catalog_generation = 0;
    uint64_t steam_generation = 0;
    std::chrono::steady_clock::time_point last_session_save{};
    std::chrono::steady_clock::time_point caret_since{};

    // Snapshot of current catalog entries built for rendering & hit-testing.
    struct CatalogEntry {
        std::string id;
        std::string game_key;
        std::wstring title;
        std::wstring subtitle;
        std::filesystem::path cover_file;
        int steam_idx = -1;     // Index into steam_albums
        int yt_idx = -1;        // Index into yt_results
        int recent_idx = -1;    // Index into session.recent
        bool steam_ost = false;
        bool steam_installed = false;
        bool is_playlist = false;
    };
    std::vector<CatalogEntry> catalog_entries;

    // Hover & transition animations for TV / Desktop.
    int hover_part = -1;
    int hover_index = -1;
    int bar_hover = -1;
    std::string last_view_tag;
    float view_fade = 1.0f;
    int cur_backdrop_slot = -1;
    int prev_backdrop_slot = -1;
    float backdrop_fade = 1.0f;

    // OS media session publisher (Windows SMTC / Linux MPRIS).
    std::unique_ptr<media_publisher::Publisher> media_publisher;
};
