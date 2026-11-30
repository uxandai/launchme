#include "screenshots.hpp"
#include "steam_accounts.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#include "../platform/unix_time.hpp"
#include "../platform/user_config.hpp"

#ifdef _WIN32
#include <Windows.h>
#include <ShlObj.h>
#include <shellapi.h>
#else
#include "xdg_paths.hpp"
#include "../platform/system.hpp"
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <set>
#include <system_error>

namespace screenshots {
namespace {

constexpr wchar_t index_filename[] = L".launchme-screenshots.json";
constexpr size_t max_index_bytes = 4 * 1024 * 1024;
constexpr size_t max_vdf_bytes = 8 * 1024 * 1024;

bool isImageExtension(std::wstring_view ext) {
    const auto low = ascii_text::lower(text_encoding::utf8Lenient(ext));
    return low == ".png" || low == ".jpg" || low == ".jpeg" || low == ".webp" || low == ".bmp";
}

uint64_t fileTimeToUnix(std::filesystem::file_time_type ft) {
    using namespace std::chrono;
    const auto now_file = std::filesystem::file_time_type::clock::now();
    const auto now_sys = system_clock::now();
    const auto sys = time_point_cast<seconds>(ft - now_file + now_sys);
    const auto secs = sys.time_since_epoch().count();
    return secs > 0 ? static_cast<uint64_t>(secs) : 0;
}

uint64_t fileModifiedUnix(const std::filesystem::path& path) {
    std::error_code ec;
    const auto ft = std::filesystem::last_write_time(path, ec);
    return ec ? 0 : fileTimeToUnix(ft);
}

uint64_t fileSizeQuiet(const std::filesystem::path& path) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    return ec ? 0 : static_cast<uint64_t>(sz);
}

std::string normalizePathKey(const std::filesystem::path& path) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(path, ec);
    std::string utf8 = text_encoding::utf8Lenient((ec ? path : canonical).wstring());
    std::replace(utf8.begin(), utf8.end(), '\\', '/');
#ifdef _WIN32
    utf8 = ascii_text::lower(utf8);
#endif
    return utf8;
}

std::string relativeIndexKey(const std::filesystem::path& folder, const std::filesystem::path& file) {
    std::error_code ec;
    auto rel = std::filesystem::relative(file, folder, ec);
    std::string utf8 = text_encoding::utf8Lenient((ec || rel.empty() ? file.filename() : rel).wstring());
    std::replace(utf8.begin(), utf8.end(), '\\', '/');
    return utf8;
}

bool localTime(uint64_t unix_seconds, std::tm& out) {
    if (!unix_seconds) return false;
    const auto t = static_cast<std::time_t>(unix_seconds);
#ifdef _WIN32
    return localtime_s(&out, &t) == 0;
#else
    return localtime_r(&t, &out) != nullptr;
#endif
}

