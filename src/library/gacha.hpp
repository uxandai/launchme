#pragma once
// Gacha is a local library. A detected game opens its vendor's client, which owns sign-in,
// updates and game selection. Manual pins are explicit shortcuts chosen in Settings.
// The catalog (titles below) lists the rest: an uninstalled one opens its client when it is
// installed, else the official download page; a title sold on Steam opens its Steam page there,
// and a coming one (no client yet) its website.
#include "../model/game.hpp"
#include <algorithm>
#include <array>
#include <cwctype>
#include <string_view>

namespace gacha {
namespace fs = std::filesystem;
// A program from Windows' installed programs list (its DisplayName and InstallLocation).
struct Program { std::wstring name; fs::path directory; };
struct Locations {
    fs::path folder, hoyo, kuro;
    std::vector<fs::path> pins, roots;
    bool catalog = false;
    std::vector<Program> programs;
};

// Who starts the game: HoYoPlay and the Wuthering Waves launcher can be chosen in Settings; the others
// are found by their installed program's name.
enum class Client { hoyo, kuro, own };
struct Title {
    const char* id;
    const wchar_t* name;
    Client client;
    std::array<const char*, 3> folders;      // The game's own folder names (under the client, the Gacha folder or Program Files).
    std::array<const char*, 2> binaries;     // Its executables (a region's other build second).
    std::array<const wchar_t*, 2> programs;  // Lowercase parts of its client's installed-program name.
    std::array<const char*, 3> launchers;    // The client's executable names, in its folder.
    const wchar_t* website;                  // The official page with the PC download (or the game's page).
    uint32_t steam_app_id = 0;               // Sold on Steam too.
    uint32_t rawg_id = 0;                    // Its RAWG page (Uzupełniaj opisy w tle).
    bool coming = false;                     // Not out yet: its website only.
};

inline constexpr Title titles[]{
    // HoYoPlay: games\<folder>\<exe> beside its launcher.exe (sg-hyp-api getGameConfigs).
    {"genshin", L"Genshin Impact", Client::hoyo, {"Genshin Impact game", "Genshin Impact"}, {"GenshinImpact.exe", "YuanShen.exe"},
     {L"hoyoplay", L"genshin impact"}, {"launcher.exe"}, L"https://genshin.hoyoverse.com/en/", 0, 401805},
    {"starrail", L"Honkai: Star Rail", Client::hoyo, {"Star Rail Games", "Honkai Star Rail", "Star Rail"}, {"StarRail.exe"},
     {L"hoyoplay", L"star rail"}, {"launcher.exe"}, L"https://hsr.hoyoverse.com/en-us/", 0, 961051},
    {"zzz", L"Zenless Zone Zero", Client::hoyo, {"ZenlessZoneZero Game", "Zenless Zone Zero"}, {"ZenlessZoneZero.exe"},
     {L"hoyoplay", L"zenless"}, {"launcher.exe"}, L"https://zenless.hoyoverse.com/en-us/", 4162040, 799266},
    {"honkai3", L"Honkai Impact 3rd", Client::hoyo, {"Honkai Impact 3rd game", "Honkai Impact 3rd"}, {"BH3.exe"},
     {L"hoyoplay", L"honkai impact"}, {"launcher.exe"}, L"https://honkaiimpact3.hoyoverse.com/global/en-us", 1671200, 58125},
    {"petitplanet", L"Petit Planet", Client::hoyo, {"Petit Planet Game", "Petit Planet"}, {"PetitPlanet.exe"},
     {L"hoyoplay"}, {"launcher.exe"}, L"https://planet.hoyoverse.com/en-us/home", 0, 0},
    // Kuro: Program Files\Wuthering Waves\launcher.exe, its game in "Wuthering Waves Game".
    {"wuwa", L"Wuthering Waves", Client::kuro, {"Wuthering Waves Game"}, {"Wuthering Waves.exe", "Client-Win64-Shipping.exe"},
     {L"wuthering waves"}, {"launcher.exe"}, L"https://wutheringwaves.kurogames.com/en/", 3513350, 959817},
    {"pgr", L"Punishing: Gray Raven", Client::own, {"Punishing Gray Raven"}, {"PGR.exe"},
     {L"punishing gray raven"}, {"launcher.exe"}, L"https://pgr.kurogame.net/", 4125930, 637510},
    // Gryphline and Yostar: GRYPHLINK, and C:\YostarGames\<Game>_EN_Gamelauncher.
    {"endfield", L"Arknights: Endfield", Client::own, {"GRYPHLINK", "EndField Game"}, {"Endfield.exe"},
     {L"gryphlink", L"endfield"}, {"Launcher.exe", "GRYPHLINK.exe"}, L"https://endfield.gryphline.com/", 4732690, 1009246},
    {"arknights", L"Arknights", Client::own, {"Arknights_EN_Gamelauncher"}, {"Arknights.exe"},
     {L"arknights_en", L"arknights launcher"}, {"Arknights_EN_Gamelauncher.exe"}, L"https://www.arknights.global/", 0, 405280},
    {"stellasora", L"Stella Sora", Client::own, {"StellaSora_EN_Gamelauncher"}, {"StellaSora.exe"},
     {L"stellasora", L"stella sora"}, {"StellaSora_EN_Gamelauncher.exe"}, L"https://stellasora.global/", 4813850, 0},
    // Perfect World: NTE's launcher (its game NTEGlobal\NTEGlobalGame.exe, which starts HTGame.exe), Tower of Fantasy's
    // (from the Level Infinite years). NIKKE: C:\NIKKE\Launcher, its game nikke.exe beside.
    {"nte", L"Neverness to Everness", Client::own, {"Neverness To Everness", "NTEGlobal"}, {"NTEGlobalGame.exe", "NTEGlobal/NTEGlobalGame.exe"},
     {L"neverness"}, {"NTEGlobalLauncher.exe", "NTEGlobal/NTEGlobalLauncher.exe", "launcher.exe"}, L"https://nte.perfectworld.com/en/main.html", 4508340, 985269},
    {"toweroffantasy", L"Tower of Fantasy", Client::own, {"TowerOfFantasy_Global"}, {"QRSL.exe"},
     {L"tower of fantasy"}, {"HottaLauncher.exe", "HottaLaunch/HottaLauncher.exe"}, L"https://tof.perfectworld.com/", 2064650, 833441},
    {"nikke", L"Goddess of Victory: NIKKE", Client::own, {"NIKKE"}, {"nikke.exe"},
     {L"nikke"}, {"Launcher/nikke_launcher.exe", "nikke_launcher.exe"}, L"https://nikke-en.com/", 0, 881388},
    {"infinitynikki", L"Infinity Nikki", Client::own, {"InfinityNikkiGlobal Launcher"}, {"InfinityNikki.exe"},
     {L"infinity nikki", L"infinitynikki"}, {"launcher.exe"}, L"https://infinitynikki.infoldgames.com/en/home", 3164330, 990189},
    {"reverse1999", L"Reverse: 1999", Client::own, {"reverse1999_global"}, {"reverse1999.exe"},
     {L"reverse1999", L"reverse: 1999"}, {"reverse1999-launcher.exe"}, L"https://re1999.bluepoch.com/", 3092660, 974481},
    {"gfl2", L"Girls' Frontline 2: Exilium", Client::own, {"GF2Exilium"}, {"GF2_Exilium.exe"},
     {L"exilium"}, {"PCLauncher.exe"}, L"https://gf2exilium.sunborngame.com/", 3347400, 997619},
    {"snowbreak", L"Snowbreak: Containment Zone", Client::own, {"Snowbreak", "SnowBreak"}, {"Game/Binaries/Win64/Game.exe"},
     {L"snowbreak"}, {"snow_launcher.exe", "Launcher.exe", "launcher.exe"}, L"https://snowbreak.amazingseasun.com/", 2668080, 974266},
    {"duetnightabyss", L"Duet Night Abyss", Client::own, {"Duet Night Abyss"}, {"EM/Binaries/Win64/EM-Win64-Shipping.exe"},
     {L"duet night abyss"}, {"EMLauncher.exe"}, L"https://duetnightabyss.dna-panstudio.com/", 3950020, 968616},
    // Global PC editions on Steam only: their Steam page.
    {"bluearchive", L"Blue Archive", Client::own, {}, {}, {}, {}, L"https://store.steampowered.com/app/3557620/", 3557620, 694456},
    {"umamusume", L"Umamusume: Pretty Derby", Client::own, {}, {}, {}, {}, L"https://store.steampowered.com/app/3224770/", 3224770, 1005745},
    {"p5x", L"Persona 5: The Phantom X", Client::own, {}, {}, {}, {}, L"https://store.steampowered.com/app/3061570/", 3061570, 945152},
    // Coming (NetEase, January 2027): its website.
    {"ananta", L"Ananta", Client::own, {}, {}, {}, {}, L"https://www.anantagame.com/", 4814120, 994083, true},
};

inline const Title* find(std::string_view id) {
    for (const auto& title : titles) if (id == title.id) return &title;
    return nullptr;
}

namespace detail {
inline bool isFile(const fs::path& file) {
    std::error_code ec;
    return file.is_absolute() && fs::is_regular_file(file, ec);
}
inline std::wstring lower(std::wstring text) {
    for (auto& ch : text) ch = static_cast<wchar_t>(std::towlower(ch));
    return text;
}
// `binary` in `root` or in its folders up to `depth` levels down, each level's first 64 folders only:
// a game folder holds thousands of files, but its executable sits near the top.
inline fs::path below(const fs::path& root, const char* binary, int depth) {
    if (!binary || !root.is_absolute()) return {};
    if (isFile(root / binary)) return root / binary;
    if (depth <= 0) return {};
    std::error_code ec;
    int folders = 0;
    for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && folders < 64; it.increment(ec)) {
        if (!it->is_directory(ec) || it->is_symlink(ec)) continue;
        ++folders;
        const auto name = it->path().filename().wstring();
        if (name.ends_with(L"_Data") || name == L"Content" || name == L"Engine" || name == L"Persistent") continue; // Assets, never the executable.
        if (auto found = below(it->path(), binary, depth - 1); !found.empty()) return found;
    }
    return {};
}
} // namespace detail

