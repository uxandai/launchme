#include "itch_install.hpp"
#include "../library/drm_free.hpp"
#include "../library/mac_build.hpp"
#include "../library/unpack.hpp"
#include "../net/http_download.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <charconv>

namespace itch {
namespace fs = std::filesystem;
namespace {
using gog::InstallError;
using gog::InstallState;

std::string lowerName(const Upload& upload) { return ascii_text::lower(text_encoding::utf8Lenient(upload.filename)); }
bool endsWith(const std::string& name, std::initializer_list<const char*> endings) {
    return std::any_of(endings.begin(), endings.end(), [&](const char* ending) { return name.ends_with(ending); });
}
bool archive(const std::string& name) {
    return endsWith(name, {".zip", ".7z", ".rar", ".tar", ".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2", ".tbz2", ".tar.zst", ".dmg"});
}
uint64_t number(const std::string& text) {
    uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() ? value : 0;
}
fs::path records(const fs::path& config) { return config / L"installed" / L"itch"; }
fs::path record(const fs::path& config, uint64_t game) { return records(config) / (std::to_string(game) + ".json"); }
json::Value text(const std::wstring& value) { return json::string(text_encoding::utf8Lenient(value)); }

std::optional<Installed> readRecord(const fs::path& file) {
    const auto root = json::parse(file_io::readText(file, 64 * 1024));
    if (!root || root->type != json::Value::Type::object) return {};
    const auto field = [&](const char* key) { const auto* value = root->get(key); return value ? value->stringOr() : std::string{}; };
    const auto wide = [&](const char* key) { return text_encoding::wideLenient(field(key)); };
    Installed item;
    item.game = number(field("game")); item.upload = number(field("upload"));
    item.title = wide("title"); item.arguments = wide("arguments");
    item.folder = fs::path(wide("folder")); item.program = fs::path(wide("program")); item.directory = fs::path(wide("directory"));
    const auto system = field("system");
    item.system = system == "mac" ? GameSystem::mac : system == "linux" ? GameSystem::gnu_linux : GameSystem::windows;
    item.version = field("version");
    if (!item.game || file.stem() != std::to_string(item.game) || !item.folder.is_absolute() || !item.program.is_absolute()) return {};
    return item;
}
bool writeRecord(const fs::path& config, const Installed& item) {
    auto root = json::object();
    root.properties.emplace("game", json::string(std::to_string(item.game)));
    root.properties.emplace("upload", json::string(std::to_string(item.upload)));
    root.properties.emplace("title", text(item.title));
    root.properties.emplace("version", json::string(item.version));
    root.properties.emplace("folder", text(item.folder.wstring()));
    root.properties.emplace("program", text(item.program.wstring()));
    root.properties.emplace("directory", text(item.directory.wstring()));
    root.properties.emplace("arguments", text(item.arguments));
    root.properties.emplace("system", json::string(item.system == GameSystem::mac ? "mac" : item.system == GameSystem::gnu_linux ? "linux" : "windows"));
    std::error_code ec;
    fs::create_directories(records(config), ec);
    return !ec && atomic_file::write(record(config, item.game), json::serialize(root));
}

// The program of an unpacked game. macOS: its application, unless a Windows build was chosen.
bool findProgram(Installed& item, const gog::InstallCancel& cancel) {
    if (item.system == GameSystem::mac) {
        item.program = mac_build::programIn(item.folder);
        item.directory = item.program.parent_path();
        if (!item.program.empty()) return true;
    }
    const auto found = drm_free::detect(item.folder, cancel);
    if (found.executable.empty()) return false;
    item.program = found.executable; item.arguments = found.arguments;
    item.directory = found.working_directory.empty() ? found.executable.parent_path() : found.working_directory;
    return true;
}
}

InstallOperations nativeInstallOperations(const std::string& api_key) {
    return {
        [api_key](uint64_t game, uint64_t key, ApiError& error) { return fetchUploads(api_key, game, key, error); },
        [api_key](uint64_t upload, uint64_t key, ApiError& error) { return resolveDownloadUrl(api_key, upload, key, error); },
        [](const std::wstring& url, const fs::path& file, uint64_t bytes, const gog::InstallCancel& cancel, const std::function<void(uint64_t)>& progress) {
            // The signed address carries its own permission: no key goes with it, whichever file server it names.
            const auto result = httpDownload(url, file, bytes, cancel, progress, [](std::wstring_view next) { return next.starts_with(L"https://"); });
            return result == DownloadError::none ? InstallError::none : result == DownloadError::storage ? InstallError::storage :
                result == DownloadError::invalid_response ? InstallError::manifest : InstallError::network;
        }
    };
}

std::vector<gog::InstallerChoice> installChoices(const std::vector<Upload>& uploads, GameSystem host) {
    std::vector<std::pair<int, gog::InstallerChoice>> found;
    for (const auto& upload : uploads) {
        const auto score = uploadScore(upload, host);
        if (score <= 0 || !upload.size || upload.filename.empty()) continue;
        gog::InstallerChoice choice;
        choice.id = std::to_string(upload.id);
        choice.language = upload.display_name.empty() ? upload.filename : upload.display_name;
        choice.bytes = upload.size;
        choice.system = (host == GameSystem::mac && upload.p_osx) || (host == GameSystem::gnu_linux && upload.p_linux) ? host : GameSystem::windows;
        found.emplace_back(score, std::move(choice));
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<gog::InstallerChoice> choices;
    for (auto& [score, choice] : found) choices.push_back(std::move(choice));
    return choices;
}

std::vector<Installed> installedGames(const fs::path& config) {
    std::vector<Installed> games;
    std::error_code ec;
    for (fs::directory_iterator it(records(config), ec), end; !ec && it != end && games.size() < 10000; it.increment(ec)) {
        if (it->path().extension() != ".json") continue;
        if (auto item = readRecord(it->path()); item && file_io::isFile(item->program)) games.push_back(std::move(*item));
    }
    std::sort(games.begin(), games.end(), [](const Installed& a, const Installed& b) { return a.game < b.game; });
    return games;
}

std::string fileVersion(const Upload& upload) {
    if (upload.build) return "build:" + std::to_string(upload.build);
    if (!upload.md5.empty()) return "md5:" + upload.md5;
    return upload.size ? "size:" + std::to_string(upload.size) : std::string{};
}

std::optional<bool> updated(const Installed& item, const std::vector<Upload>& uploads) {
    const auto kind = [](const std::string& version) { return version.substr(0, version.find(':')); };
    const auto same = std::find_if(uploads.begin(), uploads.end(), [&](const Upload& upload) { return upload.id == item.upload; });
    if (same != uploads.end()) {
        const auto now = fileVersion(*same);
        if (item.version.empty() || now.empty() || kind(now) != kind(item.version)) return {};
        return now != item.version;
    }
    // The author took the file away: another one for the same system stands in its place.
    const auto next = std::find_if(uploads.begin(), uploads.end(), [&](const Upload& upload) {
        return uploadScore(upload, item.system) > 0 && (item.system == GameSystem::mac ? upload.p_osx : item.system == GameSystem::gnu_linux ? upload.p_linux : upload.p_windows);
    });
    return next != uploads.end();
}

InstallError install(const fs::path& config, const std::wstring& title, uint64_t download_key, const gog::InstallRequest& request,
                     const InstallOperations& operations, const gog::InstallCancel& cancel, const gog::InstallProgress& progress) {
    const auto game = number(request.product), wanted = number(request.variant);
    const auto& folder = request.install_directory;
    if (!game || !wanted) return InstallError::manifest;
    if (!folder.is_absolute() || folder == folder.root_path()) return InstallError::storage;
    ApiError error;
    const auto uploads = operations.uploads(game, download_key, error);
    if (cancel()) return InstallError::none;
    if (!error.ok()) return error.unauthorized || error.scope_denied ? InstallError::account : InstallError::network;
    const auto upload = std::find_if(uploads.begin(), uploads.end(), [&](const Upload& item) { return item.id == wanted; });
    if (upload == uploads.end()) return InstallError::unavailable;
    const auto name = fs::path(upload->filename).filename(); // Never a path of its own.
    const auto lower = lowerName(*upload);
    if (name != fs::path(upload->filename) || name == ".." || name == "." || name.empty()) return InstallError::manifest;
    const auto url = operations.address(wanted, download_key, error);
    if (cancel()) return InstallError::none;
    if (url.empty()) return error.unauthorized || error.scope_denied ? InstallError::account : InstallError::network;

    // Beside the game's folder, so that what is unpacked only has to be moved. An interrupted download goes on.
    std::error_code ec;
    const auto work = folder.parent_path() / (".launchme-itch-" + request.product + "-" + request.variant);
    const auto download = work / "download", unpacked = work / "unpacked";
    fs::remove_all(unpacked, ec);
    fs::create_directories(download, ec);
    if (!ec) fs::create_directories(unpacked, ec);
    if (ec) return InstallError::storage;
    const auto file = download / name;
    fs::path partial = file; partial += ".part";
    if (!file_io::isFile(file)) {
        progress(InstallState::downloading, 0, upload->size);
        const auto result = operations.download(url, partial, upload->size, cancel, [&](uint64_t bytes) { progress(InstallState::downloading, bytes, upload->size); });
        if (cancel()) return InstallError::none;
        if (result != InstallError::none) return result;
        progress(InstallState::verifying, 0, 0);
        if (!upload->md5.empty() && hashing::fileHex(hashing::Algorithm::md5, partial, cancel) != upload->md5) {
            if (cancel()) return InstallError::none;
            fs::remove(partial, ec);
            return InstallError::checksum;
        }
        fs::rename(partial, file, ec);
        if (ec) return InstallError::storage;
    }
    progress(InstallState::installing, 0, 0);
    bool good = true;
    if (archive(lower)) good = unpack::archive(file, unpacked, cancel);
    else if (lower.ends_with(".pkg")) good = unpack::package(file, unpacked, cancel);
    else { fs::copy_file(file, unpacked / name, ec); good = !ec; } // The program itself, an AppImage.
    if (cancel()) return InstallError::none;
    if (!good) { fs::remove_all(work, ec); return InstallError::installer; }

    Installed item;
    item.game = game; item.upload = wanted; item.title = title; item.system = request.system;
    item.version = fileVersion(*upload);
#ifndef _WIN32
    // Archives packed on Windows lose the mark that makes a program startable.
    if (item.system != GameSystem::windows) unpack::markPrograms(unpacked);
#endif
    item.folder = unpacked;
    if (!findProgram(item, cancel)) { fs::remove_all(work, ec); return cancel() ? InstallError::none : InstallError::detection; }
    const auto moved = [&](const fs::path& path) { return (folder / path.lexically_relative(unpacked)).lexically_normal(); };
    item.program = moved(item.program); item.directory = moved(item.directory); item.folder = folder;
#ifdef __APPLE__
    // An application is replaced whole: files of the old version left inside would break its signature.
    for (fs::directory_iterator it(unpacked, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".app") { std::error_code gone; fs::remove_all(folder / it->path().filename(), gone); }
#endif
    if (!unpack::merge(unpacked, folder) || !writeRecord(config, item)) return InstallError::storage;
    fs::remove_all(work, ec);
    progress(InstallState::completed, upload->size, upload->size);
    return InstallError::none;
}

bool uninstall(const fs::path& config, uint64_t game, const fs::path& folder) {
    const auto item = readRecord(record(config, game));
    // Only the folder recorded for that game, with its program still in it.
    if (!item || item->folder != folder || folder == folder.root_path() || !file_io::isFile(item->program) ||
        item->program.lexically_relative(folder).empty() || *item->program.lexically_relative(folder).begin() == "..") return false;
    std::error_code ec;
    fs::remove_all(folder, ec);
    if (ec || fs::exists(folder, ec)) return false;
    return fs::remove(record(config, game), ec) && !ec;
}

std::wstring installStatusText(const gog::InstallSnapshot& state) {
    switch (state.error) {
    case InstallError::account: return tr(L"itch.io odrzucił klucz API. Wpisz go ponownie w Ustawieniach → Biblioteka.");
    case InstallError::unavailable: return tr(L"Ta gra nie ma pliku, który da się tu zainstalować. Zajrzyj na jej stronę na itch.io.");
    case InstallError::manifest: return tr(L"Nieprawidłowa odpowiedź itch.io.");
    case InstallError::installer: return tr(L"Nie udało się rozpakować pobranego pliku.");
    case InstallError::detection: return tr(L"W pobranym pliku nie ma programu gry. Pobierz ją ze strony na itch.io.");
    default: break;
    }
    if (state.error == InstallError::none && state.state == InstallState::loading) return tr(L"Pobieranie listy plików…");
    return gog::installStatusText(state);
}
}
