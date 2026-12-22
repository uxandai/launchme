#include "game_music.hpp"

#include "../net/json.hpp"
#include "../net/url_encoding.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/wave_format.hpp"

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <set>
#include <sstream>

namespace game_music {
namespace {

#ifdef _WIN32
constexpr const wchar_t* ytdlp_program = L"yt-dlp.exe";
constexpr std::string_view ytdlp_asset = "yt-dlp.exe";
#else
constexpr const wchar_t* ytdlp_program = L"yt-dlp";
#if defined(__APPLE__)
constexpr std::string_view ytdlp_asset = "yt-dlp_macos";
#elif defined(__aarch64__)
constexpr std::string_view ytdlp_asset = "yt-dlp_linux_aarch64";
#else
constexpr std::string_view ytdlp_asset = "yt-dlp_linux";
#endif
#endif

constexpr uint64_t miss_ttl_ms = 7ull * 24 * 60 * 60 * 1000;
constexpr uintmax_t min_audio_bytes = 4 * 1024;
constexpr size_t max_audio_download_bytes = 16 * 1024 * 1024;

uint64_t unixMs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}

std::filesystem::path findOnPath(const wchar_t* name) {
    const auto search = system_info::environment(L"PATH", 32767);
    if (!search) return {};
#ifdef _WIN32
    constexpr wchar_t separator = L';';
#else
    constexpr wchar_t separator = L':';
#endif
    std::wstring_view rest(*search);
    while (!rest.empty()) {
        const auto end = std::min(rest.find(separator), rest.size());
        if (const auto folder = rest.substr(0, end); !folder.empty()) {
            const auto candidate = std::filesystem::path(folder) / name;
            if (candidate.is_absolute() && file_io::isFile(candidate)) return candidate;
        }
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return {};
}

std::wstring lowerFold(std::wstring_view input) {
    std::wstring out;
    out.reserve(input.size());
    for (wchar_t ch : input) {
        if (ch == L'™' || ch == L'®' || ch == L'©') continue;
        if (ch == 0xA0) ch = L' ';
        out += static_cast<wchar_t>(std::towlower(ch));
    }
    return out;
}

std::vector<std::wstring> tokenize(std::wstring_view text) {
    std::vector<std::wstring> tokens;
    std::wstring current;
    const auto flush = [&] {
        if (!current.empty()) {
            tokens.push_back(std::move(current));
            current.clear();
        }
    };
    for (wchar_t ch : text) {
        if (std::iswalnum(ch)) current += static_cast<wchar_t>(std::towlower(ch));
        else flush();
    }
    flush();
    return tokens;
}

bool isStopWord(std::wstring_view token) {
    static constexpr std::array<std::wstring_view, 12> stop{
        L"the", L"of", L"and", L"a", L"an", L"in", L"to", L"for", L"on", L"at", L"by", L"edition"
    };
    return std::find(stop.begin(), stop.end(), token) != stop.end();
}

// Fraction of significant query tokens present in candidate text (0..1), plus exact substring match.
double titleOverlap(std::wstring_view clean_game_title, std::wstring_view candidate_lower) {
    const auto query_tokens = tokenize(clean_game_title);
    if (query_tokens.empty()) return 0.0;
    const auto cand_tokens = tokenize(candidate_lower);
    std::set<std::wstring> cand_set(cand_tokens.begin(), cand_tokens.end());

    size_t significant = 0, matched = 0;
    for (const auto& token : query_tokens) {
        if (token.size() == 1 && !std::iswdigit(token[0])) continue;
        if (isStopWord(token)) continue;
        ++significant;
        if (cand_set.contains(token)) ++matched;
    }
    if (!significant) {
        // Titles consisting solely of short/stop words (e.g. "A" or "In"): match all tokens.
        for (const auto& token : query_tokens) {
            ++significant;
            if (cand_set.contains(token)) ++matched;
        }
    }
    return significant ? static_cast<double>(matched) / static_cast<double>(significant) : 0.0;
}

bool containsWordOrPhrase(std::wstring_view haystack, std::wstring_view needle) {
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::wstring_view::npos) {
        const bool left_ok = pos == 0 || !std::iswalnum(haystack[pos - 1]);
        const size_t end = pos + needle.size();
        const bool right_ok = end >= haystack.size() || !std::iswalnum(haystack[end]);
        if (left_ok && right_ok) return true;
        ++pos;
    }
    return false;
}

bool validYoutubeId(std::string_view id) {
    if (id.size() != 11) return false;
    return std::all_of(id.begin(), id.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
               (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
    });
}

bool validItunesPreviewUrl(std::wstring_view url) {
    if (!url.starts_with(L"https://") || url.size() > 2048 ||
        url.find_first_of(L" \r\n\t\"<>") != std::wstring_view::npos)
        return false;
    const size_t host_start = 8;
    const size_t slash = url.find(L'/', host_start);
    if (slash == std::wstring_view::npos) return false;
    auto host = lowerFold(url.substr(host_start, slash - host_start));
    return host == L"audio-ssl.itunes.apple.com" || host.ends_with(L".itunes.apple.com") ||
           host.ends_with(L".mzstatic.com") || host.ends_with(L".apple.com");
}

bool validAudioFile(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || std::filesystem::file_size(file, ec) < min_audio_bytes)
        return false;
    char head[12]{};
    std::ifstream input(file, std::ios::binary);
    input.read(head, sizeof(head));
    const auto got = input.gcount();
    if (got < 8) return false;
    // MP4 / M4A container (ftyp), MP3 (ID3 or MPEG frame sync), FLAC (fLaC), WAV (RIFF), OGG (OggS), WebM/Matroska.
    if (std::memcmp(head + 4, "ftyp", 4) == 0) return true;
    if (std::memcmp(head, "ID3", 3) == 0) return true;
    if (static_cast<unsigned char>(head[0]) == 0xFF && (static_cast<unsigned char>(head[1]) & 0xE0) == 0xE0) return true;
    if (std::memcmp(head, "fLaC", 4) == 0) return true;
    if (std::memcmp(head, "RIFF", 4) == 0) return true;
    if (std::memcmp(head, "OggS", 4) == 0) return true;
    return false;
}

