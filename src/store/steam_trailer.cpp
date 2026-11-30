#include "steam_trailer.hpp"
#include "../platform/file_io.hpp"
#include "game_details.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/video_manifest.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace {
std::string readText(const std::filesystem::path& file) { return file_io::readText(file, 4 * 1024 * 1024); }
uint64_t unixMs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}
}

std::wstring steamTrailerUrl(uint32_t app_id, std::string_view appdetails) {
    const auto root = json::parse(appdetails);
    const auto* app = root ? root->get(std::to_string(app_id)) : nullptr;
    const auto* data = app ? app->get("data") : nullptr;
    const auto* movies = data ? data->get("movies") : nullptr;
    if (!movies || movies->type != json::Value::Type::array) return {};
    // The store's highlighted trailer first, then the others in their order.
    for (const bool highlight : {true, false})
        for (const auto& movie : movies->elements) {
            const auto* flag = movie.get("highlight");
            if (highlight && !(flag && flag->flag)) continue;
            const auto* mp4 = movie.get("mp4");
            if (!mp4) continue;
            for (const char* quality : {"480", "max"}) {
                auto url = mp4->get(quality) ? mp4->get(quality)->stringOr() : std::string{};
                if (url.starts_with("http://")) url.insert(4, 1, 's');
                if (url.starts_with("https://") && url.size() < 2048 && url.find_first_of(" \r\n\"<>") == std::string::npos)
                    return text_encoding::wide(url);
            }
        }
    return {};
}

std::wstring steamTrailerDashUrl(uint32_t app_id, std::string_view appdetails) {
    const auto root = json::parse(appdetails);
    const auto* app = root ? root->get(std::to_string(app_id)) : nullptr;
    const auto* data = app ? app->get("data") : nullptr;
    const auto* movies = data ? data->get("movies") : nullptr;
    if (!movies || movies->type != json::Value::Type::array) return {};
    for (const bool highlight : {true, false})
        for (const auto& movie : movies->elements) {
            const auto* flag = movie.get("highlight");
            if (highlight && !(flag && flag->flag)) continue;
            const auto* dash = movie.get("dash_h264");
            auto url = dash ? dash->stringOr() : std::string{};
            if (url.starts_with("http://")) url.insert(4, 1, 's');
            if (url.starts_with("https://") && url.size() < 2048 && url.find_first_of(" \r\n\"<>") == std::string::npos)
                return text_encoding::wide(url);
        }
    return {};
}

namespace {
std::string attribute(std::string_view element, std::string_view name) {
    const std::string key = " " + std::string(name) + "=\"";
    const auto start = element.find(key);
    if (start == std::string_view::npos) return {};
    const auto begin = start + key.size(), end = element.find('"', begin);
    return end == std::string_view::npos ? std::string{} : std::string(element.substr(begin, end - begin));
}
long long integer(const std::string& text) { try { return text.empty() ? 0 : std::stoll(text); } catch (...) { return 0; } }
// ISO 8601 durations as DASH writes them: PT1M45.6S, PT2H3M, PT30S.
double seconds(std::string_view duration) {
    if (!duration.starts_with("PT")) return 0;
    double total = 0, value = 0, fraction = 0;
    bool decimals = false;
    for (const char ch : duration.substr(2)) {
        if (ch >= '0' && ch <= '9') { if (decimals) { fraction /= 10; value += (ch - '0') * fraction; } else value = value * 10 + (ch - '0'); }
        else if (ch == '.') { decimals = true; fraction = 1; }
        else { total += value * (ch == 'H' ? 3600 : ch == 'M' ? 60 : 1); value = 0; decimals = false; }
    }
    return total;
}
std::string expand(std::string pattern, const std::string& id, long long number) {
    const auto replace = [&](std::string_view token, const std::string& with) {
        for (size_t at = 0; (at = pattern.find(token, at)) != std::string::npos; at += with.size()) pattern.replace(at, token.size(), with);
    };
    replace("$RepresentationID$", id);
    char padded[32]{};
    snprintf(padded, sizeof padded, "%05lld", number);
    replace("$Number%05d$", padded);
    replace("$Number$", std::to_string(number));
    return pattern;
}
}

