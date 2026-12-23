#include "../src/library/ludusavi.hpp"

#include <iostream>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}
}

int main() {
    // The latest release's package for this system; legacy builds and foreign hosts are skipped.
    const auto release = ludusavi::parseLatest(R"({"tag_name":"v0.31.0","assets":[
        {"name":"ludusavi-v0.31.0-legal.zip","browser_download_url":"https://github.com/mtkennerly/ludusavi/releases/download/v0.31.0/ludusavi-v0.31.0-legal.zip"},
        {"name":"ludusavi-v0.31.0-legacy-linux.tar.gz","browser_download_url":"https://github.com/mtkennerly/ludusavi/releases/download/v0.31.0/ludusavi-v0.31.0-legacy-linux.tar.gz"},
        {"name":"ludusavi-v0.31.0-linux.tar.gz","browser_download_url":"https://github.com/mtkennerly/ludusavi/releases/download/v0.31.0/ludusavi-v0.31.0-linux.tar.gz"},
        {"name":"ludusavi-v0.31.0-mac.tar.gz","browser_download_url":"https://github.com/mtkennerly/ludusavi/releases/download/v0.31.0/ludusavi-v0.31.0-mac.tar.gz"},
        {"name":"ludusavi-v0.31.0-win64.zip","browser_download_url":"https://github.com/mtkennerly/ludusavi/releases/download/v0.31.0/ludusavi-v0.31.0-win64.zip"},
        {"name":"ludusavi-v0.31.0-win32.zip","browser_download_url":"https://evil.example/ludusavi-v0.31.0-win32.zip"}]})");
#ifdef _WIN32
    check(release && release->asset == "ludusavi-v0.31.0-win64.zip" && release->tag == "v0.31.0", "Windows package");
#elif defined(__APPLE__)
    check(release && release->asset == "ludusavi-v0.31.0-mac.tar.gz", "macOS package");
#else
    check(release && release->asset == "ludusavi-v0.31.0-linux.tar.gz", "Linux package");
