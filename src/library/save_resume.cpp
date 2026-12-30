#include "save_resume.hpp"
#include "save_resume_decoders.hpp"

#include "../i18n/i18n.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwctype>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_map>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace save_resume {
namespace {

constexpr size_t max_catalog_bytes = 8u * 1024u * 1024u;

struct GameSpec {
    SupportedGame info;
    decoders::DecodeOptions decode_options;
    std::vector<std::string> paths_win;
    std::vector<std::string> paths_linux;
    std::vector<std::string> paths_mac;
    std::vector<std::string> globs;
    std::vector<std::string> excludes;
    int max_depth = 2;
    json::Value raw_def; // Keeps title/detail/stats/facts/maps/prefix_maps rules intact.
};

struct CatalogStore {
    std::vector<SupportedGame> public_list;
    std::vector<GameSpec> specs;
    std::unordered_map<std::string, size_t> by_id;
    std::unordered_map<uint32_t, size_t> by_app_id;
};

std::mutex g_catalog_mutex;
std::shared_ptr<const CatalogStore> g_catalog;
// Retired catalogs stay alive so previously handed-out pointers/spans never dangle across reloads.
std::vector<std::shared_ptr<const CatalogStore>> g_retired_catalogs;
std::filesystem::path g_user_override_dir;

// ---- Text & formatting helpers -----------------------------------------------------------------

std::wstring trUtf8(std::string_view utf8) {
    if (utf8.empty()) return {};
    const std::wstring key = text_encoding::wideLenient(utf8);
    return std::wstring(tr(key.c_str()));
}

std::wstring normalizeTitleKey(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        if (std::iswalnum(ch)) out.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    return out;
}

std::wstring formatHoursMinutes(double seconds) {
    if (!std::isfinite(seconds) || seconds < 60.0) return {};
    const auto total_minutes = static_cast<uint64_t>(seconds / 60.0);
    const auto hours = total_minutes / 60;
    const auto mins = total_minutes % 60;
    if (hours == 0) return std::to_wstring(mins) + L"m";
    return std::to_wstring(hours) + L"h " + (mins < 10 ? L"0" : L"") + std::to_wstring(mins) + L"m";
}

std::wstring formatHmsDuration(std::string_view hms) {
    // Parses "HH:MM:SS" or "HH:MM:SS.fffffff" (e.g. Rogue Trader GameTotalTime).
    int h = 0, m = 0, s = 0;
    char c1 = 0, c2 = 0;
    std::istringstream iss{std::string(hms)};
    if (!(iss >> h >> c1 >> m >> c2 >> s) || c1 != ':' || c2 != ':') return {};
    return formatHoursMinutes(static_cast<double>(h) * 3600.0 + static_cast<double>(m) * 60.0 + static_cast<double>(s));
}

std::wstring formatGrouped(int64_t value) {
    const std::wstring raw = std::to_wstring(value < 0 ? -value : value);
    std::wstring out;
    if (value < 0) out += L'-';
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && (raw.size() - i) % 3 == 0) out += L' ';
        out += raw[i];
    }
    return out;
}

