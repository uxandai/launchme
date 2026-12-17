// Unit tests for soundtrack_catalog: YouTube playlist/video/chapter JSON parsing,
// OST scoring, mocked search/resolve flows, metadata cache, and session persistence.
#include "../src/store/soundtrack_catalog.hpp"

#include <filesystem>
#include <iostream>

using namespace soundtrack_catalog;

int main() {
    // 1. Playlist ID extraction.
    if (youtubePlaylistId(L"https://www.youtube.com/playlist?list=PL1234567890abcdef") != "PL1234567890abcdef") return 1;
    if (youtubePlaylistId(L"https://music.youtube.com/watch?v=dQw4w9WgXcQ&list=OLAK5uy_k1234567890&index=2") != "OLAK5uy_k1234567890") return 2;
    if (youtubePlaylistId(L"https://www.youtube.com/watch?v=dQw4w9WgXcQ").has_value()) return 3;

    // 2. Search JSON parsing (playlist + video).
    const std::string search_json = R"json({
        "entries": [
            {"id": "PL1234567890abcd", "title": "Hollow Knight Official Soundtrack", "channel": "Christopher Larkin - Topic", "playlist_count": 26, "_type": "playlist"},
            {"id": "dQw4w9WgXcQ", "title": "Hollow Knight Full OST (Complete Soundtrack)", "uploader": "GameMusic", "duration": 3600},
            {"id": "abc12345678", "title": "Hollow Knight OST 10 Hours Loop", "uploader": "Loops", "duration": 36000}
        ]
    })json";
    const auto items = parseSearchJson(search_json, false);
    if (items.size() != 3) { std::cerr << "expected 3 search items, got " << items.size() << "\n"; return 4; }
    if (!items[0].is_playlist || items[0].track_count != 26) return 5;
    if (items[1].is_playlist || items[1].duration != 3600.0) return 6;

    // 3. Scoring ranks official playlist > full OST > rejects 10-hour loop.
    const int s0 = scoreSearchItem(L"Hollow Knight", items[0]);
    const int s1 = scoreSearchItem(L"Hollow Knight", items[1]);
    const int s2 = scoreSearchItem(L"Hollow Knight", items[2]);
    if (!(s0 > s1 && s1 > 0 && s2 < 0)) {
        std::cerr << "scores unexpected: " << s0 << " " << s1 << " " << s2 << "\n";
        return 7;
    }

    // 4. Single Full OST video with chapters becomes clickable tracklist!
    const std::string chapters_json = R"({
        "id": "dQw4w9WgXcQ",
        "title": "Hollow Knight Full OST",
        "channel": "Christopher Larkin",
        "duration": 360,
        "chapters": [
            {"title": "Enter Hallownest", "start_time": 0, "end_time": 90},
            {"title": "Dirtmouth", "start_time": 90, "end_time": 240},
            {"title": "Crossroads", "start_time": 240, "end_time": 360}
        ]
    })";
    const auto chapter_tracks = parseAlbumTracksJson(chapters_json);
    if (chapter_tracks.size() != 3) return 8;
    if (chapter_tracks[1].title != L"Dirtmouth" || chapter_tracks[1].start_sec != 90.0 ||
        chapter_tracks[1].end_sec != 240.0 || chapter_tracks[1].youtube_id != "dQw4w9WgXcQ")
        return 9;

    // 5. Playlist tracks JSON parsing.
    const std::string playlist_json = R"({
        "id": "PL1234567890abcd",
        "title": "Hollow Knight OST",
        "channel": "Christopher Larkin - Topic",
        "entries": [
            {"id": "11111111111", "title": "Enter Hallownest", "duration": 89},
            {"id": "22222222222", "title": "[Deleted video]", "duration": 0},
            {"id": "33333333333", "title": "Greenpath", "duration": 217}
        ]
    })";
    const auto pl_tracks = parseAlbumTracksJson(playlist_json);
    if (pl_tracks.size() != 2 || pl_tracks[0].title != L"Enter Hallownest" || pl_tracks[1].title != L"Greenpath") return 10;

    // 6. Stream info JSON parsing (URL + HTTP headers + chapters).
    const std::string stream_json = R"({
        "id": "dQw4w9WgXcQ",
        "url": "https://rr1.googlevideo.com/videoplayback?mime=audio%2Fmp4",
        "duration": 217,
        "http_headers": {"User-Agent": "Mozilla/5.0"}
    })";
    const auto stream = parseStreamInfoJson(stream_json);
    if (!stream || stream->url.find(L"googlevideo.com") == std::wstring::npos || stream->duration != 217.0) return 11;
    if (stream->headers.find(L"User-Agent: Mozilla/5.0") == std::wstring::npos) return 12;

    // 7. Mocked searchGameSoundtracks deduplicates across playlist + soundtrack + ost queries.
    int calls = 0;
    auto fake_run = [&](const std::filesystem::path&, const std::filesystem::path&,
                        const std::vector<std::wstring>&, const std::function<bool()>&) {
        ++calls;
        helper_process::Result r;
        r.ok = true;
        r.output = search_json;
        return r;
    };
    const auto found = searchGameSoundtracks(L"yt-dlp-test", {}, L"Hollow Knight: Voidheart Edition", fake_run, {});
    if (calls < 3 || calls > 4 || found.size() != 2 || !found[0].is_playlist) {
        std::cerr << "calls=" << calls << " found=" << found.size() << "\n";
        return 13;
    }

    // 8. Metadata cache & session state round-trip.
    const auto tmp = std::filesystem::temp_directory_path() / "launchme_soundtrack_catalog_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    struct Cleanup { std::filesystem::path p; ~Cleanup() { std::error_code e; std::filesystem::remove_all(p, e); } } cleanup{tmp};

    Album album;
    album.id = "ytpl:PL1234567890abcd";
    album.title = L"Hollow Knight";
    album.subtitle = L"Christopher Larkin";
    album.game_key = "steam:367520";
    album.source = "youtube_playlist";
    album.tracks = pl_tracks;

    if (!saveAlbumCache(tmp, album.id, album)) return 14;
    const auto cached = loadAlbumCache(tmp, album.id);
    if (!cached || cached->title != L"Hollow Knight" || cached->tracks.size() != 2) return 15;

    SessionState session;
    session.current_album = album;
    session.track_index = 1;
    session.position_sec = 42.5;
    session.shuffle = true;
    session.repeat = 2;
    session.favorites = {"steam:367520", album.id};
    session.recent = {album};
    if (!saveSession(tmp, session)) return 16;

    const auto loaded = loadSession(tmp);
    if (loaded.current_album.id != album.id || loaded.track_index != 1 || loaded.position_sec != 42.5 ||
        !loaded.shuffle || loaded.repeat != 2 || loaded.favorites.size() != 2 || loaded.recent.size() != 1)
        return 17;

    // 9. Reverse-ordered numbered YouTube OST playlists (e.g. Hades II 34..01) are normalized ascending.
    const std::string reversed_hades = R"json({
        "channel": "Supergiant Games",
        "entries": [
            {"id": "hades000034", "title": "Hades II - 34. Finale", "duration": 210},
            {"id": "hades000002", "title": "Hades II - 02. Crossroads", "duration": 180},
            {"id": "hades000001", "title": "Hades II - 01. Death to Chronos", "duration": 150}
        ]
    })json";
    const auto normalized = parseAlbumTracksJson(reversed_hades, L"Supergiant Games");
    if (normalized.size() != 3 || normalized[0].id != "hades000001" || normalized[1].id != "hades000002" || normalized[2].id != "hades000034")
        return 18;

    // 10. Fast --print stream line parsing & batch resolveStreamUrls.
    const std::string print_out =
        "dQw4w9WgXcQ\t185.5\thttps://rr1.googlevideo.com/videoplayback?id=1\t{\"User-Agent\": \"Mozilla/5.0 Test\"}\n"
        "bad_id\t10\thttps://ignored\tNA\n"
        "abc123XYZ89\tNA\thttps://rr2.googlevideo.com/videoplayback?id=2\tNA\n";
    const auto parsed_lines = parseStreamPrintLines(print_out);
    if (parsed_lines.size() != 2 || parsed_lines[0].first != "dQw4w9WgXcQ" ||
        parsed_lines[0].second.duration < 185.0 || parsed_lines[0].second.headers.find(L"User-Agent: Mozilla/5.0 Test") == std::wstring::npos ||
        parsed_lines[1].first != "abc123XYZ89" || parsed_lines[1].second.url.find(L"videoplayback?id=2") == std::wstring::npos)
        return 19;

    int batch_calls = 0;
    auto fake_batch = [&](const std::filesystem::path&, const std::filesystem::path&,
                          const std::vector<std::wstring>& args, const std::function<bool()>&) {
        ++batch_calls;
        helper_process::Result r;
        r.ok = false; // Even if 1 video in a batch fails under --ignore-errors, valid lines must be returned.
        r.output = print_out;
        (void)args;
        return r;
    };
    const auto batched = resolveStreamUrls(L"yt-dlp-test", {}, {"dQw4w9WgXcQ", "abc123XYZ89"}, fake_batch, {});
    if (batch_calls != 1 || batched.size() != 2) return 20;

    std::cout << "soundtrack_catalog tests passed\n";
    return 0;
}