std::vector<std::wstring> dashVideoSegments(std::string_view mpd, std::wstring_view mpd_url, int max_height,
                                            double start_seconds, double clip_seconds) {
    // Segments sit beside the MPD: its URL without the file name and query.
    std::wstring base(mpd_url.substr(0, mpd_url.find(L'?')));
    base = base.substr(0, base.rfind(L'/') + 1);
    const double total = seconds(attribute(mpd.substr(0, mpd.find('>', mpd.find("<MPD"))), "mediaPresentationDuration"));
    std::string chosen_id, chosen_template;
    int chosen_height = 0;
    for (size_t at = mpd.find("<AdaptationSet"); at != std::string_view::npos; at = mpd.find("<AdaptationSet", at + 1)) {
        const auto end = mpd.find("</AdaptationSet>", at);
        if (end == std::string_view::npos) break;
        const auto set = mpd.substr(at, end - at);
        if (attribute(set.substr(0, set.find('>')), "contentType") != "video") continue;
        for (size_t r = set.find("<Representation"); r != std::string_view::npos; r = set.find("<Representation", r + 1)) {
            const auto close = set.find("</Representation>", r);
            const auto block = set.substr(r, close == std::string_view::npos ? std::string_view::npos : close - r);
            const auto head = block.substr(0, block.find('>'));
            const int height = static_cast<int>(integer(attribute(head, "height")));
            // The tallest at most max_height; failing that, the smallest there is.
            const bool better = height <= max_height ? (chosen_height > max_height || height > chosen_height) : (!chosen_height || height < chosen_height);
            if (!chosen_id.empty() && !better) continue;
            const auto segment = block.find("<SegmentTemplate");
            if (segment == std::string_view::npos) continue;
            chosen_id = attribute(head, "id");
            chosen_template = std::string(block.substr(segment, block.find('>', segment) - segment));
            chosen_height = height;
        }
    }
    if (chosen_id.empty() || total <= 0) return {};
    const auto timescale = std::max<long long>(1, integer(attribute(chosen_template, "timescale")));
    const auto duration = integer(attribute(chosen_template, "duration"));
    const auto first = std::max<long long>(1, integer(attribute(chosen_template, "startNumber")));
    const auto init = attribute(chosen_template, "initialization"), media = attribute(chosen_template, "media");
    if (duration <= 0 || init.empty() || media.empty()) return {};
    const auto count = static_cast<long long>(std::ceil(total * timescale / duration));
    if (count <= 0 || count > 2000) return {};
    // The clip: past the opening logos, at most clip_seconds; a short trailer gives its last part.
    const double segment = static_cast<double>(duration) / timescale;
    const auto wanted = std::max<long long>(1, static_cast<long long>(std::ceil(clip_seconds / segment)));
    auto skip = static_cast<long long>(std::floor(start_seconds / segment));
    if (skip + wanted > count) skip = std::max<long long>(0, count - wanted);
    const auto last = std::min(count, skip + wanted);
    std::vector<std::wstring> urls{base + text_encoding::wide(expand(init, chosen_id, 0))};
    for (long long number = first + skip; number < first + last; ++number) urls.push_back(base + text_encoding::wide(expand(media, chosen_id, number)));
    for (const auto& url : urls) if (!url.starts_with(L"https://") || url.find_first_of(L" \r\n\"<>") != std::wstring::npos) return {};
    return urls;
}