std::wstring humanizeToken(std::string_view raw) {
    std::string clean;
    clean.reserve(raw.size() + 8);
    bool upper_next = true;
    char prev = 0;
    for (unsigned char c : raw) {
        if (c == '_' || c == '-' || c == '.' || c == '/') {
            if (!clean.empty() && clean.back() != ' ') clean.push_back(' ');
            upper_next = true;
            prev = ' ';
            continue;
        }
        if (c >= 32 && c < 127) {
            const bool is_upper = (c >= 'A' && c <= 'Z');
            const bool is_lower = (c >= 'a' && c <= 'z');
            const bool is_digit = (c >= '0' && c <= '9');
            const bool prev_lower = (prev >= 'a' && prev <= 'z');
            const bool prev_digit = (prev >= '0' && prev <= '9');
            if ((is_upper && prev_lower) || (is_digit && prev_lower) || (is_upper && prev_digit)) {
                if (!clean.empty() && clean.back() != ' ') clean.push_back(' ');
                upper_next = true;
            }
            if (upper_next && is_lower) clean.push_back(static_cast<char>(c - 32));
            else if (!upper_next && is_upper && !prev_lower) clean.push_back(static_cast<char>(c + 32));
            else clean.push_back(static_cast<char>(c));
            upper_next = (c == ' ');
            prev = static_cast<char>(c);
        }
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    return text_encoding::wideLenient(clean);
}

std::string valueToString(const json::Value* v) {
    if (!v) return {};
    switch (v->type) {
    case json::Value::Type::string: return v->text;
    case json::Value::Type::boolean: return v->flag ? "true" : "false";
    case json::Value::Type::number: {
        if (!std::isfinite(v->numeric)) return {};
        if (std::floor(v->numeric) == v->numeric && std::abs(v->numeric) < 9e15) {
            return std::to_string(static_cast<int64_t>(v->numeric));
        }
        std::ostringstream oss;
        oss << v->numeric;
        return oss.str();
    }
    default: return {};
    }
}

std::optional<double> valueToNumber(const json::Value* v) {
    if (!v) return std::nullopt;
    if (v->type == json::Value::Type::number && std::isfinite(v->numeric)) return v->numeric;
    if (v->type == json::Value::Type::string && !v->text.empty()) {
        try {
            size_t idx = 0;
            const double d = std::stod(v->text, &idx);
            if (idx > 0 && std::isfinite(d)) return d;
        } catch (...) {}
    }
    return std::nullopt;
}

bool valueIsTruthy(const json::Value* v) {
    if (!v) return false;
    switch (v->type) {
    case json::Value::Type::boolean: return v->flag;
    case json::Value::Type::number: return v->numeric != 0.0;
    case json::Value::Type::string: return !v->text.empty() && v->text != "false" && v->text != "0";
    case json::Value::Type::array: return !v->elements.empty();
    case json::Value::Type::object: return !v->properties.empty();
    default: return false;
    }
}

// Resolves a dot-separated path (with optional [index] array subscript) inside `root`.
const json::Value* resolvePath(const json::Value& root, std::string_view path) {
    if (path.empty()) return &root;
    const json::Value* cur = &root;
    size_t pos = 0;
    while (pos < path.size() && cur) {
        const size_t dot = path.find('.', pos);
        const std::string_view part = dot == std::string_view::npos ? path.substr(pos) : path.substr(pos, dot - pos);
        pos = dot == std::string_view::npos ? path.size() : dot + 1;
        if (part.empty()) continue;

        const size_t lb = part.find('[');
        const std::string_view key = lb == std::string_view::npos ? part : part.substr(0, lb);
        if (!key.empty()) {
            if (cur->type != json::Value::Type::object) return nullptr;
            cur = cur->get(key);
            if (!cur) return nullptr;
        }
        if (lb != std::string_view::npos) {
            const size_t rb = part.find(']', lb + 1);
            if (rb == std::string_view::npos || cur->type != json::Value::Type::array) return nullptr;
            const auto idx_str = part.substr(lb + 1, rb - lb - 1);
            int idx = 0;
            try { idx = std::stoi(std::string(idx_str)); } catch (...) { return nullptr; }
            if (idx < 0 || static_cast<size_t>(idx) >= cur->elements.size()) return nullptr;
            cur = &cur->elements[static_cast<size_t>(idx)];
        }
    }
    return cur;
}

bool matchConditions(const json::Value& item, std::string_view conds) {
    size_t pos = 0;
    while (pos < conds.size()) {
        const size_t amp = conds.find('&', pos);
        const std::string_view cond = amp == std::string_view::npos ? conds.substr(pos) : conds.substr(pos, amp - pos);
        pos = amp == std::string_view::npos ? conds.size() : amp + 1;
        const size_t eq = cond.find('=');
        if (eq == std::string_view::npos) return false;
        const std::string_view lhs = cond.substr(0, eq);
        const std::string_view rhs = cond.substr(eq + 1);
        const auto* v = resolvePath(item, lhs);
        if (rhs == "false") {
            if (v && valueIsTruthy(v)) return false;
        } else if (rhs == "true") {
            if (!v || !valueIsTruthy(v)) return false;
        } else if (valueToString(v) != rhs) {
            return false;
        }
    }
    return true;
}

std::vector<std::string_view> splitBy(std::string_view s, char delim) {
    std::vector<std::string_view> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        const size_t next = s.find(delim, pos);
        if (next == std::string_view::npos) { out.push_back(s.substr(pos)); break; }
        out.push_back(s.substr(pos, next - pos));
        pos = next + 1;
    }
    return out;
}

// ---- OS paths & catalog discovery --------------------------------------------------------------

std::filesystem::path executableDir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(buf).parent_path();
    return {};
#elif defined(__APPLE__)
    char buf[4096]{};
    uint32_t sz = sizeof(buf);
    if (_NSGetExecutablePath(buf, &sz) == 0) return std::filesystem::path(buf).parent_path();
    return {};
#else
    char buf[4096]{};
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) { buf[n] = '\0'; return std::filesystem::path(buf).parent_path(); }
    return {};
#endif
}

std::filesystem::path homeDir() {
#ifdef _WIN32
    wchar_t* home = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&home, &len, L"USERPROFILE") == 0 && home) {
        std::filesystem::path result(home);
        std::free(home);
        return result;
    }
    return {};
#else
    if (const char* home = std::getenv("HOME"); home && *home) return std::filesystem::path(home);
    return {};
#endif
}

std::vector<std::filesystem::path> steamUserdataRoots() {
    std::vector<std::filesystem::path> roots;
#ifdef _WIN32
    for (const auto& candidate : {
             std::filesystem::path(L"C:/Program Files (x86)/Steam/userdata"),
             std::filesystem::path(L"C:/Program Files/Steam/userdata")}) {
        if (decoders::isSafeDirectory(candidate)) roots.push_back(candidate);
    }
#else
    const auto home = homeDir();
    if (!home.empty()) {
        for (const auto& candidate : {
                 home / ".local/share/Steam/userdata",
                 home / ".steam/steam/userdata",
                 home / ".var/app/com.valvesoftware.Steam/.local/share/Steam/userdata"}) {
            if (decoders::isSafeDirectory(candidate)) roots.push_back(candidate);
        }
    }
#endif
    return roots;
}