std::wstring formatFilenameTime(uint64_t unix_seconds) {
    std::tm tm{};
    if (!localTime(unix_seconds, tm)) return L"screenshot";
    wchar_t buf[32]{};
    std::swprintf(buf, std::size(buf), L"%04d-%02d-%02d_%02d-%02d-%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    return buf;
}

std::string vdfLookupKey(std::string_view app_dir, std::string_view filename) {
    std::string out(app_dir);
    out.push_back('/');
    // Normalize path separators and keep just the basename for matching against directory scan.
    const auto slash = filename.find_last_of("/\\");
    const auto base = slash == std::string_view::npos ? filename : filename.substr(slash + 1);
    out += ascii_text::lower(base);
    return out;
}

// Parse Steam's "YYYYMMDDHHMMSS_N.jpg" filename timestamp as a fallback when VDF has no entry.
uint64_t parseSteamFilenameTime(std::wstring_view stem) {
    if (stem.size() < 14) return 0;
    auto digits = [&](size_t pos, size_t len) -> int {
        int value = 0;
        for (size_t i = 0; i < len; ++i) {
            const wchar_t ch = stem[pos + i];
            if (ch < L'0' || ch > L'9') return -1;
            value = value * 10 + (ch - L'0');
        }
        return value;
    };
    const int year = digits(0, 4), month = digits(4, 2), day = digits(6, 2);
    const int hour = digits(8, 2), minute = digits(10, 2), second = digits(12, 2);
    if (year < 2000 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return 0;
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    tm.tm_isdst = -1;
    const auto t = std::mktime(&tm);
    return t > 0 ? static_cast<uint64_t>(t) : 0;
}

const GameInfo* matchGameByAppId(uint64_t id, const std::vector<GameInfo>& games) {
    if (!id) return nullptr;
    for (const auto& g : games) {
        if (g.app_id && static_cast<uint64_t>(g.app_id) == id) return &g;
        if (g.shortcut_id && g.shortcut_id == id) return &g;
        // Steam stores non-Steam shortcut screenshot folders under the 64-bit gameid whose upper 32
        // bits hold the shortcut's CRC32 | 0x80000000 and lower 32 bits are 0x02000000.
        if (g.shortcut_id && ((g.shortcut_id << 32) | 0x02000000ULL) == id) return &g;
    }
    return nullptr;
}

const GameInfo* matchGameByKey(std::string_view key, const std::vector<GameInfo>& games) {
    if (key.empty()) return nullptr;
    for (const auto& g : games) if (g.key == key) return &g;
    return nullptr;
}

const GameInfo* matchGameByFolderName(std::wstring_view folder_name, const std::vector<GameInfo>& games) {
    if (folder_name.empty()) return nullptr;
    const auto wanted = unicode_text::lower(folder_name);
    for (const auto& g : games) {
        if (unicode_text::lower(safeFolderName(g.name)) == wanted) return &g;
        if (unicode_text::lower(g.name) == wanted) return &g;
    }
    return nullptr;
}

struct IndexRecord {
    std::string game_key;
    uint32_t app_id = 0;
    std::wstring game_name;
    uint64_t captured_at = 0;
    uint32_t width = 0, height = 0;
};

std::unordered_map<std::string, IndexRecord> loadIndex(const std::filesystem::path& folder) {
    std::unordered_map<std::string, IndexRecord> records;
    const auto text = file_io::readTextWithoutBom(folder / index_filename, max_index_bytes);
    if (text.empty()) return records;
    const auto parsed = json::parse(text, max_index_bytes);
    if (!parsed || parsed->type != json::Value::Type::object) return records;
    const auto* entries = parsed->get("entries");
    if (!entries || entries->type != json::Value::Type::object) return records;
    for (const auto& [rel, item] : entries->properties) {
        if (item.type != json::Value::Type::object) continue;
        IndexRecord rec;
        if (const auto* k = item.get("game_key")) rec.game_key = k->stringOr();
        if (const auto* a = item.get("app_id"); a && a->type == json::Value::Type::number && a->numeric > 0)
            rec.app_id = static_cast<uint32_t>(a->numeric);
        if (const auto* n = item.get("game_name")) rec.game_name = text_encoding::wideLenient(n->stringOr());
        if (const auto* t = item.get("captured_at"); t && t->type == json::Value::Type::number && t->numeric > 0)
            rec.captured_at = static_cast<uint64_t>(t->numeric);
        if (const auto* w = item.get("width"); w && w->type == json::Value::Type::number && w->numeric > 0)
            rec.width = static_cast<uint32_t>(w->numeric);
        if (const auto* h = item.get("height"); h && h->type == json::Value::Type::number && h->numeric > 0)
            rec.height = static_cast<uint32_t>(h->numeric);
        records[rel] = std::move(rec);
    }
    return records;
}

bool saveIndex(const std::filesystem::path& folder, const std::unordered_map<std::string, IndexRecord>& records) {
    json::Value root = json::object();
    root.properties["version"] = json::number(1);
    json::Value map = json::object();
    for (const auto& [rel, rec] : records) {
        json::Value obj = json::object();
        if (!rec.game_key.empty()) obj.properties["game_key"] = json::string(rec.game_key);
        if (rec.app_id) obj.properties["app_id"] = json::number(static_cast<double>(rec.app_id));
        if (!rec.game_name.empty()) obj.properties["game_name"] = json::string(text_encoding::utf8Lenient(rec.game_name));
        if (rec.captured_at) obj.properties["captured_at"] = json::number(static_cast<double>(rec.captured_at));
        if (rec.width) obj.properties["width"] = json::number(static_cast<double>(rec.width));
        if (rec.height) obj.properties["height"] = json::number(static_cast<double>(rec.height));
        map.properties[rel] = std::move(obj);
    }
    root.properties["entries"] = std::move(map);
    return atomic_file::writeDurable(folder / index_filename, json::serialize(root));
}

bool moveFileToTrash(const std::filesystem::path& path) {
    if (!file_io::isFile(path)) return true;
#ifdef _WIN32
    std::wstring wide = path.wstring();
    wide.push_back(L'\0');
    wide.push_back(L'\0'); // Double null terminated for SHFileOperationW.
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = wide.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted && !file_io::isFile(path);
#else
    const auto data = xdg_paths::dataHome();
    if (data.empty()) return false;
    const auto trash_files = data / "Trash" / "files";
    const auto trash_info = data / "Trash" / "info";
    std::error_code ec;
    std::filesystem::create_directories(trash_files, ec);
    std::filesystem::create_directories(trash_info, ec);
    if (ec) return false;
    const auto stem = path.stem().wstring();
    const auto ext = path.extension().wstring();
    std::filesystem::path dest = trash_files / path.filename();
    std::filesystem::path info = trash_info / (path.filename().wstring() + L".trashinfo");
    for (int n = 1; n <= 9999 && (std::filesystem::exists(dest, ec) || std::filesystem::exists(info, ec)); ++n) {
        const auto name = stem + L"_" + std::to_wstring(n) + ext;
        dest = trash_files / name;
        info = trash_info / (name + L".trashinfo");
    }
    // Percent-encode path for .trashinfo per FreeDesktop Trash specification.
    std::string encoded_path;
    for (const unsigned char ch : text_encoding::utf8Lenient(path.wstring())) {
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
            ch == '/' || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            encoded_path.push_back(static_cast<char>(ch));
        } else {
            char hex[4]{};
            std::snprintf(hex, sizeof(hex), "%%%02X", ch);
            encoded_path += hex;
        }
    }
    std::tm tm{};
    char date_buf[32]{};
    if (localTime(unix_time::now(), tm)) {
        std::snprintf(date_buf, sizeof(date_buf), "%04d-%02d-%02dT%02d:%02d:%02d",
                      tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    }
    const std::string meta = "[Trash Info]\nPath=" + encoded_path + "\nDeletionDate=" + date_buf + "\n";
    if (!atomic_file::writeDurable(info, meta)) return false;
    std::filesystem::rename(path, dest, ec);
    if (!ec) return true;
    std::filesystem::remove(info, ec);
    return false;
#endif
}

bool deleteFile(const std::filesystem::path& path, bool move_to_trash) {
    if (!file_io::isFile(path)) return true;
    if (move_to_trash && moveFileToTrash(path)) return true;
    std::error_code ec;
    return std::filesystem::remove(path, ec) && !ec;
}

#ifndef _WIN32
std::filesystem::path xdgPicturesDirectory() {
    if (auto env = xdg_paths::variable(L"XDG_PICTURES_DIR"); !env.empty()) return env;
    const auto home = xdg_paths::home();
    if (home.empty()) return {};
    const auto cfg = xdg_paths::configHome() / "user-dirs.dirs";
    const auto text = file_io::readTextWithoutBom(cfg, 64 * 1024);
    if (!text.empty()) {
        size_t pos = 0;
        while (pos < text.size()) {
            const auto end = text.find('\n', pos);
            std::string_view line = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.starts_with("XDG_PICTURES_DIR=")) {
                line.remove_prefix(17);
                if (line.size() >= 2 && line.front() == '"' && line.back() == '"') line = line.substr(1, line.size() - 2);
                if (line.starts_with("$HOME/")) return home / text_encoding::wideLenient(line.substr(6));
                if (!line.empty() && line.front() == '/') return std::filesystem::path(text_encoding::wideLenient(line));
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
    }
    return home / "Pictures";
}
#endif

} // namespace

std::filesystem::path defaultFolder() {
#ifdef _WIN32
    PWSTR pictures = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pictures)) && pictures) {
        std::filesystem::path out = std::filesystem::path(pictures) / L"Launchme";
        CoTaskMemFree(pictures);
        return out;
    }
    if (pictures) CoTaskMemFree(pictures);
