#include "../src/store/game_music.hpp"
#include "../src/platform/audio.hpp"
#include "../src/platform/wave_format.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace {
int fail(int code, const char* what) {
    std::cerr << "game_music_tests failed [" << code << "]: " << what << "\n";
    return code;
}

std::vector<uint8_t> fakeM4a(size_t size = 8192) {
    std::vector<uint8_t> bytes(size, 0x11);
    bytes[0] = 0; bytes[1] = 0; bytes[2] = 0; bytes[3] = 0x18;
    std::memcpy(bytes.data() + 4, "ftyp", 4);
    std::memcpy(bytes.data() + 8, "M4A ", 4);
    return bytes;
}

bool writeBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / (L"launchme_game_music_test_" + std::to_wstring(stamp));
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};
} // namespace

int main() {
    using namespace game_music;

    // 1. Title cleaning strips trademarks, ROM tags and edition suffixes.
    if (cleanTitle(L"Hollow Knight™ (USA) [Rev 1]") != L"Hollow Knight") return fail(1, "cleanTitle basic");
    if (cleanTitle(L"The Witcher 3: Wild Hunt - Game of the Year Edition") != L"The Witcher 3: Wild Hunt") return fail(2, "cleanTitle GOTY");
    if (cleanTitle(L"Hades – Nintendo Switch 2 Edition") != L"Hades") return fail(3, "cleanTitle Switch 2");
    if (cleanTitle(L"Cyberpunk 2077®: Ultimate Edition") != L"Cyberpunk 2077") return fail(4, "cleanTitle Ultimate");

    // 2. Cache key sanitization.
    if (sanitizeCacheKey("steam:367520") != L"steam_367520") return fail(5, "sanitizeCacheKey");
    if (sanitizeCacheKey("drmfree:a/b\\c:d*") != L"drmfree_a_b_c_d") return fail(6, "sanitizeCacheKey path chars");

    // 3. YouTube candidate parsing and scoring prefers real OST main theme over 1-hour loops, covers and reviews.
    const std::string yt_json = R"json({
      "entries": [
        {"id": "aaaaaaaaaaa", "title": "Hollow Knight Main Theme 1 Hour Extended", "channel": "LoopChannel", "duration": 3600},
        {"id": "bbbbbbbbbbb", "title": "Hollow Knight Main Theme Piano Cover", "channel": "Pianist", "duration": 180},
        {"id": "ccccccccccc", "title": "Hollow Knight Review - Why It Is Great", "channel": "Reviewer", "duration": 240},
        {"id": "ddddddddddd", "title": "Hollow Knight - Main Theme (Original Soundtrack)", "channel": "Christopher Larkin - Topic", "duration": 145},
        {"id": "bad_id", "title": "Hollow Knight Main Theme", "channel": "X", "duration": 120}
      ]
    })json";
    const auto yt_entries = parseYoutubeSearch(yt_json);
    if (yt_entries.size() != 4) return fail(7, "parseYoutubeSearch count");
    const auto yt_pick = pickYoutubeCandidate(L"Hollow Knight", yt_entries);
    if (!yt_pick || yt_pick->id != "ddddddddddd") return fail(8, "pickYoutubeCandidate best");

    // Reject unrelated video.
    const std::vector<YoutubeCandidate> unrelated{{"eeeeeeeeeee", "Completely Different Song OST", "Artist", 150}};
    if (pickYoutubeCandidate(L"Hollow Knight", unrelated).has_value()) return fail(9, "pickYoutubeCandidate unrelated");

    // 4. iTunes candidate parsing and scoring prefers official soundtrack over lofi/piano covers.
    const std::string itunes_json = R"json({
      "results": [
        {"trackName": "Hollow Knight (lofi version)", "collectionName": "Hollow Knight lofi beats", "artistName": "lo", "previewUrl": "https://audio-ssl.itunes.apple.com/a.m4a"},
        {"trackName": "Hollow Knight", "collectionName": "Hollow Knight (Original Soundtrack)", "artistName": "Christopher Larkin", "previewUrl": "https://audio-ssl.itunes.apple.com/real.m4a"},
        {"trackName": "Hollow Knight", "collectionName": "Evil", "artistName": "Bad", "previewUrl": "https://evil.example.com/bad.m4a"}
      ]
    })json";
    const auto it_entries = parseItunesSearch(itunes_json);
    if (it_entries.size() != 2) return fail(10, "parseItunesSearch domain filter");
    const auto it_pick = pickItunesCandidate(L"Hollow Knight", it_entries);
    if (!it_pick || it_pick->preview_url != L"https://audio-ssl.itunes.apple.com/real.m4a") return fail(11, "pickItunesCandidate best");

    // 5. yt-dlp release parsing (platform-appropriate asset).
    const std::string release_json = R"({
      "tag_name": "2026.11.01",
      "assets": [
        {"name": "yt-dlp.exe", "browser_download_url": "https://github.com/yt-dlp/yt-dlp/releases/download/2026.11.01/yt-dlp.exe"},
        {"name": "yt-dlp_linux", "browser_download_url": "https://github.com/yt-dlp/yt-dlp/releases/download/2026.11.01/yt-dlp_linux"}
      ]
    })";
    const auto rel = parseYtDlpRelease(release_json);
    if (!rel || rel->tag != "2026.11.01") return fail(12, "parseYtDlpRelease");

    // 6. resolveGameMusic: YouTube path + cache hit + miss marker retry when yt-dlp appears.
    {
        TempDir tmp;
        const auto music_dir = tmp.path / L"music";
        int yt_calls = 0;
        ResolveOptions opts;
        opts.config_root = tmp.path;
        opts.folder = music_dir;
        opts.cache_key = "steam:367520";
        opts.title = L"Hollow Knight™";
        opts.ytdlp_override = tmp.path / L"fake_ytdlp.exe";
        opts.run_process = [&](const std::filesystem::path&, const std::filesystem::path&,
                               const std::vector<std::wstring>& args, const std::function<bool()>&) {
            ++yt_calls;
            helper_process::Result r;
            r.started = true;
            r.ok = true;
            r.exit_code = 0;
            if (!args.empty() && args[0] == L"--flat-playlist") {
                r.output = yt_json;
            } else {
                for (size_t i = 0; i + 1 < args.size(); ++i) {
                    if (args[i] == L"-o") writeBytes(args[i + 1], fakeM4a());
                }
            }
            return r;
        };
        const auto first = resolveGameMusic(opts);
        if (first.source != ResolveResult::Source::youtube || !std::filesystem::is_regular_file(first.file))
            return fail(13, "resolveGameMusic youtube download");
        if (yt_calls != 2) return fail(14, "resolveGameMusic expected search+download");

        // Second call hits cache without invoking yt-dlp.
        const auto second = resolveGameMusic(opts);
        if (second.source != ResolveResult::Source::cache || second.file != first.file || yt_calls != 2)
            return fail(15, "resolveGameMusic cache hit");
    }

    // 7. resolveGameMusic: iTunes fallback when yt-dlp is unavailable.
    {
        TempDir tmp;
        ResolveOptions opts;
        opts.config_root = tmp.path;
        opts.cache_key = "steam:367520";
        opts.title = L"Hollow Knight";
        opts.allow_ytdlp = false;
        opts.http_get = [&](const std::wstring&, const std::wstring&, size_t) {
            HttpResponse resp;
            resp.status = 200;
            resp.body.assign(itunes_json.begin(), itunes_json.end());
            return resp;
        };
        opts.download_file = [&](const std::wstring&, const std::wstring&, const std::filesystem::path& file, size_t, uint32_t) {
            writeBytes(file, fakeM4a());
            return HttpResponse{200};
        };
        const auto res = resolveGameMusic(opts);
        if (res.source != ResolveResult::Source::itunes || !res.ytdlp_missing || !std::filesystem::is_regular_file(res.file))
            return fail(16, "resolveGameMusic itunes fallback");
    }

    // 7b. A miss is remembered for its title only: the game renamed (identified) is looked up again at once;
    //     another copy's cached track (shared_keys) plays with no lookup at all.
    {
        TempDir tmp;
        int searches = 0;
        ResolveOptions opts;
        opts.config_root = tmp.path;
        opts.cache_key = "drmfree:677f51680e9a91e1";
        opts.title = L"Savage Wind";
        opts.allow_ytdlp = false;
        opts.http_get = [&](const std::wstring&, const std::wstring&, size_t) {
            ++searches;
            HttpResponse resp;
            resp.status = 200;
            const std::string empty = R"({"resultCount":0,"results":[]})";
            resp.body.assign(empty.begin(), empty.end());
            return resp;
        };
        if (resolveGameMusic(opts).source != ResolveResult::Source::none || searches != 1) return fail(24, "miss under the first title");
        if (resolveGameMusic(opts).source != ResolveResult::Source::none || searches != 1) return fail(25, "fresh miss marker skips the lookup");
        opts.title = L"The Legend of Zelda: Breath of the Wild";
        if (resolveGameMusic(opts).source != ResolveResult::Source::none || searches != 2) return fail(26, "renamed game is looked up again");
        // A marker of an older version (no title in it) is asked again once.
        const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const auto untitled = std::to_string(now_ms) + " 0\n";
        writeBytes(musicFolder(tmp.path) / (sanitizeCacheKey(opts.cache_key) + L".none"), std::vector<uint8_t>(untitled.begin(), untitled.end()));
        if (resolveGameMusic(opts).source != ResolveResult::Source::none || searches != 3) return fail(27, "untitled marker retried");
        const auto other = musicFolder(tmp.path) / (sanitizeCacheKey("custom:6acf652c334e3e38") + L".m4a");
        writeBytes(other, fakeM4a());
        opts.shared_keys = {"custom:6acf652c334e3e38"};
        const auto shared = resolveGameMusic(opts);
        if (shared.source != ResolveResult::Source::cache || shared.file != other || searches != 3) return fail(28, "another copy's cached track");
    }

    // 8. LRU cache trimming keeps newest files within budget.
    {
        TempDir tmp;
        const auto dir = tmp.path / L"cache";
        const auto older = dir / L"a.m4a";
        const auto newer = dir / L"b.m4a";
        writeBytes(older, fakeM4a(10000));
        writeBytes(newer, fakeM4a(10000));
        writeBytes(dir / L"skip.none", std::vector<uint8_t>(500, 'x'));
        if (cacheBytes(dir) != 20000) return fail(22, "cacheBytes sum");
        const auto now = std::filesystem::file_time_type::clock::now();
        std::filesystem::last_write_time(older, now - std::chrono::hours(2));
        std::filesystem::last_write_time(newer, now);
        trimCache(dir, 12000);
        if (std::filesystem::exists(older) || !std::filesystem::exists(newer))
            return fail(17, "trimCache LRU");
        if (cacheBytes(dir) != 10000) return fail(23, "cacheBytes after trim");
    }

    // 9. shapeLoopEnvelope shapes short clips (< 45 s) and leaves long tracks untouched.
    {
        AudioClip short_clip;
        WAVEFORMATEX fmt{};
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = 2;
        fmt.nSamplesPerSec = 1000;
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = 4;
        fmt.nAvgBytesPerSec = 4000;
        short_clip.format.resize(sizeof(fmt));
        std::memcpy(short_clip.format.data(), &fmt, sizeof(fmt));
        // 10 seconds at 1000 Hz stereo = 10000 frames.
        short_clip.samples.resize(10000 * 4);
        auto* pcm = reinterpret_cast<int16_t*>(short_clip.samples.data());
        for (size_t i = 0; i < 10000 * 2; ++i) pcm[i] = 20000;
        shapeLoopEnvelope(short_clip);
        if (pcm[0] != 0 || pcm[10000 * 2 - 1] != 0 || pcm[5000 * 2] != 20000)
            return fail(18, "shapeLoopEnvelope short clip");
    }

    // 10. Audio::suppressMusic and pauseGameMusic flags track cleanly.
    {
        Audio audio;
        if (audio.musicSuppressed() || audio.gameMusicPaused()) return fail(19, "Audio initial flags");
        audio.suppressMusic(true);
        audio.pauseGameMusic(true);
        if (!audio.musicSuppressed() || !audio.gameMusicPaused()) return fail(20, "Audio flags true");
        audio.suppressMusic(false);
        audio.pauseGameMusic(false);
        if (audio.musicSuppressed() || audio.gameMusicPaused()) return fail(21, "Audio flags false");
    }

    std::cout << "game_music_tests: ok\n";
    return 0;
}
