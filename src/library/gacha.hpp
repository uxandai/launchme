#pragma once
// Gacha is a local library. A detected game opens its vendor's client, which owns sign-in,
// updates and game selection. Manual pins are explicit shortcuts chosen in Settings.
#include "../model/game.hpp"
#include <algorithm>

namespace gacha {
namespace fs = std::filesystem;
struct Locations {
    fs::path folder, hoyo, kuro;
    std::vector<fs::path> pins, roots;
    bool catalog = false;
};

inline std::vector<Game> scan(const Locations& paths) {
    const auto exists = [](const fs::path& file) {
        std::error_code ec;
        return file.is_absolute() && fs::is_regular_file(file, ec);
    };
    auto roots = paths.roots;
    if (paths.folder.is_absolute()) roots.insert(roots.begin(), paths.folder);
    for (const auto& client : {paths.hoyo, paths.kuro})
        if (client.is_absolute()) roots.push_back(client.parent_path());
    const auto clientFor = [&](bool kuro) {
        const auto& chosen = kuro ? paths.kuro : paths.hoyo;
        if (!chosen.empty()) return exists(chosen) ? chosen : fs::path{};
        for (const auto& root : roots) {
            if (!root.is_absolute()) continue;
            const auto vendor = kuro ? L"Wuthering Waves" : L"HoYoPlay";
            const auto directory = root.filename() == vendor ? root : root / vendor;
            if (exists(directory / "launcher.exe")) return directory / "launcher.exe";
        }
        return fs::path{};
    };
    const auto hoyo = clientFor(false), kuro = clientFor(true);
    std::vector<Game> games;
    const auto add = [&](std::string id, std::wstring name, const fs::path& exe, const fs::path& client) {
        Game game;
        game.source = GameSource::gacha;
        game.source_id = std::move(id);
        game.kind = GameKind::store;
        game.name = std::move(name);
        game.install_directory = exe.parent_path();
        game.executable = exe;
        game.play_action = {client.wstring(), {}, client.parent_path()};
        games.push_back(std::move(game));
    };
    struct Title { const char* id; const wchar_t* name; const char* folder; const char* binary; bool kuro; };
    constexpr Title titles[]{
        {"genshin", L"Genshin Impact", "Genshin Impact game", "GenshinImpact.exe", false},
        {"starrail", L"Honkai: Star Rail", "Star Rail Games", "StarRail.exe", false},
        {"zzz", L"Zenless Zone Zero", "ZenlessZoneZero Game", "ZenlessZoneZero.exe", false},
        {"honkai3", L"Honkai Impact 3rd", "Honkai Impact 3rd game", "BH3.exe", false},
        {"wuwa", L"Wuthering Waves", "Wuthering Waves Game", "Wuthering Waves.exe", true}
    };
    for (const auto& title : titles) {
        const auto& client = title.kuro ? kuro : hoyo;
        const auto before = games.size();
        if (!client.empty()) {
            auto folders = roots;
            folders.push_back(client.parent_path());
            for (const auto& root : folders) {
                if (!root.is_absolute()) continue;
                const auto base = title.kuro ? "Wuthering Waves" : "HoYoPlay";
                const fs::path dirs[]{root, root / title.folder, root / "games" / title.folder,
                                      root / base / title.folder, root / base / "games" / title.folder};
                const auto match = std::find_if(std::begin(dirs), std::end(dirs), [&](const auto& d) { return exists(d / title.binary); });
                if (match == std::end(dirs)) continue;
                add(title.id, title.name, *match / title.binary, client);
                break;
            }
        }
        if (paths.catalog && before == games.size()) {
            Game game;
            game.source = GameSource::gacha;
            game.source_id = title.id;
            game.kind = GameKind::store;
            game.name = title.name;
            game.installed = false;
            // Keep the vendor in charge of the installer and sign-in. No unofficial download links.
            const auto website = title.kuro ? L"https://wutheringwaves.kurogames.com/en/" : L"https://hoyoplay.hoyoverse.com/";
#ifdef _WIN32
            if (!client.empty()) game.install_action = {client.wstring(), {}, client.parent_path(), ActionKind::open_client};
            else
#endif
                game.install_action = {website, {}, {}, ActionKind::open_client};
            games.push_back(std::move(game));
        }
    }
    for (const auto& pin : paths.pins) {
        if (!exists(pin) || std::any_of(games.begin(), games.end(), [&](const Game& g) { return g.executable == pin; })) continue;
        // Stable key across launches, even for two identically named shortcuts.
        uint64_t hash = 14695981039346656037ull;
        for (const auto c : pin.lexically_normal().generic_u8string()) hash = (hash ^ c) * 1099511628211ull;
        add("pin" + std::to_string(hash), pin.stem().wstring(), pin, pin);
    }
    return games;
}
}
