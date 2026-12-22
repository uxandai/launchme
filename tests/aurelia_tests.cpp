// Protocol and filesystem contracts, using this executable as the fake child. No Steam session,
// network or real Aurelia executable is ever used by this test.
#include "../src/library/game_log.hpp"
#include "../src/platform/unix_descriptors.hpp"
#include "../src/store/aurelia.hpp"
#include "../src/store/aurelia_stream.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/updater.hpp"
#include "../src/platform/text_encoding.hpp"
#include <Windows.h>
#include <algorithm>
#include <iostream>
#include <thread>
#include <atomic>
#include <cwchar>
#include <fstream>
#include <iterator>
#ifndef _WIN32
#include <csignal>
#include <cstring>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#define CHECK(x) do { if (!(x)) { std::cerr << "Aurelia check " << __LINE__ << ": " << #x << '\n'; return __LINE__; } } while (false)
using C = aurelia::Command;
json::Value parsed(std::string_view text) { const auto v = json::parse(text); if (!v) throw std::runtime_error("fixture"); return *v; }

// The compat list: the minimum and the pinned release; tags with or without "v".
int compatList() {
    using S = aurelia::Support;
    if (aurelia::minimum_version != L"v0.3.1" || aurelia::pinned_version != L"v0.7.1" ||
        aurelia::pinned_version != aurelia::compatible_versions[std::size(aurelia::compatible_versions) - 1]) return 1;
    if (aurelia::support(L"") != S::missing || aurelia::support(L"garbage") != S::missing) return 2;
    if (aurelia::support(L"v0.2.6") != S::outdated || aurelia::support(L"0.3.0") != S::outdated) return 3;
    if (aurelia::support(L"v0.3.1") != S::older || aurelia::support(L"0.4.1") != S::older || aurelia::support(L"v0.7.0") != S::older) return 4;
    if (aurelia::support(L"v0.7.1") != S::supported || aurelia::support(L"0.7.1") != S::supported) return 5;
    if (aurelia::support(L"v0.7.2") != S::newer || aurelia::support(L"v1.0.0") != S::newer) return 6;
    if (aurelia::releaseUrl(L"v0.5.7") != L"https://api.github.com/repos/Drackrath/Aurelia/releases/tags/v0.5.7") return 7;
    if (!aurelia::atLeast(L"v0.7.1", L"0.7.1") || !aurelia::atLeast(L"0.8.0", L"0.7.1") || aurelia::atLeast(L"v0.7.0", L"0.7.1") || aurelia::atLeast(L"", L"0.7.0")) return 9;
    // config game: read only, the game's id.
    if (aurelia::arguments({aurelia::Command::game_config, 902}) != std::vector<std::wstring>{L"--json", L"config", L"game", L"902"}) return 8;
    return 0;
}

int main(int argc, char** argv) {
    if (const int code = compatList()) { std::cerr << "Aurelia compat list check failed: " << code << '\n'; return 900 + code; }
    // A stand-in for Aurelia's daemon: it serves the endpoint until it is ended.
    if (argc > 2 && std::string_view(argv[1]) == "--fixture-daemon") {
#ifdef _WIN32
        const auto name = text_encoding::wideLenient(argv[2]);
        const auto make = [&] { return CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, nullptr); };
        HANDLE current = make(); if (current == INVALID_HANDLE_VALUE) return 4;
        // As a real daemon: the next instance waits while a client is served; this one ends when the client does.
        while (true) {
            ConnectNamedPipe(current, nullptr);
            const HANDLE next = make();
            char buffer[64]; DWORD received = 0;
            while (ReadFile(current, buffer, sizeof(buffer), &received, nullptr) && received) {}
            DisconnectNamedPipe(current); CloseHandle(current); current = next;
        }
#else
        const std::string path = argv[2];
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address{}; address.sun_family = AF_UNIX;
        if (fd < 0 || path.size() >= sizeof(address.sun_path)) return 4;
        memcpy(address.sun_path, path.c_str(), path.size() + 1);
        unlink(path.c_str());
        if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(fd, 8) != 0) return 4;
        while (true) { const int client = accept(fd, nullptr, nullptr); if (client >= 0) close(client); }
#endif
    }
    if (argc > 1 && std::string_view(argv[1]) == "--json") {
        const std::string command = argc > 2 ? argv[2] : "";
        if (command == "login") {
            wchar_t profile[4096]{}; if (!GetEnvironmentVariableW(L"AURELIA_CONFIG_DIR", profile, 4096)) return 2;
            wchar_t endpoint[4096]{};
            if (!GetEnvironmentVariableW(L"AURELIA_DAEMON_SOCKET", endpoint, 4096) || aurelia::daemonEndpoint(profile) != endpoint) return 3;
            std::cout << R"({"logged_in":true,"steam_id":76561198000000001,"account":"fixture"})"; return 0;
        }
        if (command == "available") { std::cerr << "log before result\n\x1b[32m{\n  \"available\": true\n}\x1b[0m\n"; return 0; }
        if (command == "info" && argc > 3 && std::string_view(argv[3]) == "903") { for (int i = 0; i < 18000; ++i) std::cout << std::string(1024, 'x'); return 0; }
        if (command == "info") { Sleep(15000); return 0; }
        if (command == "chat") {
            std::cout << R"({"event":"ready","with":76561198000000001})" << std::endl;
            while (true) Sleep(50);
        }
        if (command == "verify") { std::cerr << R"({"event":"progress","state":"verifying","bytes_downloaded":1,"total_bytes":4})" << std::endl;
            std::cout << R"({"app_id":902,"status":"verified"})"; return 0; }
        std::cout << R"({"error":"fixture failure"})"; return 7;
    }
    i18n::setLanguage(i18n::Language::en);
    const auto big = parsed("18446744073709551615"), precision = parsed("8593343465227540543");
    CHECK(aurelia::integer(&big) == UINT64_MAX && aurelia::integer(&precision) == 8593343465227540543ULL);
    for (const auto invalid : {"-1", "1.0", "1e3", "18446744073709551616", "null", "true"}) { const auto n = parsed(invalid); CHECK(!aurelia::integer(&n)); }
    aurelia::Request request{C::downgrade, 902, 903, 8593343465227540543ULL};
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"downgrade", L"902", L"--depot", L"903", L"--manifest", L"8593343465227540543"}));
    request = {C::stand_in}; CHECK(aurelia::arguments(request).empty());
    request.text = L"off"; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"config", L"aureliaworks", L"off"}));
    request.text = L"auto"; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"config", L"aureliaworks", L"auto", L"--install", L"--ticket-check", L"on"}));
    request = {C::login_qr}; request.device = L"Launchme on host";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"login", L"--qr", L"--timeout", L"300", L"--device-name", L"Launchme on host"}));
    request = {C::chat_send}; request.id = 76561198000000001ULL; request.text = L"--help & \"hello\" \\";
    CHECK(aurelia::arguments(request).back() == request.text && aurelia::arguments(request)[4] == L"--");
    request.text.assign(4001, L'a'); CHECK(aurelia::arguments(request).empty());
    request = {C::play, 902}; CHECK(aurelia::arguments(request).back() == L"--steam");
