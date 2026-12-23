#include "foreign_games.hpp"
#include "../platform/command_line.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../net/json.hpp"
#ifndef _WIN32
#include "xdg_paths.hpp"
#include "heroic.hpp"
#include "lutris.hpp"
#else
#include <Windows.h>
#endif

#include <algorithm>
#include <cstdlib>

namespace foreign_games {
namespace {
constexpr size_t max_file = 16 * 1024 * 1024, max_found = 2000, max_name = 200;

std::string field(const json::Value& object, std::string_view key) {
    const auto* value = object.get(key);
    return value && value->type == json::Value::Type::string ? value->text : std::string{};
}
// A YAML scalar without its quotes and trailing spaces.
std::string scalar(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
    if (text == "null" || text == "~") return {};
    if (text.size() < 2 || text.front() != text.back() || (text.front() != '"' && text.front() != '\'')) return std::string(text);
    const char quote = text.front();
    text = text.substr(1, text.size() - 2);
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (quote == '\'' && text[i] == '\'' && i + 1 < text.size() && text[i + 1] == '\'') ++i;
        else if (quote == '"' && text[i] == '\\' && i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\')) ++i;
        out += text[i];
    }
    return out;
}
}

std::vector<Found> parseHeroic(std::string_view text, std::string_view host, const std::filesystem::path& heroic) {
    std::vector<Found> result;
    const auto root = json::parse(text);
    const auto* games = root ? root->get("games") : nullptr;
    if (!games || games->type != json::Value::Type::array) return result;
    for (const auto& entry : games->elements) {
        if (result.size() >= max_found) break;
        const auto id = field(entry, "app_name");
        auto name = text_encoding::wideLenient(field(entry, "title")).substr(0, max_name);
        const auto* install = entry.get("install");
        const auto* installed = entry.get("is_installed");
        if (id.empty() || name.empty() || !install || (installed && installed->type == json::Value::Type::boolean && !installed->flag)) continue;
        const auto file = field(*install, "executable");
        auto platform = field(*install, "platform");
        std::transform(platform.begin(), platform.end(), platform.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        const bool page = !field(entry, "browserUrl").empty();
        if (platform == "browser" || page) continue; // A web page in Heroic's own window is no game of ours.
        if (platform == "osx") platform = "mac";
        if (platform == host && !file.empty()) {
            result.push_back({"Heroic", std::move(name), std::filesystem::path(text_encoding::wideLenient(file)), {}, {}});
            continue;
        }
        if (heroic.empty() || id.find_first_of(" \"&?#%\\") != id.npos) continue;
        result.push_back({"Heroic", std::move(name), heroic, L"--no-gui " + command_line::quoteArgument(std::wstring_view(L"heroic://launch?appName=" + text_encoding::wideLenient(id) + L"&runner=sideload")), {}});
    }
    return result;
}

std::vector<Found> parseBottles(std::string_view yaml, const std::filesystem::path& runner, const std::wstring& before) {
    std::vector<Found> result;
    if (runner.empty()) return result;
    std::string name, bottle, source;
    const auto finish = [&] {
        if (!name.empty() && !bottle.empty() && (source.empty() || source == "bottle") && result.size() < max_found) {
            const auto title = text_encoding::wideLenient(name);
            result.push_back({"Bottles", title.substr(0, max_name), runner,
                              before + L"run -b " + command_line::quoteArgument(std::wstring_view(text_encoding::wideLenient(bottle))) + L" -p " + command_line::quoteArgument(std::wstring_view(title)), {}});
        }
        name.clear(); bottle.clear(); source.clear();
    };
    size_t own = 0; // The indent of the entry's fields.
    bool in_bottle = false;
    while (!yaml.empty()) {
        const auto end = yaml.find('\n');
        const auto line = yaml.substr(0, end);
        yaml.remove_prefix(end == yaml.npos ? yaml.size() : end + 1);
        const auto indent = line.find_first_not_of(' ');
        if (indent == line.npos || line[indent] == '#' || line[indent] == '\r') continue;
        if (!indent) { finish(); own = 0; in_bottle = false; continue; }
        if (!own) own = indent;
        const auto colon = line.find(':', indent);
        if (colon == line.npos) continue;
        const auto key = scalar(line.substr(indent, colon - indent));
        auto value = scalar(line.substr(colon + 1));
        if (indent > own) { if (in_bottle && key == "name") bottle = std::move(value); continue; }
        in_bottle = key == "bottle";
        if (key == "name") name = std::move(value);
        else if (key == "source") source = std::move(value);
        else if (in_bottle && !value.empty() && value.front() != '{') bottle = std::move(value);
    }
    finish();
    return result;
}

std::vector<Found> crossover(const std::filesystem::path& folder) {
    namespace fs = std::filesystem;
    std::vector<Found> result;
    std::error_code ec;
    int seen = 0;
    for (fs::recursive_directory_iterator item(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && item != end && ++seen <= 5000; item.increment(ec)) {
        std::error_code one;
        if (!item->is_directory(one)) continue;
        if (item->path().extension() != ".app") { if (item.depth() >= 3) item.disable_recursion_pending(); continue; }
        item.disable_recursion_pending();
        auto name = item->path().stem().wstring();
        auto lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + 32) : c; });
        if (lower.find(L"uninstall") != lower.npos || lower.find(L"readme") != lower.npos || result.size() >= max_found) continue;
        result.push_back({"CrossOver", name.substr(0, max_name), item->path(), {}, {}});
    }
    return result;
}