std::vector<std::filesystem::path> expandPathTemplate(std::string_view tmpl, const std::vector<uint32_t>& app_ids) {
    std::vector<std::filesystem::path> out;
    const auto home = homeDir();
    if (home.empty()) return out;

    auto pushIfDir = [&](const std::filesystem::path& p) {
        if (decoders::isSafeDirectory(p)) out.push_back(p);
    };

    if (tmpl.starts_with("{steam_remote}")) {
        const std::string_view rest = tmpl.substr(14);
        const std::string rel = rest.starts_with("/") ? std::string(rest.substr(1)) : std::string(rest);
        for (const auto& ud : steamUserdataRoots()) {
            std::error_code ec;
            for (const auto& acct : std::filesystem::directory_iterator(ud, ec)) {
                if (!decoders::isSafeDirectory(acct.path())) continue;
                for (uint32_t app_id : app_ids) {
                    if (!app_id) continue;
                    auto p = acct.path() / std::to_string(app_id) / "remote";
                    if (!rel.empty()) p /= std::filesystem::path(text_encoding::wideLenient(rel));
                    pushIfDir(p);
                }
            }
        }
        return out;
    }

    if (tmpl.starts_with("{proton}")) {
#if !defined(_WIN32) && !defined(__APPLE__)
        const std::string_view rest = tmpl.substr(8);
        const std::string rel = rest.starts_with("/") ? std::string(rest.substr(1)) : std::string(rest);
        for (const auto& steam : {home / ".local/share/Steam", home / ".steam/steam",
                                  home / ".var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
            for (uint32_t app_id : app_ids) {
                if (!app_id) continue;
                auto p = steam / "steamapps/compatdata" / std::to_string(app_id) / "pfx/drive_c/users/steamuser";
                if (!rel.empty()) p /= rel;
                pushIfDir(p);
            }
        }
#else
        (void)app_ids;
#endif
        return out;
    }

    struct Token { std::string_view name; std::filesystem::path base; };
    const Token tokens[] = {
        {"{local_low}", home / L"AppData" / L"LocalLow"},
        {"{local}", home / L"AppData" / L"Local"},
        {"{roaming}", home / L"AppData" / L"Roaming"},
        {"{saved_games}", home / L"Saved Games"},
        {"{my_games}", home / L"Documents" / L"My Games"},
        {"{documents}", home / L"Documents"},
        {"{home}", home},
    };
    for (const auto& tok : tokens) {
        if (tmpl.starts_with(tok.name)) {
            std::string_view rest = tmpl.substr(tok.name.size());
            if (rest.starts_with("/")) rest.remove_prefix(1);
            std::filesystem::path p = tok.base;
            if (!rest.empty()) p /= std::filesystem::path(text_encoding::wideLenient(rest));
            pushIfDir(p);
            return out;
        }
    }
    pushIfDir(std::filesystem::path(text_encoding::wideLenient(tmpl)));
    return out;
}

std::vector<std::filesystem::path> defaultRootsFor(const GameSpec& spec) {
    std::vector<std::filesystem::path> roots;
#ifdef _WIN32
    const auto& list = spec.paths_win;
#elif defined(__APPLE__)
    const auto& list = spec.paths_mac;
#else
    const auto& list = spec.paths_linux;
#endif
    for (const auto& tmpl : list) {
        auto expanded = expandPathTemplate(tmpl, spec.info.steam_app_ids);
        for (auto& p : expanded) {
            if (std::find(roots.begin(), roots.end(), p) == roots.end()) roots.push_back(std::move(p));
        }
    }
    return roots;
}

// ---- Catalog JSON parsing ----------------------------------------------------------------------

std::optional<GameSpec> parseGameSpec(const json::Value& obj) {
    if (obj.type != json::Value::Type::object) return std::nullopt;
    const auto* id_v = obj.get("id");
    const auto* name_v = obj.get("name");
    const auto* fmt_v = obj.get("format");
    if (!id_v || id_v->type != json::Value::Type::string || id_v->text.empty()) return std::nullopt;
    if (!name_v || name_v->type != json::Value::Type::string || name_v->text.empty()) return std::nullopt;
    if (!fmt_v || fmt_v->type != json::Value::Type::string || fmt_v->text.empty()) return std::nullopt;

    GameSpec spec;
    spec.info.id = id_v->text;
    spec.info.name = text_encoding::wideLenient(name_v->text);
    spec.info.format = fmt_v->text;
    spec.raw_def = obj;

    if (const auto* ids = obj.get("steam_app_ids"); ids && ids->type == json::Value::Type::array) {
        for (const auto& el : ids->elements) {
            if (el.type == json::Value::Type::number && el.numeric > 0) {
                spec.info.steam_app_ids.push_back(static_cast<uint32_t>(el.numeric));
            }
        }
    } else if (const auto* single = obj.get("steam_app_id"); single && single->type == json::Value::Type::number && single->numeric > 0) {
        spec.info.steam_app_ids.push_back(static_cast<uint32_t>(single->numeric));
    }

    if (const auto* aliases = obj.get("aliases"); aliases && aliases->type == json::Value::Type::array) {
        for (const auto& el : aliases->elements) {
            if (el.type == json::Value::Type::string && !el.text.empty()) {
                spec.info.aliases.push_back(text_encoding::wideLenient(el.text));
            }
        }
    }

    auto readStrArr = [](const json::Value* parent, std::string_view key, std::vector<std::string>& dst) {
        if (!parent || parent->type != json::Value::Type::object) return;
        const auto* v = parent->get(key);
        if (!v) return;
        if (v->type == json::Value::Type::string && !v->text.empty()) {
            dst.push_back(v->text);
        } else if (v->type == json::Value::Type::array) {
            for (const auto& el : v->elements) {
                if (el.type == json::Value::Type::string && !el.text.empty()) dst.push_back(el.text);
            }
        }
    };

    if (const auto* paths = obj.get("paths"); paths && paths->type == json::Value::Type::object) {
        readStrArr(paths, "win", spec.paths_win);
        readStrArr(paths, "linux", spec.paths_linux);
        readStrArr(paths, "mac", spec.paths_mac);
    }
    readStrArr(&obj, "glob", spec.globs);
    readStrArr(&obj, "globs", spec.globs);
    if (spec.globs.empty()) spec.globs.push_back("*");
    readStrArr(&obj, "exclude", spec.excludes);
    if (const auto* md = obj.get("max_depth"); md && md->type == json::Value::Type::number) {
        spec.max_depth = std::clamp(static_cast<int>(md->numeric), 0, 5);
    }
    if (const auto* ze = obj.get("zip_entries"); ze && ze->type == json::Value::Type::object) {
        for (const auto& [k, v] : ze->properties) {
            if (v.type == json::Value::Type::string && !v.text.empty()) spec.decode_options.zip_entries[k] = v.text;
        }
    }
    if (const auto* xr = obj.get("xml_root_tag"); xr && xr->type == json::Value::Type::string) {
        spec.decode_options.xml_root_tag = xr->text;
    }
    return spec;
}

void mergeSpec(std::vector<GameSpec>& specs, GameSpec incoming) {
    for (auto& existing : specs) {
        if (existing.info.id == incoming.info.id) {
            existing = std::move(incoming);
            return;
        }
    }
    specs.push_back(std::move(incoming));
}

void loadGameJsonFile(const std::filesystem::path& file, std::vector<GameSpec>& specs) {
    const auto bytes = file_io::readBytes(file, max_catalog_bytes);
    if (bytes.empty()) return;
    const auto doc = json::parse(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), max_catalog_bytes);
    if (!doc || doc->type != json::Value::Type::object) return;
    if (const auto* games = doc->get("games"); games && games->type == json::Value::Type::array) {
        for (const auto& item : games->elements) {
            if (auto spec = parseGameSpec(item)) mergeSpec(specs, std::move(*spec));
        }
    } else if (auto spec = parseGameSpec(*doc)) {
        mergeSpec(specs, std::move(*spec));
    }
}

