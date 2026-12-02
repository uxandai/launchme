#include "compat_intel.hpp"
#include "json.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace compat_intel {
namespace {

bool safeRelative(std::string_view p) {
    if (p.empty() || p.front() == '/' || p.front() == '\\') return false;
    if (p.size() >= 2 && p[1] == ':') return false;
    if (p.find("..") != std::string_view::npos) return false;
    return true;
}

std::string normalizeTitle(std::wstring_view raw) {
    std::wstring cleaned;
    cleaned.reserve(raw.size());
    for (const wchar_t ch : raw) {
        if (ch == L'\u2122' || ch == L'\u00AE' || ch == L'\u00A9') continue; // ™ ® ©
        cleaned.push_back(ch);
    }
    std::string out;
    for (const wchar_t ch : unicode_text::lower(unicode_text::decomposeCompatible(cleaned))) {
        wchar_t c = ch;
        if (c == L'ł') c = L'l';
        if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) out.push_back(static_cast<char>(c));
    }
    return out;
}

void parseStoreMap(const json::Value* obj, std::map<std::string, KnownFix>& target) {
    if (!obj || obj->type != json::Value::Type::object) return;
    for (const auto& [app_id, entry] : obj->properties) {
        if (entry.type != json::Value::Type::object) continue;
        KnownFix fix;
        if (const auto* t = entry.get("title"); t && t->type == json::Value::Type::string) fix.title = t->text;
        if (const auto* w = entry.get("wikiLink"); w && w->type == json::Value::Type::string) fix.wiki_link = w->text;
        if (const auto* wt = entry.get("winetricks"); wt && wt->type == json::Value::Type::array) {
            for (const auto& v : wt->elements) {
                if (v.type == json::Value::Type::string && !v.text.empty()) fix.winetricks.push_back(v.text);
            }
        }
        if (const auto* rip = entry.get("runInPrefix"); rip && rip->type == json::Value::Type::array) {
            for (const auto& v : rip->elements) {
                if (v.type == json::Value::Type::string && safeRelative(v.text)) fix.run_in_prefix.push_back(v.text);
            }
        }
        if (const auto* env = entry.get("envVariables"); env && env->type == json::Value::Type::object) {
            for (const auto& [k, v] : env->properties) {
                if (k.empty()) continue;
                if (v.type == json::Value::Type::string) fix.env_variables[k] = v.text;
                else if (v.type == json::Value::Type::boolean) fix.env_variables[k] = v.flag ? "true" : "false";
                else if (v.type == json::Value::Type::number) {
                    if (std::floor(v.numeric) == v.numeric) fix.env_variables[k] = std::to_string(static_cast<int64_t>(v.numeric));
                    else fix.env_variables[k] = std::to_string(v.numeric);
                }
            }
        }
        target.emplace(app_id, std::move(fix));
    }
}

AntiCheatStatus parseStatus(std::string_view s) {
    const std::string low = ascii_text::lower(s);
    if (low == "supported") return AntiCheatStatus::supported;
    if (low == "running") return AntiCheatStatus::running;
    if (low == "planned") return AntiCheatStatus::planned;
    if (low == "broken") return AntiCheatStatus::broken;
    if (low == "denied") return AntiCheatStatus::denied;
    return AntiCheatStatus::unknown;
}

bool cacheFresh(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return false;
    const auto wt = std::filesystem::last_write_time(file, ec);
    if (ec) return false;
    const auto age = std::chrono::duration_cast<std::chrono::seconds>(
        std::filesystem::file_time_type::clock::now() - wt).count();
    return age >= 0 && static_cast<uint64_t>(age) < cache_ttl_seconds;
}

std::string fetchOrCached(const std::filesystem::path& cache_file, const wchar_t* url, bool allow_network, Transport transport) {
    if (!cache_file.empty() && cacheFresh(cache_file)) {
        const auto existing = file_io::readText(cache_file, 12u * 1024 * 1024);
        if (!existing.empty()) return existing;
    }
    if (allow_network) {
        const auto get = transport ? transport : Transport([](const std::wstring& u) {
            return httpGet(u, L"Accept: application/json\r\n", 12u * 1024 * 1024);
        });
        const auto resp = get(url);
        if (resp.status == 200 && !resp.body.empty()) {
            std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
            if (!cache_file.empty()) atomic_file::writeDurable(cache_file, body);
            return body;
        }
    }
    return cache_file.empty() ? std::string{} : file_io::readText(cache_file, 12u * 1024 * 1024);
}

void applySinglePlayerExceptions(AntiCheatInfo& info, const AntiCheatQuery& query) {
    // GTA V story mode works on Proton/Wine; only GTA Online requires BattlEye.
    const std::string norm = normalizeTitle(query.title.empty() ? info.name : query.title);
    const bool is_gtav = query.steam_app_id == 271590 || query.steam_app_id == 3240220 ||
                         ascii_text::lower(query.epic_namespace) == "0584d2013f0149a791e7b9bad0eec102" ||
                         norm == "grandtheftautov" || norm == "grandtheftautovlegacy" || norm == "grandtheftautovenhanced";
    if (is_gtav && (info.status == AntiCheatStatus::denied || info.status == AntiCheatStatus::broken)) {
        info.online_only = L"GTA Online";
    }
}

} // namespace

std::optional<KnownFixesDb> KnownFixesDb::parse(std::string_view json_text) {
    const auto root = json::parse(json_text);
    if (!root || root->type != json::Value::Type::object) return std::nullopt;
    KnownFixesDb db;
    parseStoreMap(root->get("epic"), db.epic);
    parseStoreMap(root->get("gog"), db.gog);
    parseStoreMap(root->get("amazon"), db.amazon);
    return db;
}

