// Games added by hand to Heroic and Bottles, read from their own files (src/library/foreign_games.hpp).
#include "../src/library/foreign_games.hpp"

#include <algorithm>
#include <iostream>

namespace {
constexpr const char* heroic_json = R"J({"games":[
 {"runner":"sideload","app_name":"aB3","title":"Zelda: Ship","is_installed":true,"install":{"executable":"/games/soh.appimage","platform":"linux","is_dlc":false}},
 {"runner":"sideload","app_name":"win1","title":"Old \"Windows\" Game","is_installed":true,"install":{"executable":"/games/old.exe","platform":"windows"}},
 {"runner":"sideload","app_name":"web","title":"A page","is_installed":true,"browserUrl":"https://example.com","install":{"platform":"Browser"}},
 {"runner":"sideload","app_name":"gone","title":"Removed","is_installed":false,"install":{"executable":"/x","platform":"linux"}},
 {"runner":"sideload","app_name":"bad id\"","title":"Bad","install":{"executable":"/x.exe","platform":"windows"}},
 {"title":"No id","install":{}}, 7]})J";
constexpr const char* bottles_yaml =
    "# Bottles\n"
    "1f0c:\n  bottle:\n    name: Gry\n    path: gry\n  icon: com.usebottles.bottles\n  id: 9a\n  name: 'Worms: Armageddon'\n  thumbnail: null\n"
    "2f0c:\n  bottle: {}\n  id: 9b\n  name: No bottle\r\n"
    "3f0c:\n  source: umu\n  bottle:\n    name: Gry\n  name: From umu\n"
    "4f0c:\n    name: \"Say \\\"hi\\\"\"\n    id: 9c\n    bottle:\n        path: my-bottle\n        name: My bottle\n";

int run() {
    const auto linux_games = foreign_games::parseHeroic(heroic_json, "linux", "/usr/bin/heroic");
    if (linux_games.size() != 2 || linux_games[0].name != L"Zelda: Ship" || linux_games[0].program != "/games/soh.appimage" || !linux_games[0].arguments.empty()) return 1;
    if (linux_games[1].program != "/usr/bin/heroic" || linux_games[1].arguments != L"--no-gui \"heroic://launch?appName=win1&runner=sideload\"") return 2;
    // On Windows the .exe starts on its own; without Heroic's program the others are left out.
    const auto windows_games = foreign_games::parseHeroic(heroic_json, "windows", {});
    if (windows_games.size() != 2 || windows_games[0].program != "/games/old.exe") return 3;
    if (!foreign_games::parseHeroic("{", "linux", "/h").empty() || !foreign_games::parseHeroic(R"({"games":{}})", "linux", "/h").empty()) return 4;

    const auto bottles = foreign_games::parseBottles(bottles_yaml, "/usr/bin/flatpak", L"run --command=bottles-cli com.usebottles.bottles ");
    if (bottles.size() != 2 || bottles[0].name != L"Worms: Armageddon" || bottles[0].program != "/usr/bin/flatpak" ||
        bottles[0].arguments != L"run --command=bottles-cli com.usebottles.bottles run -b \"Gry\" -p \"Worms: Armageddon\"") return 5;
    if (bottles[1].arguments != L"run --command=bottles-cli com.usebottles.bottles run -b \"My bottle\" -p \"Say \\\"hi\\\"\"") return 6;
    if (!foreign_games::parseBottles(bottles_yaml, {}, {}).empty() || !foreign_games::parseBottles("\n: :\n  -\n", "/b", {}).empty()) return 7;

    // CrossOver's applications, without the ones that remove or explain.
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "launchme-foreign-games";
    std::error_code ec; fs::remove_all(root, ec);
    for (const auto* folder : {"Games/Heroes III.app/Contents", "Games/Uninstall Heroes III.app/Contents", "Notes", "Diablo.app"}) fs::create_directories(root / folder, ec);
    auto apps = foreign_games::crossover(root);
    std::sort(apps.begin(), apps.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    const bool right = apps.size() == 2 && apps[0].name == L"Diablo" && apps[1].program == root / "Games" / "Heroes III.app" && foreign_games::crossover(root / "none").empty();
    fs::remove_all(root, ec);
    return right ? 0 : 8;
}
}

int main() {
    const int code = run();
    if (code) std::cerr << "Games of other launchers failed at checkpoint " << code << '\n';
    else std::cout << "Games of other launchers: done\n";
    return code;
}
