#include "ludusavi.hpp"
#include "../platform/file_io.hpp"
#include "../net/http.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/helper_process.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#ifndef _WIN32
#include "xdg_paths.hpp"
#include <sys/stat.h>
#endif

#include <algorithm>

namespace ludusavi {
namespace {
#ifdef _WIN32
constexpr const wchar_t* program_name = L"ludusavi.exe";
constexpr std::string_view asset_suffix = "-win64.zip";
#else
constexpr const wchar_t* program_name = L"ludusavi";
#ifdef __APPLE__
constexpr std::string_view asset_suffix = "-mac.tar.gz";
#else
constexpr std::string_view asset_suffix = "-linux.tar.gz";
#endif
#endif

bool isFile(const std::filesystem::path& path) { return file_io::isFile(path); }

// PATH's ludusavi (Windows: also with its .exe).
std::filesystem::path onPath() {
    const auto search = system_info::environment(L"PATH", 32767);
    if (!search) return {};
#ifdef _WIN32
    constexpr wchar_t separator = L';';
#else
    constexpr wchar_t separator = L':';
#endif
    std::wstring_view rest(*search);
    while (!rest.empty()) {
        const auto end = std::min(rest.find(separator), rest.size());
        if (const auto folder = rest.substr(0, end); !folder.empty())
            if (const auto candidate = std::filesystem::path(folder) / program_name; candidate.is_absolute() && isFile(candidate)) return candidate;
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return {};
}
} // namespace

std::filesystem::path ownFolder(const std::filesystem::path& data) { return data / L"tools" / L"ludusavi"; }

std::filesystem::path find(const std::filesystem::path& data) {
    if (const auto own = ownFolder(data) / program_name; isFile(own)) return own;
    if (auto path = onPath(); !path.empty()) return path;
#ifndef _WIN32
    if (auto flatpak = xdg_paths::flatpakWrapper(L"com.github.mtkennerly.ludusavi"); !flatpak.empty()) return flatpak;
#endif
    return {};
}

std::optional<Release> parseLatest(std::string_view json) {
    const auto root = json::parse(json, 4 * 1024 * 1024);
    if (!root) return std::nullopt;
    Release release;
    if (const auto* tag = root->get("tag_name")) release.tag = tag->stringOr();
    const auto* assets = root->get("assets");
    if (!assets || assets->type != json::Value::Type::array) return std::nullopt;
    for (const auto& asset : assets->elements) {
        const auto name = asset.get("name") ? asset.get("name")->stringOr() : std::string{};
        const auto url = asset.get("browser_download_url") ? asset.get("browser_download_url")->stringOr() : std::string{};
        if (!name.ends_with(asset_suffix) || name.find("legacy") != std::string::npos || !url.starts_with("https://github.com/mtkennerly/ludusavi/")) continue;
        release.asset = name;
        release.url = text_encoding::wideLenient(url);
        return release;
    }
    return std::nullopt;
}

std::wstring install(const std::filesystem::path& data) {
    const auto latest = httpGet(L"https://api.github.com/repos/mtkennerly/ludusavi/releases/latest", L"", 2 * 1024 * 1024);
    if (latest.status != 200) return L"GitHub: " + std::to_wstring(latest.status);
    const auto release = parseLatest(std::string_view(reinterpret_cast<const char*>(latest.body.data()), latest.body.size()));
    if (!release) return L"No Ludusavi package for this system";
    const auto package = httpGet(release->url, L"", 128 * 1024 * 1024);
    if (package.status != 200 || package.body.size() < 1024) return L"Download failed: " + std::to_wstring(package.status);
    // Unpacked beside the tool's folder first: a failed or partial unpack never leaves a program
    // that find() would pick up (and that would hide the download button).
    const auto folder = ownFolder(data);
    auto staging = folder; staging += L".part";
    std::error_code ec;
    std::filesystem::remove_all(staging, ec);
    std::filesystem::create_directories(staging, ec);
    const auto archive = staging / text_encoding::wideLenient(release->asset);
    if (!atomic_file::write(archive, std::span<const uint8_t>(package.body))) return L"Cannot write " + archive.wstring();
    // tar unpacks both: Windows 10's bsdtar reads the zip, Linux's the tar.gz.
#ifdef _WIN32
    const auto system = system_info::environment(L"SystemRoot", 260).value_or(L"C:\\Windows");
    const std::filesystem::path tar = std::filesystem::path(system) / L"System32" / L"tar.exe";
#else
    const std::filesystem::path tar = xdg_paths::findProgram({L"tar"});
#endif
    const auto result = helper_process::run(tar, staging, {L"-xf", archive.wstring(), L"-C", staging.wstring()}, {}, [] { return false; });
    std::filesystem::remove(archive, ec);
    const auto program = staging / program_name;
    if (!result.ok || !isFile(program)) { std::filesystem::remove_all(staging, ec); return L"Cannot unpack " + text_encoding::wideLenient(release->asset); }
#ifndef _WIN32
    ::chmod(program.c_str(), 0755);
#endif
    std::filesystem::remove_all(folder, ec);
    std::filesystem::rename(staging, folder, ec);
    if (ec) { std::filesystem::remove_all(staging, ec); return L"Cannot replace " + folder.wstring(); }
    return {};
}

std::vector<std::wstring> findArguments(const Query& query) {
    std::vector<std::wstring> arguments{L"find", L"--api"};
    if (query.steam_id) arguments.insert(arguments.end(), {L"--steam-id", std::to_wstring(query.steam_id)});
    else if (!query.gog_id.empty()) arguments.insert(arguments.end(), {L"--gog-id", text_encoding::wideLenient(query.gog_id)});
    else arguments.insert(arguments.end(), {L"--normalized", L"--", query.title}); // "--": a title may start with "-".
    return arguments;
}

std::optional<std::wstring> parseFind(std::string_view json) {
    const auto root = json::parse(json, 4 * 1024 * 1024);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games || games->type != json::Value::Type::object || games->properties.empty()) return std::nullopt;
    // The best score (one result for an exact ID).
    const std::string* best = nullptr;
    double best_score = -1;
    for (const auto& [title, entry] : games->properties) {
        const auto* score = entry.get("score");
        const double value = score && score->type == json::Value::Type::number ? score->numeric : 1.0;
        if (value > best_score || (value == best_score && best && title < *best)) { best = &title; best_score = value; }
    }
    return best ? std::optional<std::wstring>(text_encoding::wideLenient(*best)) : std::nullopt;
}

std::vector<std::wstring> searchArguments(const std::wstring& text) {
    return {L"find", L"--api", L"--multiple", L"--fuzzy", L"--", text};
}

std::vector<std::wstring> parseFindAll(std::string_view json, size_t limit) {
    const auto root = json::parse(json, 8 * 1024 * 1024);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games || games->type != json::Value::Type::object) return {};
    std::vector<std::pair<double, std::string>> found;
    for (const auto& [title, entry] : games->properties) {
        const auto* score = entry.get("score");
        found.emplace_back(score && score->type == json::Value::Type::number ? score->numeric : 1.0, title);
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::vector<std::wstring> titles;
    for (const auto& [score, title] : found) {
        if (titles.size() >= limit) break;
        titles.push_back(text_encoding::wideLenient(title));
    }
    return titles;
}

std::vector<std::wstring> operationArguments(bool restore, const std::wstring& title, const std::filesystem::path& wine_prefix,
                                             int keep, const std::wstring& backup, const std::filesystem::path& folder) {
    std::vector<std::wstring> arguments{restore ? L"restore" : L"backup", L"--api", L"--force"};
    if (!folder.empty()) {
        arguments.insert(arguments.end(), {L"--path", folder.wstring()});
        if (!restore) { arguments.insert(arguments.end(), {L"--full-limit", L"1", L"--differential-limit", L"0"}); keep = 0; }
    }
    if (!restore && !wine_prefix.empty()) arguments.insert(arguments.end(), {L"--wine-prefix", wine_prefix.wstring()});
    if (!restore && keep > 0) arguments.insert(arguments.end(), {L"--full-limit", std::to_wstring(std::min(keep, 255))});
    if (restore && !backup.empty()) arguments.insert(arguments.end(), {L"--backup", backup});
    arguments.insert(arguments.end(), {L"--", title}); // A title is never read as an option.
    return arguments;
}

std::vector<std::wstring> previewArguments(const std::wstring& title, const std::filesystem::path& wine_prefix) {
    std::vector<std::wstring> arguments{L"backup", L"--preview", L"--api", L"--force"};
    if (!wine_prefix.empty()) arguments.insert(arguments.end(), {L"--wine-prefix", wine_prefix.wstring()});
    arguments.insert(arguments.end(), {L"--", title});
    return arguments;
}

Outcome parseOperation(std::string_view json) {
    Outcome result;
    const auto root = json::parse(json, 8 * 1024 * 1024);
    const auto* overall = root ? root->get("overall") : nullptr;
    if (!overall) return result;
    const auto number = [&](const char* name) {
        const auto* value = overall->get(name);
        return value && value->type == json::Value::Type::number && value->numeric >= 0 ? value->numeric : 0.0;
    };
    // Clamped before the cast: a value past the type's range would be undefined behaviour.
    result.games = static_cast<uint32_t>(std::min(number("processedGames"), 4294967295.0));
    result.bytes = static_cast<uint64_t>(std::min(number("processedBytes"), 1.8e19));
    if (const auto* games = root->get("games"); games && games->type == json::Value::Type::object)
        for (const auto& [title, game] : games->properties) {
            if (result.title.empty()) result.title = text_encoding::wideLenient(title);
            const auto* files = game.get("files");
            if (!files || files->type != json::Value::Type::object) continue;
            for (const auto& [path, file] : files->properties) {
                if (const auto* change = file.get("change"); change && change->stringOr() == "Removed") continue; // In the last backup, gone since.
                ++result.files;
                result.paths.push_back(text_encoding::wideLenient(path));
            }
        }
    std::sort(result.paths.begin(), result.paths.end());
    if (result.paths.size() > 50) result.paths.resize(50);
    result.ok = !root->get("errors");
    return result;
}

std::vector<std::wstring> backupsArguments(const std::wstring& title, const std::filesystem::path& folder) {
    std::vector<std::wstring> arguments{L"backups", L"--api"};
    if (!folder.empty()) arguments.insert(arguments.end(), {L"--path", folder.wstring()});
    if (!title.empty()) arguments.insert(arguments.end(), {L"--", title});
    return arguments;
}

uint64_t parseWhen(std::string_view iso) {
    // YYYY-MM-DDTHH:MM:SS[.fraction](Z|±HH:MM)
    if (iso.size() < 19 || iso[4] != '-' || iso[7] != '-' || (iso[10] != 'T' && iso[10] != ' ') || iso[13] != ':' || iso[16] != ':') return 0;
    const auto number = [&](size_t at, size_t length) {
        int value = 0;
        for (size_t i = at; i < at + length; ++i) { if (iso[i] < '0' || iso[i] > '9') return -1; value = value * 10 + (iso[i] - '0'); }
        return value;
    };
    const int year = number(0, 4), month = number(5, 2), day = number(8, 2), hour = number(11, 2), minute = number(14, 2), second = number(17, 2);
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || minute < 0 || second < 0) return 0;
    // Days from the civil date (Howard Hinnant's algorithm).
    const int y = year - (month <= 2);
    const int era = y / 400, yoe = y - era * 400;
    const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = static_cast<int64_t>(era) * 146097 + doe - 719468;
    int64_t seconds = days * 86400 + hour * 3600 + minute * 60 + second;
    size_t at = 19;
    if (at < iso.size() && iso[at] == '.') { ++at; while (at < iso.size() && iso[at] >= '0' && iso[at] <= '9') ++at; }
    if (at + 6 <= iso.size() && (iso[at] == '+' || iso[at] == '-') && iso[at + 3] == ':') {
        const int offset_hours = number(at + 1, 2), offset_minutes = number(at + 4, 2);
        if (offset_hours >= 0 && offset_minutes >= 0) {
            const int64_t offset = offset_hours * 3600 + offset_minutes * 60;
            seconds += iso[at] == '+' ? -offset : offset;
        }
    }
    return seconds > 0 ? static_cast<uint64_t>(seconds) : 0;
}