bool isSeparator(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == 0xA0 || ch == L'-' || ch == L'–' || ch == L'\u2014' || ch == L':';
}

std::filesystem::path nextTempPart(const std::filesystem::path& target) {
    static std::atomic<uint64_t> counter{0};
    auto part = target;
    part += L".part." + std::to_wstring(++counter);
    return part;
}

bool hasFreshMissMarker(const std::filesystem::path& marker, bool has_ytdlp, std::wstring_view title) {
    const auto text = file_io::readText(marker, 1024);
    if (text.empty()) return false;
    // Format: "<unix_ms> <with_ytdlp:0|1>\n<title searched, UTF-8>"
    uint64_t since = 0;
    int with_ytdlp = 0;
    std::istringstream in(text);
    if (!(in >> since)) return false;
    in >> with_ytdlp;
    // If the earlier miss happened without yt-dlp and yt-dlp is now installed, retry immediately.
    if (has_ytdlp && !with_ytdlp) return false;
    // The game was renamed since (identified, its title edited): the new title is looked up at once.
    // A marker without a title predates this check: asked again once.
    std::string searched;
    std::getline(in >> std::ws, searched);
    if (searched != text_encoding::utf8Lenient(title)) return false;
    const auto now = unixMs();
    return now >= since && (now - since) < miss_ttl_ms;
}

void writeMissMarker(const std::filesystem::path& marker, bool has_ytdlp, std::wstring_view title) {
    atomic_file::write(marker, std::to_string(unixMs()) + (has_ytdlp ? " 1\n" : " 0\n") + text_encoding::utf8Lenient(title) + "\n");
}

} // namespace

std::filesystem::path musicFolder(const std::filesystem::path& config_root) {
    return config_root.empty() ? std::filesystem::path{} : config_root / L"music";
}

std::filesystem::path ytDlpFolder(const std::filesystem::path& config_root) {
    return config_root.empty() ? std::filesystem::path{} : config_root / L"tools" / L"yt-dlp";
}

std::filesystem::path findYtDlp(const std::filesystem::path& config_root) {
    if (!config_root.empty()) {
        const auto own = ytDlpFolder(config_root) / ytdlp_program;
        if (file_io::isFile(own)) return own;
    }
    return findOnPath(ytdlp_program);
}

std::optional<YtDlpRelease> parseYtDlpRelease(std::string_view json_text) {
    const auto root = json::parse(json_text, 4 * 1024 * 1024);
    if (!root) return std::nullopt;
    YtDlpRelease release;
    if (const auto* tag = root->get("tag_name")) release.tag = tag->stringOr();
    const auto* assets = root->get("assets");
    if (!assets || assets->type != json::Value::Type::array) return std::nullopt;
    for (const auto& asset : assets->elements) {
        const auto name = asset.get("name") ? asset.get("name")->stringOr() : std::string{};
        const auto url = asset.get("browser_download_url") ? asset.get("browser_download_url")->stringOr() : std::string{};
        if (name != ytdlp_asset || !url.starts_with("https://github.com/yt-dlp/yt-dlp/")) continue;
        release.asset = name;
        release.url = text_encoding::wideLenient(url);
        return release;
    }
    return std::nullopt;
}

std::wstring installYtDlp(const std::filesystem::path& config_root, const HttpGet& get, const DownloadFile& download) {
    if (config_root.empty()) return L"No config folder";
    const auto fetch = get ? get : [](const std::wstring& u, const std::wstring& h, size_t m) { return httpGet(u, h, m); };
    const auto latest = fetch(L"https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest",
                              L"Accept: application/vnd.github+json\r\n", 2 * 1024 * 1024);
    if (latest.status != 200) return L"GitHub: " + std::to_wstring(latest.status);
    const auto release = parseYtDlpRelease(std::string_view(reinterpret_cast<const char*>(latest.body.data()), latest.body.size()));
    if (!release) return L"No yt-dlp package for this system";

    const auto folder = ytDlpFolder(config_root);
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto target = folder / ytdlp_program;
    const auto staging = nextTempPart(target);
    std::filesystem::remove(staging, ec);

    HttpResponse response;
    if (download) {
        response = download(release->url, L"Accept: application/octet-stream\r\n", staging, 80 * 1024 * 1024, 3 * 60 * 1000);
    } else {
        response = httpDownloadFile(release->url, L"Accept: application/octet-stream\r\n", staging, 80 * 1024 * 1024, 3 * 60 * 1000, false);
    }
    if (response.status != 200 || !file_io::isFile(staging) || std::filesystem::file_size(staging, ec) < 512 * 1024) {
        std::filesystem::remove(staging, ec);
        return L"Download failed: " + std::to_wstring(response.status);
    }
#ifndef _WIN32
    ::chmod(staging.c_str(), 0755);
#endif
    if (!atomic_file::replace(staging, target)) {
        std::filesystem::remove(staging, ec);
        return L"Cannot replace " + target.wstring();
    }
    if (!release->tag.empty()) atomic_file::write(folder / L"version.txt", release->tag + "\n");
    return {};
}