#else
    if (const auto pictures = xdgPicturesDirectory(); !pictures.empty()) return pictures / "Launchme";
#endif
    return userConfigDirectory() / L"screenshots";
}

std::filesystem::path effectiveFolder(const std::filesystem::path& configured) {
    return configured.empty() ? defaultFolder() : configured;
}

std::wstring safeFolderName(std::wstring_view game_name) {
    std::wstring out;
    out.reserve(game_name.size());
    for (const wchar_t ch : game_name) {
        if (ch < 32 || ch == L'<' || ch == L'>' || ch == L':' || ch == L'"' || ch == L'/' ||
            ch == L'\\' || ch == L'|' || ch == L'?' || ch == L'*') {
            if (!out.empty() && out.back() != L' ') out.push_back(L' ');
        } else {
            out.push_back(ch);
        }
    }
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    while (!out.empty() && out.front() == L' ') out.erase(out.begin());
    if (out.size() > 80) out.resize(80);
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    return out.empty() ? std::wstring(L"Other") : out;
}

SteamVdfData parseSteamScreenshotsVdf(std::string_view vdf) {
    SteamVdfData data;
    size_t pos = 0;
    const auto skipWs = [&] {
        while (pos < vdf.size()) {
            const char c = vdf[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++pos; continue; }
            if (c == '/' && pos + 1 < vdf.size() && vdf[pos + 1] == '/') {
                while (pos < vdf.size() && vdf[pos] != '\n') ++pos;
                continue;
            }
            break;
        }
    };
    const auto readToken = [&]() -> std::optional<std::string> {
        skipWs();
        if (pos >= vdf.size()) return std::nullopt;
        if (vdf[pos] == '{' || vdf[pos] == '}') {
            std::string s(1, vdf[pos++]);
            return s;
        }
        if (vdf[pos] == '"') {
            ++pos;
            std::string out;
            while (pos < vdf.size() && vdf[pos] != '"') {
                if (vdf[pos] == '\\' && pos + 1 < vdf.size()) {
                    ++pos;
                    const char esc = vdf[pos++];
                    if (esc == 'n') out.push_back('\n');
                    else if (esc == 't') out.push_back('\t');
                    else out.push_back(esc);
                } else {
                    out.push_back(vdf[pos++]);
                }
            }
            if (pos < vdf.size() && vdf[pos] == '"') ++pos;
            return out;
        }
        std::string out;
        while (pos < vdf.size() && vdf[pos] != ' ' && vdf[pos] != '\t' && vdf[pos] != '\r' &&
               vdf[pos] != '\n' && vdf[pos] != '{' && vdf[pos] != '}') {
            out.push_back(vdf[pos++]);
        }
        return out;
    };

    std::vector<std::string> stack;
    SteamVdfRecord current;
    bool in_record = false;
    std::string current_app;

    const auto commitRecord = [&] {
        if (in_record && !current_app.empty() && !current.filename.empty()) {
            data.records[vdfLookupKey(current_app, current.filename)] = current;
        }
        current = {};
        in_record = false;
    };

    while (auto tok = readToken()) {
        if (*tok == "}") {
            if (in_record && stack.size() == 3) commitRecord();
            if (!stack.empty()) stack.pop_back();
            continue;
        }
        auto next = readToken();
        if (!next) break;
        if (*next == "{") {
            stack.push_back(*tok);
            if (stack.size() == 3 && ascii_text::equalIgnoreCase(stack[0], "screenshots") &&
                !ascii_text::equalIgnoreCase(stack[1], "shortcutnames")) {
                current_app = stack[1];
                current = {};
                in_record = true;
            }
        } else if (*next == "}") {
            if (in_record && stack.size() == 3) commitRecord();
            if (!stack.empty()) stack.pop_back();
        } else {
            // Key-value pair inside current section.
            if (stack.size() == 2 && ascii_text::equalIgnoreCase(stack[0], "screenshots") &&
                ascii_text::equalIgnoreCase(stack[1], "shortcutnames")) {
                data.shortcut_names[*tok] = text_encoding::wideLenient(*next);
            } else if (in_record && stack.size() == 3) {
                if (ascii_text::equalIgnoreCase(*tok, "filename")) current.filename = *next;
                else if (ascii_text::equalIgnoreCase(*tok, "thumbnail")) current.thumbnail = *next;
                else if (ascii_text::equalIgnoreCase(*tok, "caption")) current.caption = text_encoding::wideLenient(*next);
                else if (ascii_text::equalIgnoreCase(*tok, "creation")) {
                    uint64_t val = 0;
                    const auto res = std::from_chars(next->data(), next->data() + next->size(), val);
                    if (res.ec == std::errc{}) current.creation = val;
                }
            }
        }
    }
    return data;
}

