// Aplikacje: detection on each system, the choice file, names and marks, and the tiles drawn for them. No network.
#include "../src/library/apps.hpp"
#include "../src/library/app_marks.hpp"
#include "../src/artwork/app_art.hpp"
#include "../src/artwork/image_codec.hpp"
#include "fixture_path.hpp"

#include <algorithm>
#include <iostream>
#include <set>

namespace {
launchers::Probe probeOf(std::set<std::filesystem::path> files, bool windows, bool mac) {
    launchers::Probe probe;
    probe.windows = windows; probe.mac = mac;
    probe.exists = [files = std::move(files)](const std::filesystem::path& file) { return files.contains(file); };
    probe.variable = [](std::wstring_view name) {
        return name == L"LOCALAPPDATA" ? std::wstring(L"C:\\Users\\p\\AppData\\Local") : name == L"ProgramFiles" ? std::wstring(L"C:\\Program Files") : std::wstring{};
    };
    return probe;
}
const apps::Found* find(const std::vector<apps::Found>& list, std::string_view id) {
    const auto found = std::find_if(list.begin(), list.end(), [&](const auto& app) { return app.id == id; });
    return found == list.end() ? nullptr : &*found;
}
}

int main() {
    i18n::setLanguage(i18n::Language::pl);
    // Every known app has a mark, except those whose own icon is all there is; every mark can be drawn.
    std::set<std::string_view> ids;
    for (const auto& app : apps::catalog()) {
        if (!ids.insert(app.id).second || launchers::find(app.id)) return 1; // One list, no store client twice.
        if (const auto* mark = app_marks::find(app.id); app.id != "nuvio" && (!mark || !mark->path)) { std::cerr << app.id << '\n'; return 2; }
    }
    const auto opaque = [](const std::vector<uint8_t>& cover) { return static_cast<double>(std::count_if(cover.begin(), cover.end(), [](uint8_t v) { return v > 127; })) / static_cast<double>(std::max<size_t>(1, cover.size())); };
    for (const auto& app : apps::catalog())
        if (const auto* mark = app_marks::find(app.id)) {
            const auto cover = app_art::rasterize(mark->path, 96);
            if (const auto share = opaque(cover); cover.size() != 96 * 96 || share < 0.05 || share > 0.95) { std::cerr << app.id << ' ' << share << '\n'; return 3; }
        }

    // The rasteriser: a square, a hole by the opposite winding, an arc's circle, a relative path, and refusals.
    const auto square = app_art::rasterize("M6 6H18V18H6Z", 24);
    if (square.size() != 576 || square[12 * 24 + 12] != 255 || square[2 * 24 + 2] != 0 || std::abs(opaque(square) - 0.25) > 0.001) return 4;
    const auto hole = app_art::rasterize("M4 4H20V20H4ZM8 8V16H16V8Z", 24);
    if (hole[12 * 24 + 12] != 0 || hole[5 * 24 + 5] != 255) return 5;
    if (std::abs(opaque(app_art::rasterize("M2 12a10 10 0 1 0 20 0a10 10 0 1 0-20 0z", 240)) - 0.5454) > 0.005) return 6;
    if (app_art::rasterize("m6 6h12v12h-12z", 24) != square) return 7;
    if (!app_art::rasterize("M1 1 X", 24).empty() || !app_art::rasterize("", 24).empty() || !app_art::rasterize("hello", 24).empty()) return 8;

    // Names.
    if (app_marks::named(L"VLC media player") != app_marks::find("vlc") || app_marks::named(L"Google Chrome") != app_marks::find("chrome") || app_marks::named(L"") || app_marks::named(L"Notion")) return 9;
    if (app_marks::slug(L"Yandex Music") != "yandexmusic" || app_marks::slug(L"Notepad++") != "notepadplusplus" || !app_marks::slug(L"Żabka").empty() || !app_marks::slug(L"a").empty()) return 10;
    if (apps::nameOf(L"/Applications/Notion.app") != L"Notion" || apps::nameOf(L"/usr/bin/vlc") != L"VLC") return 11;

    // Detection: Mac bundles, the store clients among them; Flatpak and PATH on Linux.
    {
        auto probe = probeOf({"/Applications/Spotify.app", "/Applications/Steam.app", "/Users/p/Applications/Discord.app", "/Applications/Firefox.app", "/Applications/RetroArch.app"}, false, true);
        probe.applications = {"/Applications", "/Users/p/Applications"};
        const auto found = apps::detect(probe);
        if (found.size() != 4 || !find(found, "steam") || !find(found, "spotify") || find(found, "retroarch") || find(found, "discord")->program != "/Users/p/Applications/Discord.app") return 12;
        apps::Choice choice;
        if (!apps::shown(choice, *find(found, "spotify")) || apps::shown(choice, *find(found, "firefox"))) return 13; // A browser waits in the settings.
        choice.shown = {{"spotify", false}, {"firefox", true}};
        if (apps::shown(choice, *find(found, "spotify")) || !apps::shown(choice, *find(found, "firefox"))) return 14;
    }
    {
        auto probe = probeOf({"/var/lib/flatpak/app/com.spotify.Client"}, false, false);
        probe.flatpak_apps = {"/var/lib/flatpak/app"};
        probe.which = [](std::wstring_view command) { return command == L"vlc" ? std::filesystem::path("/usr/bin/vlc") : std::filesystem::path{}; };
        const auto found = apps::detect(probe);
        if (found.size() != 2 || find(found, "spotify")->program != L"flatpak" || find(found, "spotify")->arguments != L"run com.spotify.Client" || find(found, "vlc")->program != "/usr/bin/vlc") return 15;
        const auto game = apps::makeGame(*find(found, "spotify"));
        if (gameKey(game) != "app:spotify" || !appEntry(game) || !isGame(game) || !game.installed || game.play_action->arguments != L"run com.spotify.Client" || !game.play_action->working_directory.empty()) return 16;
    }
#ifdef _WIN32
    {
        const auto probe = probeOf({L"C:\\Users\\p\\AppData\\Local\\Discord\\Update.exe", L"C:\\Program Files\\VideoLAN\\VLC\\vlc.exe"}, true, false);
        const auto found = apps::detect(probe);
        if (found.size() != 2 || find(found, "discord")->arguments != L"--processStart Discord.exe" || !find(found, "vlc")) return 17;
    }
#endif

    // The choice file: there and back, a damaged entry left out, another format refused.
    apps::Choice choice;
    choice.shown = {{"spotify", false}};
    choice.added = {{"0123456789abcdef", L"Notatki \"moje\"", fixturePath(L"C:\\Apps\\Notion.exe"), L"--tv"}};
    const auto read = apps::parse(apps::format(choice));
    if (!read.readable || read.shown != choice.shown || read.added != choice.added) return 18;
    if (apps::parse("{}").readable || apps::parse("nonsense").readable) return 19;
    if (!apps::parse(R"({"version":1,"added":[{"id":"x","name":"a","path":"relative"}]})").added.empty()) return 20;

    // The tiles: the right shape, the brand's colour at the edge, its mark in the middle.
    const auto game = apps::makeGame(apps::Found{"spotify", L"Spotify", L"/none", {}, true});
    for (const auto& [kind, width, height] : {std::tuple{ArtworkKind::cover, 512u, 512u}, {ArtworkKind::poster, 600u, 900u}, {ArtworkKind::landscape, 920u, 430u}}) {
        const auto image = image_codec::decode(app_art::tile(game, kind));
        if (!image || image->width != width || image->height != height) return 21;
        size_t green = 0;
        for (size_t i = 0; i < image->pixels.size(); i += 4) green += image->pixels[i + 1] > 150 && image->pixels[i + 2] < 90;
        if (green < 2000 || image->pixels[1] > 60) return 22;
    }
    if (!app_art::tile(game, ArtworkKind::hero).empty() || !app_art::tile(game, ArtworkKind::logo).empty()) return 23;
    // An icon of one colour stands on a darker shade of it.
    image_codec::Image icon; icon.width = icon.height = 64; icon.pixels.assign(64 * 64 * 4, 255);
    for (size_t i = 0; i < icon.pixels.size(); i += 4) { icon.pixels[i] = 240; icon.pixels[i + 1] = 60; icon.pixels[i + 2] = 40; }
    const auto icon_tile = image_codec::decode(app_art::iconTile(icon, 512, 512));
    if (!icon_tile || icon_tile->pixels[(256 * 512 + 256) * 4] != 240 || icon_tile->pixels[256 * 512 * 4] >= 220 || icon_tile->pixels[256 * 512 * 4] <= icon_tile->pixels[256 * 512 * 4 + 2]) return 24;

    // cdn.simpleicons.org's answer, and an .icns file's largest picture.
    const auto remote = app_art::parseRemote(R"(<svg fill="#1ED760" role="img" viewBox="0 0 24 24"><title>X</title><path d="M6 6H18V18H6Z"/></svg>)");
    if (!remote || remote->tone != 0x1ed760 || remote->path != "M6 6H18V18H6Z" || app_art::parseRemote("<html>not found</html>")) return 25;
    std::vector<uint8_t> icns{'i', 'c', 'n', 's', 0, 0, 0, 0};
    const auto chunk = [&](size_t size, uint8_t mark) {
        icns.insert(icns.end(), {'i', 'c', '0', '7', 0, 0, static_cast<uint8_t>((size + 8) >> 8), static_cast<uint8_t>(size + 8)});
        std::vector<uint8_t> data(size, mark); data[0] = 0x89; data[1] = 'P'; data[2] = 'N'; data[3] = 'G';
        icns.insert(icns.end(), data.begin(), data.end());
    };
    chunk(100, 1); chunk(300, 2); chunk(50, 3);
    if (const auto best = app_art::icnsPng(icns); best.size() != 300 || best[10] != 2) return 26;
    icns.resize(200); // Cut short: the whole pictures before the cut remain.
    if (app_art::icnsPng(icns).size() != 100 || !app_art::icnsPng({1, 2, 3}).empty()) return 27;
    std::cout << "apps ok\n";
    return 0;
}