std::vector<std::wstring> dashAudioSegments(std::string_view mpd, std::wstring_view mpd_url,
                                            double start_seconds, double clip_seconds) {
    std::wstring base(mpd_url.substr(0, mpd_url.find(L'?')));
    base = base.substr(0, base.rfind(L'/') + 1);
    const auto mpd_pos = mpd.find("<MPD");
    if (mpd_pos == std::string_view::npos) return {};
    const double total = seconds(attribute(mpd.substr(0, mpd.find('>', mpd_pos)), "mediaPresentationDuration"));
    std::string chosen_id, chosen_template;
    long long chosen_bw = -1;
    for (size_t at = mpd.find("<AdaptationSet"); at != std::string_view::npos; at = mpd.find("<AdaptationSet", at + 1)) {
        const auto end = mpd.find("</AdaptationSet>", at);
        if (end == std::string_view::npos) break;
        const auto set = mpd.substr(at, end - at);
        const auto set_head = set.substr(0, set.find('>'));
        const auto ctype = attribute(set_head, "contentType");
        const auto mime = attribute(set_head, "mimeType");
        if (ctype != "audio" && !mime.starts_with("audio/")) continue;
        // An AdaptationSet may put SegmentTemplate on itself rather than inside each Representation.
        std::string set_template;
        const auto rep0 = set.find("<Representation");
        if (const auto seg = set.find("<SegmentTemplate"); seg != std::string_view::npos && (rep0 == std::string_view::npos || seg < rep0)) {
            set_template = std::string(set.substr(seg, set.find('>', seg) - seg));
        }
        for (size_t r = set.find("<Representation"); r != std::string_view::npos; r = set.find("<Representation", r + 1)) {
            const auto close = set.find("</Representation>", r);
            const auto block = set.substr(r, close == std::string_view::npos ? std::string_view::npos : close - r);
            const auto head = block.substr(0, block.find('>'));
            const long long bw = integer(attribute(head, "bandwidth"));
            if (!chosen_id.empty() && bw <= chosen_bw) continue;
            std::string tmpl = set_template;
            if (const auto segment = block.find("<SegmentTemplate"); segment != std::string_view::npos) {
                tmpl = std::string(block.substr(segment, block.find('>', segment) - segment));
            }
            if (tmpl.empty()) continue;
            chosen_id = attribute(head, "id");
            chosen_template = std::move(tmpl);
            chosen_bw = bw;
        }
    }
    if (chosen_id.empty() || total <= 0) return {};
    const auto timescale = std::max<long long>(1, integer(attribute(chosen_template, "timescale")));
    const auto duration = integer(attribute(chosen_template, "duration"));
    const auto first = std::max<long long>(1, integer(attribute(chosen_template, "startNumber")));
    const auto init = attribute(chosen_template, "initialization"), media = attribute(chosen_template, "media");
    if (duration <= 0 || init.empty() || media.empty()) return {};
    const auto count = static_cast<long long>(std::ceil(total * timescale / duration));
    if (count <= 0 || count > 2000) return {};
    const double segment = static_cast<double>(duration) / timescale;
    const auto wanted = std::max<long long>(1, static_cast<long long>(std::ceil(clip_seconds / segment)));
    auto skip = static_cast<long long>(std::floor(start_seconds / segment));
    if (skip + wanted > count) skip = std::max<long long>(0, count - wanted);
    const auto last = std::min(count, skip + wanted);
    std::vector<std::wstring> urls{base + text_encoding::wide(expand(init, chosen_id, 0))};
    for (long long number = first + skip; number < first + last; ++number) urls.push_back(base + text_encoding::wide(expand(media, chosen_id, number)));
    for (const auto& url : urls) if (!url.starts_with(L"https://") || url.find_first_of(L" \r\n\"<>") != std::wstring::npos) return {};
    return urls;
}