std::map<std::wstring, GameBackups> parseBackups(std::string_view json) {
    std::map<std::wstring, GameBackups> result;
    const auto root = json::parse(json, 32 * 1024 * 1024);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games || games->type != json::Value::Type::object) return result;
    for (const auto& [title, game] : games->properties) {
        GameBackups entry;
        if (const auto* folder = game.get("backupPath")) entry.folder = std::filesystem::path(text_encoding::wideLenient(folder->stringOr()));
        if (const auto* backups = game.get("backups"); backups && backups->type == json::Value::Type::array)
            for (const auto& item : backups->elements) {
                Backup backup;
                if (const auto* name = item.get("name")) backup.name = text_encoding::wideLenient(name->stringOr());
                if (const auto* when = item.get("when")) { const auto text = when->stringOr(); backup.when = text_encoding::wideLenient(text); backup.seconds = parseWhen(text); }
                if (const auto* comment = item.get("comment"); comment && comment->type == json::Value::Type::string) backup.comment = text_encoding::wideLenient(comment->stringOr());
                if (const auto* locked = item.get("locked"); locked && locked->type == json::Value::Type::boolean) backup.locked = locked->flag;
                if (!backup.name.empty()) entry.backups.push_back(std::move(backup));
            }
        std::sort(entry.backups.begin(), entry.backups.end(), [](const Backup& a, const Backup& b) { return a.seconds > b.seconds; });
        if (!entry.backups.empty()) result.emplace(text_encoding::wideLenient(title), std::move(entry));
    }
    return result;
}