namespace {
std::string trimmedVersion(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n"), last = text.find_last_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    std::string version(text.substr(first, last - first + 1));
    if (const auto line = version.find_first_of("\r\n"); line != std::string::npos) version.resize(line);
    return version.size() <= 40 ? version : std::string{};
}
}

std::string installedYtDlpVersion(const std::filesystem::path& config_root, const std::filesystem::path& program) {
    if (program.empty()) return {};
    // Our own copy: the release tag written when it was downloaded.
    if (!config_root.empty() && program == ytDlpFolder(config_root) / ytdlp_program)
        if (auto version = trimmedVersion(file_io::readText(ytDlpFolder(config_root) / L"version.txt", 256)); !version.empty()) return version;
    const auto result = helper_process::run(program, program.parent_path(), {L"--version"}, {}, [] { return false; });
    return result.ok ? trimmedVersion(result.output) : std::string{};
}

std::string latestYtDlpVersion(const HttpGet& get) {
    const auto fetch = get ? get : [](const std::wstring& u, const std::wstring& h, size_t m) { return httpGet(u, h, m); };
    const auto latest = fetch(L"https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest",
                              L"Accept: application/vnd.github+json\r\n", 2 * 1024 * 1024);
    if (latest.status != 200) return {};
    const auto release = parseYtDlpRelease(std::string_view(reinterpret_cast<const char*>(latest.body.data()), latest.body.size()));
    return release ? trimmedVersion(release->tag) : std::string{};
}

bool ytDlpOutdated(std::string_view installed, std::string_view latest) {
    if (installed.empty() || latest.empty()) return true;
    return installed < latest; // "2025.12.08" < "2026.01.02"; a nightly "2026.01.02.1234" is newer than its day.
}

std::wstring cleanTitle(std::wstring_view raw_title) {
    std::wstring clean;
    clean.reserve(raw_title.size());
    int round = 0, square = 0;
    for (wchar_t ch : raw_title) {
        if (ch == L'™' || ch == L'®' || ch == L'©') continue;
        if (ch == L'(') { ++round; continue; }
        if (ch == L')' && round > 0) { --round; continue; }
        if (ch == L'[') { ++square; continue; }
        if (ch == L']' && square > 0) { --square; continue; }
        if (round > 0 || square > 0) continue;
        clean += ch == 0xA0 ? L' ' : ch;
    }
    auto trim = [&](std::wstring& s) {
        while (!s.empty() && isSeparator(s.front())) s.erase(s.begin());
        while (!s.empty() && isSeparator(s.back())) s.pop_back();
    };
    trim(clean);
    static constexpr std::array<std::wstring_view, 18> suffixes{
        L"nintendo switch 2 edition",
        L"nintendo switch edition",
        L"for nintendo switch 2",
        L"for nintendo switch",
        L"game of the year edition",
        L"goty edition",
        L"definitive edition",
        L"complete edition",
        L"anniversary edition",
        L"enhanced edition",
        L"ultimate edition",
        L"special edition",
        L"deluxe edition",
        L"gold edition",
        L"standard edition",
        L"director's cut",
        L"hd remaster",
        L"remastered",
    };
    bool stripped = true;
    while (stripped && !clean.empty()) {
        stripped = false;
        const auto low = lowerFold(clean);
        for (const auto suffix : suffixes) {
            if (low.size() <= suffix.size() + 1 || !low.ends_with(suffix)) continue;
            const size_t cut = low.size() - suffix.size();
            if (!isSeparator(clean[cut - 1])) continue;
            clean.resize(cut);
            trim(clean);
            stripped = true;
            break;
        }
    }
    // Collapse repeated spaces.
    std::wstring collapsed;
    collapsed.reserve(clean.size());
    bool space = false;
    for (wchar_t ch : clean) {
        if (ch == L' ' || ch == L'\t') {
            if (!space) collapsed += L' ';
            space = true;
        } else {
            collapsed += ch;
            space = false;
        }
    }
    return collapsed;
}

std::wstring sanitizeCacheKey(std::string_view cache_key) {
    std::wstring out;
    out.reserve(std::min<size_t>(cache_key.size(), 96));
    for (unsigned char ch : cache_key) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_') {
            out += static_cast<wchar_t>(ch);
        } else {
            out += L'_';
        }
        if (out.size() >= 96) break;
    }
    while (!out.empty() && out.back() == L'_') out.pop_back();
    return out;
}