void loadGameJsonDir(const std::filesystem::path& dir, std::vector<GameSpec>& specs) {
    if (!decoders::isSafeDirectory(dir)) return;
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& it : std::filesystem::directory_iterator(dir, ec)) {
        if (ascii_text::lower(it.path().extension().string()) == ".json" &&
            decoders::isRegularSafeFile(it.path(), max_catalog_bytes)) {
            files.push_back(it.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) loadGameJsonFile(f, specs);
}

std::filesystem::path discoverBundledCatalog() {
    const auto exe_dir = executableDir();
    if (!exe_dir.empty()) {
        const auto bundled = exe_dir / "assets" / "save_resume" / "catalog.json";
        if (decoders::isRegularSafeFile(bundled, max_catalog_bytes)) return bundled;
        const auto sibling = exe_dir / "res" / "save_resume" / "games";
        if (decoders::isSafeDirectory(sibling)) return sibling;
    }
#ifdef LAUNCHME_SAVE_RESUME_SOURCE_DIR
    {
        const std::filesystem::path src_dir(LAUNCHME_SAVE_RESUME_SOURCE_DIR);
        if (decoders::isSafeDirectory(src_dir)) return src_dir;
    }
#endif
    const auto cwd_games = std::filesystem::current_path() / "res" / "save_resume" / "games";
    if (decoders::isSafeDirectory(cwd_games)) return cwd_games;
    return {};
}

std::shared_ptr<const CatalogStore> buildCatalog(const std::filesystem::path& bundled_path,
                                                 const std::filesystem::path& user_override_dir) {
    std::vector<GameSpec> specs;
    const auto base = bundled_path.empty() ? discoverBundledCatalog() : bundled_path;
    if (!base.empty()) {
        if (decoders::isSafeDirectory(base)) loadGameJsonDir(base, specs);
        else if (decoders::isRegularSafeFile(base, max_catalog_bytes)) loadGameJsonFile(base, specs);
    }
    if (!user_override_dir.empty()) loadGameJsonDir(user_override_dir, specs);

    auto store = std::make_shared<CatalogStore>();
    store->specs = std::move(specs);
    store->public_list.reserve(store->specs.size());
    for (size_t i = 0; i < store->specs.size(); ++i) {
        const auto& info = store->specs[i].info;
        store->public_list.push_back(info);
        store->by_id[info.id] = i;
        for (uint32_t app_id : info.steam_app_ids) {
            if (app_id && !store->by_app_id.contains(app_id)) store->by_app_id[app_id] = i;
        }
    }
    return store;
}

std::shared_ptr<const CatalogStore> ensureCatalog() {
    std::lock_guard lock(g_catalog_mutex);
    if (!g_catalog) g_catalog = buildCatalog({}, g_user_override_dir);
    return g_catalog;
}

// ---- Declarative field evaluation --------------------------------------------------------------

std::string applyStringCleanup(std::string s, const json::Value& rule) {
    if (const auto* sp = rule.get("strip_prefix"); sp && sp->type == json::Value::Type::string && !sp->text.empty()) {
        if (s.starts_with(sp->text)) s.erase(0, sp->text.size());
    }
    if (const auto* ss = rule.get("strip_suffix"); ss && ss->type == json::Value::Type::string && !ss->text.empty()) {
        if (s.ends_with(ss->text)) s.erase(s.size() - ss->text.size());
    }
    if (const auto* sl = rule.get("strip_last_segment"); sl && sl->type == json::Value::Type::string && sl->text.size() == 1) {
        const auto pos = s.rfind(sl->text[0]);
        if (pos != std::string::npos && pos > 0) s.erase(pos);
    }
    return s;
}

std::wstring applyLookupAndFormat(const std::string& raw_str,
                                  const std::optional<double>& raw_num,
                                  const json::Value& rule,
                                  const json::Value& def) {
    // 1. Named exact map lookup (case-insensitive fallback).
    if (const auto* map_name = rule.get("map"); map_name && map_name->type == json::Value::Type::string) {
        const auto* maps = def.get("maps");
        const auto* tbl = maps ? maps->get(map_name->text) : nullptr;
        if (tbl && tbl->type == json::Value::Type::object) {
            if (const auto* hit = tbl->get(raw_str); hit && hit->type == json::Value::Type::string) {
                return text_encoding::wideLenient(hit->text);
            }
            const auto low = ascii_text::lower(raw_str);
            for (const auto& [k, v] : tbl->properties) {
                if (ascii_text::lower(k) == low && v.type == json::Value::Type::string) {
                    return text_encoding::wideLenient(v.text);
                }
            }
        }
        const bool fb_hum = rule.get("fallback_humanize") && rule.get("fallback_humanize")->flag;
        if (!fb_hum) return {};
        return humanizeToken(raw_str);
    }

    // 2. Ordered prefix map lookup.
    if (const auto* pm_name = rule.get("prefix_map"); pm_name && pm_name->type == json::Value::Type::string) {
        const auto* pmaps = def.get("prefix_maps");
        const auto* arr = pmaps ? pmaps->get(pm_name->text) : nullptr;
        if (arr && arr->type == json::Value::Type::array) {
            for (const auto& pair : arr->elements) {
                if (pair.type == json::Value::Type::array && pair.elements.size() >= 2 &&
                    pair.elements[0].type == json::Value::Type::string &&
                    pair.elements[1].type == json::Value::Type::string &&
                    raw_str.starts_with(pair.elements[0].text)) {
                    return text_encoding::wideLenient(pair.elements[1].text);
                }
            }
        }
        const bool fb_hum = rule.get("fallback_humanize") && rule.get("fallback_humanize")->flag;
        if (!fb_hum) return {};
        return humanizeToken(raw_str);
    }

    // 3. Numeric formatting.
    const auto* fmt_v = rule.get("format");
    const std::string fmt = fmt_v && fmt_v->type == json::Value::Type::string ? fmt_v->text : std::string{};
    if (fmt == "duration_hms") return formatHmsDuration(raw_str);

    if (raw_num) {
        double val = *raw_num;
        if (const auto* min_v = rule.get("min"); min_v && min_v->type == json::Value::Type::number && val < min_v->numeric) {
            return {};
        }
        if (const auto* sc = rule.get("scale"); sc && sc->type == json::Value::Type::number) val *= sc->numeric;
        if (fmt == "duration_sec") return formatHoursMinutes(val);
        if (fmt == "duration_ticks") return formatHoursMinutes(val / 10'000'000.0);
        if (fmt == "percent") return std::to_wstring(static_cast<int>(std::round(val))) + L"%";
        if (fmt == "grouped") return formatGrouped(static_cast<int64_t>(std::llround(val)));
        if (const auto* dec = rule.get("decimals"); dec && dec->type == json::Value::Type::number && dec->numeric >= 0) {
            std::wostringstream oss;
            oss << std::fixed << std::setprecision(static_cast<int>(dec->numeric)) << val;
            return oss.str();
        }
        if (std::floor(val) == val && std::abs(val) < 9e15) return std::to_wstring(static_cast<int64_t>(val));
        std::wostringstream oss;
        oss << val;
        return oss.str();
    }

    if (raw_str.empty()) return {};
    if (rule.get("humanize") && rule.get("humanize")->flag) return humanizeToken(raw_str);
    if (rule.get("i18n_value") && rule.get("i18n_value")->flag) return trUtf8(raw_str);
    return text_encoding::wideLenient(raw_str);
}

bool passesGuards(const json::Value& rule, const decoders::DecodedSave& decoded) {
    if (const auto* wt = rule.get("when_true"); wt && wt->type == json::Value::Type::string) {
        if (!valueIsTruthy(resolvePath(decoded.root, wt->text))) return false;
    }
    if (const auto* weq = rule.get("when_eq"); weq && weq->type == json::Value::Type::array && weq->elements.size() >= 2) {
        const auto* v = resolvePath(decoded.root, weq->elements[0].stringOr());
        if (valueToString(v) != weq->elements[1].stringOr()) return false;
    }
    if (const auto* wne = rule.get("when_not_eq"); wne && wne->type == json::Value::Type::array && wne->elements.size() >= 2) {
        const auto* v = resolvePath(decoded.root, wne->elements[0].stringOr());
        const auto s = valueToString(v);
        if (s.empty() || s == wne->elements[1].stringOr()) return false;
    }
    return true;
}

std::wstring evaluateRule(const json::Value& rule, const decoders::DecodedSave& decoded, const json::Value& def) {
    if (rule.type != json::Value::Type::object) return {};
    if (!passesGuards(rule, decoded)) return {};

    // Composite parts rule: joins non-empty sub-rules with `join` (default " · ").
    if (const auto* parts = rule.get("parts"); parts && parts->type == json::Value::Type::array) {
        const std::wstring sep = rule.get("join") && rule.get("join")->type == json::Value::Type::string
                                     ? text_encoding::wideLenient(rule.get("join")->text)
                                     : std::wstring(L" \u00B7 ");
        std::wstring out;
        for (const auto& sub : parts->elements) {
            const auto piece = evaluateRule(sub, decoded, def);
            if (piece.empty()) continue;
            if (!out.empty()) out += sep;
            out += piece;
        }
        return out;
    }

    // Constant literal (typically paired with a `when_true` / `when_eq` guard).
    if (const auto* lit = rule.get("literal"); lit && lit->type == json::Value::Type::string) {
        return (rule.get("i18n_value") && rule.get("i18n_value")->flag)
                   ? trUtf8(lit->text)
                   : text_encoding::wideLenient(lit->text);
    }

    std::string raw_str;
    std::optional<double> raw_num;
    bool already_formatted = false;
    std::wstring formatted_direct;

    if (const auto* expr_v = rule.get("expr"); expr_v && expr_v->type == json::Value::Type::string) {
        const std::string_view expr = expr_v->text;
        const size_t colon = expr.find(':');
        if (colon == std::string_view::npos) return {};
        const std::string_view op = expr.substr(0, colon);
        const std::string_view arg = expr.substr(colon + 1);

        if (op == "pipe") {
            const auto last_colon = arg.rfind(':');
            if (last_colon == std::string_view::npos) return {};
            const auto* v = resolvePath(decoded.root, arg.substr(0, last_colon));
            int idx = 0;
            try { idx = std::stoi(std::string(arg.substr(last_colon + 1))); } catch (...) { return {}; }
            const auto s = valueToString(v);
            const auto segs = splitBy(s, '|');
            if (idx < 0 || static_cast<size_t>(idx) >= segs.size()) return {};
            raw_str = std::string(segs[static_cast<size_t>(idx)]);
            try {
                size_t p = 0;
                const double d = std::stod(raw_str, &p);
                if (p == raw_str.size() && std::isfinite(d)) raw_num = d;
            } catch (...) {}
        } else if (op == "count") {
            const auto* v = resolvePath(decoded.root, arg);
            if (!v) return {};
            if (v->type == json::Value::Type::array) raw_num = static_cast<double>(v->elements.size());
            else if (v->type == json::Value::Type::object) raw_num = static_cast<double>(v->properties.size());
            else return {};
        } else if (op == "count_where") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 2) return {};
            const auto* arr = resolvePath(decoded.root, segs[0]);
            if (!arr || arr->type != json::Value::Type::array) return {};
            int count = 0;
            for (const auto& el : arr->elements) if (matchConditions(el, segs[1])) ++count;
            raw_num = static_cast<double>(count);
        } else if (op == "find_field" || op == "last_where") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 3) return {};
            const auto* arr = resolvePath(decoded.root, segs[0]);
            if (!arr || arr->type != json::Value::Type::array) return {};
            const json::Value* hit = nullptr;
            for (const auto& el : arr->elements) {
                if (matchConditions(el, segs[1])) {
                    hit = resolvePath(el, segs[2]);
                    if (op == "find_field" && hit) break;
                }
            }
            if (!hit) return {};
            raw_str = valueToString(hit);
            raw_num = valueToNumber(hit);
        } else if (op == "list_where") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 3) return {};
            const auto* arr = resolvePath(decoded.root, segs[0]);
            if (!arr || arr->type != json::Value::Type::array) return {};
            const int limit = rule.get("limit") ? std::max(1, rule.get("limit")->intOr(5)) : 5;
            std::wstring joined;
            int count = 0;
            for (const auto& el : arr->elements) {
                if (!matchConditions(el, segs[1])) continue;
                const auto* fv = resolvePath(el, segs[2]);
                auto s = applyStringCleanup(valueToString(fv), rule);
                if (s.empty()) continue;
                const auto item_w = (rule.get("humanize") && rule.get("humanize")->flag) ? humanizeToken(s) : text_encoding::wideLenient(s);
                if (!joined.empty()) joined += L", ";
                joined += item_w;
                if (++count >= limit) break;
            }
            if (joined.empty()) return {};
            formatted_direct = std::move(joined);
            already_formatted = true;
        } else if (op == "tasks_active_first" || op == "tasks_active_list" || op == "tasks_done_list") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 2) return {};
            const auto* acq = resolvePath(decoded.root, segs[0]);
            const auto* res = resolvePath(decoded.root, segs[1]);
            if (!acq || acq->type != json::Value::Type::object) return {};
            struct Item { std::string key; int64_t stamp; };
            std::vector<Item> matched;
            for (const auto& [k, v] : acq->properties) {
                const auto* rv = (res && res->type == json::Value::Type::object) ? res->get(k) : nullptr;
                const bool done = rv && rv->type != json::Value::Type::null_value;
                if ((op == "tasks_done_list") != done) continue;
                int64_t stamp = 0;
                if (v.type == json::Value::Type::object) {
                    const int64_t day = v.get("dayCounter") ? v.get("dayCounter")->intOr(0) : 0;
                    const int64_t min = v.get("dayMinutes") ? v.get("dayMinutes")->intOr(0) : 0;
                    const int64_t sec = v.get("seconds") ? v.get("seconds")->intOr(0) : 0;
                    stamp = day * 86400 + min * 60 + sec;
                }
                matched.push_back({k, stamp});
            }
            if (matched.empty()) return {};
            std::sort(matched.begin(), matched.end(), [](const Item& a, const Item& b) {
                return a.stamp != b.stamp ? a.stamp > b.stamp : a.key < b.key;
            });
            if (op == "tasks_active_first") {
                raw_str = matched.front().key;
            } else {
                const int limit = rule.get("limit") ? std::max(1, rule.get("limit")->intOr(5)) : 5;
                std::wstring joined;
                for (int i = 0; i < static_cast<int>(matched.size()) && i < limit; ++i) {
                    auto s = applyStringCleanup(matched[static_cast<size_t>(i)].key, rule);
                    if (s.empty()) continue;
                    const auto w = (rule.get("humanize") && rule.get("humanize")->flag) ? humanizeToken(s) : text_encoding::wideLenient(s);
                    if (!joined.empty()) joined += L", ";
                    joined += w;
                }
                if (joined.empty()) return {};
                formatted_direct = std::move(joined);
                already_formatted = true;
            }
        } else if (op == "sum_obj" || op == "max_obj") {
            const auto* obj = resolvePath(decoded.root, arg);
            if (!obj || obj->type != json::Value::Type::object || obj->properties.empty()) return {};
            double acc = 0.0;
            bool any = false;
            for (const auto& [_, v] : obj->properties) {
                if (auto n = valueToNumber(&v)) {
                    acc = !any ? *n : (op == "sum_obj" ? acc + *n : std::max(acc, *n));
                    any = true;
                }
            }
            if (!any) return {};
            raw_num = acc;
        } else if (op == "clock_day_min") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 2) return {};
            const auto day = valueToNumber(resolvePath(decoded.root, segs[0]));
            const auto mins = valueToNumber(resolvePath(decoded.root, segs[1]));
            if (!day || *day < 1.0) return {};
            formatted_direct = std::wstring(tr(L"Dzień")) + L" " + std::to_wstring(static_cast<int>(*day));
            if (mins && *mins >= 0.0) {
                const int total = static_cast<int>(*mins) % 1440;
                const int h = total / 60;
                const int m = total % 60;
                formatted_direct += L" \u00B7 " + (h < 10 ? std::wstring(L"0") : std::wstring{}) + std::to_wstring(h) +
                                    L":" + (m < 10 ? std::wstring(L"0") : std::wstring{}) + std::to_wstring(m);
            }
            already_formatted = true;
        } else if (op == "clock_day_hm") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 3) return {};
            const auto day = valueToNumber(resolvePath(decoded.root, segs[0]));
            const auto hr = valueToNumber(resolvePath(decoded.root, segs[1]));
            const auto mn = valueToNumber(resolvePath(decoded.root, segs[2]));
            if (!day || *day < 1.0) return {};
            formatted_direct = std::wstring(tr(L"Dzień")) + L" " + std::to_wstring(static_cast<int>(*day));
            if (hr && mn) {
                const int h = std::clamp(static_cast<int>(*hr), 0, 23);
                const int m = std::clamp(static_cast<int>(*mn), 0, 59);
                formatted_direct += L" \u00B7 " + (h < 10 ? std::wstring(L"0") : std::wstring{}) + std::to_wstring(h) +
                                    L":" + (m < 10 ? std::wstring(L"0") : std::wstring{}) + std::to_wstring(m);
            }
            already_formatted = true;
        } else if (op == "pair") {
            const auto segs = splitBy(arg, '|');
            if (segs.size() < 2) return {};
            const auto a = valueToNumber(resolvePath(decoded.root, segs[0]));
            const auto b = valueToNumber(resolvePath(decoded.root, segs[1]));
            if (!a || !b || *b <= 0.0) return {};
            formatted_direct = std::to_wstring(static_cast<int64_t>(std::llround(*a))) + L"/" +
                               std::to_wstring(static_cast<int64_t>(std::llround(*b)));
            already_formatted = true;
        } else if (op == "zip_entry_area") {
            // Extracts readable area token from Owlcat-style ZIP entries like "<32hex>VoidshipBridge_Default_Mechanics.json".
            for (const auto& name : decoded.zip_names) {
                if (!name.ends_with("_Mechanics.json") || name.size() <= 48) continue;
                size_t start = 0;
                while (start < name.size() && start < 32 &&
                       ((name[start] >= '0' && name[start] <= '9') || (name[start] >= 'a' && name[start] <= 'f'))) {
                    ++start;
                }
                if (start != 32) continue;
                const std::string_view rest = std::string_view(name).substr(32);
                if (rest.starts_with("DLC")) continue;
                const auto us = rest.find('_');
                raw_str = std::string(us == std::string_view::npos ? rest : rest.substr(0, us));
                if (!raw_str.empty()) break;
            }
            if (raw_str.empty()) return {};
        } else {
            return {};
        }
    } else if (const auto* path_v = rule.get("path"); path_v && path_v->type == json::Value::Type::string) {
        const std::string_view p = path_v->text;
        if (p == "@filename") {
            raw_str = decoded.filename;
        } else if (p == "@stem") {
            raw_str = decoded.stem;
        } else if (p.starts_with("@filename_csv:")) {
            int idx = 0;
            try { idx = std::stoi(std::string(p.substr(14))); } catch (...) { return {}; }
            const auto segs = splitBy(decoded.filename, ',');
            if (idx < 0 || static_cast<size_t>(idx) >= segs.size()) return {};
            raw_str = std::string(ascii_text::trim(segs[static_cast<size_t>(idx)]));
        } else {
            const auto* v = resolvePath(decoded.root, p);
            if (!v || v->type == json::Value::Type::null_value) return {};
            if (const auto* wt_val = rule.get("when_true_value"); wt_val && wt_val->type == json::Value::Type::string) {
                if (!valueIsTruthy(v)) return {};
                raw_str = wt_val->text;
            } else {
                raw_str = valueToString(v);
                raw_num = valueToNumber(v);
            }
        }
    } else {
        return {};
    }

    std::wstring core;
    if (already_formatted) {
        core = std::move(formatted_direct);
    } else {
        raw_str = applyStringCleanup(std::move(raw_str), rule);
        core = applyLookupAndFormat(raw_str, raw_num, rule, def);
    }
    if (core.empty()) return {};

    std::wstring out;
    if (const auto* ip = rule.get("i18n_prefix"); ip && ip->type == json::Value::Type::string && !ip->text.empty()) {
        out += trUtf8(ip->text);
        if (const auto* sep = rule.get("sep"); sep && sep->type == json::Value::Type::string) {
            out += text_encoding::wideLenient(sep->text);
        } else {
            out += L" ";
        }
    } else if (const auto* px = rule.get("prefix"); px && px->type == json::Value::Type::string) {
        out += text_encoding::wideLenient(px->text);
    }
    out += core;
    if (const auto* is = rule.get("i18n_suffix"); is && is->type == json::Value::Type::string && !is->text.empty()) {
        out += L" " + trUtf8(is->text);
    } else if (const auto* sx = rule.get("suffix"); sx && sx->type == json::Value::Type::string) {
        out += text_encoding::wideLenient(sx->text);
    }
    return out;
}