std::vector<Entry> scanSteam(const std::filesystem::path& steam_root, uint64_t steam_account,
                             const std::vector<GameInfo>& games) {
    std::vector<Entry> out;
    if (steam_root.empty()) return out;
    const auto userdata = steam_root / L"userdata";
    if (!file_io::isFolder(userdata)) return out;

    std::vector<std::filesystem::path> account_dirs;
    if (steam_account > steam_accounts::steam_id_offset) {
        const auto id32 = steam_account - steam_accounts::steam_id_offset;
        const auto dir = userdata / std::to_wstring(id32);
        if (file_io::isFolder(dir)) account_dirs.push_back(dir);
    }
    if (account_dirs.empty()) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(userdata, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_directory(ec)) account_dirs.push_back(it->path());
        }
    }

    for (const auto& account_dir : account_dirs) {
        const auto base_760 = account_dir / L"760";
        const auto remote = base_760 / L"remote";
        if (!file_io::isFolder(remote)) continue;

        SteamVdfData vdf;
        if (const auto text = file_io::readTextWithoutBom(base_760 / L"screenshots.vdf", max_vdf_bytes); !text.empty()) {
            vdf = parseSteamScreenshotsVdf(text);
        }

        std::error_code ec;
        for (std::filesystem::directory_iterator app_it(remote, ec), end; !ec && app_it != end; app_it.increment(ec)) {
            if (!app_it->is_directory(ec)) continue;
            const auto app_dir_name = app_it->path().filename().string();
            const auto shots_dir = app_it->path() / L"screenshots";
            if (!file_io::isFolder(shots_dir)) continue;

            uint64_t numeric_id = 0;
            const auto parsed_id = std::from_chars(app_dir_name.data(), app_dir_name.data() + app_dir_name.size(), numeric_id);
            const bool has_numeric = parsed_id.ec == std::errc{} && parsed_id.ptr == app_dir_name.data() + app_dir_name.size();

            const GameInfo* matched = has_numeric ? matchGameByAppId(numeric_id, games) : nullptr;
            std::wstring fallback_name;
            if (matched) fallback_name = matched->name;
            else if (const auto sn = vdf.shortcut_names.find(app_dir_name); sn != vdf.shortcut_names.end() && !sn->second.empty())
                fallback_name = sn->second;
            else fallback_name = L"Steam #" + text_encoding::wideLenient(app_dir_name);

            const auto thumbs_dir = shots_dir / L"thumbnails";
            std::error_code fec;
            for (std::filesystem::directory_iterator file_it(shots_dir, fec), fend; !fec && file_it != fend; file_it.increment(fec)) {
                if (!file_it->is_regular_file(fec)) continue;
                const auto& file_path = file_it->path();
                if (!isImageExtension(file_path.extension().wstring())) continue;

                Entry entry;
                entry.source = Source::steam;
                entry.path = file_path;
                entry.id = normalizePathKey(file_path);
                entry.file_size = fileSizeQuiet(file_path);
                if (matched) {
                    entry.game_key = matched->key;
                    entry.app_id = matched->app_id;
                    entry.game_name = matched->name;
                } else {
                    if (has_numeric && numeric_id <= UINT32_MAX) entry.app_id = static_cast<uint32_t>(numeric_id);
                    entry.game_name = fallback_name;
                }

                const auto fname_utf8 = text_encoding::utf8Lenient(file_path.filename().wstring());
                const auto vdf_it = vdf.records.find(vdfLookupKey(app_dir_name, fname_utf8));
                if (vdf_it != vdf.records.end() && vdf_it->second.creation) {
                    entry.captured_at = vdf_it->second.creation;
                } else if (const auto from_name = parseSteamFilenameTime(file_path.stem().wstring())) {
                    entry.captured_at = from_name;
                } else {
                    entry.captured_at = fileModifiedUnix(file_path);
                }

                const auto thumb_candidate = thumbs_dir / file_path.filename();
                if (file_io::isFile(thumb_candidate)) entry.thumbnail = thumb_candidate;

                out.push_back(std::move(entry));
            }
        }
    }
    return out;
}