std::vector<YoutubeCandidate> parseYoutubeSearch(std::string_view json_text) {
    std::vector<YoutubeCandidate> out;
    const auto extract = [&](const json::Value& item) {
        const auto* id = item.get("id");
        const auto* title = item.get("title");
        if (!id || id->type != json::Value::Type::string || !validYoutubeId(id->text)) return;
        if (!title || title->type != json::Value::Type::string || title->text.empty()) return;
        YoutubeCandidate cand;
        cand.id = id->text;
        cand.title = title->text;
        if (const auto* ch = item.get("channel"); ch && ch->type == json::Value::Type::string) cand.channel = ch->text;
        else if (const auto* up = item.get("uploader"); up && up->type == json::Value::Type::string) cand.channel = up->text;
        if (const auto* dur = item.get("duration"); dur && dur->type == json::Value::Type::number && dur->numeric > 0)
            cand.duration = dur->numeric;
        out.push_back(std::move(cand));
    };

    if (const auto root = json::parse(json_text, 4 * 1024 * 1024)) {
        if (const auto* entries = root->get("entries"); entries && entries->type == json::Value::Type::array) {
            for (const auto& entry : entries->elements) extract(entry);
            return out;
        }
        extract(*root);
        return out;
    }

    // Fallback: NDJSON (one JSON object per line).
    size_t start = 0;
    while (start < json_text.size()) {
        const size_t nl = json_text.find('\n', start);
        const auto line = json_text.substr(start, nl == std::string_view::npos ? json_text.size() - start : nl - start);
        if (const auto item = json::parse(line, 1024 * 1024)) extract(*item);
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    return out;
}

int scoreYoutubeCandidate(std::wstring_view clean_game_title, const YoutubeCandidate& candidate) {
    if (!validYoutubeId(candidate.id) || candidate.title.empty()) return -1000;
    if (candidate.duration > 0 && (candidate.duration < 30.0 || candidate.duration > 600.0)) return -1000;

    const auto title_low = lowerFold(text_encoding::wideLenient(candidate.title));
    const auto channel_low = lowerFold(text_encoding::wideLenient(candidate.channel));
    const double overlap = titleOverlap(clean_game_title, title_low);
    if (overlap < 0.5) return -1000;

    // Hard rejects: non-music videos, 1-hour loops, full soundtrack compilations.
    static constexpr std::array<std::wstring_view, 17> hard_reject{
        L"1 hour", L"10 hour", L"10 hours", L"2 hours", L"3 hours",
        L"full ost", L"full soundtrack", L"complete soundtrack", L"all songs",
        L"walkthrough", L"gameplay", L"playthrough", L"let's play",
        L"review", L"reaction", L"trailer", L"tutorial"
    };
    for (const auto bad : hard_reject) {
        if (containsWordOrPhrase(title_low, bad)) return -1000;
    }

    int score = static_cast<int>(std::lround(overlap * 50.0));
    const auto query_low = lowerFold(clean_game_title);
    if (!query_low.empty() && title_low.find(query_low) != std::wstring::npos) score += 20;

    // Positive soundtrack signals.
    if (containsWordOrPhrase(title_low, L"main theme")) score += 35;
    else if (containsWordOrPhrase(title_low, L"title theme") || containsWordOrPhrase(title_low, L"title screen")) score += 30;
    else if (containsWordOrPhrase(title_low, L"opening theme") || containsWordOrPhrase(title_low, L"menu theme")) score += 22;
    else if (containsWordOrPhrase(title_low, L"theme")) score += 12;

    if (containsWordOrPhrase(title_low, L"original soundtrack") || containsWordOrPhrase(title_low, L"ost")) score += 20;
    else if (containsWordOrPhrase(title_low, L"soundtrack") || containsWordOrPhrase(title_low, L"bgm")) score += 15;

    // Official auto-generated YouTube Music Topic channels.
    if (channel_low.ends_with(L"- topic")) score += 20;

    // Sweet-spot duration (1–5 minutes).
    if (candidate.duration >= 60.0 && candidate.duration <= 300.0) score += 12;
    else if (candidate.duration > 420.0) score -= 15;

    // Soft penalties for covers/remixes/extended versions (still allowed if nothing better exists).
    static constexpr std::array<std::wstring_view, 16> soft_penalties{
        L"cover", L"remix", L"piano", L"guitar", L"violin", L"acoustic",
        L"8-bit", L"8bit", L"lofi", L"lo-fi", L"metal", L"music box",
        L"synthwave", L"nightcore", L"slowed", L"extended"
    };
    for (const auto pen : soft_penalties) {
        if (containsWordOrPhrase(title_low, pen)) score -= 35;
    }
    return score;
}

std::optional<YoutubeCandidate> pickYoutubeCandidate(std::wstring_view clean_game_title,
                                                     const std::vector<YoutubeCandidate>& candidates) {
    int best_score = 10; // Require a meaningful positive match.
    const YoutubeCandidate* best = nullptr;
    for (const auto& candidate : candidates) {
        const int score = scoreYoutubeCandidate(clean_game_title, candidate);
        if (score > best_score) {
            best_score = score;
            best = &candidate;
        }
    }
    return best ? std::optional<YoutubeCandidate>(*best) : std::nullopt;
}

std::vector<ItunesCandidate> parseItunesSearch(std::string_view json_text) {
    std::vector<ItunesCandidate> out;
    const auto root = json::parse(json_text, 2 * 1024 * 1024);
    const auto* results = root ? root->get("results") : nullptr;
    if (!results || results->type != json::Value::Type::array) return out;
    for (const auto& item : results->elements) {
        const auto preview = item.get("previewUrl") ? text_encoding::wideLenient(item.get("previewUrl")->stringOr()) : std::wstring{};
        if (!validItunesPreviewUrl(preview)) continue;
        ItunesCandidate cand;
        cand.preview_url = preview;
        if (const auto* t = item.get("trackName")) cand.track = text_encoding::wideLenient(t->stringOr());
        if (const auto* c = item.get("collectionName")) cand.collection = text_encoding::wideLenient(c->stringOr());
        if (const auto* a = item.get("artistName")) cand.artist = text_encoding::wideLenient(a->stringOr());
        if (const auto* d = item.get("trackTimeMillis"); d && d->type == json::Value::Type::number && d->numeric > 0)
            cand.duration_ms = static_cast<uint32_t>(d->numeric);
        out.push_back(std::move(cand));
    }
    return out;
}

int scoreItunesCandidate(std::wstring_view clean_game_title, const ItunesCandidate& candidate) {
    if (!validItunesPreviewUrl(candidate.preview_url)) return -1000;
    const auto track_low = lowerFold(candidate.track);
    const auto col_low = lowerFold(candidate.collection);
    const auto combined = track_low + L" " + col_low;

    const double col_overlap = titleOverlap(clean_game_title, col_low);
    const double track_overlap = titleOverlap(clean_game_title, track_low);
    const double best_overlap = std::max(col_overlap, track_overlap);
    if (best_overlap < 0.6) return -1000;

    int score = static_cast<int>(std::lround(best_overlap * 50.0));
    const auto query_low = lowerFold(clean_game_title);
    if (!query_low.empty() && col_low.find(query_low) != std::wstring::npos) score += 20;
    if (!query_low.empty() && track_low == query_low) score += 25;

    // Prefer genuine original soundtracks.
    if (containsWordOrPhrase(col_low, L"original soundtrack") || containsWordOrPhrase(col_low, L"original game soundtrack") ||
        containsWordOrPhrase(col_low, L"original video game soundtrack"))
        score += 35;
    else if (containsWordOrPhrase(col_low, L"soundtrack") || containsWordOrPhrase(col_low, L"ost"))
        score += 22;

    if (containsWordOrPhrase(track_low, L"main theme") || containsWordOrPhrase(track_low, L"title theme")) score += 28;
    else if (containsWordOrPhrase(track_low, L"theme") || containsWordOrPhrase(track_low, L"opening")) score += 12;

    static constexpr std::array<std::wstring_view, 15> cover_penalties{
        L"lofi", L"lo-fi", L"piano", L"music box", L"8-bit", L"8bit",
        L"cover", L"remix", L"epic version", L"lullaby", L"tribute",
        L"karaoke", L"acoustic", L"guitar", L"metal"
    };
    for (const auto pen : cover_penalties) {
        if (containsWordOrPhrase(combined, pen)) score -= 45;
    }
    return score;
}

std::optional<ItunesCandidate> pickItunesCandidate(std::wstring_view clean_game_title,
                                                   const std::vector<ItunesCandidate>& candidates) {
    int best_score = 20;
    const ItunesCandidate* best = nullptr;
    for (const auto& candidate : candidates) {
        const int score = scoreItunesCandidate(clean_game_title, candidate);
        if (score > best_score) {
            best_score = score;
            best = &candidate;
        }
    }
    return best ? std::optional<ItunesCandidate>(*best) : std::nullopt;
}

std::filesystem::path findCachedFile(const std::filesystem::path& folder, std::wstring_view stem) {
    if (folder.empty() || stem.empty()) return {};
    static constexpr std::array<const wchar_t*, 6> exts{L".m4a", L".mp3", L".flac", L".wav", L".ogg", L".wma"};
    for (const auto* ext : exts) {
        const auto path = folder / (std::wstring(stem) + ext);
        std::error_code ec;
        if (std::filesystem::is_regular_file(path, ec) && std::filesystem::file_size(path, ec) >= min_audio_bytes) {
            std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), ec);
            return path;
        }
    }
    return {};
}

