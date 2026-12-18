#pragma once
// Background game soundtrack lookup and cache: finds a game's main theme / OST via YouTube
// (yt-dlp, downloaded on demand into <config>/tools/yt-dlp like Ludusavi) with Apple iTunes
// Search API (30-second official OST previews, zero external tools) as fallback. Downloaded
// tracks are cached once per game in <config>/music and trimmed LRU under a size limit.
#include "../net/http.hpp"
#include "../platform/flac.hpp"
#include "../platform/helper_process.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace game_music {

struct YtDlpRelease {
    std::string tag;
    std::string asset;
    std::wstring url;
};

struct YoutubeCandidate {
    std::string id;
    std::string title;
    std::string channel;
    double duration = 0; // Seconds; 0 when unknown.
};

struct ItunesCandidate {
    std::wstring track;
    std::wstring collection;
    std::wstring artist;
    std::wstring preview_url;
    uint32_t duration_ms = 0;
};

using HttpGet = std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, size_t max_bytes)>;
using DownloadFile = std::function<HttpResponse(const std::wstring& url, const std::wstring& headers,
                                                const std::filesystem::path& file, size_t max_bytes, uint32_t timeout_ms)>;
using RunProcess = std::function<helper_process::Result(const std::filesystem::path& executable,
                                                        const std::filesystem::path& working_directory,
                                                        const std::vector<std::wstring>& arguments,
                                                        const std::function<bool()>& cancel)>;

std::filesystem::path musicFolder(const std::filesystem::path& config_root);
std::filesystem::path ytDlpFolder(const std::filesystem::path& config_root);
std::filesystem::path findYtDlp(const std::filesystem::path& config_root);

std::optional<YtDlpRelease> parseYtDlpRelease(std::string_view json);
// Downloads the latest yt-dlp standalone release into <config>/tools/yt-dlp. Returns empty on success.
std::wstring installYtDlp(const std::filesystem::path& config_root, const HttpGet& get = {}, const DownloadFile& download = {});
// The installed yt-dlp's version ("2025.12.08"): what installYtDlp wrote next to it, else `yt-dlp --version`
// (worker threads only); empty when unknown.
std::string installedYtDlpVersion(const std::filesystem::path& config_root, const std::filesystem::path& program);
// The latest release's tag on GitHub, empty when it cannot be read.
std::string latestYtDlpVersion(const HttpGet& get = {});
// A newer release than the installed one (both yt-dlp's dated versions, compared as text; unknown: true).
bool ytDlpOutdated(std::string_view installed, std::string_view latest);

// Strips trademark marks, ROM region tags and edition suffixes so searches hit the base soundtrack.
std::wstring cleanTitle(std::wstring_view raw_title);
std::wstring sanitizeCacheKey(std::string_view cache_key);

std::vector<YoutubeCandidate> parseYoutubeSearch(std::string_view json);
int scoreYoutubeCandidate(std::wstring_view clean_game_title, const YoutubeCandidate& candidate);
std::optional<YoutubeCandidate> pickYoutubeCandidate(std::wstring_view clean_game_title,
                                                     const std::vector<YoutubeCandidate>& candidates);

std::vector<ItunesCandidate> parseItunesSearch(std::string_view json);
int scoreItunesCandidate(std::wstring_view clean_game_title, const ItunesCandidate& candidate);
std::optional<ItunesCandidate> pickItunesCandidate(std::wstring_view clean_game_title,
                                                   const std::vector<ItunesCandidate>& candidates);

std::filesystem::path findCachedFile(const std::filesystem::path& folder, std::wstring_view stem);
uint64_t cacheBytes(const std::filesystem::path& folder);
void trimCache(const std::filesystem::path& folder, uint64_t limit_bytes);

// Adds a gentle fade-in / fade-out on short clips (< 45 s, e.g. iTunes previews) so looping is seamless.
void shapeLoopEnvelope(AudioClip& clip);

// Brings a track to one loudness (-18 dBFS RMS of its non-quiet parts, gain within ±12 dB) so soundtracks
// match; peaks past the limit bend softly instead of clipping. Returns the gain applied, in dB.
double normalizeLoudness(AudioClip& clip);

// Właściwości gry → Muzyka: the game's own pick among YouTube's results or a pasted link.
// A YouTube link (watch, youtu.be, shorts, embed, music.youtube.com) or a bare video id: its id.
std::optional<std::string> youtubeId(std::wstring_view text);
std::wstring youtubeUrl(std::string_view id);
// What plays for a game, beside its audio file as <stem>.track: its source ("youtube", "itunes"), the
// video's id, its title, and whether the player picked it (a pick downloads again when the cache lost it).
struct Track {
    std::string source, id;
    std::wstring title;
    bool picked = false;
};
std::optional<Track> readTrack(const std::filesystem::path& folder, std::string_view cache_key);
bool writeTrack(const std::filesystem::path& folder, std::string_view cache_key, const Track& track);
// yt-dlp's first `count` results for a query, or the one video of a link (`query` is then its URL).
std::vector<YoutubeCandidate> searchYoutube(const std::filesystem::path& ytdlp, const std::filesystem::path& folder,
                                            const std::wstring& query, int count, const RunProcess& run, const std::function<bool()>& cancel);
// One video's audio into `target` (M4A, at most 15 MB): false when it could not be had.
bool downloadYoutube(const std::filesystem::path& ytdlp, const std::filesystem::path& folder, std::string_view id,
                     const std::filesystem::path& target, const RunProcess& run, const std::function<bool()>& cancel);
// Listening before the pick: <music>/preview/<id>.m4a (emptied when Właściwości gry closes).
std::filesystem::path previewFile(const std::filesystem::path& folder, std::string_view id);
void clearPreviews(const std::filesystem::path& folder);
// The pick becomes the game's track: `audio` copied over whatever it had, its .track written, its miss forgotten.
bool pickTrack(const std::filesystem::path& folder, std::string_view cache_key, const std::filesystem::path& audio, const Track& track);
// The game's own track and its .track go (the next focus looks one up again).
void forgetTrack(const std::filesystem::path& folder, std::string_view cache_key);

struct ResolveOptions {
    std::filesystem::path config_root;
    std::filesystem::path folder; // Empty: musicFolder(config_root).
    std::string cache_key;
    std::vector<std::string> shared_keys; // The game's other copies (stores, consoles): their cached track plays too.
    std::wstring title;
    uint64_t limit_bytes = 250ull * 1024 * 1024;
    bool allow_ytdlp = true;
    bool allow_itunes = true;
    std::filesystem::path ytdlp_override;
    HttpGet http_get;
    DownloadFile download_file;
    RunProcess run_process;
    std::function<bool()> cancel;
};

struct ResolveResult {
    enum class Source { none, cache, youtube, itunes };
    std::filesystem::path file;
    Source source = Source::none;
    bool ytdlp_missing = false;
};

ResolveResult resolveGameMusic(const ResolveOptions& options);

} // namespace game_music
