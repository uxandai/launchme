#include "companion_assets.hpp"
#include "json.hpp"
#include "companion_characters.hpp"
#include "../platform/user_config.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/updater.hpp"
#include "../platform/zip_archive.hpp"
#include "../platform/dir_walk.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <sstream>
#include <thread>

namespace companion_assets {
namespace {
constexpr std::wstring_view release_path = L"/uxandai/launchme/releases/download/companion-assets/";
bool hexDigest(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
bool assetName(std::wstring_view name) {
    return !name.empty() && name.size() <= 120 && name.ends_with(L".zip") &&
           std::all_of(name.begin(), name.end(), [](wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c == L'.'; }) &&
           name.find(L"..") == std::wstring_view::npos;
}
// A folder renamed, again for up to 3 s: a virus scanner still reading the files just unpacked holds it.
bool renameFolder(const std::filesystem::path& from, const std::filesystem::path& to) {
    for (int attempt = 0; attempt < 30; ++attempt) {
        std::error_code ec;
        std::filesystem::rename(from, to, ec);
        if (!ec) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}
void writeInstalled(const std::filesystem::path& root, const Installed& done) {
    std::string text;
    for (const auto& [id, sha] : done) text += id + "=" + sha + "\n";
    atomic_file::write(root / L"installed.txt", text);
}
} // namespace

std::string_view packId(Pack pack) {
    if (pack == Pack::characters) return "characters";
    if (pack == Pack::consoles) return "consoles";
#ifdef _WIN32
    return "memory-win-x64";
#else
    return "memory-linux-x64";
#endif
}

std::wstring_view folderName(Pack pack) { return pack == Pack::characters ? L"characters" : pack == Pack::consoles ? L"consoles" : L"memory"; }

std::optional<Manifest> parseManifest(std::string_view text) {
    const auto data = json::parse(text);
    const auto* packs = data ? data->get("packs") : nullptr;
    if (!packs || packs->type != json::Value::Type::array) return std::nullopt;
    Manifest out;
    for (const auto& item : packs->elements) {
        Entry entry;
        entry.id = item.get("id") ? item.get("id")->stringOr() : std::string{};
        entry.file = item.get("file") ? text_encoding::wideLenient(item.get("file")->stringOr()) : std::wstring{};
        entry.sha256 = item.get("sha256") ? item.get("sha256")->stringOr() : std::string{};
        const auto* size = item.get("size");
        if (size && size->type == json::Value::Type::number && size->numeric > 0 && size->numeric < 4e9 && std::floor(size->numeric) == size->numeric)
            entry.size = static_cast<uint64_t>(size->numeric);
        if (entry.id.empty() || entry.id.size() > 40 || !assetName(entry.file) || !entry.size || !hexDigest(entry.sha256)) continue;
        if (std::any_of(out.begin(), out.end(), [&](const Entry& e) { return e.id == entry.id; })) continue;
        out.push_back(std::move(entry));
    }
    return out;
}

const Entry* find(const Manifest& manifest, Pack pack) {
    const auto id = packId(pack);
    const auto found = std::find_if(manifest.begin(), manifest.end(), [&](const Entry& e) { return e.id == id; });
    return found == manifest.end() ? nullptr : &*found;
}

std::optional<Manifest> fetchManifest(const Get& get, const std::function<bool()>& cancel) {
    auto url = assetUrl(manifest_file);
    for (int hop = 0; hop < 4 && !(cancel && cancel()); ++hop) {
        const auto reply = get(url, L"Accept: application/json, application/octet-stream\r\n", 256 * 1024);
        if ((reply.status == 301 || reply.status == 302 || reply.status == 303 || reply.status == 307 || reply.status == 308) && !reply.location.empty()) {
            if (!allowedUrl(reply.location)) return std::nullopt;
            url = reply.location;
            continue;
        }
        if (reply.status == 200 && !reply.truncated) return parseManifest({reinterpret_cast<const char*>(reply.body.data()), reply.body.size()});
        break;
    }
    return std::nullopt;
}

std::wstring assetUrl(std::wstring_view file) { return L"https://github.com" + std::wstring(release_path) + std::wstring(file); }

bool allowedUrl(std::wstring_view url) {
    if (!url.starts_with(L"https://")) return false;
    const auto host_end = url.find(L'/', 8);
    if (host_end == std::wstring_view::npos) return false;
    const auto host = url.substr(8, host_end - 8);
    return (host == L"github.com" && url.substr(host_end).starts_with(release_path)) ||
           host == L"release-assets.githubusercontent.com" || host == L"objects.githubusercontent.com";
}

Installed installed(const std::filesystem::path& root) {
    Installed out;
    const auto text = file_io::readText(root / L"installed.txt", 64 * 1024);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        auto sha = line.substr(equals + 1);
        if (hexDigest(sha)) out[line.substr(0, equals)] = std::move(sha);
    }
    return out;
}

bool has(const std::filesystem::path& root, const Installed& done, Pack pack) {
    std::error_code ec;
    return done.contains(std::string(packId(pack))) && std::filesystem::is_directory(root / folderName(pack), ec);
}

bool newer(const Manifest& manifest, const Installed& done, Pack pack) {
    const auto* entry = find(manifest, pack);
    const auto found = done.find(std::string(packId(pack)));
    return entry && found != done.end() && found->second != entry->sha256;
}

Result install(const std::filesystem::path& root, Pack pack, const Entry& entry, const Download& download,
               const std::function<bool()>& cancel, const std::function<void(uint64_t)>& progress) {
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec) return Result::storage;
    // The .part is named by the digest: a different build of the pack never resumes from the old bytes.
    const auto partial = root / (std::wstring(folderName(pack)) + L"-" + text_encoding::wideLenient(entry.sha256.substr(0, 16)) + L".zip.part");
    for (const auto& item : dir_walk::Entries(root)) // Leftovers of earlier builds.
        if (const auto name = item.path().filename().wstring(); name.starts_with(std::wstring(folderName(pack)) + L"-") && name.ends_with(L".part") && item.path() != partial)
            std::filesystem::remove(item.path(), ec);
    const auto error = download(assetUrl(entry.file), partial, entry.size, cancel, progress, allowedUrl);
    if (cancel && cancel()) return Result::cancelled;
    if (error == DownloadError::storage) return Result::storage;
    if (error != DownloadError::none) return Result::network;
    if (std::filesystem::file_size(partial, ec) != entry.size || ec || updater::sha256File(partial) != entry.sha256) {
        std::filesystem::remove(partial, ec);
        return Result::invalid;
    }
    // Unpacked beside its folder, then swapped in: a half-written folder is never the one in use.
    const auto target = root / folderName(pack);
    const auto fresh = root / (std::wstring(folderName(pack)) + L".new"), old = root / (std::wstring(folderName(pack)) + L".old");
    std::filesystem::remove_all(fresh, ec);
    std::filesystem::remove_all(old, ec);
    {
        zip_archive::Reader zip;
        if (!zip.open(partial)) { std::filesystem::remove(partial, ec); return Result::invalid; }
        const auto& entries = zip.entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            if (cancel && cancel()) { std::filesystem::remove_all(fresh, ec); return Result::cancelled; }
            const auto& item = entries[i];
            if (item.folder) continue;
            if (!zip_archive::safeName(item.name)) { std::filesystem::remove_all(fresh, ec); std::filesystem::remove(partial, ec); return Result::invalid; }
            if (!zip.extract(static_cast<int>(i), fresh / std::filesystem::path(text_encoding::wideLenient(item.name)))) {
                std::filesystem::remove_all(fresh, ec);
                return Result::storage;
            }
        }
    }
    if (std::filesystem::exists(target, ec) && !renameFolder(target, old)) { std::filesystem::remove_all(fresh, ec); return Result::storage; }
    if (!renameFolder(fresh, target)) { renameFolder(old, target); std::filesystem::remove_all(fresh, ec); return Result::storage; }
    std::filesystem::remove_all(old, ec); // A library still loaded from it (Windows) stays until the next start.
    std::filesystem::remove(partial, ec);
    auto done = installed(root);
    done[std::string(packId(pack))] = entry.sha256;
    writeInstalled(root, done);
    return Result::ok;
}