uint64_t cacheBytes(const std::filesystem::path& folder) {
    if (folder.empty()) return 0;
    uint64_t total = 0;
    std::error_code ec;
    for (const auto& item : std::filesystem::directory_iterator(folder, ec)) {
        std::error_code file_ec;
        if (!item.is_regular_file(file_ec)) continue;
        const auto ext = lowerFold(item.path().extension().wstring());
        if (ext != L".m4a" && ext != L".mp3" && ext != L".flac" && ext != L".wav" && ext != L".ogg" && ext != L".wma") continue;
        const auto size = item.file_size(file_ec);
        if (!file_ec) total += size;
    }
    return total;
}

void trimCache(const std::filesystem::path& folder, uint64_t limit_bytes) {
    if (folder.empty() || !limit_bytes) return;
    struct Entry {
        std::filesystem::path path;
        std::filesystem::file_time_type touched;
        uint64_t size = 0;
    };
    std::vector<Entry> items;
    uint64_t total = 0;
    std::error_code ec;
    for (const auto& item : std::filesystem::directory_iterator(folder, ec)) {
        std::error_code file_ec;
        if (!item.is_regular_file(file_ec)) continue;
        const auto ext = lowerFold(item.path().extension().wstring());
        if (ext != L".m4a" && ext != L".mp3") continue;
        const auto size = item.file_size(file_ec);
        if (file_ec) continue;
        items.push_back({item.path(), item.last_write_time(file_ec), size});
        total += size;
    }
    if (total <= limit_bytes) return;
    std::sort(items.begin(), items.end(), [](const Entry& a, const Entry& b) { return a.touched < b.touched; });
    for (const auto& item : items) {
        if (total <= limit_bytes) break;
        std::error_code removed;
        if (std::filesystem::remove(item.path, removed)) total -= item.size;
    }
}

void shapeLoopEnvelope(AudioClip& clip) {
    if (clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) return;
    const auto* fmt = reinterpret_cast<const WAVEFORMATEX*>(clip.format.data());
    if (fmt->wBitsPerSample != 16 || !fmt->nBlockAlign || !fmt->nSamplesPerSec || !fmt->nChannels) return;
    const size_t total_frames = clip.samples.size() / fmt->nBlockAlign;
    const double seconds = static_cast<double>(total_frames) / static_cast<double>(fmt->nSamplesPerSec);
    // Only shape short preview clips (< 45 s); full tracks already have natural intros/outros.
    if (seconds <= 3.0 || seconds >= 45.0) return;

    const size_t fade_in = std::min<size_t>(total_frames / 4, static_cast<size_t>(fmt->nSamplesPerSec * 1.2));
    const size_t fade_out = std::min<size_t>(total_frames / 4, static_cast<size_t>(fmt->nSamplesPerSec * 1.5));
    auto* pcm = reinterpret_cast<int16_t*>(clip.samples.data());
    const size_t channels = fmt->nChannels;
    for (size_t f = 0; f < fade_in; ++f) {
        const float gain = static_cast<float>(f) / static_cast<float>(std::max<size_t>(1, fade_in));
        for (size_t c = 0; c < channels; ++c)
            pcm[f * channels + c] = static_cast<int16_t>(std::lround(pcm[f * channels + c] * gain));
    }
    for (size_t i = 0; i < fade_out; ++i) {
        const size_t f = total_frames - 1 - i;
        const float gain = static_cast<float>(i) / static_cast<float>(std::max<size_t>(1, fade_out));
        for (size_t c = 0; c < channels; ++c)
            pcm[f * channels + c] = static_cast<int16_t>(std::lround(pcm[f * channels + c] * gain));
    }
}