std::filesystem::path configFile(const std::filesystem::path& program) {
    if (!program.empty() && isFile(program.parent_path() / L"ludusavi.portable")) return program.parent_path() / L"config.yaml";
#ifdef _WIN32
    if (const auto app_data = system_info::environment(L"APPDATA", 4095)) return std::filesystem::path(*app_data) / L"ludusavi" / L"config.yaml";
    return {};
#else
    constexpr const wchar_t* flatpak = L"com.github.mtkennerly.ludusavi";
    if (program.filename() == flatpak)
        if (const auto home = system_info::environment(L"HOME", 4095)) return std::filesystem::path(*home) / L".var/app" / flatpak / L"config/ludusavi/config.yaml";
    return xdg_paths::configHome() / L"ludusavi" / L"config.yaml";
#endif
}

std::filesystem::path backupFolder(const std::filesystem::path& program) {
    const auto text = file_io::readText(configFile(program), 4 * 1024 * 1024);
    // backup:\n  path: "C:/Users/…/ludusavi-backup"
    const auto section = text.find("\nbackup:");
    if (section == std::string::npos && !text.starts_with("backup:")) return {};
    size_t at = section == std::string::npos ? 0 : section + 1;
    for (at = text.find('\n', at); at != std::string::npos && at + 1 < text.size(); at = text.find('\n', at + 1)) {
        const auto end = text.find('\n', at + 1);
        std::string_view line(text.data() + at + 1, (end == std::string::npos ? text.size() : end) - at - 1);
        if (!line.empty() && line.front() != ' ' && line.front() != '\r') break; // The next top-level key.
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        if (!line.starts_with("path:")) continue;
        line.remove_prefix(5);
        while (!line.empty() && (line.front() == ' ' || line.front() == '"' || line.front() == '\'')) line.remove_prefix(1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '"' || line.back() == '\'')) line.remove_suffix(1);
        return std::filesystem::path(text_encoding::wideLenient(std::string(line))).lexically_normal();
    }
    return {};
}

