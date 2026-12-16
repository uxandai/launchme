#pragma once
// Runtime state of the built-in Soundtrack Player held by Launcher (src/app/music_player*.cpp).
#include "../platform/media_publisher.hpp"
#include "../store/soundtrack_catalog.hpp"
#include "../ui/music_player_view.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct MusicPlayerState {
    // Persistent catalog & session data.
    soundtrack_catalog::SessionState session;
    bool session_loaded = false;
    bool startup_resumed = false;

    // Scanned Steam OSTs (installed + owned) and cached cover paths.
    std::vector<soundtrack_catalog::Album> steam_albums;
    bool steam_scanned = false;
    bool steam_scanning = false;
    uint64_t steam_scanned_account = 0;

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
    std::vector<int> play_order; // Track indices in playback order (supports shuffle).
    bool active = false;         // Track is loaded (playing, buffering, or user-paused).
    bool buffering = false;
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
    std::unordered_set<std::string> cover_requested;
    int next_cover_slot = 0;

    // Prefetched + cached resolved YouTube stream URLs (googlevideo URLs stay valid ~4-6 hours).
    struct CachedStream {
        soundtrack_catalog::StreamInfo info;
        std::chrono::steady_clock::time_point fetched_at{};
    };
    std::unordered_map<std::string, CachedStream> stream_url_cache;
    std::string prefetched_yt_id;
    std::optional<soundtrack_catalog::StreamInfo> prefetched_stream;
    bool prefetching = false;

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

    // Hover state for Desktop / mouse.
    int hover_part = -1;
    int hover_index = -1;
    int bar_hover = -1;

    // OS media session publisher (Windows SMTC / Linux MPRIS).
    std::unique_ptr<media_publisher::Publisher> media_publisher;
};
