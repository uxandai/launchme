#pragma once
// Soundtrack catalog, YouTube OST search/playlist/chapter/stream-URL resolution (via yt-dlp),
// lightweight metadata cache, and persistent player session (music_player_state.json).
// Independent of AppSettings::game_music (reuses yt-dlp from <config>/tools/yt-dlp).
#include "game_music.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace soundtrack_catalog {

struct Track {
    std::string id;                   // Unique ID: yt video id, "yt:<id>#<idx>" for chapter, or local path key.
    std::wstring title;
    std::wstring artist;              // Channel, composer or album name.
    double duration = 0.0;            // Seconds (0 if unknown).
    double start_sec = 0.0;           // Chapter start inside a single Full OST video.
    double end_sec = 0.0;             // Chapter end (0 = until EOF).
    std::string youtube_id;           // YouTube video ID for streaming via yt-dlp.
    std::filesystem::path local_file; // Local audio file (Steam OST / disk).
    bool isLocal() const { return !local_file.empty(); }
    bool operator==(const Track&) const = default;
};

struct Album {
    std::string id;                   // "steam:<appid>", "ytpl:<list_id>", "ytvid:<vid_id>", "game:<key>"
    std::wstring title;
    std::wstring subtitle;            // e.g. "Steam OST · FLAC" or YouTube channel
    std::string game_key;             // Linked library gameKey when known.
    uint32_t steam_appid = 0;
    uint32_t parent_steam_appid = 0;  // Base game Steam app ID for Steam soundtracks.
    bool steam_installed = false;
    bool steam_owned = false;
    std::string source;               // "steam", "youtube_playlist", "youtube_video", "youtube_search"
    std::string youtube_url;
    std::filesystem::path cover_file; // Optional local cover image (Steam librarycache / game cover).
    std::vector<Track> tracks;
};

struct SearchItem {
    std::string id;                   // Video ID or Playlist ID.
    std::wstring title;
    std::wstring channel;
    double duration = 0.0;            // Seconds (videos).
    int track_count = 0;              // >0 for playlists when known.
    bool is_playlist = false;
    std::string url;
};

struct StreamInfo {
    std::wstring url;
    std::wstring headers;             // Optional CRLF-separated HTTP headers for the decoder.
    double duration = 0.0;
    std::vector<Track> chapters;      // Non-empty when a single video exposes >= 2 chapters.
};

struct SessionState {
    Album current_album;
    int track_index = 0;
    double position_sec = 0.0;
    bool shuffle = false;
    int repeat = 0;                   // 0 = off, 1 = all, 2 = one.
    std::vector<std::string> favorites; // Album IDs or game keys.
    std::vector<Album> recent;        // Up to 20 recently played albums (compact metadata).
};

// Detects a YouTube playlist ID ("list=...") from a URL.
std::optional<std::string> youtubePlaylistId(std::wstring_view text);

// Pure JSON & fast --print parsers (directly unit-tested).
std::vector<SearchItem> parseSearchJson(std::string_view json, bool assume_playlist = false);
std::vector<Track> parseAlbumTracksJson(std::string_view json, const std::wstring& fallback_artist = {});
std::optional<StreamInfo> parseStreamInfoJson(std::string_view json);
std::vector<std::pair<std::string, StreamInfo>> parseStreamPrintLines(std::string_view output);

// Scores a YouTube search result for a game OST lookup (higher = better; < 0 = reject).
int scoreSearchItem(std::wstring_view clean_game_title, const SearchItem& item);

// Searches YouTube for a game's OST: checks playlists + "<title> soundtrack" + "<title> ost".
std::vector<SearchItem> searchGameSoundtracks(const std::filesystem::path& ytdlp,
                                              const std::filesystem::path& work_dir,
                                              const std::wstring& game_title,
                                              const game_music::RunProcess& run,
                                              const std::function<bool()>& cancel);

// Free-text or pasted YouTube URL search (video or playlist).
std::vector<SearchItem> searchQuery(const std::filesystem::path& ytdlp,
                                    const std::filesystem::path& work_dir,
                                    const std::wstring& query,
                                    int count,
                                    const game_music::RunProcess& run,
                                    const std::function<bool()>& cancel);

// Loads all tracks of a playlist or chapters of a Full OST video.
std::vector<Track> loadAlbumTracks(const std::filesystem::path& ytdlp,
                                   const std::filesystem::path& work_dir,
                                   const std::string& url,
                                   bool is_playlist,
                                   const std::wstring& fallback_artist,
                                   const game_music::RunProcess& run,
                                   const std::function<bool()>& cancel);

// Extracts the direct audio stream URL (+ optional headers and chapters) for a YouTube video ID.
std::optional<StreamInfo> resolveStreamUrl(const std::filesystem::path& ytdlp,
                                           const std::filesystem::path& work_dir,
                                           std::string_view youtube_id,
                                           const game_music::RunProcess& run,
                                           const std::function<bool()>& cancel);

// Batch-resolves multiple YouTube video IDs in a single yt-dlp invocation (amortizes startup overhead).
std::vector<std::pair<std::string, StreamInfo>> resolveStreamUrls(const std::filesystem::path& ytdlp,
                                                                  const std::filesystem::path& work_dir,
                                                                  const std::vector<std::string>& youtube_ids,
                                                                  const game_music::RunProcess& run,
                                                                  const std::function<bool()>& cancel);

// Metadata cache & persistent session storage under <config>.
std::filesystem::path catalogCacheFolder(const std::filesystem::path& config_root);
std::filesystem::path sessionStateFile(const std::filesystem::path& config_root);
bool saveAlbumCache(const std::filesystem::path& config_root, std::string_view cache_id, const Album& album);
std::optional<Album> loadAlbumCache(const std::filesystem::path& config_root, std::string_view cache_id, uint64_t max_age_sec = 7ull * 86400);
SessionState loadSession(const std::filesystem::path& config_root);
bool saveSession(const std::filesystem::path& config_root, const SessionState& state);

} // namespace soundtrack_catalog