namespace {
uint32_t be32(const uint8_t* at) { return uint32_t(at[0]) << 24 | uint32_t(at[1]) << 16 | uint32_t(at[2]) << 8 | at[3]; }
uint64_t be64(const uint8_t* at) { return uint64_t(be32(at)) << 32 | be32(at + 4); }
void put32(uint8_t* at, uint32_t value) { for (int i = 0; i < 4; ++i) at[i] = static_cast<uint8_t>(value >> (24 - 8 * i)); }
void put64(uint8_t* at, uint64_t value) { put32(at, static_cast<uint32_t>(value >> 32)); put32(at + 4, static_cast<uint32_t>(value)); }

std::span<const uint8_t> findBox(std::span<const uint8_t> data, std::string_view wanted) {
    for (size_t at = 0; at + 8 <= data.size();) {
        const uint32_t length = be32(data.data() + at);
        if (length < 8 || at + length > data.size()) return {};
        if (std::string_view(reinterpret_cast<const char*>(data.data() + at + 4), 4) == wanted)
            return data.subspan(at, length);
        at += length;
    }
    return {};
}

std::vector<uint8_t> makeBox(std::string_view type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out(8 + payload.size());
    put32(out.data(), static_cast<uint32_t>(out.size()));
    std::memcpy(out.data() + 4, type.data(), 4);
    if (!payload.empty()) std::memcpy(out.data() + 8, payload.data(), payload.size());
    return out;
}

bool rewriteTrackIdInTrak(std::vector<uint8_t>& trak, uint32_t track_id) {
    if (trak.size() < 8) return false;
    for (size_t at = 8; at + 8 <= trak.size();) {
        const uint32_t length = be32(trak.data() + at);
        if (length < 8 || at + length > trak.size()) return false;
        if (std::string_view(reinterpret_cast<const char*>(trak.data() + at + 4), 4) == "tkhd") {
            const uint8_t version = trak[at + 8];
            const size_t id_off = version == 1 ? 28 : 20;
            if (length < id_off + 4) return false;
            put32(trak.data() + at + id_off, track_id);
            return true;
        }
        at += length;
    }
    return false;
}

bool rewriteTrackIdInTrex(std::vector<uint8_t>& trex, uint32_t track_id) {
    if (trex.size() < 16) return false;
    put32(trex.data() + 12, track_id);
    return true;
}

bool rewriteMvhdNextTrackId(std::vector<uint8_t>& mvhd, uint32_t next_id) {
    if (mvhd.size() < 108) return false;
    const uint8_t version = mvhd[8];
    const size_t off = version == 1 ? 116 : 104;
    if (mvhd.size() < off + 4) return false;
    put32(mvhd.data() + off, next_id);
    return true;
}

// Every tfdt/tfhd inside moof/traf: rebase baseMediaDecodeTime and optionally rewrite track_ID.
bool rebaseBoxes(uint8_t* data, size_t size, std::optional<uint64_t>& origin, uint32_t track_id, int depth) {
    for (size_t at = 0; at + 8 <= size;) {
        const uint32_t length = be32(data + at);
        if (length < 8 || at + length > size || depth > 4) return false;
        const std::string_view type(reinterpret_cast<const char*>(data + at + 4), 4);
        if (type == "traf" && !rebaseBoxes(data + at + 8, length - 8, origin, track_id, depth + 1)) return false;
        if (type == "tfhd" && track_id != 0 && length >= 16) {
            put32(data + at + 12, track_id);
        }
        if (type == "tfdt" && length >= 16) {
            const bool wide = data[at + 8] == 1;
            if (wide && length < 20) return false;
            const uint64_t time = wide ? be64(data + at + 12) : be32(data + at + 12);
            if (!origin) origin = time;
            const uint64_t moved = time >= *origin ? time - *origin : 0;
            if (wide) put64(data + at + 12, moved); else put32(data + at + 12, static_cast<uint32_t>(moved));
        }
        at += length;
    }
    return true;
}
}