std::optional<Entry> evaluateSpec(const GameSpec& spec, const decoders::DecodedSave& decoded) {
    Entry entry;
    entry.game_id = spec.info.id;
    entry.saved_at = decoded.saved_at;
    entry.save_size = decoded.save_size;

    if (const auto* titles = spec.raw_def.get("title"); titles && titles->type == json::Value::Type::array) {
        for (const auto& rule : titles->elements) {
            if (auto val = evaluateRule(rule, decoded, spec.raw_def); !val.empty()) {
                entry.title = std::move(val);
                break;
            }
        }
    }
    if (const auto* details = spec.raw_def.get("detail"); details && details->type == json::Value::Type::array) {
        for (const auto& rule : details->elements) {
            if (auto val = evaluateRule(rule, decoded, spec.raw_def); !val.empty()) {
                entry.detail = std::move(val);
                break;
            }
        }
    }
    if (const auto* stats = spec.raw_def.get("stats"); stats && stats->type == json::Value::Type::array) {
        for (const auto& rule : stats->elements) {
            if (auto val = evaluateRule(rule, decoded, spec.raw_def); !val.empty()) {
                entry.stats.push_back(std::move(val));
            }
        }
    }
    if (const auto* facts = spec.raw_def.get("facts"); facts && facts->type == json::Value::Type::array) {
        for (const auto& rule : facts->elements) {
            if (auto val = evaluateRule(rule, decoded, spec.raw_def); !val.empty()) {
                if (const auto* lbl = rule.get("label"); lbl && lbl->type == json::Value::Type::string && !lbl->text.empty()) {
                    entry.facts.push_back(text_encoding::wideLenient(lbl->text) + L": " + val);
                } else {
                    entry.facts.push_back(std::move(val));
                }
            }
        }
    }
    if (entry.title.empty() && entry.detail.empty() && entry.stats.empty()) return std::nullopt;
    return entry;
}