double normalizeLoudness(AudioClip& clip) {
    if (clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) return 0;
    const auto* fmt = reinterpret_cast<const WAVEFORMATEX*>(clip.format.data());
    if (fmt->wBitsPerSample != 16 || !fmt->nBlockAlign || !fmt->nSamplesPerSec || !fmt->nChannels) return 0;
    auto* pcm = reinterpret_cast<int16_t*>(clip.samples.data());
    const size_t count = clip.samples.size() / sizeof(int16_t);
    // Energy per 400 ms block; blocks under -50 dBFS (silence, fades) and 10 dB under the rest's mean are left out,
    // so a quiet intro or a gap does not make a track look quieter than it sounds.
    const size_t block = std::max<size_t>(1, static_cast<size_t>(fmt->nSamplesPerSec) * fmt->nChannels * 2 / 5);
    std::vector<double> energy;
    energy.reserve(count / block + 1);
    for (size_t at = 0; at < count; at += block) {
        const size_t end = std::min(count, at + block);
        double sum = 0;
        for (size_t i = at; i < end; ++i) { const double v = pcm[i] / 32768.0; sum += v * v; }
        energy.push_back(sum / static_cast<double>(end - at));
    }
    const double floor_abs = std::pow(10.0, -50.0 / 10.0);
    const auto meanAbove = [&](double floor) {
        double sum = 0; size_t used = 0;
        for (const double e : energy) if (e >= floor) { sum += e; ++used; }
        return used ? sum / static_cast<double>(used) : 0.0;
    };
    const double first = meanAbove(floor_abs);
    if (first <= 0) return 0; // Silence throughout: nothing to bring up.
    const double mean = std::max(meanAbove(std::max(floor_abs, first * 0.1)), first);
    const double loudness = 10.0 * std::log10(mean);
    const double gain_db = std::clamp(-18.0 - loudness, -12.0, 12.0);
    if (std::abs(gain_db) < 0.5) return 0;
    const double gain = std::pow(10.0, gain_db / 20.0);
    // Past 0.8 of full scale a soft knee (tanh) bends the louder peaks under 1.0: no hard clipping.
    constexpr double knee = 0.8, room = 1.0 - knee;
    for (size_t i = 0; i < count; ++i) {
        double v = pcm[i] / 32768.0 * gain;
        const double a = std::abs(v);
        if (a > knee) v = std::copysign(knee + room * std::tanh((a - knee) / room), v);
        pcm[i] = static_cast<int16_t>(std::clamp(std::lround(v * 32767.0), -32768L, 32767L));
    }
    return gain_db;
}

std::optional<std::string> youtubeId(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
    while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);
    const auto narrow = [](std::wstring_view part) {
        std::string id;
        for (const wchar_t ch : part) { if (ch > 127) return std::string{}; id += static_cast<char>(ch); }
        return id;
    };
    if (const auto bare = narrow(text); validYoutubeId(bare)) return bare;
    auto lower = lowerFold(text);
    if (lower.size() != text.size()) return std::nullopt; // ™ and the like: no link.
    for (const auto* scheme : {L"https://", L"http://"}) if (lower.starts_with(scheme)) { lower.erase(0, std::wcslen(scheme)); text.remove_prefix(std::wcslen(scheme)); }
    const size_t slash = lower.find(L'/');
    if (slash == std::wstring::npos) return std::nullopt;
    auto host = lower.substr(0, slash);
    if (host.starts_with(L"www.")) host.erase(0, 4);
    if (host.starts_with(L"m.")) host.erase(0, 2);
    const auto path = text.substr(slash);
    const auto take = [&](std::wstring_view from) -> std::optional<std::string> {
        const size_t end = std::min(from.find_first_of(L"?&#/"), from.size());
        if (auto id = narrow(from.substr(0, end)); validYoutubeId(id)) return id;
        return std::nullopt;
    };
    if (host == L"youtu.be") return take(path.substr(1));
    if (host != L"youtube.com" && host != L"music.youtube.com" && host != L"youtube-nocookie.com") return std::nullopt;
    for (const auto* prefix : {L"/shorts/", L"/embed/", L"/live/", L"/v/"})
        if (path.starts_with(prefix)) return take(path.substr(std::wcslen(prefix)));
    if (!path.starts_with(L"/watch")) return std::nullopt;
    for (size_t at = path.find(L'?'); at != std::wstring_view::npos; at = path.find(L'&', at + 1))
        if (path.substr(at + 1).starts_with(L"v=")) return take(path.substr(at + 3));
    return std::nullopt;
}

std::wstring youtubeUrl(std::string_view id) {
    return L"https://www.youtube.com/watch?v=" + text_encoding::wideLenient(std::string(id));
}

std::optional<Track> readTrack(const std::filesystem::path& folder, std::string_view cache_key) {
    const auto stem = sanitizeCacheKey(cache_key);
    if (folder.empty() || stem.empty()) return std::nullopt;
    // Format: "<source> <0|1 picked> <id or ->\n<title, UTF-8>"
    const auto text = file_io::readText(folder / (stem + L".track"), 4096);
    std::istringstream in(text);
    Track track;
    int picked = 0;
    if (!(in >> track.source >> picked >> track.id) || track.source.empty()) return std::nullopt;
    if (track.id == "-") track.id.clear();
    if (!track.id.empty() && !validYoutubeId(track.id)) return std::nullopt;
    track.picked = picked != 0;
    std::string title;
    std::getline(in >> std::ws, title);
    track.title = text_encoding::wideLenient(title);
    return track;
}