std::vector<uint8_t> mergeDashInitSegments(std::span<const uint8_t> video_init, std::span<const uint8_t> audio_init) {
    const auto ftyp = findBox(video_init, "ftyp");
    const auto v_moov = findBox(video_init, "moov");
    const auto a_moov = findBox(audio_init, "moov");
    if (ftyp.empty() || v_moov.size() < 16 || a_moov.size() < 16) return {};
    const auto v_body = v_moov.subspan(8);
    const auto a_body = a_moov.subspan(8);
    const auto mvhd_span = findBox(v_body, "mvhd");
    const auto v_trak_span = findBox(v_body, "trak");
    const auto a_trak_span = findBox(a_body, "trak");
    const auto v_mvex = findBox(v_body, "mvex");
    const auto a_mvex = findBox(a_body, "mvex");
    if (mvhd_span.empty() || v_trak_span.empty() || a_trak_span.empty() || v_mvex.size() < 16 || a_mvex.size() < 16) return {};
    const auto v_trex_span = findBox(v_mvex.subspan(8), "trex");
    const auto a_trex_span = findBox(a_mvex.subspan(8), "trex");
    if (v_trex_span.empty() || a_trex_span.empty()) return {};

    std::vector<uint8_t> mvhd(mvhd_span.begin(), mvhd_span.end());
    std::vector<uint8_t> v_trak(v_trak_span.begin(), v_trak_span.end());
    std::vector<uint8_t> a_trak(a_trak_span.begin(), a_trak_span.end());
    std::vector<uint8_t> v_trex(v_trex_span.begin(), v_trex_span.end());
    std::vector<uint8_t> a_trex(a_trex_span.begin(), a_trex_span.end());

    if (!rewriteMvhdNextTrackId(mvhd, 3) ||
        !rewriteTrackIdInTrak(v_trak, 1) || !rewriteTrackIdInTrak(a_trak, 2) ||
        !rewriteTrackIdInTrex(v_trex, 1) || !rewriteTrackIdInTrex(a_trex, 2)) return {};

    std::vector<uint8_t> mvex_payload;
    mvex_payload.insert(mvex_payload.end(), v_trex.begin(), v_trex.end());
    mvex_payload.insert(mvex_payload.end(), a_trex.begin(), a_trex.end());
    const auto mvex = makeBox("mvex", mvex_payload);

    std::vector<uint8_t> moov_payload;
    moov_payload.insert(moov_payload.end(), mvhd.begin(), mvhd.end());
    moov_payload.insert(moov_payload.end(), v_trak.begin(), v_trak.end());
    moov_payload.insert(moov_payload.end(), a_trak.begin(), a_trak.end());
    moov_payload.insert(moov_payload.end(), mvex.begin(), mvex.end());
    const auto moov = makeBox("moov", moov_payload);

    std::vector<uint8_t> merged;
    merged.reserve(ftyp.size() + moov.size());
    merged.insert(merged.end(), ftyp.begin(), ftyp.end());
    merged.insert(merged.end(), moov.begin(), moov.end());
    return merged;
}

std::vector<uint8_t> rebaseDashSegment(std::span<const uint8_t> segment, std::optional<uint64_t>& origin, uint32_t track_id) {
    std::vector<uint8_t> result;
    for (size_t at = 0; at + 8 <= segment.size();) {
        const uint32_t length = be32(segment.data() + at);
        if (length < 8 || at + length > segment.size()) return {}; // 64-bit sizes are not used by these segments.
        const std::string_view type(reinterpret_cast<const char*>(segment.data() + at + 4), 4);
        if (type == "moof" || type == "mdat") {
            const auto start = result.size();
            result.insert(result.end(), segment.begin() + at, segment.begin() + at + length);
            if (type == "moof" && !rebaseBoxes(result.data() + start + 8, length - 8, origin, track_id, 0)) return {};
        }
        at += length;
    }
    return result;
}

namespace {
std::atomic_bool trailer_downloading{false};
}

bool tryBeginTrailerDownload() { return !trailer_downloading.exchange(true); }
void endTrailerDownload() { trailer_downloading.store(false); }