std::vector<Entry> scanOwnFolder(const std::filesystem::path& folder, const std::vector<GameInfo>& games) {
    std::vector<Entry> out;
    if (folder.empty() || !file_io::isFolder(folder)) return out;

    const auto index = loadIndex(folder);
    const auto addFile = [&](const std::filesystem::path& file_path, const std::wstring& subfolder_name) {
        if (!isImageExtension(file_path.extension().wstring())) return;
        const auto rel = relativeIndexKey(folder, file_path);

        Entry entry;
        entry.source = Source::launchme;
        entry.path = file_path;
        entry.id = normalizePathKey(file_path);
        entry.file_size = fileSizeQuiet(file_path);

        if (const auto it = index.find(rel); it != index.end()) {
            const auto& rec = it->second;
            entry.game_key = rec.game_key;
            entry.app_id = rec.app_id;
            entry.game_name = rec.game_name;
            entry.captured_at = rec.captured_at;
            entry.width = rec.width;
            entry.height = rec.height;
            if (const auto* g = matchGameByKey(entry.game_key, games)) {
                entry.game_name = g->name;
                if (!entry.app_id) entry.app_id = g->app_id;
            }
        }
        if (entry.game_key.empty() && !subfolder_name.empty()) {
            if (const auto* g = matchGameByFolderName(subfolder_name, games)) {
                entry.game_key = g->key;
                entry.app_id = g->app_id;
                entry.game_name = g->name;
            }
        }
        if (entry.game_name.empty()) {
            entry.game_name = subfolder_name.empty() ? std::wstring(L"Launchme") : subfolder_name;
        }
        if (!entry.captured_at) entry.captured_at = fileModifiedUnix(file_path);

        out.push_back(std::move(entry));
    };

    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec)) {
            addFile(it->path(), {});
        } else if (it->is_directory(ec)) {
            const auto sub_name = it->path().filename().wstring();
            if (sub_name.starts_with(L".")) continue;
            std::error_code sec;
            for (std::filesystem::directory_iterator sub_it(it->path(), sec), send; !sec && sub_it != send; sub_it.increment(sec)) {
                if (sub_it->is_regular_file(sec)) addFile(sub_it->path(), sub_name);
            }
        }
    }
    return out;
}