bool writeTrack(const std::filesystem::path& folder, std::string_view cache_key, const Track& track) {
    const auto stem = sanitizeCacheKey(cache_key);
    if (folder.empty() || stem.empty() || track.source.empty() || track.source.find_first_of(" \r\n") != std::string::npos ||
        (!track.id.empty() && !validYoutubeId(track.id))) return false;
    auto title = text_encoding::utf8Lenient(track.title);
    std::replace(title.begin(), title.end(), '\n', ' ');
    std::replace(title.begin(), title.end(), '\r', ' ');
    return atomic_file::write(folder / (stem + L".track"),
                              track.source + (track.picked ? " 1 " : " 0 ") + (track.id.empty() ? std::string("-") : track.id) + "\n" + title + "\n");
}

std::vector<YoutubeCandidate> searchYoutube(const std::filesystem::path& ytdlp, const std::filesystem::path& folder,
                                            const std::wstring& query, int count, const RunProcess& run, const std::function<bool()>& cancel) {
    if (ytdlp.empty() || query.empty() || !run) return {};
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const bool link = youtubeId(query).has_value();
    const std::wstring target = link ? youtubeUrl(*youtubeId(query)) : L"ytsearch" + std::to_wstring(std::clamp(count, 1, 20)) + L":" + query;
    const auto found = run(ytdlp, folder,
                           {L"--flat-playlist", L"--dump-single-json", L"--no-warnings", L"--no-playlist", L"--socket-timeout", L"10", target},
                           cancel);
    if (!found.ok || found.output.empty()) return {};
    auto results = parseYoutubeSearch(found.output);
    if (results.size() > static_cast<size_t>(std::max(count, 1))) results.resize(static_cast<size_t>(std::max(count, 1)));
    return results;
}

bool downloadYoutube(const std::filesystem::path& ytdlp, const std::filesystem::path& folder, std::string_view id,
                     const std::filesystem::path& target, const RunProcess& run, const std::function<bool()>& cancel) {
    if (ytdlp.empty() || !validYoutubeId(id) || target.empty() || !run) return false;
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    const auto part = nextTempPart(target);
    std::filesystem::remove(part, ec);
    const auto dl = run(ytdlp, folder,
                        {L"--no-playlist", L"--no-warnings", L"--no-part",
                         L"--socket-timeout", L"15", L"--max-filesize", L"15M",
                         L"-f", L"bestaudio[ext=m4a]/bestaudio[ext=mp4]/140",
                         L"-o", part.wstring(), youtubeUrl(id)},
                        cancel);
    if (!(cancel && cancel()) && dl.ok && validAudioFile(part) && atomic_file::replace(part, target)) return true;
    std::filesystem::remove(part, ec);
    return false;
}

std::filesystem::path previewFile(const std::filesystem::path& folder, std::string_view id) {
    if (folder.empty() || !validYoutubeId(id)) return {};
    return folder / L"preview" / (text_encoding::wideLenient(std::string(id)) + L".m4a");
}

void clearPreviews(const std::filesystem::path& folder) {
    if (folder.empty()) return;
    std::error_code ec;
    std::filesystem::remove_all(folder / L"preview", ec);
}

bool pickTrack(const std::filesystem::path& folder, std::string_view cache_key, const std::filesystem::path& audio, const Track& track) {
    const auto stem = sanitizeCacheKey(cache_key);
    if (folder.empty() || stem.empty() || !validAudioFile(audio)) return false;
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto target = folder / (stem + L".m4a");
    const auto part = nextTempPart(target);
    if (!std::filesystem::copy_file(audio, part, std::filesystem::copy_options::overwrite_existing, ec)) return false;
    forgetTrack(folder, cache_key);
    if (!atomic_file::replace(part, target)) { std::filesystem::remove(part, ec); return false; }
    std::filesystem::remove(folder / (stem + L".none"), ec);
    return writeTrack(folder, cache_key, track);
}

void forgetTrack(const std::filesystem::path& folder, std::string_view cache_key) {
    const auto stem = sanitizeCacheKey(cache_key);
    if (folder.empty() || stem.empty()) return;
    std::error_code ec;
    for (const auto* ext : {L".m4a", L".mp3", L".flac", L".wav", L".ogg", L".wma", L".track"}) std::filesystem::remove(folder / (stem + ext), ec);
}