#ifdef _WIN32
    request.steam = false; CHECK(aurelia::arguments(request)[6] == L"none" && aurelia::arguments(request)[5] == L"--steam-mode");
#elif defined(__APPLE__)
    // macOS: the Mac's own build plainly, a Windows one through the Windows Steam client in Wine.
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"play", L"902", L"--no-update", L"--steam"}));
    request.steam = false; request.text = L"macos";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"play", L"902", L"--no-update", L"--steam-mode", L"none"}));
    request.text = L"windows";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"play", L"902", L"--no-update", L"--platform", L"windows", L"--steam-mode", L"wine"}));
    request.folder = L"/soju/bin/wine"; // aureliaworks: in this Wine, without the Steam client.
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"play", L"902", L"--no-update", L"--platform", L"windows", L"--steam-mode", L"none", L"--proton", L"/soju/bin/wine"}));
    request.folder.clear();
    request.text = L"linux"; CHECK(aurelia::arguments(request).empty());
    request = {C::install, 902}; request.text = L"macos"; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"install", L"902"}));
    request.text = L"windows"; request.folder = L"/games/steam";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"install", L"902", L"--platform", L"windows", L"--library", L"/games/steam"}));
    request = {C::steam_wine_runner}; CHECK(aurelia::arguments(request).empty()); // The program's full path only.
    request.folder = L"/soju/bin/wine";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"config", L"steam-wine-runner", L"/soju/bin/wine"}));
#else
    // Linux: never `--windows` (no Proton); the native build or the Windows one through Aurelia's Proton.
    request.steam = false; CHECK(aurelia::arguments(request)[5] == L"none" && aurelia::arguments(request)[4] == L"--steam-mode");
    {
        const auto standalone = aurelia::arguments(request);
        CHECK(std::find(standalone.begin(), standalone.end(), L"--windows") == standalone.end());
    }
    request.text = L"linux";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"play", L"902", L"--no-update", L"--platform", L"linux", L"--steam-mode", L"none"}));
    request.text = L"macos"; CHECK(aurelia::arguments(request).empty());
    request = {C::install, 902}; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"install", L"902"}));
    request.text = L"linux"; request.folder = L"/games/steam";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"install", L"902", L"--platform", L"linux", L"--library", L"/games/steam"}));
