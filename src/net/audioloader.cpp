#include "audioloader.hpp"
#include "json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/sound_packs.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/zip_archive.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace audioloader {
namespace {
using json::Value;
namespace fs = std::filesystem;
constexpr std::wstring_view host = L"https://api.deckthemes.com/";
constexpr size_t max_files = 200;
constexpr uint64_t max_unpacked = 128ull * 1024 * 1024;

std::string text(const Value& value, std::string_view key) {
    const auto* found = value.get(key);
    return found && found->type == Value::Type::string ? found->text : std::string{};
}
int64_t number(const Value* value) {
    return value && value->type == Value::Type::number && std::isfinite(value->numeric) ? static_cast<int64_t>(value->numeric) : 0;
}
bool plainId(std::string_view id) {
    return !id.empty() && id.size() <= 64 && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '-'; });
}
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(c < 128 ? std::tolower(c) : c); });
    return value;
}
} // namespace

std::wstring pageUrl(int page) {
    return std::wstring(host) + L"themes?filters=AUDIO.Audio&order=Most%20Downloaded&perPage=" + std::to_wstring(page_size) + L"&page=" + std::to_wstring(std::max(1, page));
}
std::wstring archiveUrl(const Theme& theme) { return std::wstring(host) + L"blobs/" + text_encoding::wideLenient(theme.blob); }

Page parse(std::string_view body, int page) {
    Page result;
    const auto data = json::parse(body, 4 * 1024 * 1024);
    const auto* items = data ? data->get("items") : nullptr;
    if (!items || items->type != Value::Type::array) return result;
    result.available = true;
    for (const auto& item : items->elements) {
        if (text(item, "target") != "Audio") continue; // Music packs are menu music, not interface sounds.
        Theme theme;
        theme.id = text(item, "id");
        const auto* download = item.get("download");
        if (download) { theme.blob = text(*download, "id"); theme.downloads = number(download->get("downloadCount")); }
        auto name = text(item, "displayName");
        if (name.empty()) name = text(item, "name");
        theme.name = text_encoding::wideLenient(name);
        theme.author = text_encoding::wideLenient(text(item, "specifiedAuthor"));
        theme.version = text_encoding::wideLenient(text(item, "version"));
        if (plainId(theme.id) && plainId(theme.blob) && !folderName(theme).empty()) result.themes.push_back(std::move(theme));
    }
    if (static_cast<int64_t>(page) * page_size < number(data->get("total")) && !items->elements.empty()) result.next = page + 1;
    return result;
}

Page load(int page, const Get& get) {
    const auto reply = get(pageUrl(page), 4 * 1024 * 1024);
    if (reply.status != 200 || reply.truncated) return {};
    return parse({reinterpret_cast<const char*>(reply.body.data()), reply.body.size()}, page);
}

std::wstring folderName(const Theme& theme) {
    std::wstring result;
    for (const wchar_t c : theme.name)
        if (c >= 32 && std::wstring_view(L"\\/:*?\"<>|").find(c) == std::wstring_view::npos) result += c;
    if (result.size() > 80) result.resize(80);
    while (!result.empty() && (result.back() == L' ' || result.back() == L'.')) result.pop_back(); // Windows drops them.
    while (!result.empty() && (result.front() == L' ' || result.front() == L'.')) result.erase(result.begin());
    return result;
}

Error unpack(const fs::path& archive, const fs::path& sounds, const std::wstring& folder) {
    zip_archive::Reader zip;
    if (folder.empty() || !zip.open(archive)) return Error::archive;
    // The folder pack.json is in ("" when it is at the top): only what is below it is taken.
    std::string base;
    bool found = false;
    for (const auto& entry : zip.entries()) {
        const auto slash = entry.name.rfind('/');
        if (entry.folder || lower(slash == std::string::npos ? entry.name : entry.name.substr(slash + 1)) != "pack.json") continue;
        const auto at = slash == std::string::npos ? std::string{} : entry.name.substr(0, slash + 1);
        if (!found || at.size() < base.size()) { base = at; found = true; }
    }
    if (!found) return Error::archive;
    std::error_code error;
    const auto staging = sounds / (L"." + folder + L".new"), target = sounds / folder;
    fs::remove_all(staging, error);
    if (!fs::create_directories(staging, error)) return Error::disk;
    const auto fail = [&](Error why) { std::error_code ignored; fs::remove_all(staging, ignored); return why; };
    size_t files = 0; uint64_t bytes = 0;
    for (size_t i = 0; i < zip.entries().size(); ++i) {
        const auto& entry = zip.entries()[i];
        if (entry.folder || !entry.name.starts_with(base)) continue;
        const auto name = entry.name.substr(base.size());
        if (!zip_archive::safeName(name)) continue;
        // Sounds and their description; pictures, programs and the rest stay out.
        const auto dot = name.rfind('.');
        const auto extension = dot == std::string::npos ? std::string{} : lower(name.substr(dot));
        if (lower(name) != "pack.json" && extension != ".wav" && extension != ".mp3" && extension != ".flac") continue;
        bytes += entry.size;
        if (++files > max_files || bytes > max_unpacked) return fail(Error::archive);
        if (!zip.extract(static_cast<int>(i), staging / fs::path(text_encoding::wideLenient(name)))) return fail(Error::archive);
    }
    if (!sound_packs::read(staging)) return fail(Error::no_sounds);
    // The old copy goes only when the new one can take its place.
    const auto old = sounds / (L"." + folder + L".old");
    fs::remove_all(old, error);
    if (fs::exists(target, error)) { fs::rename(target, old, error); if (error) return fail(Error::disk); }
    fs::rename(staging, target, error);
    if (error) { std::error_code back; if (fs::exists(old, back)) fs::rename(old, target, back); return fail(Error::disk); }
    fs::remove_all(old, error);
    return Error::none;
}

Error install(const Theme& theme, const fs::path& sounds, const Get& get) {
    const auto reply = get(archiveUrl(theme), max_archive);
    if (reply.status != 200 || reply.truncated || reply.body.empty()) return Error::network;
    std::error_code error;
    fs::create_directories(sounds, error);
    const auto archive = sounds / (L"." + folderName(theme) + L".zip");
    if (!atomic_file::write(archive, std::span<const uint8_t>(reply.body))) return Error::disk;
    const auto result = unpack(archive, sounds, folderName(theme));
    fs::remove(archive, error);
    return result;
}
} // namespace audioloader