ResolveResult resolveGameMusic(const ResolveOptions& options) {
    const auto folder = options.folder.empty() ? musicFolder(options.config_root) : options.folder;
    const auto stem = sanitizeCacheKey(options.cache_key);
    const auto title = cleanTitle(options.title);
    if (folder.empty() || stem.empty() || title.empty()) return {};

    const auto cancelled = [&] { return options.cancel && options.cancel(); };
    if (cancelled()) return {};

    // "Bez muzyki" (Właściwości gry → Muzyka): no track at all, not even another copy's.
    const auto own = readTrack(folder, options.cache_key);
    if (own && own->picked && own->id.empty()) return {};

    // 1. Cached or user-placed file on disk wins immediately: the game's own, else another copy's
    //    (the same game from another store or console shares its soundtrack).
    if (auto existing = findCachedFile(folder, stem); !existing.empty())
        return {std::move(existing), ResolveResult::Source::cache, false};
    for (const auto& other : options.shared_keys) {
        const auto other_stem = sanitizeCacheKey(other);
        if (other_stem.empty() || other_stem == stem) continue;
        if (auto existing = findCachedFile(folder, other_stem); !existing.empty())
            return {std::move(existing), ResolveResult::Source::cache, false};
    }

    const auto ytdlp = options.allow_ytdlp
                           ? (!options.ytdlp_override.empty() ? options.ytdlp_override : findYtDlp(options.config_root))
                           : std::filesystem::path{};
    const bool has_ytdlp = !ytdlp.empty();

    const auto marker = folder / (stem + L".none");
    if (hasFreshMissMarker(marker, has_ytdlp, title)) return {{}, ResolveResult::Source::none, !has_ytdlp};

    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto target = folder / (stem + L".m4a");

    const auto run = options.run_process
                         ? options.run_process
                         : [](const std::filesystem::path& exe, const std::filesystem::path& cwd,
                              const std::vector<std::wstring>& args, const std::function<bool()>& cancel) {
                               return helper_process::run(exe, cwd, args, {}, cancel);
                           };

    // 2. The player's pick (Właściwości gry → Muzyka) the cache lost: the same video again.
    if (own && own->picked) {
        if (has_ytdlp && !cancelled() && downloadYoutube(ytdlp, folder, own->id, target, run, cancelled)) {
            trimCache(folder, options.limit_bytes);
            return {target, ResolveResult::Source::youtube, false};
        }
        return {{}, ResolveResult::Source::none, !has_ytdlp}; // Never another track in its place.
    }

    // 3. Primary source: YouTube via yt-dlp (direct M4A audio stream, no FFmpeg needed).
    if (has_ytdlp && !cancelled()) {
        std::optional<YoutubeCandidate> chosen;
        for (const auto* suffix : {L" main theme ost", L" soundtrack"}) {
            if (cancelled()) return {};
            const std::wstring query = std::wstring(L"ytsearch5:") + title + suffix;
            const auto search = run(ytdlp, folder,
                                    {L"--flat-playlist", L"--dump-single-json", L"--no-warnings",
                                     L"--no-playlist", L"--socket-timeout", L"10", query},
                                    cancelled);
            if (cancelled()) return {};
            if (!search.ok || search.output.empty()) continue;
            const auto candidates = parseYoutubeSearch(search.output);
            chosen = pickYoutubeCandidate(title, candidates);
            if (chosen) break;
        }
        if (chosen && !cancelled()) {
            const auto part = nextTempPart(target);
            std::filesystem::remove(part, ec);
            const std::wstring url = L"https://www.youtube.com/watch?v=" + text_encoding::wideLenient(chosen->id);
            const auto dl = run(ytdlp, folder,
                                {L"--no-playlist", L"--no-warnings", L"--no-part",
                                 L"--socket-timeout", L"15", L"--max-filesize", L"15M",
                                 L"-f", L"bestaudio[ext=m4a]/bestaudio[ext=mp4]/140",
                                 L"-o", part.wstring(), url},
                                cancelled);
            if (cancelled()) {
                std::filesystem::remove(part, ec);
                return {};
            }
            if (dl.ok && validAudioFile(part) && atomic_file::replace(part, target)) {
                std::filesystem::remove(marker, ec);
                writeTrack(folder, options.cache_key, {"youtube", chosen->id, text_encoding::wideLenient(chosen->title), false});
                trimCache(folder, options.limit_bytes);
                return {target, ResolveResult::Source::youtube, false};
            }
            std::filesystem::remove(part, ec);
        }
    }

    // 4. Zero-dependency fallback: Apple iTunes Search API (official OST 30-second M4A previews).
    if (options.allow_itunes && !cancelled()) {
        const auto get = options.http_get
                             ? options.http_get
                             : [](const std::wstring& u, const std::wstring& h, size_t m) { return httpGet(u, h, m); };
        const auto dl = options.download_file
                            ? options.download_file
                            : [](const std::wstring& u, const std::wstring& h, const std::filesystem::path& f,
                                 size_t m, uint32_t t) { return httpDownloadFile(u, h, f, m, t, false); };

        const std::wstring encoded = url_encoding::component(title + L" soundtrack");
        const std::wstring search_url = L"https://itunes.apple.com/search?term=" + encoded +
                                        L"&media=music&entity=song&limit=12";
        const auto response = get(search_url, L"Accept: application/json\r\n", 1024 * 1024);
        if (!cancelled() && response.status == 200 && !response.body.empty()) {
            const auto candidates = parseItunesSearch(std::string_view(
                reinterpret_cast<const char*>(response.body.data()), response.body.size()));
            if (const auto chosen = pickItunesCandidate(title, candidates)) {
                const auto part = nextTempPart(target);
                std::filesystem::remove(part, ec);
                const auto audio = dl(chosen->preview_url, L"Accept: audio/mp4, audio/*\r\n", part,
                                      max_audio_download_bytes, 30 * 1000);
                if (cancelled()) {
                    std::filesystem::remove(part, ec);
                    return {};
                }
                if (audio.status == 200 && validAudioFile(part) && atomic_file::replace(part, target)) {
                    std::filesystem::remove(marker, ec);
                    writeTrack(folder, options.cache_key, {"itunes", {}, chosen->track + (chosen->artist.empty() ? L"" : L" · " + chosen->artist), false});
                    trimCache(folder, options.limit_bytes);
                    return {target, ResolveResult::Source::itunes, !has_ytdlp};
                }
                std::filesystem::remove(part, ec);
            }
        }
    }

    if (!cancelled()) writeMissMarker(marker, has_ytdlp, title);
    return {{}, ResolveResult::Source::none, !has_ytdlp};
}

} // namespace game_music