#endif
    // Steam's collections, read only (pull, list, show <id>; never push or sync); an id is only letters,
    // digits, '-' and '_'.
    request = {C::collections_pull}; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"collections", L"pull"}));
    request = {C::collections_list}; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"collections", L"list"}));
    request = {C::collections_show}; request.text = L"uc-1a2b"; CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"collections", L"show", L"uc-1a2b"}));
    request.text = L"--force"; CHECK(aurelia::arguments(request).empty());
    request.text = L"a b"; CHECK(aurelia::arguments(request).empty());
    request.text.clear(); CHECK(aurelia::arguments(request).empty());
    {
        const auto list = aurelia::collectionList(*json::parse(R"({"namespace_version":3,"collections":[{"id":"favorite","name":"","dynamic":false},{"id":"uc-x","name":"RPG","dynamic":false},{"id":"uc-d","name":"Dyn","dynamic":true}]})"));
        CHECK(list && list->size() == 2 && (*list)[0].id == "user-collections.favorite" && (*list)[1].id == "user-collections.uc-x" && (*list)[1].name == L"RPG");
        CHECK(!aurelia::collectionList(*json::parse(R"({"collections":[{"id":"../x","name":"Bad"}]})")));
        CHECK(!aurelia::collectionList(*json::parse(R"([])")));
        const auto members = aurelia::collectionMembers(*json::parse(R"({"id":"uc-x","app_ids":[620,902]})"));
        CHECK(members && *members == std::vector<uint32_t>({620, 902}));
        CHECK(!aurelia::collectionMembers(*json::parse(R"({"app_ids":[0]})")) && !aurelia::collectionMembers(*json::parse(R"({"app_ids":"620"})")));
        // Aurelia is the library when it is on and replaces Steam, or no Steam client is signed in here.
        CHECK(aurelia::librarySource(true, false, false) && aurelia::librarySource(true, true, true) && !aurelia::librarySource(true, false, true) &&
              !aurelia::librarySource(false, true, false));
    }
    request = {C::presence}; request.text = L"bogus"; CHECK(aurelia::arguments(request).empty());
    request = {C::presence}; request.text = L"offline";
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"config", L"presence", L"offline"}));
    request = {C::presence, 7}; request.text = L"online"; // Not the chat history that follows it in the switch.
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"config", L"presence", L"online"}));
    request = {C::move, 902}; request.folder = L"relative"; CHECK(aurelia::arguments(request).empty());
    CHECK(aurelia::arguments({C::uninstall, 0}).empty());
    request = {C::cloud_sync, 902}; request.direction = aurelia::Request::Direction::down;
    CHECK(aurelia::arguments(request).back() == L"--down");
    {
        // Log Aurelii: a logged sync asks for Aurelia's -vv output too.
        const auto plain = aurelia::arguments(request);
        request.log = L"saves.aurelia.log";
        const auto logged = aurelia::arguments(request);
        CHECK(std::find(plain.begin(), plain.end(), L"-vv") == plain.end() && std::find(logged.begin(), logged.end(), L"-vv") != logged.end());
        request.log.clear();
    }
    // `running`: the games Aurelia runs now; anything else is no answer.
    CHECK(aurelia::runningApps(*json::parse(R"({"running":[{"app_id":902,"name":"Fixture","pid":4242}]})")) == std::vector<uint32_t>{902});
    CHECK(aurelia::runningApps(*json::parse(R"({"running":[]})")) && aurelia::runningApps(*json::parse(R"({"running":[]})"))->empty());
    CHECK(!aurelia::runningApps(*json::parse(R"({"status":"ok"})")) && !aurelia::runningApps(*json::parse(R"({"running":[{"app_id":0}]})")));
    // The in-app sign-in: the account on the command line, the password never (the child's environment).
    CHECK(aurelia::arguments({C::login_qr}) == std::vector<std::wstring>({L"--json", L"login", L"--qr", L"--timeout", L"300"}));
    request = {C::login_password}; request.text = L"fixture"; request.secret = L"hunter2";
    {
        const auto line = aurelia::arguments(request);
        CHECK(line == std::vector<std::wstring>({L"--json", L"login", L"-u", L"fixture"}));
        CHECK(std::find(line.begin(), line.end(), request.secret) == line.end());
    }
    for (const auto* invalid : {L"", L"-h", L"--qr", L"two words", L"tab\tname"}) { request.text = invalid; CHECK(aurelia::arguments(request).empty()); }
    request.text.assign(65, L'a'); CHECK(aurelia::arguments(request).empty());
    request.text = L"fixture"; request.secret.clear(); CHECK(aurelia::arguments(request).empty());
    // Steam Family Sharing: a borrowed game is kept and marked; one neither owned nor shared is not.
    // Aurelia 0.4+ also returns non-game types (Soundtrack, Music, Tool, DLC) in list --json: skip them.
    {
        const auto shared = aurelia::library(parsed(R"([{"app_id":902,"name":"Owned","type":"Game","is_installed":true,"is_owned":true},{"app_id":903,"name":"Borrowed","type":"Removed","is_installed":false,"is_owned":false,"is_family_shared":true},{"app_id":904,"name":"Neither","is_installed":true,"is_owned":false},{"app_id":905,"name":"OST","type":"Soundtrack","is_installed":true,"is_owned":true},{"app_id":906,"name":"Album","type":"Music","is_installed":true,"is_owned":true},{"app_id":907,"name":"Legacy","type":null,"is_installed":false,"is_owned":true},{"app_id":908,"name":"App 908","is_installed":false,"is_owned":true}])"), 76561198000000001ULL);
        // 908: Aurelia 0.5.8's stand-in for an app without app info, not installed: left out.
        CHECK(shared && shared->size() == 3 && !shared->front().family_shared && (*shared)[1].app_id == 903 && (*shared)[1].family_shared && shared->back().app_id == 907);
    }
    std::vector<json::Value> frames;
    aurelia::JsonStream stream;
    const std::string chunks = "log [debug]\n\x1b[32m{\n\"id\":8593343465227540543,\"text\":\"braces {} [ ] and \\\"quote\\\"\"}\x1b[0m\n[1,2]";
    for (char c : chunks) CHECK(stream.feed(std::string_view(&c, 1), [&](const auto& item) { frames.push_back(item); }));
    CHECK(frames.size() == 2 && aurelia::integer(frames[0].get("id")) == 8593343465227540543ULL && !stream.incomplete());
    aurelia::JsonStream small(8); CHECK(!small.feed("{\"123456789\":0}", {}));
    aurelia::JsonStream incomplete; CHECK(incomplete.feed("{\"id\":", {}) && incomplete.incomplete());
    const auto games = aurelia::library(parsed(R"([{"app_id":902,"name":"Fixture","is_installed":true,"is_owned":true,"install_path":"D:\\Library\\Fixture","playtime_forever_minutes":120}])"), 76561198000000001ULL);
    CHECK(games && games->size() == 1 && games->front().store_playtime_minutes == 120 && games->front().account_id == "76561198000000001");
    CHECK(!aurelia::library(parsed(R"([{"app_id":902,"name":"Broken"}])"), 1));
    CHECK(!aurelia::library(parsed("{}"), 1));
    CHECK(!aurelia::library(parsed("[]"), 0));
    const auto friend_list = aurelia::friends(parsed(R"([{"steam_id":76561198000000001,"persona_name":"Friend","persona_state":1,"game_name":"Fixture"}])"));
    CHECK(friend_list.friends.size() == 1 && friend_list.friends[0].id == 76561198000000001ULL && friend_list.friends[0].status == 1);
    CHECK(!friend_list.no_presence && friend_list.error.empty());
    // Bare IDs (the daemon's persona_state is null until Steam answers) are not a roster of offline friends.
    const auto bare = aurelia::friends(parsed(R"([{"steam_id":76561198000000001,"persona_name":null,"persona_state":null},{"steam_id":76561198000000002}])"));
    CHECK(bare.no_presence && !bare.error.empty() && bare.friends.size() == 2);
    CHECK(!aurelia::friends(parsed(R"([{"steam_id":76561198000000001,"persona_name":"Luna","persona_state":null},{"steam_id":76561198000000002}])")).no_presence); // One name is enough.
    CHECK(!aurelia::friends(parsed(R"([{"steam_id":76561198000000001,"persona_state":0}])")).no_presence); // A known "offline".
    CHECK(!aurelia::friends(parsed("[]")).no_presence);
    auto cloud = aurelia::cloud({true, false, parsed(R"({"files":[{"filename":"save.dat"}]})")}, false);
    CHECK(cloud.state == aurelia::CloudState::files); // A remote file listing never claims synchronization.
    cloud = aurelia::cloud({true, false, parsed(R"({"status":"ok","failed":[{"filename":"save.dat"}]})")}, true);
    CHECK(cloud.state == aurelia::CloudState::failed); // Exit 0 is not a successful restore.
    cloud = aurelia::cloud({true, false, parsed(R"({"status":"conflicts","conflicts":[{}]})")}, true);
    CHECK(cloud.state == aurelia::CloudState::conflicts && cloud.conflicts == 1);
    CHECK(aurelia::cloud({true, false, parsed(R"({"status":"incomplete","skipped":[{}]})")}, true).state == aurelia::CloudState::incomplete);
    CHECK(aurelia::cloud({true, false, parsed(R"({"status":"ok","conflicts":[],"failed":[],"skipped":[]})")}, true).state == aurelia::CloudState::synced);
    CHECK(aurelia::cloud({true, false, parsed(R"({"status":"ok","conflicts":"broken"})")}, true).state == aurelia::CloudState::failed);
    CHECK(!aurelia::checked({C::install, 902}, {true, false, parsed(R"({"app_id":902,"status":"cancelled"})")}).ok);
    CHECK(!aurelia::checked({C::verify, 902}, {true, false, parsed(R"({"app_id":903,"status":"verified"})")}).ok);
    const auto dlc = aurelia::dlcs(parsed(R"({"dlc":[{"app_id":903,"name":"DLC","owned":null,"installed":false,"disabled":false}]})"));
    CHECK(dlc && !dlc->front().owned.has_value());
    const auto progress = aurelia::downloads(parsed(R"([{"app_id":902,"downloaded_bytes":0,"total_bytes":9000000000,"is_downloading":true}])"));
    CHECK(progress && progress->front().progress.percent() == 0 && progress->front().progress.total == 9000000000ULL);
    CHECK(!aurelia::downloads(parsed("{}")));
    // The install backlog: paused, stopped and interrupted entries are not running downloads.
    const auto backlog = aurelia::downloads(parsed(R"([{"app_id":1,"state":"running","is_downloading":true},{"app_id":2,"state":"paused","downloaded_bytes":5,"total_bytes":10},{"app_id":3,"state":"aborted"},{"app_id":4,"state":"queued"}])"));
    CHECK(backlog && backlog->size() == 4 && !(*backlog)[0].backlog && (*backlog)[1].backlog && (*backlog)[2].backlog && (*backlog)[3].backlog);
    CHECK((*backlog)[0].progress.phase == InstallPhase::downloading && (*backlog)[1].progress.phase == InstallPhase::paused &&
          !(*backlog)[1].progress.live && (*backlog)[3].progress.phase == InstallPhase::queued);
    CHECK(aurelia::arguments({C::install_pause, 902}) == std::vector<std::wstring>({L"--json", L"install", L"pause", L"902"}));
    CHECK(aurelia::arguments({C::install_resume, 902}) == std::vector<std::wstring>({L"--json", L"install", L"resume", L"902"}));
    CHECK(aurelia::arguments({C::install_forget, 902}) == std::vector<std::wstring>({L"--json", L"install", L"forget", L"902"}));
    { aurelia::Request forget{C::install_forget, 902}; forget.delete_files = true; CHECK(aurelia::arguments(forget).back() == L"--delete-files"); }
    CHECK(aurelia::arguments({C::install_pause}).empty()); // Needs a game.
    CHECK(aurelia::arguments({C::duplicates}) == std::vector<std::wstring>({L"--json", L"duplicates"}));
    { aurelia::Request relink{C::relink, 902}; CHECK(aurelia::arguments(relink).empty()); // Relative or missing library: refused.
      relink.folder = L"D:\\SteamLibrary";
#ifdef _WIN32
      CHECK(aurelia::arguments(relink) == std::vector<std::wstring>({L"--json", L"relink", L"902", L"D:\\SteamLibrary"}));
      relink.command = C::import_files; CHECK(aurelia::arguments(relink)[1] == L"import");
#endif
    }
    CHECK(aurelia::checked({C::install_resume, 902}, {true, false, parsed(R"({"app_id":902,"status":"installed"})")}).ok);
    CHECK(!aurelia::checked({C::relink, 902}, {true, false, parsed(R"({"app_id":902,"status":"imported"})")}).ok);
    const auto twice = aurelia::duplicates(parsed(R"({"duplicates":[{"app_id":620,"name":"Portal 2","keep":{"install_path":"C:/a"},"remove":[{"install_path":"D:/b","size_bytes":100},{"install_path":"E:/c","size_bytes":50}]},{"app_id":7,"remove":[]}]})"));
    CHECK(twice && twice->size() == 1 && twice->front().app == 620 && twice->front().stale.size() == 2 && twice->front().reclaimable == 150);
    CHECK(!aurelia::duplicates(parsed("[]")));
    const auto history = aurelia::chatHistory(parsed(R"([{"timestamp":20,"from_self":true,"message":"second"},{"timestamp":10,"from_self":false,"message":"first"}])"));
    CHECK(history && history->front().text == L"first");
    CHECK(!aurelia::chatHistory(parsed(R"([{"timestamp":20,"message":"bad"}])")));
    const auto achievements = aurelia::achievements(parsed(R"({"achievements":[{"achievement_key":"FIRST","name":"First","visible":true,"unlocked":true,"unlock_time":123,"rarity":3.4}]})"));
    CHECK(achievements.complete && achievements.total == 1 && achievements.unlocked == 1 && achievements.items[0].unlocked_at == 123);

    const std::string hash(64, 'a');
    const auto asset = text_encoding::utf8(aurelia::asset_name); // aurelia_windows_x86_64.exe, aurelia_linux_x86_64...
    const auto release_text = R"({"tag_name":"v0.1.40","assets":[{"name":")" + asset + R"(","browser_download_url":"https://github.com/Drackrath/Aurelia/releases/download/v0.1.40/)" + asset + R"(","size":8693760,"digest":"sha256:)" + hash + R"("}]})";
    const auto release = aurelia::parseRelease(release_text);
    CHECK(release && release->size == 8693760 && release->sha256 == hash);
    CHECK(!aurelia::parseRelease("{}") && !aurelia::parseRelease("broken"));
    auto wrong = release_text;
    for (size_t at; (at = wrong.find(asset)) != std::string::npos;) wrong.replace(at, asset.size(), "aurelia_macOS_arm64");
    CHECK(!aurelia::parseRelease(wrong)); // Another system's build is never installed.
    CHECK(aurelia::allowedDownload(release->url) && !aurelia::allowedDownload(L"https://github.com.evil/Drackrath/Aurelia/releases/download/a"));
    CHECK(!aurelia::allowedDownload(L"https://github.com/other/Aurelia/releases/download/a"));
    CHECK(!aurelia::allowedDownload(L"http://release-assets.githubusercontent.com/a"));

    const auto root = std::filesystem::temp_directory_path() / (L"launchme-aurelia-test-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    struct Cleanup { std::filesystem::path root; ~Cleanup() { std::error_code e; std::filesystem::remove_all(root, e); } } cleanup{root};
    const auto roster = parsed(R"([{"app_id":902,"name":"Owned","is_installed":true,"is_owned":true}])");
    CHECK(aurelia::saveLibraryCache(root / L"cache", 76561198000000001ULL, roster));
    CHECK(aurelia::loadLibraryCache(root / L"cache", 76561198000000001ULL));
    CHECK(!aurelia::loadLibraryCache(root / L"cache", 76561198000000002ULL));
    CHECK(!aurelia::saveLibraryCache(root / L"cache", 0, roster));
    std::vector<C> calls; bool shared = false, target = true, conflict = false, upload_failure = false, native = false, play_failure = false, play_cancel = false, cloud_off = false;
#ifdef __APPLE__ // Its own names for the native build and for how a Windows one runs.
    const std::string native_targets = R"({"targets":[{"id":"macos","platform":"macos","steam_mode":"none","available":true},{"id":"macos-host","platform":"macos","steam_mode":"host","available":true},{"platform":"windows","steam_mode":"wine","available":true}]})";
    const std::string windows_targets = R"({"targets":[{"id":"macos-host","platform":"macos","steam_mode":"host","available":true},{"platform":"windows","steam_mode":"wine","available":true}]})";
    {
        const auto there = aurelia::steamWine({true, false, parsed(R"({"steam_exe_present":true,"saved_login":true,"logged_in":false,"steam_wine_runner_configured":true})")});
        CHECK(there.known && there.installed && there.signed_in && there.runner);
        CHECK(!aurelia::steamWine({true, false, parsed("{}")}).known && !aurelia::steamWine({}).known);
    }
#else
    const std::string native_targets = R"({"targets":[{"id":"linux","platform":"linux","steam_mode":null,"available":true},{"platform":"windows","steam_mode":"none","available":true}]})";
    const std::string windows_targets = R"({"targets":[{"id":"linux-host","platform":"linux","steam_mode":"host","available":true},{"platform":"windows","steam_mode":"none","available":true}]})";
#endif
    std::wstring played; // The build `play` was asked for (Linux).
    std::filesystem::path synced_log; // The log a sync was given.
    aurelia::Transport workflow = [&](const aurelia::Request& r, const aurelia::Cancel&, const aurelia::Event&) {
        calls.push_back(r.command);
        auto reply = [&](std::string_view value) { return aurelia::Reply{true, false, parsed(value)}; };
        if (r.command == C::library) return shared ? reply(R"([{"app_id":902,"name":"Borrowed","is_owned":false,"is_family_shared":true}])") : aurelia::Reply{true, false, roster};
        if (r.command == C::launch_targets && native)
            return reply(native_targets);
        if (r.command == C::launch_targets) return target ? reply(windows_targets) : reply(R"({"targets":[{"platform":"windows","steam_mode":"host","available":true}]})");
        if (r.command == C::play) {
            played = r.text;
            if (play_cancel) return aurelia::Reply{false, true, {}, L"Cancelled"};
            if (play_failure) return aurelia::Reply{false, false, {}, L"Exited with code 1"};
            return reply(R"({"app_id":902,"status":"finished"})");
        }
        // Aurelia 0.3: the game's own switch; off, `play` leaves its saves alone and so does Launchme.
        if (r.command == C::game_config) return cloud_off ? reply(R"({"app_id":902,"cloud_sync":false,"cloud_sync_effective":false})") : reply(R"({"app_id":902,"cloud_sync":null,"cloud_sync_effective":true})");
        if (r.command == C::cloud_sync) {
            synced_log = r.log;
            if (conflict && r.direction == aurelia::Request::Direction::down) return reply(R"({"status":"conflicts","conflicts":[{"filename":"save.dat"}]})");
            if (upload_failure && r.direction == aurelia::Request::Direction::up) return reply(R"({"status":"failed","failed":[{"filename":"save.dat"}]})");
            return reply(R"({"status":"ok","failed":[],"skipped":[],"conflicts":[]})");
        }
        return aurelia::Reply{};
    };
    request = {C::standalone, 902}; request.auto_cloud = true;
    CHECK(aurelia::launchStandalone(workflow, request, [] { return false; }).ok);
    CHECK(calls == std::vector<C>({C::library, C::launch_targets, C::game_config, C::cloud_sync, C::play, C::cloud_sync}));
    shared = true; calls.clear(); CHECK(!aurelia::launchStandalone(workflow, request, [] { return false; }).ok && calls.size() == 1);
    shared = false; target = false; calls.clear(); CHECK(!aurelia::launchStandalone(workflow, request, [] { return false; }).ok && calls.size() == 2);
    target = true; conflict = true; calls.clear();
    auto blocked = aurelia::launchStandalone(workflow, request, [] { return false; });
    CHECK(!blocked.ok && !aurelia::flag(blocked.data, "launch_finished") && calls.size() == 4);
    conflict = false; upload_failure = true; calls.clear();
    auto failed_upload = aurelia::launchStandalone(workflow, request, [] { return false; });
    CHECK(!failed_upload.ok && aurelia::flag(failed_upload.data, "launch_finished") && !aurelia::flag(failed_upload.data, "cloud_uploaded") && calls.size() == 6);
    // A game that ended with an error still had its saves sent up; the error is play's.
    upload_failure = false; play_failure = true; calls.clear();
    auto crashed = aurelia::launchStandalone(workflow, request, [] { return false; });
    CHECK(!crashed.ok && crashed.error == L"Exited with code 1" && aurelia::flag(crashed.data, "launch_finished") &&
          aurelia::flag(crashed.data, "cloud_uploaded") && calls == std::vector<C>({C::library, C::launch_targets, C::game_config, C::cloud_sync, C::play, C::cloud_sync}));
    // Cancelled (Launchme closing): nothing more is sent; Launchme sends the saves at its next start.
    play_failure = false; play_cancel = true; calls.clear();
    auto detached = aurelia::launchStandalone(workflow, request, [] { return false; });
    CHECK(!detached.ok && detached.cancelled && !aurelia::flag(detached.data, "cloud_uploaded") && calls.size() == 5);
    play_cancel = false;
    // Cloud turned off for the game in Aurelia: no sync before or after, the game still starts.
    cloud_off = true; calls.clear();
    auto unsynced = aurelia::launchStandalone(workflow, request, [] { return false; });
    CHECK(unsynced.ok && aurelia::flag(unsynced.data, "launch_finished") && !aurelia::flag(unsynced.data, "cloud_uploaded") &&
          calls == std::vector<C>({C::library, C::launch_targets, C::game_config, C::play}));
    cloud_off = false;
    // Log Aurelii: each step and its outcome noted; the syncs are given the log (their -vv output goes there).
    {
        request.log = root / L"standalone.aurelia.log"; calls.clear(); synced_log.clear();
        CHECK(aurelia::launchStandalone(workflow, request, [] { return false; }).ok && synced_log == request.log);
        std::ifstream input(request.log, std::ios::binary);
        const std::string written((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        CHECK(written.find("aurelia --json list") != std::string::npos && written.find("cloud sync 902 -vv --down") != std::string::npos &&
              written.find("cloud sync 902 -vv --up") != std::string::npos && written.find("  ok") != std::string::npos);
        request.log.clear();
    }
    // Aurelia's logs in a folder of their own inside the game's: each keeps its own last max_files.
    {
        const auto data = root / L"logs-data";
        const auto folder = game_log::folder(data, L"Fixture", "steam:902"), aurelia = game_log::folder(data, L"Fixture", "steam:902", L"aurelia");
        CHECK(aurelia == folder / L"aurelia");
        std::filesystem::create_directories(aurelia);
        for (int i = 0; i < 12; ++i) {
            wchar_t name[64]{}; swprintf(name, std::size(name), L"2020-01-01_00-00-%02d.log", i);
            std::ofstream(folder / name) << "launch";
            std::ofstream(aurelia / name) << "aurelia";
        }
        const auto launch_log = game_log::begin(data, L"Fixture", "steam:902");
        const auto aurelia_log = game_log::begin(data, L"Fixture", "steam:902", L"aurelia");
        CHECK(launch_log.parent_path() == folder && aurelia_log.parent_path() == aurelia);
        const auto count = [](const std::filesystem::path& where) {
            size_t files = 0;
            for (const auto& entry : std::filesystem::directory_iterator(where)) files += entry.is_regular_file() ? 1 : 0;
            return files;
        };
        CHECK(count(folder) == game_log::max_files - 1 && count(aurelia) == game_log::max_files - 1 && std::filesystem::is_directory(aurelia));
    }
#ifndef _WIN32
    // Linux: the native build when it is installed, else the Windows build through Aurelia's Proton.
    upload_failure = false; calls.clear();
    CHECK(aurelia::launchStandalone(workflow, request, [] { return false; }).ok && played == L"windows");
    native = true; target = false;
    CHECK(aurelia::launchStandalone(workflow, request, [] { return false; }).ok && played ==
#ifdef __APPLE__
          L"macos");
#else
          L"linux");
#endif
    native = false; target = true;
#endif
#ifdef _WIN32
    // Minimal PE header: validates architecture, never executed.
    std::string image(4096, '\0'); IMAGE_DOS_HEADER dos{}; dos.e_magic = IMAGE_DOS_SIGNATURE; dos.e_lfanew = 128;
    memcpy(image.data(), &dos, sizeof(dos)); const DWORD sig = IMAGE_NT_SIGNATURE; memcpy(image.data() + 128, &sig, 4);
    IMAGE_FILE_HEADER header{}; header.Machine = IMAGE_FILE_MACHINE_AMD64; memcpy(image.data() + 132, &header, sizeof(header));
#elif defined(__APPLE__)
    // Minimal Mach-O header of an executable for this machine: validated, never executed.
    std::string image(4096, '\0');
    const auto word = [&](size_t at, uint32_t value) { memcpy(image.data() + at, &value, 4); };
    word(0, 0xFEEDFACF); // MH_MAGIC_64
#ifdef __aarch64__
    word(4, 0x0100000C); // CPU_TYPE_ARM64
#else
    word(4, 0x01000007); // CPU_TYPE_X86_64
#endif
    word(12, 2); // MH_EXECUTE
    {
        auto library = image; library[12] = 6; // MH_DYLIB
        CHECK(atomic_file::write(root / L"library.part", library));
        aurelia::Release foreign{L"v0.9.0", {}, library.size(), updater::sha256File(root / L"library.part")};
        CHECK(!aurelia::publish(root / L"helper", foreign, root / L"library.part"));
    }
#else
    // Minimal ELF64 header of an x86-64 (or AArch64) executable: validated, never executed.
    std::string image(4096, '\0');
    memcpy(image.data(), "\x7f" "ELF\x02\x01\x01", 7);
    image[16] = 2; // ET_EXEC
#if defined(__aarch64__)
    image[18] = static_cast<char>(183);
#else
    image[18] = 62;
#endif
    image[52] = 64; // e_ehsize
    {
        auto pe = image; pe[0] = 'M'; pe[1] = 'Z'; // Not an ELF: refused like a PE on Linux.
        CHECK(atomic_file::write(root / L"pe.part", pe));
        aurelia::Release foreign{L"v0.9.0", {}, pe.size(), updater::sha256File(root / L"pe.part")};
        CHECK(!aurelia::publish(root / L"helper", foreign, root / L"pe.part"));
    }
#endif
    const auto partial = root / L"fixture.part"; CHECK(atomic_file::write(partial, image));
    aurelia::Release package{L"v1.0.0", {}, image.size(), updater::sha256File(partial)};
    CHECK(aurelia::publish(root / L"helper", package, partial));
    CHECK(aurelia::installed(root / L"helper").version == L"v1.0.0");
#ifndef _WIN32
    {
        const auto exe = aurelia::installed(root / L"helper").executable;
        CHECK(exe == root / L"helper" / L"v1.0.0" / L"aurelia" && access(exe.c_str(), X_OK) == 0);
    }
#endif
    CHECK(atomic_file::write(partial, "bad executable")); package.version = L"v1.0.1";
    CHECK(!aurelia::publish(root / L"helper", package, partial));
    CHECK(aurelia::installed(root / L"helper").version == L"v1.0.0"); // Failed update retains the previous install.
    CHECK(atomic_file::write(root / L"helper" / L"current.txt", "../escape")); CHECK(aurelia::installed(root / L"helper").executable.empty());

    wchar_t self[4096]{}; CHECK(GetModuleFileNameW(nullptr, self, 4096));
    aurelia::Runtime runtime{self, root / L"profile"};
    const auto pipe = aurelia::daemonEndpoint(runtime.profile);
#ifdef _WIN32
    CHECK(pipe.starts_with(L"\\\\.\\pipe\\launchme-aurelia-") && pipe != aurelia::daemonEndpoint(root / L"other-profile"));
#else
    // Linux: a Unix socket in the runtime folder, named after the profile and the user.
    CHECK(std::filesystem::path(pipe).filename().wstring().starts_with(L"launchme-aurelia-") && pipe.ends_with(L".sock") &&
          pipe != aurelia::daemonEndpoint(root / L"other-profile") && pipe.size() < 108);
#endif
    CHECK(pipe == aurelia::daemonEndpoint(root / L"." / L"profile"));
    // An existing endpoint without its identity marker must never invoke the CLI's broad stale-daemon fallback.
    const auto marker = aurelia::daemonMarker(pipe);
    const auto healthy = [&](const aurelia::Runtime& r) { return aurelia::invoke(r, {C::health}, [] { return false; }).ok; };
    // Two installed versions of the helper (this executable as both), for a daemon left by the older one.
    const auto versions = root / L"helper-versions";
    std::error_code e;
    std::filesystem::create_directories(versions / L"v1", e); std::filesystem::create_directories(versions / L"v2", e);
    const std::filesystem::path older = versions / L"v1" / std::filesystem::path(self).filename(), newer = versions / L"v2" / std::filesystem::path(self).filename();
    CHECK(std::filesystem::copy_file(self, older, std::filesystem::copy_options::overwrite_existing, e) && !e);
    CHECK(std::filesystem::copy_file(self, newer, std::filesystem::copy_options::overwrite_existing, e) && !e);
#ifndef _WIN32
    std::filesystem::permissions(older, std::filesystem::perms::owner_all, e); std::filesystem::permissions(newer, std::filesystem::perms::owner_all, e);
#endif
    const aurelia::Runtime updated{newer, runtime.profile};
#ifdef _WIN32
    const HANDLE server = CreateNamedPipeW(pipe.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, 1, 4096, 4096, 0, nullptr);
    CHECK(server != INVALID_HANDLE_VALUE);
    OVERLAPPED pending{}; pending.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ConnectNamedPipe(server, &pending);
    CHECK(!healthy(runtime)); // Something that is not Launchme's Aurelia serves it: refused, never ended.
    CancelIoEx(server, &pending); WaitForSingleObject(pending.hEvent, 1000); CloseHandle(server); CloseHandle(pending.hEvent);
    // A stand-in daemon, ended with its handle whatever a check says (it never outlives the test).
    struct Fixture {
        HANDLE process = nullptr; DWORD pid = 0;
        Fixture() = default;
        Fixture(const Fixture&) = delete;
        Fixture& operator=(const Fixture&) = delete;
        ~Fixture() { if (process) { TerminateProcess(process, 1); WaitForSingleObject(process, 3000); CloseHandle(process); } }
    };
    const auto spawn = [&](Fixture& daemon, const std::filesystem::path& exe) {
        std::wstring line = L"\"" + exe.wstring() + L"\" --fixture-daemon " + pipe;
        STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION process{};
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) return false;
        CloseHandle(process.hThread); daemon.process = process.hProcess; daemon.pid = process.dwProcessId;
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) { if (WaitNamedPipeW(pipe.c_str(), 50)) return true; Sleep(20); }
        return false;
    };
    const auto pidMarker = [&](DWORD pid) { return atomic_file::write(marker, "{\"version\":\"0.1.41\",\"pid\":" + std::to_string(pid) + "}"); };
    {
        // Launchme's own daemon with its marker: used as it is.
        Fixture daemon;
        CHECK(spawn(daemon, self) && pidMarker(daemon.pid));
        CHECK(healthy(runtime) && WaitForSingleObject(daemon.process, 0) == WAIT_TIMEOUT);
        // Without its marker (cleaned, or removed by a newer CLI that could not stop it): ended; the command goes on.
        std::filesystem::remove(marker, e);
        CHECK(healthy(runtime) && WaitForSingleObject(daemon.process, 5000) == WAIT_OBJECT_0);
    }
    {
        // An older version's daemon after an update, its marker still there: ended too.
        Fixture daemon;
        CHECK(spawn(daemon, older) && pidMarker(daemon.pid));
        CHECK(healthy(updated) && WaitForSingleObject(daemon.process, 5000) == WAIT_OBJECT_0 && !std::filesystem::exists(marker));
    }
#else
    {
        const std::filesystem::path socket_path(pipe);
        const int server = unix_descriptors::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address{}; address.sun_family = AF_UNIX;
        memcpy(address.sun_path, socket_path.c_str(), socket_path.string().size() + 1);
        CHECK(server >= 0 && bind(server, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 && listen(server, 4) == 0);
        CHECK(!healthy(runtime)); // Something that is not Launchme's Aurelia listens: refused, never ended.
        // A marker naming another process is not trusted either.
        CHECK(atomic_file::write(marker, R"({"pid":1,"version":"0.1.41"})"));
        CHECK(!healthy(runtime));
        close(server);
        std::filesystem::remove(marker, e);
        // A socket nothing listens on any more is left for Aurelia to replace.
        CHECK(healthy(runtime));
        std::filesystem::remove(socket_path, e);
        const auto spawn = [&](const std::filesystem::path& exe) {
            const std::string program = exe.string(), socket_name = socket_path.string();
            char* arguments[] = {const_cast<char*>(program.c_str()), const_cast<char*>("--fixture-daemon"), const_cast<char*>(socket_name.c_str()), nullptr};
            pid_t pid = 0;
            if (posix_spawn(&pid, program.c_str(), nullptr, nullptr, arguments, environ) != 0) return pid_t{0};
            for (int wait = 0; wait < 250; ++wait) {
                const int probe = unix_descriptors::socket(AF_UNIX, SOCK_STREAM, 0);
                const bool up = connect(probe, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
                close(probe);
                if (up) break;
                usleep(20000);
            }
            return pid;
        };
        // A stand-in daemon, ended whatever a check says (it never outlives the test).
        struct Fixture { pid_t pid = 0; ~Fixture() { if (pid > 0) { kill(pid, SIGKILL); waitpid(pid, nullptr, 0); } } };
        const auto ended = [](Fixture& daemon) {
            for (int wait = 0; wait < 250; ++wait) { int status = 0; if (waitpid(daemon.pid, &status, WNOHANG) == daemon.pid) { daemon.pid = 0; return true; } usleep(20000); }
            return false;
        };
        const auto pidMarker = [&](pid_t pid) { return atomic_file::write(marker, "{\"version\":\"0.1.41\",\"pid\":" + std::to_string(pid) + "}"); };
        {
            // Launchme's own daemon with its marker: used as it is.
            Fixture daemon{spawn(self)};
            CHECK(daemon.pid > 0 && pidMarker(daemon.pid));
            CHECK(healthy(runtime) && kill(daemon.pid, 0) == 0);
            // Without its marker (removed by a newer CLI that could not stop it): ended; the command goes on.
            std::filesystem::remove(marker, e);
            CHECK(healthy(runtime) && ended(daemon));
        }
        {
            // An older version's daemon after an update, its marker still there: ended too.
            Fixture daemon{spawn(older)};
            CHECK(daemon.pid > 0 && pidMarker(daemon.pid));
            CHECK(healthy(updated) && ended(daemon) && !std::filesystem::exists(marker));
        }
        std::filesystem::remove(socket_path, e);
        // Something else at the socket's path is never handed to Aurelia (it would delete it).
        CHECK(atomic_file::write(socket_path, "not a socket"));
        CHECK(!healthy(runtime));
        std::filesystem::remove(socket_path, e);
    }
#endif
    std::cout << "Aurelia native runner: query" << std::endl;
    const auto never = [] { return false; };
    auto reply = aurelia::invoke(runtime, {C::health}, never);
    CHECK(reply.ok && aurelia::integer(reply.data.get("steam_id")) == 76561198000000001ULL);
    reply = aurelia::invoke(runtime, {C::available, 902}, never); CHECK(reply.ok && aurelia::flag(reply.data, "available"));
    bool event = false; reply = aurelia::invoke(runtime, {C::verify, 902}, never, [&](const auto& v) { if (aurelia::text(v, "event") == "progress") event = true; });
    CHECK(reply.ok && event);
    reply = aurelia::invoke(runtime, {C::unpin, 902}, never); CHECK(!reply.ok && reply.error == L"fixture failure");
    const auto start = GetTickCount64(); reply = aurelia::invoke(runtime, {C::info, 902}, [start] { return GetTickCount64() - start > 200; });
    CHECK(reply.cancelled && GetTickCount64() - start < 5000);
    runtime.query_timeout_ms = 80;
    reply = aurelia::invoke(runtime, {C::info, 902}, never); CHECK(!reply.ok && !reply.cancelled);
    runtime.query_timeout_ms = 90000;
    std::cout << "Aurelia native runner: output limit" << std::endl;
    reply = aurelia::invoke(runtime, {C::info, 903}, never); CHECK(!reply.ok);
    std::cout << "Aurelia native runner: streaming cancellation" << std::endl;
    request = {C::join, 1145350}; request.id = 76561198000000001ULL;
    CHECK(aurelia::arguments(request).empty());
    request.lobby = 109775240912345678ULL;
    CHECK(aurelia::arguments(request) == std::vector<std::wstring>({L"--json", L"join", L"76561198000000001", L"--app", L"1145350", L"--lobby", L"109775240912345678"}));
    std::atomic_bool stop = false; request = {C::chat_live}; request.id = 76561198000000001ULL;
    const auto live_start = GetTickCount64();
    reply = aurelia::invoke(runtime, request, [&] { return stop.load() || GetTickCount64() - live_start > 3000; }, [&](const auto& v) { if (aurelia::text(v, "event") == "ready") stop = true; });
    CHECK(stop && reply.cancelled);
    std::cout << "Aurelia protocol, installer, process cancellation and state contracts passed\n";
    return 0;
}
