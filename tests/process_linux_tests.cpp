// Linux only: starting programs (posix_spawn), the launch job (a session), Steam's registry.vdf
// and the Linux side of the store helpers. Only shell scripts in a temporary folder are started;
// no link, file or folder is handed to the desktop (xdg-open), and the user's Steam is untouched.
#include "../src/library/steam_accounts.hpp"
#include "../src/library/steam.hpp"
#include "../src/library/steam_flatpak.hpp"
#include "../src/library/steam_registry.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/command_line.hpp"
#include "../src/platform/game_activity.hpp"
#include "../src/library/storage.hpp"
#ifdef __APPLE__
#include "../src/mac/login_item_mac.hpp"
#endif
#include "../src/platform/launch.hpp"
#include "../src/platform/proc_fs.hpp"
#include "../src/platform/process_spawn.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/store/gog_install.hpp"

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <unistd.h>

namespace {
int failures = 0;
void check(bool condition, const char* what) {
    if (!condition) { ++failures; std::cerr << "FAILED: " << what << '\n'; }
}
void writeScript(const std::filesystem::path& file, const std::string& body, bool executable) {
    std::ofstream(file, std::ios::binary) << "#!/bin/sh\n" << body;
    std::filesystem::permissions(file, executable ? std::filesystem::perms::owner_all : std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace);
}
// The processes of `session` that are still running.
std::vector<uint32_t> members(uint32_t session) {
    std::vector<uint32_t> result;
    for (const auto pid : proc_fs::processes())
        if (const auto stat = proc_fs::stat(pid); stat && !stat->ended() && stat->session == session) result.push_back(pid);
    return result;
}
template<class Condition> bool waitFor(Condition condition) {
    for (int i = 0; i < 300; ++i) { if (condition()) return true; Sleep(10); }
    return condition();
}

void arguments() {
    using process_spawn::splitArguments;
    check(splitArguments("-silent -applaunch 10 +map \"de dust\"") == std::vector<std::string>{"-silent", "-applaunch", "10", "+map", "de dust"}, "plain split");
    check(splitArguments("  ") .empty() && splitArguments("\"\"") == std::vector<std::string>{""}, "empty arguments");
    check(splitArguments("a\\\\b \"c\\\"d\" e\\\\\\\"f") == std::vector<std::string>{"a\\\\b", "c\"d", "e\\\"f"}, "backslash rules");
    for (const auto* text : {L"plain", L"with space", L"quote\"inside", L"trailing\\", L"C:\\Games\\", L"two\\\\\"x"}) {
        const auto line = text_encoding::utf8(command_line::quoteArgument(text) + L' ' + command_line::quoteArgument(L"next"));
        check(splitArguments(line) == std::vector<std::string>{text_encoding::utf8(text), "next"}, "quoteArgument round trip");
    }
}

void launches(const std::filesystem::path& root) {
    // A script that leaves a program running and exits: the session still holds the game.
    const auto script = root / "game.sh";
    const auto marker = root / "arguments.txt";
    writeScript(script, "printf '%s|' \"$@\" > \"" + marker.string() + "\"\nsleep 30 &\nexit 0\n", true);
    GameAction action{script.wstring(), L"one \"two words\"", root, ActionKind::play};
    check(executeGameAction(nullptr, action) == 33, "script started");
    const auto process = takeLaunchedProcess();
    check(process > 0 && takeLaunchedProcess() == 0, "launched process reported once");
    const auto job = launchJob(process);
    check(job == process, "the job is the program's session");
    check(waitFor([&] { std::ifstream in(marker); std::string text; std::getline(in, text); return text == "one|two words|"; }), "arguments arrive split");
    // The script itself has exited (and was reaped); its sleep keeps the job running.
    check(waitFor([&] { return !proc_fs::stat(static_cast<uint32_t>(process)); }), "leader reaped, no zombie");
    auto left = members(static_cast<uint32_t>(job));
    check(waitFor([&] { left = members(static_cast<uint32_t>(job)); return left.size() == 1 && proc_fs::name(left.front()) == "sleep"; }), "the program the script started stays in the session");
    check(readLaunchJob(job) == GameActivity::running, "job running while its program runs");
    for (const auto pid : left) ::kill(static_cast<pid_t>(pid), SIGKILL);
    check(waitFor([&] { return readLaunchJob(job) == GameActivity::stopped; }), "job stopped once the session is empty");
    check(readLaunchJob(0) == GameActivity::unknown, "no job, no answer");

    // Without its executable bit a .sh still runs (as Windows runs a .bat).
    const auto plain = root / "plain.sh";
    const auto plain_marker = root / "plain.txt";
    writeScript(plain, "echo ran > \"" + plain_marker.string() + "\"\n", false);
    check(executeGameAction(nullptr, {plain.wstring(), {}, {}, ActionKind::play}) == 33, "non-executable shell script started");
    check(waitFor([&] { return std::filesystem::exists(plain_marker); }), "non-executable shell script ran");
    takeLaunchedProcess();

    check(executeGameAction(nullptr, {(root / "missing.sh").wstring(), {}, {}, ActionKind::play}) == launch_error::file_missing, "missing file");
    check(executeGameAction(nullptr, {(root / "gone" / "game.sh").wstring(), {}, {}, ActionKind::play}) == launch_error::path_missing, "missing folder");
    check(executeGameAction(nullptr, {script.wstring(), {}, root / "gone", ActionKind::play}) == launch_error::path_missing, "missing working folder");
    // Windows programs run through umu/Proton/Wine (tests/wine_runner_tests.cpp); with none
    // installed (an empty home, data folder and PATH) there is nothing to handle them.
    std::ofstream(root / "game.exe") << "MZ";
    {
        const auto saved = [](const char* name) { const char* value = std::getenv(name); return value ? std::optional<std::string>(value) : std::nullopt; };
        const auto path = saved("PATH"), home = saved("HOME"), config = saved("LAUNCHME_CONFIG_DIR"), data = saved("XDG_DATA_HOME"), steam = saved("STEAM_DIR");
        std::filesystem::create_directories(root / "empty");
        for (const auto* name : {"PATH", "HOME", "LAUNCHME_CONFIG_DIR", "XDG_DATA_HOME"}) ::setenv(name, (root / "empty").c_str(), 1);
        ::unsetenv("STEAM_DIR");
        check(executeGameAction(nullptr, {(root / "game.exe").wstring(), {}, {}, ActionKind::play}) == launch_error::no_handler, "Windows program needs Wine");
#ifndef __APPLE__
        // Only fake clients on PATH. The Flatpak install has its own registry and runtime.
        const auto fake = root / "empty";
        const auto sandbox = fake / ".var/app/com.valvesoftware.Steam";
        const auto client = sandbox / "data/Steam";
        std::filesystem::create_directories(client / "steamapps");
        std::filesystem::create_directories(fake / ".steam");
        std::filesystem::create_directories(sandbox / ".steam");
        std::ofstream(sandbox / ".steam/registry.vdf") << "flatpak";
        std::ofstream(fake / ".steam/registry.vdf") << "native";
        writeScript(fake / "flatpak", "printf '%s|' \"$@\" > \"" + marker.string() + "\"\n", true);
        writeScript(fake / "steam", "exit 1\n", true);
        writeScript(client / "steam.sh", "exit 1\n", true);
        check(findSteamRoot() == client && steam_flatpak::owns(client) && !steam_flatpak::owns(fake / "Steam"), "Flatpak root");
        check(steam_registry::file() == sandbox / ".steam/registry.vdf", "ignore a stale native registry");
        ::setenv("STEAM_DIR", client.c_str(), 1);
        check(steam_registry::file() == sandbox / ".steam/registry.vdf", "Flatpak registry even with native registry present");
        const auto verify = [&](const GameAction& launch, const std::string& expected) {
            check(executeGameAction(nullptr, launch) == 33, "fake Flatpak started");
            check(waitFor([&] { std::ifstream in(marker); std::string text; std::getline(in, text);
                return text == "run|com.valvesoftware.Steam|" + expected; }), "Flatpak Steam arguments");
        };
        const GameAction play{L"steam://rungameid/570", {}, {}, ActionKind::play};
        verify(play, "steam://rungameid/570|");
        verify(silentSteamAction(play, steamExecutable(client)), "-silent|--|steam://rungameid/570|");
        verify(steamOptionsAction(play, steamExecutable(client), 570, L"-map \"two words\"", true), "-silent|-applaunch|570|-map|two words|");
#endif
        const auto restore = [](const char* name, const std::optional<std::string>& value) { if (value) ::setenv(name, value->c_str(), 1); else ::unsetenv(name); };
        restore("PATH", path); restore("HOME", home); restore("LAUNCHME_CONFIG_DIR", config); restore("XDG_DATA_HOME", data); restore("STEAM_DIR", steam);
    }
    check(executeGameAction(nullptr, {L"launchme-no-such-program-xyz", {}, {}, ActionKind::play}) == launch_error::file_missing, "program not in PATH");
    check(hostLink(L"ms-windows-store://pdp/?ProductId=9NBLGGH4R315") == L"https://apps.microsoft.com/detail/9NBLGGH4R315" &&
          hostLink(L"ms-windows-store://pdp/?ProductId=a b") == L"ms-windows-store://pdp/?ProductId=a b" && hostLink(L"steam://run/1") == L"steam://run/1", "Windows' own links");
#ifdef __APPLE__
    for (const auto* page : {L"sound", L"bluetooth", L"network-wifi", L"powersleep"})
        check(hostLink(std::wstring(L"ms-settings:") + page).starts_with(L"x-apple.systempreferences:com.apple."), "the system's settings pages");
#endif
    check(executeGameAction(nullptr, {}) == launch_error::other && takeLaunchedProcess() == 0, "empty action");
}

void registry(const std::filesystem::path& root) {
    const auto file = root / "registry.vdf";
    atomic_file::write(file, "\"Registry\"\n{\n\t\"HKCU\"\n\t{\n\t\t\"Software\"\n\t\t{\n\t\t\t\"Valve\"\n\t\t\t{\n\t\t\t\t\"Steam\"\n\t\t\t\t{\n"
        "\t\t\t\t\t\"language\"\t\t\"polish\"\n\t\t\t\t\t\"RunningAppID\"\t\t\"570\"\n\t\t\t\t\t\"apps\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"570\"\n\t\t\t\t\t\t{\n"
        "\t\t\t\t\t\t\t\"Running\"\t\t\"1\"\n\t\t\t\t\t\t\t\"name\"\t\t\"a \\\"quoted\\\" name\"\n\t\t\t\t\t\t}\n\t\t\t\t\t}\n\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n");
    check(steam_registry::number(file, {}, "runningappid") == 570u, "top-level value, any case");
    check(steam_registry::number(file, {"Apps", "570"}, "Running") == 1u, "nested value");
    check(steam_registry::value(file, {"Apps", "570"}, "name") == "a \"quoted\" name", "escaped value");
    check(!steam_registry::value(file, {"Apps", "10"}, "Running"), "missing key");
    check(steam_registry::set(file, {{"AutoLoginUser", "second"}, {"Language", "english"}}), "values written");
    check(steam_registry::value(file, {}, "AutoLoginUser") == "second" && steam_registry::value(file, {}, "language") == "english" &&
          steam_registry::value(file, {"Apps", "570"}, "name") == "a \"quoted\" name", "other content kept");
    check(!steam_registry::set(root / "none.vdf", {{"AutoLoginUser", "x"}}), "no file, no Steam");
    check(!steam_registry::parse("\"a\" { \"b\" \"c\"").has_value(), "unbalanced file rejected");

    // Signing in to another account: registry.vdf in a fake home, loginusers.vdf in a fake root.
    const auto home = root / "home";
#ifdef __APPLE__
    const auto kept = home / "Library" / "Application Support" / "Steam";
#else
    const auto kept = home / ".steam";
#endif
    std::filesystem::create_directories(kept);
    std::filesystem::copy_file(file, kept / "registry.vdf");
    const auto steam_root = root / "steam";
    std::filesystem::create_directories(steam_root / "config");
    atomic_file::write(steam_root / "config" / "loginusers.vdf", "\"users\"\n{\n\t\"76561197960265729\"\n\t{\n\t\t\"AccountName\"\t\t\"first\"\n"
        "\t\t\"RememberPassword\"\t\t\"1\"\n\t\t\"AutoLogin\"\t\t\"1\"\n\t}\n\t\"76561197960265730\"\n\t{\n\t\t\"AccountName\"\t\t\"other\"\n"
        "\t\t\"RememberPassword\"\t\t\"1\"\n\t}\n}\n");
    const std::optional<std::string> previous = std::getenv("HOME") ? std::optional<std::string>(std::getenv("HOME")) : std::nullopt;
    ::setenv("HOME", home.c_str(), 1);
    check(steam_registry::file() == kept / "registry.vdf", "registry.vdf in the home folder");
    const auto accounts = steam_accounts::loginUsers(steam_root);
    check(accounts.size() == 2 && steam_accounts::prepareSignIn(steam_root, accounts[1]), "sign-in prepared");
    check(steam_registry::value({}, "AutoLoginUser") == "other" && steam_registry::value({}, "RememberPassword") == "1", "registry.vdf names the account");
    const auto after = steam_accounts::loginUsers(steam_root);
    check(after.size() == 2 && !after[0].auto_login && after[1].auto_login, "loginusers.vdf names the account");
    if (previous) ::setenv("HOME", previous->c_str(), 1); else ::unsetenv("HOME");
    steam_accounts::libraryFolders(steam_root); // No Steam libraries here: an empty list, no error.
}

void stores(const std::filesystem::path& root) {
    // Only an HTTPS address is downloaded, only a file that exists is started.
    const auto operations = gog::nativeInstallOperations();
    bool called = false;
    check(operations.download({L"setup.exe", L"http://cdn.gog.com/x", std::string(32, '0'), 1}, root / "setup.exe.part", [] { return false; },
                              [&](uint64_t) { called = true; }) != gog::InstallError::none && !called, "GOG download refused before any byte");
    check(operations.execute(root / "setup.exe", {}, [] { return false; }) != gog::InstallError::none, "GOG installer not started");
    check(!std::filesystem::exists(root / "setup.exe.part"), "no partial file");
}

// What removing a game's files may take with it.
void removal() {
    const std::filesystem::path home = "/home/deck";
    const auto target = [&](Game game, std::vector<std::filesystem::path> others = {}) { return storage::trashTarget(game, home, others).string(); };
    const auto program = [](const char* path) { Game game; game.executable = path; return game; };
    check(target(program("/home/deck/Gry/Hero/hero.sh")) == "/home/deck/Gry/Hero", "its own folder");
    check(target(program("/home/deck/hero.sh")) == "/home/deck/hero.sh", "never the home folder");
    check(target(program("/home/deck/Documents/hero.sh")) == "/home/deck/Documents/hero.sh", "never a personal folder");
    check(target(program("/home/deck/Gry/hero.sh")) == "/home/deck/Gry/hero.sh", "never the folder of all games");
    check(target(program("/home/deck/Stuff/one.sh"), {"/home/deck/Stuff/two.sh"}) == "/home/deck/Stuff/one.sh", "never another game's files");
    check(target(program("/usr/bin/supertux")).empty() && target(program("/bin/sh")).empty(), "nothing of the system's");
    check(target(program("/Applications/Hero.app/Contents/MacOS/hero")) == "/Applications/Hero.app", "a Mac application goes whole");
    Game folder; folder.install_directory = "/home/deck"; folder.executable = "/home/deck/x/hero";
    check(target(folder) == "/home/deck/x/hero", "a wrong folder given by hand");
    Game rom; rom.rom = "/roms/switch/Hero/exefs/main";
    check(target(rom) == "/roms/switch/Hero", "an unpacked game");
}

// Which drive a game is on, from a mount table.
void drives() {
    const std::vector<storage::Mount> table{{"/", "/dev/a2"}, {"/home", "/dev/a2"}, {"/run/media/deck/SD", "/dev/sd1"}, {"/mnt/Games", "nas:/games"}, {"/mnt/Games 2", "/dev/c1"}};
    const auto on = [&](const char* path) { return storage::mountOf(path, table).string(); };
    check(on("/home/deck/Games/One") == "/" && on("/run/media/deck/SD/steamapps") == "/run/media/deck/SD", "Btrfs parts are one drive, a card is another");
    check(on("/mnt/Games 2/x") == "/mnt/Games 2" && on("/mnt/Games") == "/mnt/Games" && on("/mnt/Gamesroom") == "/", "whole folder names only");
    check(storage::driveLabel(L"/run/media/deck/SD") == L"SD" && !storage::driveLabel(L"/").empty(), "names of drives");
    check(!storage::driveRoot(std::filesystem::current_path()).empty() && !storage::mounts().empty(), "this machine's table");
}

#ifdef __APPLE__
void loginItem(const std::filesystem::path& root) {
    const auto agents = root / "Library" / "LaunchAgents", file = agents / "app.launchme.launcher.plist";
    check(login_item::apply(true, "/Applications/A & B.app/Contents/MacOS/launchme", agents), "login item written");
    check(std::system(("/usr/bin/plutil -lint -s '" + file.string() + "'").c_str()) == 0, "a valid property list");
    std::ifstream in(file);
    check(std::string(std::istreambuf_iterator<char>(in), {}).find("<string>/Applications/A &amp; B.app/Contents/MacOS/launchme</string><string>--minimized</string>") != std::string::npos, "the program and its argument");
    check(login_item::apply(false, {}, agents) && !std::filesystem::exists(file) && login_item::apply(false, {}, agents), "login item removed, twice is fine");
}
#endif

// FreeDesktop's Trash. LAUNCHME_TEST_VOLUME: a folder on another file system, whose own Trash is then used.
void trash(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    const auto data = root / "data", games = root / "games";
    fs::create_directories(games);
    const auto put = [](const fs::path& file) { std::ofstream(file) << "x"; };
    const auto text = [](const fs::path& file) { std::ifstream in(file); return std::string(std::istreambuf_iterator<char>(in), {}); };
    const auto game = games / "My Game ąę";
    for (int i = 0; i < 2; ++i) {
        fs::create_directories(game);
        put(game / "game.bin");
        check(storage::moveToFreedesktopTrash(game, data) && !fs::exists(game), "game folder in the Trash");
    }
    const auto files = data / "Trash" / "files", infos = data / "Trash" / "info";
    check(fs::exists(files / "My Game ąę" / "game.bin") && fs::exists(files / "My Game ąę_1" / "game.bin"), "same name twice, both kept");
    check(text(infos / "My Game ąę_1.trashinfo").find("/games/My%20Game%20%C4%85%C4%99\nDeletionDate=") != std::string::npos, "where it came from");
    check(!storage::moveToFreedesktopTrash(games / "missing", data) && !fs::exists(infos / "missing.trashinfo"), "nothing recorded for a missing file");
    if (const char* other = std::getenv("LAUNCHME_TEST_VOLUME")) {
        const fs::path volume = other, own = volume / (".Trash-" + std::to_string(::getuid()));
        fs::create_directories(volume / "Games" / "One");
        check(storage::moveToFreedesktopTrash(volume / "Games" / "One", data) && fs::exists(own / "files" / "One"), "the drive's own Trash");
        check(text(own / "info" / "One.trashinfo").find("\nPath=Games/One\n") != std::string::npos, "path from the drive's top folder");
        check(!storage::moveToFreedesktopTrash(volume, data), "never a whole drive");
#ifdef __APPLE__
        put(volume / "rom.bin");
        check(storage::movePathToTrash(volume / "rom.bin") && !fs::exists(volume / "rom.bin"), "macOS' Trash");
#endif
    }
}
}

int main() {
    // This process is found by its own name, among this user's.
    {
        const auto mine = proc_fs::named(proc_fs::name(static_cast<uint32_t>(::getpid())));
        check(std::find(mine.begin(), mine.end(), static_cast<uint32_t>(::getpid())) != mine.end(), "named() finds this process");
        check(proc_fs::named("no-such-program").empty(), "named() finds nothing else");
    }
    const auto root = std::filesystem::canonical(std::filesystem::temp_directory_path()) / ("launchme-process-tests-" + std::to_string(getpid()));
    std::filesystem::create_directories(root);
    arguments();
    launches(root);
    registry(root);
    stores(root);
    trash(root);
    drives();
    removal();
#ifdef __APPLE__
    loginItem(root);
#endif
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    if (failures) return 1;
    std::cout << "Launches, launch jobs, registry.vdf and store helper checks passed\n";
    return 0;
}