namespace {
// The lines of the config with where each starts; YAML as Ludusavi writes it (block style, two spaces).
struct Line { size_t begin = 0, end = 0, indent = 0; std::string_view text; }; // `text` without the indent and the line's end.
std::vector<Line> linesOf(std::string_view config) {
    std::vector<Line> lines;
    for (size_t at = 0; at < config.size();) {
        const auto end = std::min(config.find('\n', at), config.size());
        auto text = config.substr(at, end - at);
        if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
        Line line{at, std::min(end + 1, config.size())};
        while (line.indent < text.size() && text[line.indent] == ' ') ++line.indent;
        line.text = text.substr(line.indent);
        lines.push_back(line);
        at = end + 1;
    }
    return lines;
}

// A scalar as YAML's three styles write one on a line.
std::wstring scalar(std::string_view text) {
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        const auto value = json::parse(text); // Its escapes are JSON's, as far as Ludusavi uses them.
        return value ? text_encoding::wideLenient(value->stringOr()) : std::wstring{};
    }
    std::string plain(text);
    if (text.size() >= 2 && text.front() == '\'' && text.back() == '\'') {
        plain.clear();
        for (size_t i = 1; i + 1 < text.size(); ++i) { plain += text[i]; if (text[i] == '\'' && text[i + 1] == '\'') ++i; }
    }
    return text_encoding::wideLenient(plain);
}

std::string quote(const std::wstring& value) {
    std::string text = "\"";
    for (const char c : text_encoding::utf8Lenient(value)) {
        if (c == '"' || c == '\\') text += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) text += c;
    }
    return text + '"';
}