void collectCandidates(const std::filesystem::path& dir,
                       const GameSpec& spec,
                       int depth,
                       std::vector<std::filesystem::path>& out) {
    if (!decoders::isSafeDirectory(dir)) return;
    std::error_code ec;
    for (const auto& it : std::filesystem::directory_iterator(dir, ec)) {
        const auto p = it.path();
        if (decoders::isSafeDirectory(p)) {
            if (depth < spec.max_depth) collectCandidates(p, spec, depth + 1, out);
            continue;
        }
        const std::string fname = text_encoding::utf8(p.filename().wstring());
        bool matched = false;
        for (const auto& g : spec.globs) {
            if (decoders::globMatch(g, fname)) { matched = true; break; }
        }
        if (!matched) continue;
        bool excluded = false;
        for (const auto& ex : spec.excludes) {
            if (decoders::globMatch(ex, fname)) { excluded = true; break; }
        }
        if (excluded) continue;
        if (decoders::isRegularSafeFile(p, 40u * 1024u * 1024u)) out.push_back(p);
    }
}

const GameSpec* findSpecById(const CatalogStore& store, std::string_view id) {
    const auto it = store.by_id.find(std::string(id));
    return it == store.by_id.end() ? nullptr : &store.specs[it->second];
}

} // namespace

