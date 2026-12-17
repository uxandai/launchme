// Unit tests for steam_soundtracks: filename cleanup, FLAC-over-MP3 preference,
// natural track ordering, and steam://install URI generation.
#include "../src/library/steam_soundtracks.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    if (steam_soundtracks::cleanTrackFilename(L"01 - Enter Hallownest.flac") != L"Enter Hallownest") return 1;
    if (steam_soundtracks::cleanTrackFilename(L"02. Dirtmouth.mp3") != L"Dirtmouth") return 2;
    if (steam_soundtracks::cleanTrackFilename(L"1-10_City of Tears.wav") != L"City of Tears") return 3;
    if (steam_soundtracks::installUri(123456) != L"steam://install/123456") return 4;

    const auto tmp = std::filesystem::temp_directory_path() / "launchme_steam_ost_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    struct Cleanup { std::filesystem::path p; ~Cleanup() { std::error_code e; std::filesystem::remove_all(p, e); } } cleanup{tmp};

    std::filesystem::create_directories(tmp / L"FLAC", ec);
    std::filesystem::create_directories(tmp / L"MP3", ec);
    const auto touch = [](const std::filesystem::path& p) { std::ofstream f(p, std::ios::binary); f << "x"; };
    touch(tmp / L"FLAC" / L"10 - Finale.flac");
    touch(tmp / L"FLAC" / L"02 - Second.flac");
    touch(tmp / L"FLAC" / L"01 - First.flac");
    touch(tmp / L"MP3" / L"01 - First.mp3");
    touch(tmp / L"MP3" / L"02 - Second.mp3");
    touch(tmp / L"MP3" / L"10 - Finale.mp3");
    touch(tmp / L"cover.jpg");

    std::wstring fmt;
    const auto tracks = steam_soundtracks::scanAudioFolder(tmp, L"Test OST", &fmt);
    if (tracks.size() != 3) { std::cerr << "expected 3 FLAC tracks, got " << tracks.size() << "\n"; return 5; }
    if (fmt != L"FLAC") { std::cerr << "expected FLAC format\n"; return 6; }
    if (tracks[0].title != L"First" || tracks[1].title != L"Second" || tracks[2].title != L"Finale") {
        std::cerr << "natural order failed\n";
        return 7;
    }

    // Secondary Steam library + manifest without appinfo.vdf + modern hash-subfolder cover art + orphan music folder.
    const auto steam_root = tmp / L"steam_root";
    const auto ext_lib = tmp / L"ext_lib";
    std::filesystem::create_directories(steam_root / L"steamapps", ec);
    std::filesystem::create_directories(steam_root / L"appcache" / L"librarycache" / L"3758190" / L"bc5573e0", ec);
    std::filesystem::create_directories(ext_lib / L"steamapps" / L"music" / L"Wuchang Fallen Feathers Soundtrack", ec);
    std::filesystem::create_directories(ext_lib / L"steamapps" / L"music" / L"Empty Leftover OST", ec);
    std::filesystem::create_directories(ext_lib / L"steamapps" / L"music" / L"Loose Bonus OST", ec);
    {
        auto escaped = ext_lib.string();
        std::string vdf_path;
        for (char c : escaped) { if (c == '\\') vdf_path += "\\\\"; else vdf_path += c; }
        std::ofstream lf(steam_root / L"steamapps" / L"libraryfolders.vdf", std::ios::binary);
        lf << "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"" << vdf_path << "\"\n\t}\n}\n";
    }
    {
        std::ofstream mf(ext_lib / L"steamapps" / L"appmanifest_3758190.acf", std::ios::binary);
        mf << "\"AppState\"\n{\n"
           << "\t\"appid\"\t\t\"3758190\"\n"
           << "\t\"name\"\t\t\"WUCHANG: Fallen Feathers Soundtrack\"\n"
           << "\t\"StateFlags\"\t\t\"4\"\n"
           << "\t\"installdir\"\t\t\"Wuchang Fallen Feathers Soundtrack\"\n"
           << "}\n";
    }
    touch(steam_root / L"appcache" / L"librarycache" / L"3758190" / L"bc5573e0" / L"header.jpg");
    soundtrack_catalog::Album pending;
    pending.source = "steam";
    pending.steam_appid = 3758190;
    pending.id = "steam:3758190";
    pending.game_key = "linked-game";
    if (!steam_soundtracks::installedAlbums(steam_root, {pending}).empty()) return 12;
    touch(ext_lib / L"steamapps" / L"music" / L"Wuchang Fallen Feathers Soundtrack" / L"01 Wuchang.flac");
    touch(ext_lib / L"steamapps" / L"music" / L"Wuchang Fallen Feathers Soundtrack" / L"01 Wuchang.mp3");
    touch(ext_lib / L"steamapps" / L"music" / L"Loose Bonus OST" / L"01 Theme.mp3");

    auto other = pending;
    other.steam_appid = 7654321;
    const auto ready = steam_soundtracks::installedAlbums(steam_root, {other, pending});
    if (ready.size() != 1 || !ready[0].steam_installed || ready[0].game_key != pending.game_key ||
        ready[0].tracks.size() != 1 || ready[0].tracks[0].local_file.extension() != L".flac") return 13;

    const auto scanned = steam_soundtracks::scan(steam_root, {});
    if (scanned.size() != 2) {
        std::cerr << "expected 2 scanned Steam OSTs without appinfo.vdf, got " << scanned.size() << "\n";
        return 8;
    }
    bool saw_wuchang = false, saw_loose = false;
    for (const auto& a : scanned) {
        if (a.steam_appid == 3758190) {
            saw_wuchang = true;
            if (!a.steam_installed || a.tracks.size() != 1 || a.cover_file.filename() != L"header.jpg") {
                std::cerr << "wuchang album metadata/cover mismatch\n";
                return 9;
            }
        } else if (a.title == L"Loose Bonus OST") {
            saw_loose = true;
            if (!a.steam_installed || a.tracks.size() != 1) return 10;
        }
    }
    if (!saw_wuchang || !saw_loose) {
        std::cerr << "missing expected Steam OSTs\n";
        return 11;
    }

    std::cout << "steam_soundtracks tests passed\n";
    return 0;
}
