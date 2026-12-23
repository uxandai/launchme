#include "gog_install.hpp"
#include "gog_dlc_note.hpp"
#include "store_updates.hpp"
#include "../library/installed_program.hpp"
#include "../library/mac_build.hpp"
#include "../platform/hashing.hpp"
#include "../net/http_download.hpp"
#include "../net/json.hpp"
#include "../model/key_codec.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"
#include "../platform/atomic_file.hpp"
#ifdef _WIN32
#include <Windows.h>
#include <objbase.h>
#include <bcrypt.h>
#include <shellapi.h>
#else
#include "../library/launch_options_store.hpp"
#include "../library/unpack.hpp"
#include "../platform/process_spawn.hpp"
#include "../platform/wine_runner.hpp"
#endif
#include <array>
#include <chrono>
#include <algorithm>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

namespace gog {
namespace {
bool checksum(const std::filesystem::path& file, const std::string& expected, const InstallCancel& cancel) {
    const auto digest = hashing::fileHex(hashing::Algorithm::md5, file, cancel);
    return !digest.empty() && !cancel() && digest == expected;
}
#ifdef _WIN32
InstallError execute(const std::filesystem::path& file, const InstallRequest& request, const InstallCancel& cancel) {
    if (cancel()) return InstallError::none;
    const auto args = silentInstallerArguments(request.install_directory);
    if (args.empty()) return InstallError::storage;
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    struct Com { HRESULT result; ~Com() { if (SUCCEEDED(result)) CoUninitialize(); } } initialized{com};
    const auto folder = file.parent_path();
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = reinterpret_cast<HWND>(request.owner_window);
    info.lpFile = file.c_str(); info.lpParameters = args.c_str(); info.lpDirectory = folder.c_str(); info.nShow = SW_SHOWNORMAL;
    // The installer manifest invokes Windows UAC when needed; no credentials
    // are collected by Launchme. Inno Setup owns its child processes/rollback.
    if (!ShellExecuteExW(&info) || !info.hProcess) return InstallError::installer;
    struct Process { HANDLE value; ~Process() { CloseHandle(value); } } process{info.hProcess};
    while (WaitForSingleObject(info.hProcess, 100) == WAIT_TIMEOUT) {
        // Shutdown/logout stops monitoring, never force-kills an installer.
        // Keep downloads; startup's local scan discovers any completed game.
        if (cancel()) return InstallError::none;
    }
    DWORD code = 1;
    if (!GetExitCodeProcess(info.hProcess, &code) || (code != 0 && code != 3010)) return InstallError::installer;
    return InstallError::none;
}
#else
// A Windows installer (Inno Setup) runs in the prefix the game will start in, with its own Proton or Wine.
std::shared_ptr<const CompatLaunch> gameLaunch(const InstallRequest& request) {
    Game game;
    game.source = GameSource::gog; game.kind = GameKind::store;
    game.source_id = request.dlc_of.empty() ? request.product : request.dlc_of; game.install_directory = request.install_directory;
    return launch_options_store::compatLaunch(game);
}
InstallError prepare(const InstallRequest& request) {
    if (request.system != GameSystem::windows) return InstallError::none;
    const auto launch = gameLaunch(request);
    wine_runner::Request check;
    check.program = "wineboot"; check.launch = *launch; check.purpose = wine_runner::Purpose::tool;
    return wine_runner::plan(check, wine_runner::context(*launch)).error.empty() ? InstallError::none : InstallError::no_wine;
}
// macOS and Linux builds are unpacked, not run: no administrator password, no files outside the game's folder.
InstallError unpackNative(const std::filesystem::path& file, const InstallRequest& request, const InstallCancel& cancel) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto staging = request.install_directory.parent_path() / (".launchme-gog-" + request.product);
    fs::remove_all(staging, ec); // Ours, left by an interrupted installation.
    fs::create_directories(staging, ec);
    if (ec) return InstallError::storage;
    const auto extension = file.extension();
    // A DLC adds to the game's own files; its start.sh and title are not the game's.
    const bool dlc = !request.dlc_of.empty();
    const bool unpacked = extension == ".sh" ? unpack::zip(file, dlc ? "data/noarch/game/" : "data/noarch/", dlc ? staging / "game" : staging, cancel) :
        extension == ".pkg" ? unpack::package(file, staging, cancel) : extension == ".dmg" && unpack::archive(file, staging, cancel);
    auto result = unpacked ? InstallError::none : InstallError::installer;
    if (unpacked && !cancel() && !unpack::merge(staging, request.install_directory)) result = InstallError::storage;
    fs::remove_all(staging, ec);
    return result;
}
InstallError execute(const std::filesystem::path& file, const InstallRequest& request, const InstallCancel& cancel) {
    if (cancel()) return InstallError::none;
    if (request.system != GameSystem::windows) return unpackNative(file, request, cancel);
    const auto launch = gameLaunch(request);
    std::error_code ec;
    std::filesystem::create_directories(request.install_directory, ec); // Proton shows its container only folders that exist.
    if (ec) return InstallError::storage;
    pid_t pid = 0;
    if (wine_runner::runInPrefix(*launch, file, wineInstallerArguments(request.install_directory, launch->prefix), pid) != 0 || pid <= 0)
        return InstallError::no_wine;
    while (true) {
        if (const auto code = process_spawn::waitExit(pid, std::chrono::milliseconds(250)))
            return *code == 0 || *code == (3010 & 0xFF) ? InstallError::none : InstallError::installer; // 3010 (restart later) as an exit status.
        if (cancel()) return InstallError::none; // As on Windows: the installer is left to finish.
    }
}
#endif
// The installer's version beside the marker: Aktualizuj when GOG's same installer is newer.
bool remember(const InstallRequest& request) {
    const auto config = userConfigDirectory();
    store_updates::writeGogInstalled(config, request.product, {request.variant, text_encoding::utf8(request.version)});
    return atomic_file::write(config / L"installed" / L"gog" / (text_encoding::wide(request.product) + L".path"),
        text_encoding::utf8(request.install_directory.wstring()));
}
std::filesystem::path dlcFile(const std::filesystem::path& config, const std::string& product) {
    return config / L"installed" / L"gog" / (text_encoding::wide(product) + L".dlc");
}
// GOG's installers leave goggame-<product>.info, for a DLC too.
std::filesystem::path infoFile(const std::filesystem::path& directory, const std::string& product) {
    return directory / (L"goggame-" + text_encoding::wide(product) + L".info");
}
bool rememberDlc(const InstallRequest& request) {
    if (request.system == GameSystem::windows && !file_io::isFile(infoFile(request.install_directory, request.product))) return false;
    const auto config = userConfigDirectory();
    auto all = installedDlc(config, request.dlc_of, request.install_directory);
    if (std::find(all.begin(), all.end(), request.product) == all.end()) all.push_back(request.product);
    std::string text = text_encoding::utf8(request.install_directory.wstring()) + '\n';
    for (const auto& id : all) text += id + '\n';
    return atomic_file::write(dlcFile(config, request.dlc_of), text);
}
bool detect(const InstallRequest& request) {
    if (!request.dlc_of.empty()) return rememberDlc(request);
    if (request.system != GameSystem::windows) return !nativeGame(request.install_directory).program.empty() && remember(request);
    const auto file = request.install_directory / (L"goggame-" + text_encoding::wide(request.product) + L".info");
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() <= 0 || input.tellg() > 2 * 1024 * 1024) return false;
    std::string text(static_cast<size_t>(input.tellg()), '\0'); input.seekg(0); input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
    const auto root = json::parse(text);
    const auto id = root ? root->get("gameId") : nullptr;
    const auto tasks = root ? root->get("playTasks") : nullptr;
    if (!id || id->text != request.product || !tasks || tasks->type != json::Value::Type::array) return false;
    for (const auto& task : tasks->elements) {
        const auto type = task.get("type"), path = task.get("path"), primary = task.get("isPrimary");
        if (!type || type->stringOr() != "FileTask" || !path || !primary || !primary->flag) continue;
        if (!installed_program::resolve(request.install_directory, std::filesystem::path(text_encoding::wide(path->stringOr()))).empty()) return remember(request);
    }
    return false;
}
}
std::vector<std::string> installedDlc(const std::filesystem::path& config, const std::string& product, const std::filesystem::path& directory) {
    std::vector<std::string> out;
    const auto digits = [](std::string_view id) { return !id.empty() && id.size() <= 96 && id.find_first_not_of("0123456789") == id.npos; };
    if (!digits(product) || !directory.is_absolute()) return out;
    const auto add = [&](std::string id) { if (digits(id) && id != product && out.size() < 512 && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(std::move(id)); };
    // Launchme's own list, of this very folder: the folder first, a DLC on every other line.
    std::istringstream list(file_io::readText(dlcFile(config, product), 65536));
    std::string line;
    if (std::getline(list, line) && line == text_encoding::utf8(directory.wstring())) while (std::getline(list, line)) add(line);
    std::error_code ec;
    int seen = 0;
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end && seen++ < 20000; it.increment(ec)) {
        const auto name = text_encoding::utf8Lenient(it->path().filename().wstring());
        if (!name.starts_with("goggame-") || !name.ends_with(".info")) continue;
        const auto root = json::parse(file_io::readTextWithoutBom(it->path(), 2 * 1024 * 1024));
        const auto id = root ? root->get("gameId") : nullptr, base = root ? root->get("rootGameId") : nullptr;
        if (id && (!base || base->text == product)) add(id->text);
    }
    return out;
}
NativeGame nativeGame(const std::filesystem::path& directory) {
    NativeGame game;
    if constexpr (hostGameSystem() == GameSystem::mac) {
        game.program = mac_build::programIn(directory);
        // <Name>.app/Contents/MacOS/<program>
        if (!game.program.empty()) {
            game.directory = game.program.parent_path();
            game.name = game.program.parent_path().parent_path().parent_path().stem().wstring();
        }
    } else if constexpr (hostGameSystem() == GameSystem::gnu_linux) {
        const auto start = directory / "start.sh";
        std::ifstream about(directory / "gameinfo"); // Its first line is the title.
        if (!about || !file_io::isFile(start)) return game;
        std::string title;
        std::getline(about, title);
        while (!title.empty() && (title.back() == '\r' || title.back() == ' ')) title.pop_back();
        game.program = start; game.directory = directory;
        if (title.size() <= 256) game.name = text_encoding::wideLenient(title);
    }
    return game;
}
namespace {
std::filesystem::path markerFile(const std::filesystem::path& config, const std::string& product) {
    return config / L"installed" / L"gog" / (text_encoding::wide(product) + L".path");
}
}
bool ownInstall(const std::filesystem::path& config, const std::string& product, const std::filesystem::path& directory) {
    return !product.empty() && product.find_first_not_of("0123456789") == product.npos && directory.is_absolute() && directory != directory.root_path() &&
        file_io::readText(markerFile(config, product), 32768) == text_encoding::utf8(directory.wstring());
}
bool uninstallOwn(const std::filesystem::path& config, const std::string& product, const std::filesystem::path& directory) {
    // Only a folder with that game in it: a marker left behind must not delete what replaced it.
    if (!ownInstall(config, product, directory) || (nativeGame(directory).program.empty() &&
        !file_io::isFile(directory / (L"goggame-" + text_encoding::wide(product) + L".info")))) return false;
    std::error_code ec;
    std::filesystem::remove_all(directory, ec);
    if (ec || std::filesystem::exists(directory, ec)) return false;
    std::filesystem::remove(store_updates::gogVersionFile(config, product), ec);
    std::filesystem::remove(dlcFile(config, product), ec);
    std::filesystem::remove(extrasFile(config, product), ec);
    return std::filesystem::remove(markerFile(config, product), ec) && !ec;
}
#ifndef _WIN32
std::vector<std::string> wineInstallerArguments(const std::filesystem::path& directory, const std::filesystem::path& prefix) {
    return {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-", "/NOCLOSEAPPLICATIONS", "/NORESTARTAPPLICATIONS",
            "/DIR=" + wine_runner::windowsPath(directory, prefix)};
}
#endif
InstallOperations nativeInstallOperations() {
    return {
        [](const InstallerPart& part, const std::filesystem::path& file, const InstallCancel& cancel, const std::function<void(uint64_t)>& progress) {
            const auto result = httpDownload(part.url, file, part.bytes, cancel, progress, installerDownloadUrl);
            return result == DownloadError::none ? InstallError::none : result == DownloadError::storage ? InstallError::storage :
                result == DownloadError::invalid_response ? InstallError::manifest : InstallError::network;
        }, checksum, execute, detect,
#ifdef _WIN32
        {},
#else
        prepare,
#endif
        [](const InstallRequest& request) { return installedDlc(userConfigDirectory(), request.product, request.install_directory); },
        [](const std::string& product, bool has) { atomic_file::write(extrasFile(userConfigDirectory(), product), has ? "1" : "0"); }
    };
}
}