std::vector<Entry> scanAll(const ScanOptions& options) {
    std::vector<Entry> all;
    auto own = scanOwnFolder(effectiveFolder(options.own_folder), options.games);
    all.insert(all.end(), std::make_move_iterator(own.begin()), std::make_move_iterator(own.end()));

    if (options.include_steam && !options.steam_root.empty()) {
        auto steam = scanSteam(options.steam_root, options.steam_account, options.games);
        all.insert(all.end(), std::make_move_iterator(steam.begin()), std::make_move_iterator(steam.end()));
    }

    // Deduplicate by normalized path (keep Launchme index entry if both point to the same folder).
    std::set<std::string> seen;
    std::erase_if(all, [&](const Entry& e) { return !seen.insert(e.id).second; });

    // Newest screenshots on top.
    std::sort(all.begin(), all.end(), [](const Entry& a, const Entry& b) {
        if (a.captured_at != b.captured_at) return a.captured_at > b.captured_at;
        return a.id > b.id;
    });
    return all;
}

std::vector<GameGroup> groupByGame(const std::vector<Entry>& entries, bool alphabetical) {
    std::vector<GameGroup> groups;
    std::unordered_map<std::string, size_t> lookup;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        std::string gkey = !e.game_key.empty() ? e.game_key
                                               : ("name:" + text_encoding::utf8Lenient(unicode_text::lower(e.game_name)));
        auto [it, inserted] = lookup.emplace(gkey, groups.size());
        if (inserted) {
            groups.push_back({gkey, e.game_name, e.captured_at, {i}});
        } else {
            auto& g = groups[it->second];
            g.indices.push_back(i);
            if (e.captured_at > g.latest_at) g.latest_at = e.captured_at;
        }
    }
    std::sort(groups.begin(), groups.end(), [&](const GameGroup& a, const GameGroup& b) {
        if (alphabetical) {
            const int cmp = unicode_text::compareIgnoreCase(a.name, b.name);
            if (cmp != 0) return cmp < 0;
            return a.latest_at > b.latest_at;
        }
        if (a.latest_at != b.latest_at) return a.latest_at > b.latest_at;
        return unicode_text::compareIgnoreCase(a.name, b.name) < 0;
    });
    return groups;
}