#endif
    check(!ludusavi::parseLatest(R"({"tag_name":"v1","assets":[{"name":"ludusavi-v1-win64.zip","browser_download_url":"https://evil.example/x.zip"},
        {"name":"ludusavi-v1-linux.tar.gz","browser_download_url":"https://evil.example/y.tar.gz"}]})"), "only GitHub's own downloads");

    // Finding the game: by ID, else by its title.
    ludusavi::Query steam{292030, "", L"The Witcher 3"};
    check(ludusavi::findArguments(steam) == std::vector<std::wstring>{L"find", L"--api", L"--steam-id", L"292030"}, "Steam ID");
    ludusavi::Query gog{0, "1207664663", L"The Witcher 3"};
    check(ludusavi::findArguments(gog) == std::vector<std::wstring>{L"find", L"--api", L"--gog-id", L"1207664663"}, "GOG ID");
    ludusavi::Query title{0, "", L"The Witcher 3 Wild Hunt"};
    check(ludusavi::findArguments(title) == std::vector<std::wstring>{L"find", L"--api", L"--normalized", L"--", L"The Witcher 3 Wild Hunt"}, "title");
    check(ludusavi::parseFind(R"({"games":{"The Witcher 3: Wild Hunt":{"score":1.0}}})") == std::optional<std::wstring>(L"The Witcher 3: Wild Hunt"), "found");
    check(ludusavi::parseFind(R"({"games":{"A":{"score":0.5},"B":{"score":0.9}}})") == std::optional<std::wstring>(L"B"), "best score");
    check(!ludusavi::parseFind(R"({"errors":{"unknownGames":["x"]},"games":{}})") && !ludusavi::parseFind("No info"), "unknown game");

    // Backups and restores.
    check(ludusavi::operationArguments(false, L"Game", "/pfx") == std::vector<std::wstring>{L"backup", L"--api", L"--force", L"--wine-prefix", L"/pfx", L"--", L"Game"},
          "backup with a prefix");
    check(ludusavi::operationArguments(true, L"Game", "/pfx") == std::vector<std::wstring>{L"restore", L"--api", L"--force", L"--", L"Game"}, "restore");
    const auto done = ludusavi::parseOperation(R"({"overall":{"totalGames":1,"totalBytes":150,"processedGames":1,"processedBytes":150},
        "games":{"Game":{"decision":"Processed","files":{"/a/save1":{"bytes":100},"/a/save2":{"bytes":50},"/a/old":{"change":"Removed","bytes":0}},"registry":{}}}})");
    check(done.ok && done.games == 1 && done.bytes == 150 && done.files == 2, "backup outcome");
    const auto nothing = ludusavi::parseOperation(R"({"overall":{"totalGames":0,"totalBytes":0,"processedGames":0,"processedBytes":0},"games":{}})");
    check(nothing.ok && !nothing.games, "nothing to back up");
    check(!ludusavi::parseOperation("garbage").ok, "not Ludusavi's answer");

    check(done.title == L"Game" && done.paths == std::vector<std::wstring>{L"/a/save1", L"/a/save2"}, "the files of a backup");
    check(ludusavi::operationArguments(true, L"Game", {}, 0, L"backup-1", "/copies") ==
          std::vector<std::wstring>{L"restore", L"--api", L"--force", L"--path", L"/copies", L"--backup", L"backup-1", L"--", L"Game"}, "restore from the folder of the backups");
    check(ludusavi::previewArguments(L"-A", {}) == std::vector<std::wstring>{L"backup", L"--preview", L"--api", L"--force", L"--", L"-A"}, "preview");

    // The player's own games in config.yaml.
    const std::string empty = "backup:\n  path: /b\ncustomGames: []\nlast: 1\n";
    const auto added = ludusavi::withCustomGame(empty, L"Moja \"Gra\"", {"/saves/a", "/saves/b c"});
    check(added && *added == "backup:\n  path: /b\ncustomGames:\n  - name: \"Moja \\\"Gra\\\"\"\n    integration: override\n    files:\n"
                             "      - \"/saves/a\"\n      - \"/saves/b c\"\nlast: 1\n", "the first own game");
    if (added) {
        check(ludusavi::customTitles(*added) == std::vector<std::wstring>{L"Moja \"Gra\""}, "its title read back");
        check(ludusavi::withCustomGame(*added, L"Moja \"Gra\"", {}) == std::optional<std::string>(empty), "taken out again");
    }
    const std::string own = "customGames:\r\n- name: 'It''s'\r\n  ignore: false\r\n  files:\r\n  - /old\r\n  - /older\r\n  registry:\r\n  - HKCU\r\n- name: Plain\r\n  files: []\r\ntail: x\r\n";
    check(ludusavi::customTitles(own) == std::vector<std::wstring>{L"It's", L"Plain"}, "titles in every style");
    const auto replaced = ludusavi::withCustomGame(own, L"It's", {"/new"});
    check(replaced && replaced->find("/old") == std::string::npos && replaced->find("- \"/new\"\n  registry:\r\n  - HKCU\r\n- name: Plain") != std::string::npos &&
          replaced->ends_with("tail: x\r\n"), "only its files change");
    const auto second = ludusavi::withCustomGame(own, L"Third", {"/c"});
    check(second && ludusavi::customTitles(*second) == std::vector<std::wstring>{L"Third", L"It's", L"Plain"}, "beside the others");
    check(ludusavi::customTitles(*ludusavi::withCustomGame("theme: dark", L"A", {"/a"})) == std::vector<std::wstring>{L"A"}, "a config without the list");
    check(!ludusavi::withCustomGame("customGames: [{name: A}]\n", L"B", {"/b"}), "flow style is left alone");

    if (failures) { std::cerr << failures << " failure(s)\n"; return 1; }
    std::cout << "Ludusavi requests and answers passed\n";
    return 0;
}