// ---- Public API --------------------------------------------------------------------------------

void loadCatalog(const std::filesystem::path& bundled_path,
                 const std::filesystem::path& user_override_dir) {
    std::lock_guard lock(g_catalog_mutex);
    g_user_override_dir = user_override_dir;
    auto next = buildCatalog(bundled_path, g_user_override_dir);
    if (g_catalog) g_retired_catalogs.push_back(g_catalog);
    g_catalog = std::move(next);
}

void setUserCatalogDirectory(const std::filesystem::path& user_override_dir) {
    loadCatalog({}, user_override_dir);
}

std::span<const SupportedGame> catalog() {
    const auto store = ensureCatalog();
    return store->public_list;
}

const SupportedGame* findById(std::string_view id) {
    const auto store = ensureCatalog();
    const auto it = store->by_id.find(std::string(id));
    return it == store->by_id.end() ? nullptr : &store->public_list[it->second];
}

const SupportedGame* match(const Game& game) {
    const auto store = ensureCatalog();
    if (game.app_id) {
        if (const auto it = store->by_app_id.find(game.app_id); it != store->by_app_id.end()) {
            return &store->public_list[it->second];
        }
    }
    const auto norm = normalizeTitleKey(game.name);
    if (norm.empty()) return nullptr;
    for (const auto& item : store->public_list) {
        if (normalizeTitleKey(item.name) == norm) return &item;
        for (const auto& alias : item.aliases) {
            if (normalizeTitleKey(alias) == norm) return &item;
        }
    }
    return nullptr;
}