std::vector<Found> scan() {
    std::vector<Found> result;
    const auto take = [&](std::vector<Found> found) { std::move(found.begin(), found.end(), std::back_inserter(result)); };
    const auto text = [](const std::filesystem::path& file) { return file_io::readText(file, max_file); };
#ifdef _WIN32
    wchar_t roaming[MAX_PATH * 4]{};
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", roaming, static_cast<DWORD>(std::size(roaming)));
    if (length && length < std::size(roaming)) {
        const auto heroic = std::filesystem::path(roaming) / L"heroic";
        for (const auto& file : {heroic / L"sideload_apps" / L"library.json", heroic / L"store" / L"sideload_apps" / L"library.json"})
            if (auto found = parseHeroic(text(file), "windows", {}); !found.empty()) { take(std::move(found)); break; }
    }
#else
#ifdef __APPLE__
    constexpr std::string_view host = "mac";
#else
    constexpr std::string_view host = "linux";
#endif
    const auto program = heroic::executable();
    for (const auto& heroic : heroic::configFolders())
        for (const auto& file : {heroic / "sideload_apps" / "library.json", heroic / "store" / "sideload_apps" / "library.json"})
            if (auto found = parseHeroic(text(file), host, program); !found.empty()) { take(std::move(found)); break; }
#ifdef __APPLE__
    if (const char* home = std::getenv("HOME"); home && *home) take(crossover(std::filesystem::path(home) / "Applications" / "CrossOver"));
#else
    if (const auto lutris = lutris::executable(); !lutris.empty())
        for (const auto& database : lutris::databases()) {
            const auto rows = lutris::readDatabase(database);
            if (!rows) continue;
            for (const auto& row : *rows) {
                if (!row.installed || row.name.empty() || row.runner.empty() || row.runner == "steam" || row.service == "steam" || lutris::storeOf(row.service) || lutris::battlenetClient(row)) continue;
                result.push_back({"Lutris", text_encoding::wideLenient(row.name).substr(0, max_name), lutris, L"lutris:rungameid/" + std::to_wstring(row.id), {}});
            }
        }
    if (const auto home = xdg_paths::flatpakHome(L"com.usebottles.bottles"); !home.empty())
        if (const auto flatpak = xdg_paths::findProgram({L"flatpak"}); !flatpak.empty())
            take(parseBottles(text(home / "data" / "bottles" / "library.yml"), flatpak, L"run --command=bottles-cli com.usebottles.bottles "));
    take(parseBottles(text(xdg_paths::dataHome() / "bottles" / "library.yml"), xdg_paths::findProgram({L"bottles-cli"}), {}));
#endif
#endif
    std::stable_sort(result.begin(), result.end(), [](const Found& a, const Found& b) { return a.launcher != b.launcher ? a.launcher < b.launcher : a.name < b.name; });
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}
}