std::filesystem::path spriteFile(const std::filesystem::path& root, std::string_view key, std::string_view costume, std::string_view name) {
    return root / folderName(Pack::characters) / std::filesystem::path(text_encoding::wideLenient(std::string(key))) /
           std::filesystem::path(text_encoding::wideLenient(std::string(costume))) / std::filesystem::path(text_encoding::wideLenient(std::string(name) + ".webp"));
}
std::filesystem::path root() { return userConfigDirectory() / L"companion-assets"; }

std::vector<uint8_t> picture(int id) {
    // companion_ui::poseId: 64000 + character * 32 + slot; spriteId: 2000 + ((character * 32 + slot) * 3 + frame) * 32 + emotion.
    int look = 0, slot = 0, frame = 0, emotion = 0;
    bool pose = false;
    if (id >= 64000 && id < 64000 + 20 * 32) { pose = true; look = (id - 64000) / 32; slot = (id - 64000) % 32; }
    else if (id >= 2000 && id < 64000) {
        int rest = id - 2000;
        emotion = rest % 32; rest /= 32;
        frame = rest % 3; rest /= 3;
        slot = rest % 32; look = rest / 32;
    } else return {};
    if (!pose && emotion >= static_cast<int>(companion::emotion_count)) return {};
    const auto* character = companion::character(static_cast<companion::Look>(look));
    if (!character) return {};
    const auto costume = std::find_if(character->costumes.begin(), character->costumes.end(), [&](const auto& c) { return c.slot == slot; });
    if (costume == character->costumes.end()) return {};
    static constexpr const char* frames[]{"", "_talk", "_blink"};
    const std::string name = pose ? std::string("pose") : std::string(companion::emotionKey(static_cast<companion::Emotion>(emotion))) + frames[frame];
    return file_io::readBytes(spriteFile(root(), character->key, costume->folder, name), 8 * 1024 * 1024);
}
} // namespace companion_assets
