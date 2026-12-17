#include "soundtrack_catalog.hpp"
#include "../net/json.hpp"
#include "../net/url_encoding.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <unordered_set>

namespace soundtrack_catalog {
namespace {

std::wstring wide(std::string_view s) { return text_encoding::wideLenient(s); }
std::string utf8(std::wstring_view s) { return text_encoding::utf8(s); }

double numberField(const json::Value* v) {
    if (!v) return 0.0;
    if (v->type == json::Value::Type::number) return v->numeric;
    return 0.0;
}

bool validPlaylistId(std::string_view id) {
    if (id.size() < 10 || id.size() > 80) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

bool validVideoId(std::string_view id) {
    if (id.size() != 11) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

std::wstring lowerClean(std::wstring_view text) {
    std::wstring out;
    out.reserve(text.size());
    bool space = true;
    for (wchar_t ch : text) {
        if (std::iswalnum(ch)) {
            out.push_back(static_cast<wchar_t>(std::towlower(ch)));
            space = false;
        } else if (!space) {
            out.push_back(L' ');
            space = true;
        }
    }
    if (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

std::vector<std::wstring> words(std::wstring_view clean) {
    std::vector<std::wstring> out;
    size_t pos = 0;
    while (pos < clean.size()) {
        while (pos < clean.size() && clean[pos] == L' ') ++pos;
        const size_t start = pos;
        while (pos < clean.size() && clean[pos] != L' ') ++pos;
        if (pos > start) out.emplace_back(clean.substr(start, pos - start));
    }
    return out;
}

bool containsAny(std::wstring_view hay, std::initializer_list<const wchar_t*> needles) {
    for (const auto* n : needles) if (hay.find(n) != std::wstring_view::npos) return true;
    return false;
}

json::Value serializeTrack(const Track& t) {
    auto o = json::object();
    o.properties["id"] = json::string(t.id);
    o.properties["title"] = json::string(utf8(t.title));
    if (!t.artist.empty()) o.properties["artist"] = json::string(utf8(t.artist));
    if (t.duration > 0.0) o.properties["duration"] = json::number(t.duration);
    if (t.start_sec > 0.0) o.properties["start_sec"] = json::number(t.start_sec);
    if (t.end_sec > 0.0) o.properties["end_sec"] = json::number(t.end_sec);
    if (!t.youtube_id.empty()) o.properties["youtube_id"] = json::string(t.youtube_id);
    if (!t.local_file.empty()) o.properties["local_file"] = json::string(utf8(t.local_file.wstring()));
    return o;
}

Track deserializeTrack(const json::Value& v) {
    Track t;
    if (v.type != json::Value::Type::object) return t;
    if (const auto* p = v.get("id")) t.id = p->stringOr();
    if (const auto* p = v.get("title")) t.title = wide(p->stringOr());
    if (const auto* p = v.get("artist")) t.artist = wide(p->stringOr());
    t.duration = numberField(v.get("duration"));
    t.start_sec = numberField(v.get("start_sec"));
    t.end_sec = numberField(v.get("end_sec"));
    if (const auto* p = v.get("youtube_id")) t.youtube_id = p->stringOr();
    if (const auto* p = v.get("local_file")) {
        const auto s = p->stringOr();
        if (!s.empty()) t.local_file = std::filesystem::path(wide(s));
    }
    return t;
}

json::Value serializeAlbum(const Album& a, bool include_tracks) {
    auto o = json::object();
    o.properties["id"] = json::string(a.id);
    o.properties["title"] = json::string(utf8(a.title));
    if (!a.subtitle.empty()) o.properties["subtitle"] = json::string(utf8(a.subtitle));
    if (!a.game_key.empty()) o.properties["game_key"] = json::string(a.game_key);
    if (a.steam_appid) o.properties["steam_appid"] = json::number(static_cast<double>(a.steam_appid));
    if (a.parent_steam_appid) o.properties["parent_steam_appid"] = json::number(static_cast<double>(a.parent_steam_appid));
    if (a.steam_installed) o.properties["steam_installed"] = json::boolean(true);
    if (a.steam_owned) o.properties["steam_owned"] = json::boolean(true);
    if (!a.source.empty()) o.properties["source"] = json::string(a.source);
    if (!a.youtube_url.empty()) o.properties["youtube_url"] = json::string(a.youtube_url);
    if (!a.cover_file.empty()) o.properties["cover_file"] = json::string(utf8(a.cover_file.wstring()));
    if (include_tracks && !a.tracks.empty()) {
        auto arr = json::array();
        arr.elements.reserve(a.tracks.size());
        for (const auto& t : a.tracks) arr.elements.push_back(serializeTrack(t));
        o.properties["tracks"] = std::move(arr);
    }
    return o;
}

Album deserializeAlbum(const json::Value& v) {
    Album a;
    if (v.type != json::Value::Type::object) return a;
    if (const auto* p = v.get("id")) a.id = p->stringOr();
    if (const auto* p = v.get("title")) a.title = wide(p->stringOr());
    if (const auto* p = v.get("subtitle")) a.subtitle = wide(p->stringOr());
    if (const auto* p = v.get("game_key")) a.game_key = p->stringOr();
    a.steam_appid = static_cast<uint32_t>(std::max(0.0, numberField(v.get("steam_appid"))));
    a.parent_steam_appid = static_cast<uint32_t>(std::max(0.0, numberField(v.get("parent_steam_appid"))));
    if (const auto* p = v.get("steam_installed"); p && p->type == json::Value::Type::boolean) a.steam_installed = p->flag;
    if (const auto* p = v.get("steam_owned"); p && p->type == json::Value::Type::boolean) a.steam_owned = p->flag;
    if (const auto* p = v.get("source")) a.source = p->stringOr();
    if (const auto* p = v.get("youtube_url")) a.youtube_url = p->stringOr();
    if (const auto* p = v.get("cover_file")) {
        const auto s = p->stringOr();
        if (!s.empty()) a.cover_file = std::filesystem::path(wide(s));
    }
    if (const auto* arr = v.get("tracks"); arr && arr->type == json::Value::Type::array) {
        a.tracks.reserve(arr->elements.size());
        for (const auto& item : arr->elements) {
            auto t = deserializeTrack(item);
            if (!t.title.empty() && (!t.youtube_id.empty() || !t.local_file.empty())) a.tracks.push_back(std::move(t));
        }
    }
    return a;
}

std::vector<Track> extractChapters(const json::Value& root, const std::string& video_id, const std::wstring& artist) {
    std::vector<Track> out;
    const auto* chapters = root.get("chapters");
    if (!chapters || chapters->type != json::Value::Type::array || chapters->elements.size() < 2) return out;
    out.reserve(chapters->elements.size());
    for (size_t i = 0; i < chapters->elements.size(); ++i) {
        const auto& ch = chapters->elements[i];
        if (ch.type != json::Value::Type::object) continue;
        const double start = numberField(ch.get("start_time"));
        const double end = numberField(ch.get("end_time"));
        const auto title = ch.get("title") ? wide(ch.get("title")->stringOr()) : std::wstring{};
        if (title.empty()) continue;
        Track t;
        t.id = "yt:" + video_id + "#" + std::to_string(i);
        t.title = title;
        t.artist = artist;
        t.start_sec = std::max(0.0, start);
        t.end_sec = end > t.start_sec ? end : 0.0;
        t.duration = t.end_sec > t.start_sec ? (t.end_sec - t.start_sec) : 0.0;
        t.youtube_id = video_id;
        out.push_back(std::move(t));
    }
    return out;
}

// Extracts an explicit track number from common OST title formats:
// "01. Song", "01 - Song", "#01 Song", "Hades II - 34. Song", "Hades II OST - 01 Song", "Track 02 - Song".
std::optional<int> extractTitleTrackNumber(std::wstring_view title) {
    auto parseDigitsAt = [&](size_t pos) -> std::optional<std::pair<int, size_t>> {
        if (pos >= title.size() || !std::iswdigit(title[pos])) return std::nullopt;
        size_t end = pos;
        int val = 0;
        while (end < title.size() && std::iswdigit(title[end]) && end - pos < 4) {
            val = val * 10 + (title[end] - L'0');
            ++end;
        }
        if (end == pos || val <= 0 || val > 500) return std::nullopt;
        // Reject years like "2024" or durations like "01:23".
        if (end < title.size() && title[end] == L':') return std::nullopt;
        return std::pair{val, end};
    };

    // 1. Leading number: "01. ...", "01 - ...", "#01 ...", "(01) ...", "Track 01 ..."
    size_t p = 0;
    while (p < title.size() && (title[p] == L' ' || title[p] == L'#' || title[p] == L'[' || title[p] == L'(')) ++p;
    if (unicode_text::startsWithIgnoreCase(title.substr(p), L"track ")) p += 6;
    if (const auto d = parseDigitsAt(p)) {
        const size_t e = d->second;
        if (e < title.size() && (title[e] == L'.' || title[e] == L'-' || title[e] == L')' || title[e] == L']' || title[e] == L' ')) {
            // Require separator (or space followed by "-" / ".") or 2+ digits / leading "#".
            if (title[e] != L' ' || (e + 1 < title.size() && (title[e + 1] == L'-' || title[e + 1] == L'|' || title[e + 1] == L'–')) ||
                (e - p >= 2) || p > 0) {
                return d->first;
            }
        }
    }

    // 2. Embedded number after a separator: "Hades II OST - 01. Title", "Game Soundtrack | 34 - Title"
    for (size_t i = 0; i + 3 < title.size(); ++i) {
        if (title[i] != L'-' && title[i] != L'|' && title[i] != L'–' && title[i] != L':' && title[i] != L'#') continue;
        size_t q = i + 1;
        while (q < title.size() && title[q] == L' ') ++q;
        if (unicode_text::startsWithIgnoreCase(title.substr(q), L"track ")) q += 6;
        if (const auto d = parseDigitsAt(q)) {
            const size_t e = d->second;
            if (e < title.size() && (title[e] == L'.' || title[e] == L' ' || title[e] == L'-' || title[e] == L')')) {
                if (title[e] == L'.' || title[e] == L'-' || title[i] == L'#' || (e - q >= 2))
                    return d->first;
            }
        }
    }
    return std::nullopt;
}

// YouTube OST playlists are frequently uploaded newest-first (e.g. 34, 33, ..., 01).
// When >= 60% of tracks carry explicit track numbers and are out of ascending order, sort ascending.
void maybeNormalizeTrackOrder(std::vector<Track>& tracks) {
    if (tracks.size() < 3) return;
    struct Keyed {
        size_t idx = 0;
        std::optional<int> num;
    };
    std::vector<Keyed> keys;
    keys.reserve(tracks.size());
    size_t numbered = 0;
    int first_num = -1, last_num = -1;
    size_t inversions = 0;
    int prev_num = -1;
    for (size_t i = 0; i < tracks.size(); ++i) {
        const auto n = extractTitleTrackNumber(tracks[i].title);
        keys.push_back({i, n});
        if (n) {
            ++numbered;
            if (first_num < 0) first_num = *n;
            last_num = *n;
            if (prev_num >= 0 && *n < prev_num) ++inversions;
            prev_num = *n;
        }
    }
    if (numbered * 5 < tracks.size() * 3) return; // < 60% numbered: keep curated playlist order.
    if (inversions == 0) return;                  // Already ascending!
    // Only reorder when clearly descending (e.g. 34..01) or substantially scrambled.
    if (first_num <= last_num && inversions * 3 < numbered) return;

    std::vector<size_t> order(tracks.size());
    for (size_t i = 0; i < tracks.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const auto& na = keys[a].num;
        const auto& nb = keys[b].num;
        if (na && nb) return *na < *nb;
        if (na != nb) return na.has_value();
        return a < b;
    });
    std::vector<Track> reordered;
    reordered.reserve(tracks.size());
    for (const size_t i : order) reordered.push_back(std::move(tracks[i]));
    tracks = std::move(reordered);
}

} // namespace

std::optional<std::string> youtubePlaylistId(std::wstring_view text) {
    const auto s = utf8(text);
    const auto pos = s.find("list=");
    if (pos == std::string::npos) return std::nullopt;
    const size_t start = pos + 5;
    size_t end = start;
    while (end < s.size() && s[end] != '&' && s[end] != '#' && s[end] != ' ' && s[end] != '\r' && s[end] != '\n') ++end;
    const auto id = s.substr(start, end - start);
    if (!validPlaylistId(id)) return std::nullopt;
    return id;
}

std::vector<SearchItem> parseSearchJson(std::string_view json_text, bool assume_playlist) {
    std::vector<SearchItem> out;
    const auto parsed = json::parse(json_text, 4 * 1024 * 1024);
    if (!parsed || parsed->type != json::Value::Type::object) return out;

    const auto parseOne = [&](const json::Value& obj) {
        if (obj.type != json::Value::Type::object) return;
        const auto id = obj.get("id") ? obj.get("id")->stringOr() : std::string{};
        const auto title = obj.get("title") ? wide(obj.get("title")->stringOr()) : std::wstring{};
        if (id.empty() || title.empty() || title == L"[Deleted video]" || title == L"[Private video]") return;
        std::wstring channel;
        if (const auto* c = obj.get("channel")) channel = wide(c->stringOr());
        if (channel.empty()) if (const auto* c = obj.get("uploader")) channel = wide(c->stringOr());
        const auto url_raw = obj.get("url") ? obj.get("url")->stringOr() : std::string{};
        const auto type_raw = obj.get("_type") ? obj.get("_type")->stringOr() : std::string{};
        const bool is_pl = type_raw == "playlist" ||
                           url_raw.find("list=") != std::string::npos ||
                           (!validVideoId(id) && (assume_playlist || validPlaylistId(id)));
        SearchItem item;
        item.id = id;
        item.title = title;
        item.channel = std::move(channel);
        item.duration = numberField(obj.get("duration"));
        item.track_count = obj.get("playlist_count") ? obj.get("playlist_count")->intOr(0) : 0;
        item.is_playlist = is_pl;
        if (is_pl) item.url = "https://www.youtube.com/playlist?list=" + id;
        else item.url = "https://www.youtube.com/watch?v=" + id;
        out.push_back(std::move(item));
    };

    if (const auto* entries = parsed->get("entries"); entries && entries->type == json::Value::Type::array) {
        for (const auto& entry : entries->elements) parseOne(entry);
    } else {
        parseOne(*parsed);
    }
    return out;
}

std::vector<Track> parseAlbumTracksJson(std::string_view json_text, const std::wstring& fallback_artist) {
    std::vector<Track> out;
    const auto parsed = json::parse(json_text, 8 * 1024 * 1024);
    if (!parsed || parsed->type != json::Value::Type::object) return out;

    const auto root_channel = [&] {
        if (const auto* c = parsed->get("channel"); c && !c->stringOr().empty()) return wide(c->stringOr());
        if (const auto* c = parsed->get("uploader"); c && !c->stringOr().empty()) return wide(c->stringOr());
        return fallback_artist;
    }();

    if (const auto* entries = parsed->get("entries"); entries && entries->type == json::Value::Type::array) {
        out.reserve(entries->elements.size());
        for (const auto& entry : entries->elements) {
            if (entry.type != json::Value::Type::object) continue;
            const auto id = entry.get("id") ? entry.get("id")->stringOr() : std::string{};
            const auto title = entry.get("title") ? wide(entry.get("title")->stringOr()) : std::wstring{};
            if (!validVideoId(id) || title.empty() || title == L"[Deleted video]" || title == L"[Private video]") continue;
            std::wstring artist;
            if (const auto* c = entry.get("channel")) artist = wide(c->stringOr());
            if (artist.empty()) if (const auto* c = entry.get("uploader")) artist = wide(c->stringOr());
            if (artist.empty()) artist = root_channel;
            Track t;
            t.id = id;
            t.title = title;
            t.artist = std::move(artist);
            t.duration = numberField(entry.get("duration"));
            t.youtube_id = id;
            out.push_back(std::move(t));
        }
        maybeNormalizeTrackOrder(out);
        return out;
    }

    // Single video: prefer chapters if present (Full OST videos), else a single track.
    const auto id = parsed->get("id") ? parsed->get("id")->stringOr() : std::string{};
    if (!validVideoId(id)) return out;
    auto chapters = extractChapters(*parsed, id, root_channel);
    if (!chapters.empty()) return chapters;
    const auto title = parsed->get("title") ? wide(parsed->get("title")->stringOr()) : std::wstring{};
    if (title.empty()) return out;
    Track t;
    t.id = id;
    t.title = title;
    t.artist = root_channel;
    t.duration = numberField(parsed->get("duration"));
    t.youtube_id = id;
    out.push_back(std::move(t));
    return out;
}

std::optional<StreamInfo> parseStreamInfoJson(std::string_view json_text) {
    const auto parsed = json::parse(json_text, 4 * 1024 * 1024);
    if (!parsed || parsed->type != json::Value::Type::object) return std::nullopt;
    const auto url = parsed->get("url") ? parsed->get("url")->stringOr() : std::string{};
    if (url.empty()) return std::nullopt;

    StreamInfo info;
    info.url = wide(url);
    info.duration = numberField(parsed->get("duration"));
    if (const auto* headers = parsed->get("http_headers"); headers && headers->type == json::Value::Type::object) {
        std::wstring joined;
        for (const auto& [k, v] : headers->properties) {
            const auto val = v.stringOr();
            if (k.empty() || val.empty()) continue;
            joined += wide(k) + L": " + wide(val) + L"\r\n";
        }
        info.headers = std::move(joined);
    }
    const auto id = parsed->get("id") ? parsed->get("id")->stringOr() : std::string{};
    const auto artist = parsed->get("channel") ? wide(parsed->get("channel")->stringOr())
                      : parsed->get("uploader") ? wide(parsed->get("uploader")->stringOr()) : std::wstring{};
    if (validVideoId(id)) info.chapters = extractChapters(*parsed, id, artist);
    return info;
}

std::vector<std::pair<std::string, StreamInfo>> parseStreamPrintLines(std::string_view output) {
    std::vector<std::pair<std::string, StreamInfo>> out;
    size_t pos = 0;
    while (pos < output.size()) {
        size_t end = output.find('\n', pos);
        if (end == std::string_view::npos) end = output.size();
        std::string_view line = output.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;

        const size_t t1 = line.find('\t');
        if (t1 == std::string_view::npos) continue;
        const size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string_view::npos) continue;
        const size_t t3 = line.find('\t', t2 + 1);

        const std::string_view id = line.substr(0, t1);
        const std::string_view dur_s = line.substr(t1 + 1, t2 - t1 - 1);
        const std::string_view url = t3 == std::string_view::npos ? line.substr(t2 + 1) : line.substr(t2 + 1, t3 - t2 - 1);
        const std::string_view hdrs_json = t3 == std::string_view::npos ? std::string_view{} : line.substr(t3 + 1);

        if (!validVideoId(id) || url.empty() || url == "NA" ||
            (!url.starts_with("http://") && !url.starts_with("https://")))
            continue;

        StreamInfo info;
        info.url = wide(url);
        if (!dur_s.empty() && dur_s != "NA") {
            try { info.duration = std::max(0.0, std::stod(std::string(dur_s))); } catch (...) {}
        }
        if (!hdrs_json.empty() && hdrs_json != "NA" && hdrs_json.front() == '{') {
            if (const auto parsed = json::parse(hdrs_json, 64 * 1024); parsed && parsed->type == json::Value::Type::object) {
                std::wstring joined;
                for (const auto& [k, v] : parsed->properties) {
                    const auto val = v.stringOr();
                    if (k.empty() || val.empty()) continue;
                    joined += wide(k) + L": " + wide(val) + L"\r\n";
                }
                info.headers = std::move(joined);
            }
        }
        out.emplace_back(std::string(id), std::move(info));
    }
    return out;
}

int scoreSearchItem(std::wstring_view clean_game_title, const SearchItem& item) {
    const auto title_l = lowerClean(item.title);
    const auto chan_l = lowerClean(item.channel);
    const auto game_l = lowerClean(clean_game_title);
    if (title_l.empty() || game_l.empty()) return -100;

    // Reject spammy / non-OST content.
    if (containsAny(title_l, {L"10 hour", L"10 hours", L"1 hour", L"reaction", L"review", L"gameplay",
                              L"walkthrough", L"playthrough", L"trailer", L"karaoke", L"nightcore",
                              L"slowed", L"reverb", L"8d audio", L"piano tutorial", L"synthesia"}))
        return -50;
    if (!item.is_playlist && item.duration > 0.0 && item.duration < 25.0) return -30;

    int score = 0;
    const auto gw = words(game_l);
    int matched = 0;
    for (const auto& w : gw) {
        if (w.size() <= 1) continue;
        if (title_l.find(w) != std::wstring::npos) ++matched;
    }
    if (!gw.empty()) {
        if (matched == 0) return -40;
        score += (matched * 40) / static_cast<int>(gw.size());
    }
    if (title_l.find(game_l) != std::wstring::npos) score += 25;

    if (item.is_playlist) score += 50; // Strongly favor full OST playlists over single videos / compilations.
    if (containsAny(title_l, {L"original soundtrack", L"official soundtrack", L"complete soundtrack", L"full ost", L"full soundtrack"}))
        score += 30;
    else if (containsAny(title_l, {L"soundtrack", L"ost", L"score", L"bgm"}))
        score += 18;

    if (containsAny(chan_l, {L"topic", L"official", L"soundtrack", L"ost", L"music"})) score += 10;
    if (!item.is_playlist && item.duration >= 900.0 && item.duration <= 14400.0) score += 14; // Full OST video (likely chapters).
    if (containsAny(title_l, {L"cover", L"remix", L"metal", L"lofi", L"lo fi", L"acoustic", L"orchestral cover"}))
        score -= 22;
    return score;
}

std::vector<SearchItem> searchGameSoundtracks(const std::filesystem::path& ytdlp,
                                              const std::filesystem::path& work_dir,
                                              const std::wstring& game_title,
                                              const game_music::RunProcess& run,
                                              const std::function<bool()>& cancel) {
    std::vector<SearchItem> combined;
    if (ytdlp.empty() || !run || (cancel && cancel())) return combined;
    const auto clean = game_music::cleanTitle(game_title);
    if (clean.empty()) return combined;

    std::unordered_set<std::string> seen;
    const auto append = [&](std::vector<SearchItem> items) {
        for (auto& item : items) {
            if (seen.insert(item.id).second) combined.push_back(std::move(item));
        }
    };

    // 1. Playlists search for "<title> original soundtrack" (and "<title> ost" if fewer than 4 playlists returned)
    // so full OST playlists always dominate both primary pick and "Inna wersja YT" alternatives.
    for (const auto* pl_suffix : {L" original soundtrack", L" ost"}) {
        if (cancel && cancel()) break;
        const auto pl_url = L"https://www.youtube.com/results?search_query=" +
                            url_encoding::component(clean + pl_suffix) + L"&sp=EgIQAw%3D%3D";
        const auto res = run(ytdlp, work_dir,
                             {L"--flat-playlist", L"--dump-single-json", L"--no-warnings",
                              L"--playlist-end", L"6", L"--socket-timeout", L"12", pl_url},
                             cancel);
        if (res.ok && !res.output.empty()) append(parseSearchJson(res.output, true));
        size_t pl_count = 0;
        for (const auto& c : combined) if (c.is_playlist) ++pl_count;
        if (pl_count >= 4) break;
    }

    // 2. Videos search for "<title> soundtrack" and "<title> ost".
    for (const auto* suffix : {L" soundtrack", L" ost"}) {
        if (cancel && cancel()) break;
        const std::wstring q = L"ytsearch8:" + clean + suffix;
        const auto res = run(ytdlp, work_dir,
                             {L"--flat-playlist", L"--dump-single-json", L"--no-warnings",
                              L"--no-playlist", L"--socket-timeout", L"12", q},
                             cancel);
        if (res.ok && !res.output.empty()) append(parseSearchJson(res.output, false));
    }

    std::stable_sort(combined.begin(), combined.end(), [&](const SearchItem& a, const SearchItem& b) {
        return scoreSearchItem(clean, a) > scoreSearchItem(clean, b);
    });
    std::erase_if(combined, [&](const SearchItem& item) { return scoreSearchItem(clean, item) < -10; });
    if (combined.size() > 16) combined.resize(16);
    return combined;
}

std::vector<SearchItem> searchQuery(const std::filesystem::path& ytdlp,
                                    const std::filesystem::path& work_dir,
                                    const std::wstring& query,
                                    int count,
                                    const game_music::RunProcess& run,
                                    const std::function<bool()>& cancel) {
    if (ytdlp.empty() || query.empty() || !run || (cancel && cancel())) return {};
    if (const auto pl = youtubePlaylistId(query)) {
        SearchItem item;
        item.id = *pl;
        item.title = L"YouTube Playlist";
        item.is_playlist = true;
        item.url = "https://www.youtube.com/playlist?list=" + *pl;
        return {item};
    }
    if (const auto vid = game_music::youtubeId(query)) {
        const auto res = run(ytdlp, work_dir,
                             {L"--dump-single-json", L"--no-warnings", L"--no-playlist",
                              L"--socket-timeout", L"12", game_music::youtubeUrl(*vid)},
                             cancel);
        if (res.ok && !res.output.empty()) return parseSearchJson(res.output, false);
        return {};
    }

    std::vector<SearchItem> combined;
    std::unordered_set<std::string> seen;
    const auto append = [&](std::vector<SearchItem> items) {
        for (auto& item : items) {
            if (seen.insert(item.id).second) combined.push_back(std::move(item));
        }
    };

    const int n = std::clamp(count, 1, 20);
    const auto res = run(ytdlp, work_dir,
                         {L"--flat-playlist", L"--dump-single-json", L"--no-warnings",
                          L"--no-playlist", L"--socket-timeout", L"12",
                          L"ytsearch" + std::to_wstring(n) + L":" + query},
                         cancel);
    if (res.ok && !res.output.empty()) append(parseSearchJson(res.output, false));

    // Also include top matching playlists when user searches for an album/OST.
    if (!cancel || !cancel()) {
        const auto pl_url = L"https://www.youtube.com/results?search_query=" +
                            url_encoding::component(query) + L"&sp=EgIQAw%3D%3D";
        const auto pl_res = run(ytdlp, work_dir,
                                {L"--flat-playlist", L"--dump-single-json", L"--no-warnings",
                                 L"--playlist-end", L"4", L"--socket-timeout", L"10", pl_url},
                                cancel);
        if (pl_res.ok && !pl_res.output.empty()) {
            auto pls = parseSearchJson(pl_res.output, true);
            for (auto& p : pls) {
                const auto key = "P:" + p.id;
                if (seen.insert(key).second) combined.insert(combined.begin(), std::move(p));
            }
        }
    }
    return combined;
}

std::vector<Track> loadAlbumTracks(const std::filesystem::path& ytdlp,
                                   const std::filesystem::path& work_dir,
                                   const std::string& url,
                                   bool is_playlist,
                                   const std::wstring& fallback_artist,
                                   const game_music::RunProcess& run,
                                   const std::function<bool()>& cancel) {
    if (ytdlp.empty() || url.empty() || !run || (cancel && cancel())) return {};
    std::vector<std::wstring> args;
    if (is_playlist) {
        args = {L"--flat-playlist", L"--dump-single-json", L"--no-warnings",
                L"--playlist-end", L"150", L"--socket-timeout", L"15", wide(url)};
    } else {
        args = {L"--dump-single-json", L"--no-warnings", L"--no-playlist",
                L"--socket-timeout", L"15", wide(url)};
    }
    const auto res = run(ytdlp, work_dir, args, cancel);
    if (!res.ok || res.output.empty()) return {};
    return parseAlbumTracksJson(res.output, fallback_artist);
}

namespace {
constexpr const wchar_t* stream_format_selector =
    L"bestaudio[protocol^=http][protocol!=m3u8_native][protocol!=m3u8][ext=m4a]/"
    L"bestaudio[protocol^=http][protocol!=m3u8_native][protocol!=m3u8][ext=mp4]/"
    L"140/bestaudio[ext=m4a]/bestaudio";
constexpr const wchar_t* stream_print_template = L"%(id)s\t%(duration)s\t%(url)s\t%(http_headers)j";
} // namespace

std::optional<StreamInfo> resolveStreamUrl(const std::filesystem::path& ytdlp,
                                           const std::filesystem::path& work_dir,
                                           std::string_view youtube_id,
                                           const game_music::RunProcess& run,
                                           const std::function<bool()>& cancel) {
    if (ytdlp.empty() || !validVideoId(youtube_id) || !run || (cancel && cancel())) return std::nullopt;
    const auto res = run(ytdlp, work_dir,
                         {L"--no-playlist", L"--no-warnings", L"--socket-timeout", L"15",
                          L"-f", stream_format_selector,
                          L"--print", stream_print_template, game_music::youtubeUrl(youtube_id)},
                         cancel);
    if (res.output.empty()) return std::nullopt;
    auto lines = parseStreamPrintLines(res.output);
    if (!lines.empty()) return std::move(lines.front().second);
    if (res.ok) return parseStreamInfoJson(res.output);
    return std::nullopt;
}

std::vector<std::pair<std::string, StreamInfo>> resolveStreamUrls(const std::filesystem::path& ytdlp,
                                                                  const std::filesystem::path& work_dir,
                                                                  const std::vector<std::string>& youtube_ids,
                                                                  const game_music::RunProcess& run,
                                                                  const std::function<bool()>& cancel) {
    if (ytdlp.empty() || youtube_ids.empty() || !run || (cancel && cancel())) return {};
    std::vector<std::wstring> args = {
        L"--no-playlist", L"--no-warnings", L"--ignore-errors", L"--socket-timeout", L"15",
        L"-f", stream_format_selector,
        L"--print", stream_print_template,
    };
    std::unordered_set<std::string> seen;
    size_t added = 0;
    for (const auto& id : youtube_ids) {
        if (!validVideoId(id) || !seen.insert(id).second) continue;
        args.push_back(game_music::youtubeUrl(id));
        if (++added >= 5) break;
    }
    if (added == 0) return {};
    const auto res = run(ytdlp, work_dir, args, cancel);
    if (res.output.empty()) return {};
    return parseStreamPrintLines(res.output);
}

std::filesystem::path catalogCacheFolder(const std::filesystem::path& config_root) {
    return config_root.empty() ? std::filesystem::path{} : config_root / L"music_catalog";
}

std::filesystem::path sessionStateFile(const std::filesystem::path& config_root) {
    return config_root.empty() ? std::filesystem::path{} : config_root / L"music_player_state.json";
}

bool saveAlbumCache(const std::filesystem::path& config_root, std::string_view cache_id, const Album& album) {
    const auto folder = catalogCacheFolder(config_root);
    const auto stem = game_music::sanitizeCacheKey(cache_id);
    if (folder.empty() || stem.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    auto doc = json::object();
    doc.properties["saved_at"] = json::number(static_cast<double>(unix_time::now()));
    doc.properties["album"] = serializeAlbum(album, true);
    return atomic_file::writeDurable(folder / (stem + L".json"), json::serialize(doc));
}

std::optional<Album> loadAlbumCache(const std::filesystem::path& config_root, std::string_view cache_id, uint64_t max_age_sec) {
    const auto folder = catalogCacheFolder(config_root);
    const auto stem = game_music::sanitizeCacheKey(cache_id);
    if (folder.empty() || stem.empty()) return std::nullopt;
    const auto text = file_io::readText(folder / (stem + L".json"), 2 * 1024 * 1024);
    if (text.empty()) return std::nullopt;
    const auto parsed = json::parse(text, 2 * 1024 * 1024);
    if (!parsed || parsed->type != json::Value::Type::object) return std::nullopt;
    const uint64_t saved_at = static_cast<uint64_t>(std::max(0.0, numberField(parsed->get("saved_at"))));
    const uint64_t now = unix_time::now();
    if (max_age_sec > 0 && saved_at > 0 && now > saved_at && (now - saved_at) > max_age_sec) return std::nullopt;
    const auto* album_node = parsed->get("album");
    if (!album_node) return std::nullopt;
    auto album = deserializeAlbum(*album_node);
    if (album.id.empty() || album.tracks.empty()) return std::nullopt;
    return album;
}

SessionState loadSession(const std::filesystem::path& config_root) {
    SessionState state;
    const auto file = sessionStateFile(config_root);
    if (file.empty()) return state;
    const auto text = file_io::readText(file, 2 * 1024 * 1024);
    if (text.empty()) return state;
    const auto parsed = json::parse(text, 2 * 1024 * 1024);
    if (!parsed || parsed->type != json::Value::Type::object) return state;
    if (const auto* cur = parsed->get("current_album")) state.current_album = deserializeAlbum(*cur);
    if (const auto* idx = parsed->get("track_index")) state.track_index = std::max(0, idx->intOr(0));
    state.position_sec = std::max(0.0, numberField(parsed->get("position_sec")));
    if (const auto* sh = parsed->get("shuffle"); sh && sh->type == json::Value::Type::boolean) state.shuffle = sh->flag;
    if (const auto* rep = parsed->get("repeat")) state.repeat = std::clamp(rep->intOr(0), 0, 2);
    if (const auto* favs = parsed->get("favorites"); favs && favs->type == json::Value::Type::array) {
        for (const auto& f : favs->elements) if (const auto s = f.stringOr(); !s.empty()) state.favorites.push_back(s);
    }
    if (const auto* rec = parsed->get("recent"); rec && rec->type == json::Value::Type::array) {
        for (const auto& r : rec->elements) {
            auto a = deserializeAlbum(r);
            if (!a.id.empty() && !a.title.empty()) state.recent.push_back(std::move(a));
            if (state.recent.size() >= 20) break;
        }
    }
    return state;
}

bool saveSession(const std::filesystem::path& config_root, const SessionState& state) {
    const auto file = sessionStateFile(config_root);
    if (file.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    auto doc = json::object();
    if (!state.current_album.id.empty()) doc.properties["current_album"] = serializeAlbum(state.current_album, true);
    doc.properties["track_index"] = json::number(static_cast<double>(std::max(0, state.track_index)));
    doc.properties["position_sec"] = json::number(std::max(0.0, state.position_sec));
    doc.properties["shuffle"] = json::boolean(state.shuffle);
    doc.properties["repeat"] = json::number(static_cast<double>(std::clamp(state.repeat, 0, 2)));
    auto favs = json::array();
    for (const auto& f : state.favorites) favs.elements.push_back(json::string(f));
    doc.properties["favorites"] = std::move(favs);
    auto rec = json::array();
    const size_t limit = std::min<size_t>(20, state.recent.size());
    for (size_t i = 0; i < limit; ++i) rec.elements.push_back(serializeAlbum(state.recent[i], false));
    doc.properties["recent"] = std::move(rec);
    return atomic_file::writeDurable(file, json::serialize(doc));
}

} // namespace soundtrack_catalog