std::optional<std::string> decryptTeamCherrySave(std::string_view bytes) {
    return decoders::decryptTeamCherrySave(bytes);
}

std::string encryptTeamCherrySave(std::string_view json_utf8) {
    return decoders::encryptTeamCherrySave(json_utf8);
}

std::optional<Entry> parseFileForGame(std::string_view id, const std::filesystem::path& file) {
    const auto store = ensureCatalog();
    const auto* spec = findSpecById(*store, id);
    if (!spec) return std::nullopt;
    const auto decoded = decoders::decodeFile(spec->info.format, file, spec->decode_options);
    if (!decoded) return std::nullopt;
    return evaluateSpec(*spec, *decoded);
}

std::optional<Entry> parseHollowKnightFile(const std::filesystem::path& file) {
    return parseFileForGame("hollow_knight", file);
}

std::optional<Entry> parseSilksongFile(const std::filesystem::path& file) {
    return parseFileForGame("silksong", file);
}

std::optional<Entry> parseEsotericEbbFile(const std::filesystem::path& file) {
    return parseFileForGame("esoteric_ebb", file);
}

std::optional<Entry> readForGame(std::string_view id, const std::vector<std::filesystem::path>& roots_override) {
    const auto store = ensureCatalog();
    const auto* spec = findSpecById(*store, id);
    if (!spec) return std::nullopt;
    const auto roots = roots_override.empty() ? defaultRootsFor(*spec) : roots_override;
    if (roots.empty()) return std::nullopt;

    std::vector<std::filesystem::path> candidates;
    for (const auto& root : roots) collectCandidates(root, *spec, 0, candidates);
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return decoders::fileUnixTime(a) > decoders::fileUnixTime(b);
    });

    for (const auto& file : candidates) {
        const auto decoded = decoders::decodeFile(spec->info.format, file, spec->decode_options);
        if (!decoded) continue;
        if (auto entry = evaluateSpec(*spec, *decoded)) return entry;
    }
    return std::nullopt;
}

std::optional<Entry> readForGame(const Game& game, const std::vector<std::filesystem::path>& roots) {
    const auto* spec = match(game);
    return spec ? readForGame(spec->id, roots) : std::nullopt;
}

} // namespace save_resume