// customGames: its line and the items after it (the first line of each, "- name: …"), and the first line past them.
struct Custom { size_t header = 0, end = 0; std::vector<size_t> items; };
std::optional<Custom> customGames(const std::vector<Line>& lines) {
    Custom found;
    while (found.header < lines.size() && !(lines[found.header].indent == 0 && lines[found.header].text.starts_with("customGames:"))) ++found.header;
    if (found.header == lines.size()) return {};
    size_t at = found.header + 1;
    std::optional<size_t> indent;
    for (; at < lines.size(); ++at) {
        const auto& line = lines[at];
        if (line.text.empty()) continue;
        const bool item = line.text.starts_with("- ") && (!indent || line.indent == *indent);
        if (line.indent == 0 && !item) break; // The next key ("- " may stand at the margin).
        if (item) { indent = line.indent; found.items.push_back(at); }
    }
    found.end = at;
    return found;
}

// A key's value within an item: its line, "name:" being on the item's own.
std::optional<size_t> keyOf(const std::vector<Line>& lines, size_t item, size_t end, std::string_view key) {
    const auto indent = lines[item].indent + 2;
    if (lines[item].text.substr(2).starts_with(key)) return item;
    for (size_t i = item + 1; i < end; ++i) if (lines[i].indent == indent && lines[i].text.starts_with(key)) return i;
    return {};
}
std::wstring nameOf(const std::vector<Line>& lines, size_t item, size_t end) {
    const auto at = keyOf(lines, item, end, "name:");
    if (!at) return {};
    const auto text = *at == item ? lines[item].text.substr(2) : lines[*at].text;
    return scalar(text.substr(5));
}
}

std::vector<std::wstring> customTitles(std::string_view config) {
    std::vector<std::wstring> titles;
    const auto lines = linesOf(config);
    if (const auto custom = customGames(lines))
        for (size_t i = 0; i < custom->items.size(); ++i)
            if (auto name = nameOf(lines, custom->items[i], i + 1 < custom->items.size() ? custom->items[i + 1] : custom->end); !name.empty())
                titles.push_back(std::move(name));
    return titles;
}

std::optional<std::string> withCustomGame(std::string_view config, const std::wstring& title, const std::vector<std::filesystem::path>& files) {
    if (title.empty()) return {};
    const auto lines = linesOf(config);
    const auto custom = customGames(lines);
    const auto listed = [&](size_t indent) { // "files:" and its paths; forward slashes, as Ludusavi's own globs need.
        std::string text = std::string(indent, ' ') + (files.empty() ? "files: []\n" : "files:\n");
        for (const auto& file : files) text += std::string(indent + 2, ' ') + "- " + quote(file.generic_wstring()) + '\n';
        return text;
    };
    const auto entry = [&](size_t indent) { return std::string(indent, ' ') + "- name: " + quote(title) + "\n" + std::string(indent + 2, ' ') + "integration: override\n" + listed(indent + 2); };
    std::string result(config);
    if (!result.empty() && result.back() != '\n') return withCustomGame(result + '\n', title, files);
    if (!custom) return files.empty() ? result : result + "customGames:\n" + entry(2);
    if (custom->items.empty()) {
        const auto value = lines[custom->header].text.substr(12);
        const auto first = value.find_first_not_of(' ');
        if (first != std::string_view::npos && value.substr(first) != "[]" && value.substr(first) != "~" && value.substr(first) != "null") return {}; // Flow style.
        if (files.empty()) return result;
        return result.replace(lines[custom->header].begin, lines[custom->header].end - lines[custom->header].begin, "customGames:\n" + entry(2));
    }
    for (size_t i = 0; i < custom->items.size(); ++i) {
        const size_t item = custom->items[i], end = i + 1 < custom->items.size() ? custom->items[i + 1] : custom->end;
        if (nameOf(lines, item, end) != title) continue;
        if (files.empty()) {
            result.erase(lines[item].begin, lines[end - 1].end - lines[item].begin);
            if (custom->items.size() == 1) result.replace(lines[custom->header].begin, lines[custom->header].end - lines[custom->header].begin, "customGames: []\n");
            return result;
        }
        const auto key = keyOf(lines, item, end, "files:");
        if (!key) { result.insert(lines[item].end, listed(lines[item].indent + 2)); return result; }
        if (*key == item) return {};
        size_t last = *key + 1; // Its paths: deeper lines, or "- " at the key's own indent.
        while (last < end && (lines[last].text.empty() || lines[last].indent > lines[*key].indent ||
                              (lines[last].indent == lines[*key].indent && lines[last].text.starts_with("- ")))) ++last;
        return result.replace(lines[*key].begin, lines[last - 1].end - lines[*key].begin, listed(lines[*key].indent));
    }
    if (files.empty()) return result;
    const auto indent = lines[custom->items.front()].indent;
    return result.insert(lines[custom->items.front()].begin, entry(indent));
}
}