std::optional<Entry> saveCapturedBytes(const std::filesystem::path& folder, const GameInfo& game,
                                       std::span<const uint8_t> encoded, std::wstring_view extension,
                                       uint32_t width, uint32_t height, uint64_t now) {
    if (encoded.empty()) return std::nullopt;
    const auto root = effectiveFolder(folder);
    const std::wstring display_name = game.name.empty() ? std::wstring(L"Launchme") : game.name;
    const auto game_dir = root / safeFolderName(display_name);
    std::error_code ec;
    std::filesystem::create_directories(game_dir, ec);
    if (ec) return std::nullopt;

    const std::wstring ext = extension.starts_with(L".") ? std::wstring(extension) : (L"." + std::wstring(extension));
    const std::wstring base = formatFilenameTime(now);
    std::filesystem::path target = game_dir / (base + ext);
    for (int n = 1; n <= 999 && std::filesystem::exists(target, ec); ++n) {
        target = game_dir / (base + L"_" + std::to_wstring(n) + ext);
    }

    if (!atomic_file::writeDurable(target, encoded)) return std::nullopt;

    auto index = loadIndex(root);
    IndexRecord rec;
    rec.game_key = game.key;
    rec.app_id = game.app_id;
    rec.game_name = display_name;
    rec.captured_at = now;
    rec.width = width;
    rec.height = height;
    index[relativeIndexKey(root, target)] = rec;
    saveIndex(root, index);

    Entry entry;
    entry.id = normalizePathKey(target);
    entry.source = Source::launchme;
    entry.path = target;
    entry.game_key = game.key;
    entry.app_id = game.app_id;
    entry.game_name = display_name;
    entry.captured_at = now;
    entry.width = width;
    entry.height = height;
    entry.file_size = static_cast<uint64_t>(encoded.size());
    return entry;
}

bool removeEntry(const Entry& entry, const std::filesystem::path& own_folder, bool move_to_trash) {
    const bool ok = deleteFile(entry.path, move_to_trash);
    if (!ok) return false;
    if (!entry.thumbnail.empty()) deleteFile(entry.thumbnail, move_to_trash);

    if (entry.source == Source::launchme) {
        const auto root = effectiveFolder(own_folder);
        auto index = loadIndex(root);
        const auto rel = relativeIndexKey(root, entry.path);
        if (index.erase(rel)) saveIndex(root, index);
        // Clean up empty game subfolder cleanly.
        std::error_code ec;
        const auto parent = entry.path.parent_path();
        if (parent != root && std::filesystem::is_empty(parent, ec) && !ec) {
            std::filesystem::remove(parent, ec);
        }
    }
    return true;
}

std::wstring formatTimestamp(uint64_t unix_seconds) {
    std::tm tm{};
    if (!localTime(unix_seconds, tm)) return {};
    wchar_t buf[32]{};
    std::swprintf(buf, std::size(buf), L"%04d-%02d-%02d %02d:%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    return buf;
}

std::wstring formatDate(uint64_t unix_seconds) {
    std::tm tm{};
    if (!localTime(unix_seconds, tm)) return {};
    wchar_t buf[24]{};
    std::swprintf(buf, std::size(buf), L"%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return buf;
}

} // namespace screenshots