void trimTrailers(std::span<const std::filesystem::path> folders, uint64_t limit_bytes) {
    struct Item { std::filesystem::path file; std::filesystem::file_time_type played; uint64_t size; };
    std::vector<Item> items;
    uint64_t total = 0;
    for (const auto& videos : folders) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(videos, ec)) {
            std::error_code item;
            if (!entry.is_regular_file(item) || entry.path().extension() != L".mp4") continue;
            const auto size = entry.file_size(item);
            items.push_back({entry.path(), entry.last_write_time(item), size});
            total += size;
        }
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.played < b.played; });
    for (const auto& item : items) {
        if (total <= limit_bytes) break;
        std::error_code removed;
        if (std::filesystem::remove(item.file, removed)) total -= item.size;
    }
}

void trimTrailers(const std::filesystem::path& videos, uint64_t limit_bytes) {
    const std::array folders{videos};
    trimTrailers(folders, limit_bytes);
}

std::filesystem::path steamTrailerFile(uint32_t app_id, const std::filesystem::path& config_root, const std::filesystem::path& folder,
                                       uint64_t limit_bytes, const TrailerDownload& download, bool with_audio) {
    if (!app_id || folder.empty()) return {};
    const auto videos = folder / L"steam" / L"videos";
    const auto target = videos / (std::to_wstring(app_id) + (with_audio ? L".audio.clip.mp4" : L".clip.mp4"));
    std::error_code ec;
    std::filesystem::remove(videos / (std::to_wstring(app_id) + L".mp4"), ec); // A whole trailer from before the clips.
    if (std::filesystem::is_regular_file(target, ec) && std::filesystem::file_size(target, ec) > 1024) {
        std::filesystem::last_write_time(target, std::filesystem::file_time_type::clock::now(), ec); // Played: kept longest.
        return target;
    }
    auto failed = target; failed += L".none";
    {
        std::ifstream marker(failed);
        uint64_t since = 0;
        if (marker >> since && unixMs() - since < 3ull * 24 * 60 * 60 * 1000) return {};
    }
    const auto metadata = config_root / L"metadata";
    // Any language's copy (fetchGameDetails keeps one per UI language): the movies are the same.
    const auto cached = [&] {
        std::string text;
        for (const auto* suffix : {L".details.json", L".en.details.json", L".pt-BR.details.json", L".es.details.json"})
            if (text = readText(metadata / (std::to_wstring(app_id) + suffix)); !text.empty()) break;
        return text;
    };
    auto details = cached();
    if (details.empty()) { // The store page's details, cached for the details screen as well.
        fetchGameDetails(app_id, metadata);
        details = cached();
    }
    const auto url = steamTrailerUrl(app_id, details);
    const auto dash = url.empty() ? steamTrailerDashUrl(app_id, details) : std::wstring{};
    if (url.empty() && dash.empty()) {
        if (!details.empty()) atomic_file::write(failed, std::to_string(unixMs())); // No trailer on the page.
        return {};
    }
    if (!tryBeginTrailerDownload()) return {};
    struct Release { ~Release() { endTrailerDownload(); } } release;
    HttpResponse response;
    if (!url.empty()) response = download ? download(url, target)
                                          : httpDownloadFile(url, L"Accept: video/mp4\r\n", target, 160 * 1024 * 1024, 5 * 60 * 1000, false);
    else {
        // DASH: video track (and audio track when with_audio is enabled) joined into one fragmented MP4.
        const auto manifest = httpGet(dash, L"Accept: application/dash+xml\r\n", 1024 * 1024);
        const std::string_view mpd_text = manifest.status == 200
            ? std::string_view(reinterpret_cast<const char*>(manifest.body.data()), manifest.body.size())
            : std::string_view{};
        const auto video_segments = !mpd_text.empty() ? dashVideoSegments(mpd_text, dash) : std::vector<std::wstring>{};
        const auto audio_segments = (!mpd_text.empty() && with_audio) ? dashAudioSegments(mpd_text, dash) : std::vector<std::wstring>{};
        const auto fetchSeg = [&](const std::wstring& seg_url) {
            return download ? download(seg_url, {}) : httpGet(seg_url, L"Accept: video/mp4\r\n", 16 * 1024 * 1024);
        };
        auto part = target; part += L".part";
        std::filesystem::create_directories(target.parent_path(), ec);
        std::ofstream output(part, std::ios::binary | std::ios::trunc);
        size_t written = 0;
        bool complete = video_segments.size() > 1 && output.is_open();
        bool mux_audio = false;
        if (complete) {
            auto v_init = fetchSeg(video_segments[0]);
            if (v_init.status != 200 || v_init.body.empty()) {
                complete = false;
            } else if (audio_segments.size() > 1) {
                auto a_init = fetchSeg(audio_segments[0]);
                auto merged = (a_init.status == 200 && !a_init.body.empty())
                                  ? mergeDashInitSegments(v_init.body, a_init.body)
                                  : std::vector<uint8_t>{};
                if (!merged.empty()) {
                    mux_audio = true;
                    written += merged.size();
                    output.write(reinterpret_cast<const char*>(merged.data()), static_cast<std::streamsize>(merged.size()));
                } else {
                    written += v_init.body.size();
                    output.write(reinterpret_cast<const char*>(v_init.body.data()), static_cast<std::streamsize>(v_init.body.size()));
                }
            } else {
                written += v_init.body.size();
                output.write(reinterpret_cast<const char*>(v_init.body.data()), static_cast<std::streamsize>(v_init.body.size()));
            }
        }
        std::optional<uint64_t> v_origin, a_origin;
        bool audio_done = !mux_audio;
        const size_t steps = mux_audio ? std::max(video_segments.size(), audio_segments.size()) : video_segments.size();
        for (size_t i = 1; complete && i < steps; ++i) {
            if (i < video_segments.size()) {
                auto piece = fetchSeg(video_segments[i]);
                if (piece.status == 404 && i > 1) break;
                if (piece.status != 200 || piece.body.empty() || (written += piece.body.size()) > 64 * 1024 * 1024) { complete = false; break; }
                piece.body = rebaseDashSegment(piece.body, v_origin, mux_audio ? 1u : 0u);
                if (piece.body.empty()) { complete = false; break; }
                output.write(reinterpret_cast<const char*>(piece.body.data()), static_cast<std::streamsize>(piece.body.size()));
            }
            if (!audio_done && i < audio_segments.size()) {
                auto piece = fetchSeg(audio_segments[i]);
                if (piece.status == 404 && i > 1) { audio_done = true; continue; }
                if (piece.status != 200 || piece.body.empty() || (written += piece.body.size()) > 64 * 1024 * 1024) { audio_done = true; continue; }
                piece.body = rebaseDashSegment(piece.body, a_origin, 2u);
                if (piece.body.empty()) { audio_done = true; continue; }
                output.write(reinterpret_cast<const char*>(piece.body.data()), static_cast<std::streamsize>(piece.body.size()));
            }
        }
        output.close();
        complete = complete && !output.fail() && atomic_file::replace(part, target);
        if (!complete) std::filesystem::remove(part, ec);
        response.status = complete ? 200 : 0;
    }
    auto part = target; part += L".part";
    if (response.status != 200) {
        if (!std::filesystem::exists(part, ec)) atomic_file::write(failed, std::to_string(unixMs())); // Interrupted ones resume.
        return {};
    }
    char head[8]{};
    { std::ifstream input(target, std::ios::binary); input.read(head, 8); }
    if (std::filesystem::file_size(target, ec) > 1024 && std::memcmp(head + 4, "ftyp", 4) == 0) {
        video_manifest::add(folder, target);
        const std::array trailer_folders{videos, folder / L"nintendo" / L"videos"};
        trimTrailers(trailer_folders, limit_bytes); // Oldest-played go first; this one is the newest.
        return target;
    }
    std::filesystem::remove(target, ec);
    atomic_file::write(failed, std::to_string(unixMs()));
    return {};
}