const KnownFix* KnownFixesDb::find(GameSource source, std::string_view app_id) const {
    const std::map<std::string, KnownFix>* store = nullptr;
    if (source == GameSource::epic) store = &epic;
    else if (source == GameSource::gog) store = &gog;
    else if (source == GameSource::amazon) store = &amazon;
    if (!store) return nullptr;
    const auto it = store->find(std::string(app_id));
    return it != store->end() ? &it->second : nullptr;
}

std::optional<AntiCheatDb> AntiCheatDb::parse(std::string_view json_text) {
    const auto root = json::parse(json_text);
    if (!root || root->type != json::Value::Type::array) return std::nullopt;
    AntiCheatDb db;
    db.entries.reserve(root->elements.size());
    for (const auto& item : root->elements) {
        if (item.type != json::Value::Type::object) continue;
        Entry e;
        if (const auto* slug = item.get("slug"); slug && slug->type == json::Value::Type::string) e.info.slug = slug->text;
        if (const auto* name = item.get("name"); name && name->type == json::Value::Type::string) {
            e.info.name = text_encoding::wideLenient(name->text);
            e.normalized_title = normalizeTitle(e.info.name);
        }
        if (const auto* st = item.get("status"); st && st->type == json::Value::Type::string) e.info.status = parseStatus(st->text);
        if (const auto* acs = item.get("anticheats"); acs && acs->type == json::Value::Type::array) {
            for (const auto& a : acs->elements) {
                if (a.type == json::Value::Type::string && !a.text.empty()) e.info.anticheats.push_back(text_encoding::wideLenient(a.text));
            }
        }
        if (const auto* ids = item.get("storeIds"); ids && ids->type == json::Value::Type::object) {
            if (const auto* steam = ids->get("steam"); steam && steam->type == json::Value::Type::string) {
                try { e.steam_app_id = static_cast<uint32_t>(std::stoul(steam->text)); } catch (...) {}
            }
            if (const auto* epic = ids->get("epic"); epic && epic->type == json::Value::Type::object) {
                if (const auto* ns = epic->get("namespace"); ns && ns->type == json::Value::Type::string)
                    e.epic_namespace = ascii_text::lower(ns->text);
                if (const auto* sl = epic->get("slug"); sl && sl->type == json::Value::Type::string)
                    e.epic_slug = ascii_text::lower(sl->text);
            }
        }
        if (const auto* ref = item.get("reference"); ref && ref->type == json::Value::Type::string) e.info.reference = ref->text;
        if (!e.info.name.empty()) db.entries.push_back(std::move(e));
    }
    return db;
}

std::optional<AntiCheatInfo> AntiCheatDb::resolve(const AntiCheatQuery& query) const {
    const std::string q_epic = ascii_text::lower(query.epic_namespace);
    const std::string q_norm = normalizeTitle(query.title);
    for (const auto& e : entries) {
        if (query.steam_app_id && e.steam_app_id == query.steam_app_id) {
            auto out = e.info; applySinglePlayerExceptions(out, query); return out;
        }
    }
    if (!q_epic.empty()) {
        for (const auto& e : entries) {
            if (!e.epic_namespace.empty() && e.epic_namespace == q_epic) {
                auto out = e.info; applySinglePlayerExceptions(out, query); return out;
            }
        }
    }
    if (!q_norm.empty()) {
        for (const auto& e : entries) {
            if (!e.normalized_title.empty() && e.normalized_title == q_norm) {
                auto out = e.info; applySinglePlayerExceptions(out, query); return out;
            }
        }
    }
    // Known single-player exception fallback (GTA V Enhanced / Legacy variants).
    if (query.steam_app_id == 271590 || query.steam_app_id == 3240220 ||
        q_epic == "0584d2013f0149a791e7b9bad0eec102" ||
        q_norm == "grandtheftautov" || q_norm == "grandtheftautovlegacy" || q_norm == "grandtheftautovenhanced") {
        AntiCheatInfo gtav;
        gtav.slug = "grand-theft-auto-v";
        gtav.name = L"Grand Theft Auto V";
        gtav.status = AntiCheatStatus::denied;
        gtav.anticheats = {L"BattlEye"};
        gtav.online_only = L"GTA Online";
        return gtav;
    }
    return std::nullopt;
}

std::optional<KnownFixesDb> loadKnownFixes(const std::filesystem::path& cache_file, bool allow_network, Transport transport) {
    const auto text = fetchOrCached(cache_file, known_fixes_url, allow_network, std::move(transport));
    return text.empty() ? std::nullopt : KnownFixesDb::parse(text);
}

std::optional<AntiCheatDb> loadAntiCheatDb(const std::filesystem::path& cache_file, bool allow_network, Transport transport) {
    const auto text = fetchOrCached(cache_file, anticheat_url, allow_network, std::move(transport));
    return text.empty() ? std::nullopt : AntiCheatDb::parse(text);
}

std::wstring statusBadgeLabel(const AntiCheatInfo& info) {
    std::wstring label = L"Anti-Cheat: ";
    switch (info.status) {
    case AntiCheatStatus::supported: label += tr(L"Wspierany"); break;
    case AntiCheatStatus::running: label += tr(L"Działa"); break;
    case AntiCheatStatus::planned: label += tr(L"Planowany"); break;
    case AntiCheatStatus::broken: label += tr(L"Nie działa"); break;
    case AntiCheatStatus::denied: label += tr(L"Zablokowany"); break;
    default: return {};
    }
    if (!info.anticheats.empty()) label += L" (" + info.anticheats.front() + L")";
    if (!info.online_only.empty()) label += L" · " + info.online_only;
    return label;
}

} // namespace compat_intel