inline std::vector<Game> scan(const Locations& paths) {
    using detail::isFile;
    auto roots = paths.roots;
    if (paths.folder.is_absolute()) roots.insert(roots.begin(), paths.folder);
    for (const auto& client : {paths.hoyo, paths.kuro})
        if (client.is_absolute()) roots.push_back(client.parent_path());
    // The installed programs a title's client is named by (HoYoPlay, "Wuthering Waves", "NIKKE"...).
    const auto programsOf = [&](const Title& title) {
        std::vector<fs::path> found;
        for (const auto& program : paths.programs) {
            if (!program.directory.is_absolute()) continue;
            const auto name = detail::lower(program.name);
            for (const auto* part : title.programs)
                if (part && name.find(part) != name.npos) { found.push_back(program.directory); break; }
        }
        return found;
    };
    const auto launcherIn = [&](const Title& title, const fs::path& directory) {
        for (const auto* launcher : title.launchers) if (launcher && isFile(directory / launcher)) return directory / launcher;
        return fs::path{};
    };
    const auto clientFor = [&](const Title& title) {
        if (title.client != Client::own) {
            const bool kuro = title.client == Client::kuro;
            const auto& chosen = kuro ? paths.kuro : paths.hoyo;
            if (!chosen.empty()) return isFile(chosen) ? chosen : fs::path{};
            for (const auto& root : roots) {
                if (!root.is_absolute()) continue;
                const auto vendor = kuro ? L"Wuthering Waves" : L"HoYoPlay";
                const auto directory = root.filename() == vendor ? root : root / vendor;
                if (isFile(directory / "launcher.exe")) return directory / "launcher.exe";
            }
        } else {
            // A folder named like the game (a launcher installs beside it) in the chosen roots.
            for (const auto& root : roots)
                for (const auto* folder : title.folders)
                    if (folder && root.is_absolute())
                        if (auto launcher = launcherIn(title, root / folder); !launcher.empty()) return launcher;
        }
        for (const auto& directory : programsOf(title)) {
            if (auto launcher = launcherIn(title, directory); !launcher.empty()) return launcher;
            if (auto launcher = launcherIn(title, directory.parent_path()); !launcher.empty()) return launcher;
        }
        return fs::path{};
    };
    const auto gameFor = [&](const Title& title, const fs::path& client) {
        // The client's folder; a launcher in its own "Launcher" folder has the game beside that (NIKKE).
        auto home = client.parent_path();
        if (detail::lower(home.filename().wstring()) == L"launcher") home = home.parent_path();
        auto folders = roots;
        if (!client.empty()) folders.push_back(home);
        for (const auto& directory : programsOf(title)) folders.push_back(directory);
        for (const auto& root : folders) {
            if (!root.is_absolute()) continue;
            for (const auto* binary : title.binaries) {
                if (!binary) continue;
                // The usual places by name, then (the client's own folder only) anywhere a few levels down.
                const auto base = title.client == Client::kuro ? "Wuthering Waves" : "HoYoPlay";
                for (const auto* folder : title.folders) {
                    if (!folder) continue;
                    for (const auto& dir : {root / folder, root / "games" / folder, root / base / folder, root / base / "games" / folder})
                        if (isFile(dir / binary)) return dir / binary;
                }
                if (isFile(root / binary)) return root / binary;
            }
        }
        if (!client.empty())
            for (const auto* binary : title.binaries)
                if (auto found = detail::below(home, binary, 3); !found.empty()) return found;
        return fs::path{};
    };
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
    for (const auto& title : titles) {
        const auto client = title.coming ? fs::path{} : clientFor(title);
        if (!client.empty())
            if (const auto exe = gameFor(title, client); !exe.empty()) {
                add(title.id, title.name, exe, client);
                continue;
            }
        if (!paths.catalog) continue;
        Game game;
        game.source = GameSource::gacha;
        game.source_id = title.id;
        game.kind = GameKind::store;
        game.name = title.name;
        game.installed = false;
        // Keep the vendor in charge of the installer and sign-in. No unofficial download links.
#ifdef _WIN32
        if (!client.empty()) game.install_action = {client.wstring(), {}, client.parent_path(), ActionKind::open_client};
        else
#endif
            game.install_action = {title.website, {}, {}, ActionKind::open_client};
        games.push_back(std::move(game));
    }
    for (const auto& pin : paths.pins) {
        if (!isFile(pin) || std::any_of(games.begin(), games.end(), [&](const Game& g) { return g.executable == pin; })) continue;
        // Stable key across launches, even for two identically named shortcuts.
        uint64_t hash = 14695981039346656037ull;
        for (const auto c : pin.lexically_normal().generic_u8string()) hash = (hash ^ c) * 1099511628211ull;
        add("pin" + std::to_string(hash), pin.stem().wstring(), pin, pin);
    }
    return games;
}
}
