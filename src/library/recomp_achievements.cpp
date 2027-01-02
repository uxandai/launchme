#include "recomp_achievements.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "local_achievements.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <set>

namespace recomp_achievements {
namespace fs = std::filesystem;
namespace {
using json::Value;
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;

std::string safeFileId(std::string_view id) {
    std::string out;
    for (char c : id)
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') out += c;
    while (!out.empty() && out.front() == '.') out.erase(out.begin());
    return out;
}

bool isTitleToml(const fs::path& p, std::string_view title_id) {
    const auto name = utf8Lenient(p.filename().wstring());
    if (name.size() != 13 || !ascii_text::equalIgnoreCase(std::string_view(name).substr(8), ".toml")) return false;
    if (!title_id.empty()) return ascii_text::equalIgnoreCase(std::string_view(name).substr(0, 8), title_id);
    return std::all_of(name.begin(), name.begin() + 8, [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
}

void collectTomlsIn(const fs::path& dir, std::string_view title_id, std::vector<fs::path>& out) {
    std::error_code ec;
    const auto sub = dir / L"achievements";
    if (!fs::is_directory(sub, ec)) return;
    for (fs::directory_iterator it(sub, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && isTitleToml(it->path(), title_id)) out.push_back(it->path());
}

void collectTomlsDirect(const fs::path& dir, std::string_view title_id, std::vector<fs::path>& out) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && isTitleToml(it->path(), title_id)) out.push_back(it->path());
}

fs::path expandCatalogFolder(std::string_view spec, const fs::path& install_folder) {
    if (spec.empty()) return {};
    recomp::Context ctx;
    ctx.install = install_folder;
    recomp::fillUserFolders(ctx);
    // RecompLauncher's catalog uses {game} as an alias for the install folder.
    std::string rewritten(spec);
    for (size_t pos = 0; (pos = rewritten.find("{game}", pos)) != std::string::npos;) {
        rewritten.replace(pos, 6, "{install}");
        pos += 9;
    }
    const auto expanded = recomp::expand(rewritten, ctx);
    return expanded ? fs::path(*expanded) : fs::path{};
}

std::string strField(const Value& obj, std::string_view key, size_t limit = 4096) {
    const auto* v = obj.get(key);
    return v && v->type == Value::Type::string && v->text.size() <= limit ? v->text : std::string{};
}
uint32_t u32Field(const Value& obj, std::string_view key) {
    const auto* v = obj.get(key);
    if (!v || v->type != Value::Type::number || v->numeric < 0 || v->numeric > 4294967295.0) return 0;
    return static_cast<uint32_t>(v->numeric);
}

bool onlyAddedX360(const std::vector<recomp::Achievement>& defs, std::string_view console) {
    if (console != "x360" || defs.empty()) return false;
    return std::all_of(defs.begin(), defs.end(), [](const recomp::Achievement& a) {
        return a.id >= x360_added_from && a.native_id == 0;
    });
}
} // namespace

uint64_t filetimeToUnix(uint64_t filetime) {
    const uint64_t secs = filetime / 10000000ULL;
    return secs >= 11644473600ULL ? secs - 11644473600ULL : 0;
}

uint32_t gamerscorePoints(uint32_t gamerscore) {
    if (gamerscore == 0) return 0;
    if (gamerscore <= 10) return 5;
    if (gamerscore <= 25) return 10;
    if (gamerscore <= 50) return 25;
    return 50;
}

std::string normalizeTitleId(std::string_view text) {
    const auto trimmed = ascii_text::trim(text);
    if (trimmed.size() != 8) return {};
    std::string out(trimmed);
    for (char& c : out) {
        if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return {};
    }
    return out;
}

std::map<uint32_t, uint64_t> parseUnlockToml(std::string_view text) {
    std::map<uint32_t, uint64_t> out;
    std::optional<uint32_t> current;
    size_t at = 0;
    while (at < text.size()) {
        const size_t end = std::min(text.find('\n', at), text.size());
        auto line = ascii_text::trim(text.substr(at, end - at));
        at = end + 1;
        if (line.empty() || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            current.reset();
            auto sec = ascii_text::trim(line.substr(1, line.size() - 2));
            if (sec.starts_with("unlocked.")) {
                sec.remove_prefix(9);
                sec = ascii_text::trim(sec);
                if (sec.size() >= 2 && sec.front() == '"' && sec.back() == '"') sec = sec.substr(1, sec.size() - 2);
                int base = 10;
                if (sec.starts_with("0x") || sec.starts_with("0X")) { sec.remove_prefix(2); base = 16; }
                if (!sec.empty() && sec.size() <= 10) {
                    uint64_t val = 0;
                    bool ok = true;
                    for (char c : sec) {
                        int d = -1;
                        if (c >= '0' && c <= '9') d = c - '0';
                        else if (base == 16 && c >= 'a' && c <= 'f') d = 10 + (c - 'a');
                        else if (base == 16 && c >= 'A' && c <= 'F') d = 10 + (c - 'A');
                        if (d < 0) { ok = false; break; }
                        val = val * static_cast<uint64_t>(base) + static_cast<uint64_t>(d);
                    }
                    if (ok && val <= native_id_max) {
                        current = static_cast<uint32_t>(val);
                        out.try_emplace(*current, 0);
                    }
                }
            }
            continue;
        }
        if (!current) continue;
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const auto key = ascii_text::trim(line.substr(0, eq));
        if (key != "filetime") continue;
        auto val_str = ascii_text::trim(line.substr(eq + 1));
        if (const auto hash = val_str.find('#'); hash != std::string_view::npos) val_str = ascii_text::trim(val_str.substr(0, hash));
        if (val_str.empty()) continue;
        uint64_t ft = 0;
        bool ok = true;
        for (char c : val_str) {
            if (c < '0' || c > '9') { ok = false; break; }
            ft = ft * 10 + static_cast<uint64_t>(c - '0');
        }
        if (ok) out[*current] = filetimeToUnix(ft);
    }
    return out;
}

std::vector<fs::path> defaultUserRoots() {
    std::vector<fs::path> roots;
    recomp::Context ctx;
    recomp::fillUserFolders(ctx);
    const auto add = [&](const fs::path& p) {
        std::error_code ec;
        if (!p.empty() && fs::is_directory(p, ec)) roots.push_back(p);
    };
    add(ctx.roaming);
    add(ctx.local);
    if (!ctx.home.empty()) {
        add(ctx.home / L"Saved Games");
        add(ctx.home / L"AppData" / L"LocalLow");
        add(ctx.home / L".local" / L"share");
        add(ctx.home / L".config");
        for (const wchar_t* docs : {L"Documents", L"Dokumenty", L"Dokumente", L"Documentos", L"Documenti", L"Mes documents", L"Documenten"})
            add(ctx.home / docs);
        std::error_code ec;
        for (fs::directory_iterator it(ctx.home, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            const auto name = ascii_text::lower(utf8Lenient(it->path().filename().wstring()));
            if (name.starts_with("onedrive")) {
                add(it->path());
                for (const wchar_t* docs : {L"Documents", L"Dokumenty", L"Dokumente", L"Documentos", L"Documenti", L"Mes documents", L"Documenten"})
                    add(it->path() / docs);
            }
        }
    }
    add(ctx.documents);
    // Deduplicate canonically.
    std::set<fs::path> seen;
    std::vector<fs::path> unique;
    for (const auto& r : roots) {
        std::error_code ec;
        auto canon = fs::weakly_canonical(r, ec);
        if (ec) canon = r;
        if (seen.insert(canon).second) unique.push_back(r);
    }
    return unique;
}

std::vector<fs::path> findUnlockFiles(const fs::path& install_folder, std::string_view catalog_folder,
                                      std::string_view title_id, bool search_user_roots,
                                      const std::vector<fs::path>& extra_roots) {
    const auto tid = normalizeTitleId(title_id);
    if (tid.empty()) return {};
    std::vector<fs::path> out;
    if (!catalog_folder.empty() && !install_folder.empty()) {
        if (const auto folder = expandCatalogFolder(catalog_folder, install_folder); !folder.empty()) {
            collectTomlsIn(folder, tid, out);
            collectTomlsDirect(folder, tid, out);
        }
    }
    if (!install_folder.empty()) {
        std::vector<std::pair<fs::path, int>> stack{{install_folder, 0}};
        size_t visited = 0;
        std::error_code ec;
        while (!stack.empty() && visited < 400) {
            auto [dir, depth] = std::move(stack.back());
            stack.pop_back();
            collectTomlsIn(dir, tid, out);
            if (depth < 3) {
                for (fs::directory_iterator it(dir, ec), end; !ec && it != end && visited < 400; it.increment(ec)) {
                    ++visited;
                    if (it->is_directory(ec) && !it->is_symlink(ec)) stack.emplace_back(it->path(), depth + 1);
                }
                ec.clear();
            }
        }
    }
    auto roots = extra_roots;
    if (search_user_roots) {
        auto sys = defaultUserRoots();
        roots.insert(roots.end(), std::make_move_iterator(sys.begin()), std::make_move_iterator(sys.end()));
    }
    std::error_code ec;
    for (const auto& root : roots) {
        collectTomlsIn(root, tid, out);
        size_t dirs = 0;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end && dirs < 400; it.increment(ec)) {
            if (!it->is_directory(ec) || it->is_symlink(ec)) continue;
            ++dirs;
            collectTomlsIn(it->path(), tid, out);
            size_t sub = 0;
            for (fs::directory_iterator it2(it->path(), ec), end2; !ec && it2 != end2 && sub < 40; it2.increment(ec)) {
                if (!it2->is_directory(ec) || it2->is_symlink(ec)) continue;
                ++sub;
                collectTomlsIn(it2->path(), tid, out);
            }
            ec.clear();
        }
        ec.clear();
    }
    std::set<fs::path> seen;
    std::vector<fs::path> unique;
    for (const auto& p : out) {
        auto canon = fs::weakly_canonical(p, ec);
        if (ec) { canon = p; ec.clear(); }
        if (seen.insert(canon).second) unique.push_back(p);
    }
    std::sort(unique.begin(), unique.end());
    return unique;
}

std::map<uint32_t, uint64_t> readRexUnlocks(const std::vector<fs::path>& files) {
    std::map<uint32_t, uint64_t> merged;
    for (const auto& file : files) {
        const auto text = file_io::readText(file, 1024 * 1024);
        if (text.empty()) continue;
        for (const auto& [id, at] : parseUnlockToml(text)) {
            auto [it, inserted] = merged.try_emplace(id, at);
            if (!inserted && at && (!it->second || at < it->second)) it->second = at;
        }
    }
    return merged;
}

// ---- Local persistent store --------------------------------------------------------------------

Store loadStore(const fs::path& file) {
    Store store;
    const auto root = json::parse(file_io::readText(file, 16 * 1024 * 1024), 16 * 1024 * 1024);
    if (!root || root->type != Value::Type::object) return store;
    const auto* games = root->get("games");
    if (!games || games->type != Value::Type::object) return store;
    for (const auto& [game_id, entry] : games->properties) {
        if (entry.type != Value::Type::object || game_id.empty()) continue;
        GameStore gs;
        if (const auto* unlocks = entry.get("unlocks"); unlocks && unlocks->type == Value::Type::object) {
            for (const auto& [ach_key, u] : unlocks->properties) {
                if (u.type != Value::Type::object || ach_key.empty()) continue;
                Unlock one;
                if (const auto* at = u.get("at"); at && at->type == Value::Type::number && at->numeric > 0)
                    one.at = static_cast<uint64_t>(at->numeric);
                one.source = strField(u, "source", 32);
                gs.unlocks[ach_key] = std::move(one);
            }
        }
        if (const auto* natives = entry.get("native_list"); natives && natives->type == Value::Type::array) {
            for (const auto& n : natives->elements) {
                if (n.type != Value::Type::object) continue;
                xex_achievements::Achievement one;
                one.id = u32Field(n, "id");
                one.title = wideLenient(strField(n, "title", 200));
                one.description = wideLenient(strField(n, "description", 600));
                one.gamerscore = u32Field(n, "gamerscore");
                if (one.id) gs.native_list.push_back(std::move(one));
            }
        }
        store.games[game_id] = std::move(gs);
    }
    return store;
}

bool saveStore(const Store& store, const fs::path& file) {
    auto root = json::object();
    root.properties["format"] = json::number(1);
    auto& games = root.properties["games"] = json::object();
    for (const auto& [game_id, gs] : store.games) {
        auto entry = json::object();
        auto& unlocks = entry.properties["unlocks"] = json::object();
        for (const auto& [ach_key, u] : gs.unlocks) {
            auto one = json::object();
            one.properties["at"] = json::number(static_cast<double>(u.at));
            if (!u.source.empty()) one.properties["source"] = json::string(u.source);
            unlocks.properties[ach_key] = std::move(one);
        }
        if (!gs.native_list.empty()) {
            auto& natives = entry.properties["native_list"] = json::array();
            for (const auto& n : gs.native_list) {
                auto one = json::object();
                one.properties["id"] = json::number(static_cast<double>(n.id));
                one.properties["title"] = json::string(utf8Lenient(n.title));
                one.properties["description"] = json::string(utf8Lenient(n.description));
                one.properties["gamerscore"] = json::number(static_cast<double>(n.gamerscore));
                natives.elements.push_back(std::move(one));
            }
        }
        games.properties[game_id] = std::move(entry);
    }
    return atomic_file::writeDurable(file, json::serialize(root));
}

bool recordUnlock(Store& store, const std::string& game_id, const std::string& ach_key, uint64_t at, std::string_view source) {
    if (game_id.empty() || ach_key.empty()) return false;
    auto& unlocks = store.games[game_id].unlocks;
    const auto [it, inserted] = unlocks.try_emplace(ach_key, Unlock{at, std::string(source)});
    if (!inserted && !it->second.at && at) it->second.at = at;
    return inserted;
}

bool setNativeList(Store& store, const std::string& game_id, std::vector<xex_achievements::Achievement> entries) {
    if (game_id.empty() || entries.empty()) return false;
    auto& kept = store.games[game_id].native_list;
    const bool same = kept.size() == entries.size() && std::equal(kept.begin(), kept.end(), entries.begin(),
        [](const auto& a, const auto& b) { return a.id == b.id && a.title == b.title && a.description == b.description && a.gamerscore == b.gamerscore; });
    if (same) return false;
    kept = std::move(entries);
    return true;
}

// ---- SPEC v1 RL_SESSION messages ---------------------------------------------------------------

std::optional<Message> parseMessage(std::string_view json_line) {
    const auto parsed = json::parse(json_line, 1 << 20);
    if (!parsed || parsed->type != Value::Type::object) return {};
    const auto t = strField(*parsed, "t", 32);
    if (t.empty()) return {};
    Message msg;
    const auto boolOf = [&](std::string_view key) {
        const auto* v = parsed->get(key);
        return v && v->type == Value::Type::boolean && v->flag;
    };
    if (t == "hello") {
        msg.type = Message::Type::hello;
        msg.console = strField(*parsed, "console", 32);
        msg.memory = boolOf("memory");
        msg.name = strField(*parsed, "game", 120);
        msg.version = strField(*parsed, "version", 64);
    } else if (t == "native_list") {
        msg.type = Message::Type::native_list;
        if (const auto* arr = parsed->get("achievements"); arr && arr->type == Value::Type::array) {
            for (const auto& item : arr->elements) {
                if (item.type != Value::Type::object || msg.native_list.size() >= 1000) continue;
                xex_achievements::Achievement one;
                one.id = u32Field(item, "id");
                one.title = wideLenient(strField(item, "title", 200));
                one.description = wideLenient(strField(item, "description", 600));
                one.gamerscore = u32Field(item, "gamerscore");
                if (one.id) msg.native_list.push_back(std::move(one));
            }
        }
    } else if (t == "native") {
        msg.type = Message::Type::native;
        msg.id = u32Field(*parsed, "id");
        msg.earlier = boolOf("earlier");
    } else if (t == "event") {
        msg.type = Message::Type::event;
        msg.name = strField(*parsed, "name", 120);
        msg.earlier = boolOf("earlier");
    } else if (t == "unlock") {
        msg.type = Message::Type::unlock;
        msg.id = u32Field(*parsed, "id");
    } else if (t == "progress") {
        msg.type = Message::Type::progress;
        msg.id = u32Field(*parsed, "id");
    } else if (t == "save_loaded") {
        msg.type = Message::Type::save_loaded;
    } else if (t == "casual") {
        msg.type = Message::Type::casual;
        msg.name = strField(*parsed, "reason", 120);
    } else if (t == "presence") {
        msg.type = Message::Type::presence;
        msg.name = strField(*parsed, "text", 256);
    } else if (t == "list_ok") {
        msg.type = Message::Type::list_ok;
    } else if (t == "broken") {
        msg.type = Message::Type::broken;
        msg.id = u32Field(*parsed, "id");
        msg.name = strField(*parsed, "why", 200);
    }
    return msg;
}

std::string buildQuietMessage() { return R"({"t":"quiet"})"; }

std::string buildListMessage(const std::vector<recomp::Achievement>& achievements, const std::set<uint32_t>& unlocked,
                             std::string_view rich_presence) {
    auto root = json::object();
    root.properties["t"] = json::string("list");
    auto& arr = root.properties["achievements"] = json::array();
    for (const auto& a : achievements) {
        if (a.trigger.empty()) continue;
        auto item = json::object();
        item.properties["id"] = json::number(static_cast<double>(a.id));
        item.properties["trigger"] = json::string(a.trigger);
        if (!a.title.empty()) item.properties["title"] = json::string(utf8Lenient(a.title));
        arr.elements.push_back(std::move(item));
    }
    if (arr.elements.empty() && rich_presence.empty()) return {};
    if (!unlocked.empty()) {
        auto& u = root.properties["unlocked"] = json::array();
        for (uint32_t id : unlocked) u.elements.push_back(json::number(static_cast<double>(id)));
    }
    if (!rich_presence.empty()) root.properties["rich_presence"] = json::string(std::string(rich_presence));
    return json::serialize(root);
}

// ---- Resolution --------------------------------------------------------------------------------

std::string schemaKey(const std::vector<recomp::Achievement>& defs, const std::string& key, std::string_view source) {
    std::string_view raw = key;
    if (raw.starts_with("event:")) {
        raw.remove_prefix(6);
        for (const auto& def : defs)
            if (!def.event.empty() && def.event == raw) return std::to_string(def.id);
        return key;
    }
    if (raw.starts_with("native:")) raw.remove_prefix(7);
    else if (source != "native" && source != "rexglue") return key; // Legacy native records had bare IDs.
    uint32_t native = 0;
    const auto parsed = std::from_chars(raw.data(), raw.data() + raw.size(), native);
    if (parsed.ec != std::errc{} || parsed.ptr != raw.data() + raw.size() || !native) return key;
    for (const auto& def : defs)
        if (def.native_id == native) return std::to_string(def.id);
    return std::to_string(native);
}

Resolved resolve(const Target& target, const Store* store) {
    Resolved out;
    out.title_id = normalizeTitleId(target.title_id);
    const std::string safe_id = safeFileId(target.game_id);

    // 1. Local SPEC v1 list (<config>/recomps/lists/<game_id>.json) wins when present.
    std::vector<recomp::Achievement> defs;
    std::string console = ascii_text::lower(target.origin);
    if (!target.config_dir.empty() && !safe_id.empty()) {
        const auto list_file = target.config_dir / L"lists" / (wideLenient(safe_id) + L".json");
        if (const auto parsed = recomp::parseAchievementList(file_io::readTextWithoutBom(list_file, 2 * 1024 * 1024))) {
            defs = parsed->achievements;
            out.rich_presence = parsed->rich_presence;
            if (console.empty()) console = ascii_text::lower(parsed->console);
        }
    }

    // 2. Otherwise the game's recomplauncher.json manifest (installed copy or on disk).
    if (defs.empty()) {
        std::string manifest_text = target.manifest_json;
        if (manifest_text.empty() && !target.install_folder.empty())
            manifest_text = file_io::readTextWithoutBom(target.install_folder / L"recomplauncher.json", 1024 * 1024);
        if (!manifest_text.empty()) {
            if (const auto manifest = recomp::parseManifest(manifest_text, target.system)) {
                if (!target.pack_id.empty()) {
                    for (const auto& pack : manifest->games)
                        if (pack.id == target.pack_id && !pack.achievements.empty()) { defs = pack.achievements; break; }
                }
                if (defs.empty()) defs = manifest->achievements;
            }
        }
    }

    // 3. Native achievement list: cached from RL_SESSION native_list or read from default.xex (Xbox 360).
    std::vector<xex_achievements::Achievement> natives;
    const GameStore* stored = nullptr;
    if (store && !target.game_id.empty()) {
        if (const auto it = store->games.find(target.storeKey()); it != store->games.end()) {
            stored = &it->second;
            natives = stored->native_list;
        }
    }
    if (natives.empty() && (console == "x360" || console.empty())) {
        std::vector<fs::path> xex_roots;
        if (!target.install_folder.empty()) xex_roots.push_back(target.install_folder);
        for (const auto& p : target.input_paths) if (!p.empty()) xex_roots.push_back(p);
        if (const auto source = xex_achievements::findSource(xex_roots); !source.empty()) {
            const fs::path cache = (!target.config_dir.empty() && !safe_id.empty())
                ? target.config_dir / L"xex-cache" / (wideLenient(safe_id) + L".json") : fs::path{};
            if (const auto table = xex_achievements::readFromSource(source, cache, target.language)) {
                if (out.title_id.empty()) out.title_id = normalizeTitleId(table->title_id);
                if (console.empty()) console = "x360";
                natives = table->achievements;
            }
        }
    }

    // 4. Merge native entries and manifest/local definitions (matching RecompLauncher's with_names).
    if (!natives.empty()) {
        if (defs.empty() || onlyAddedX360(defs, console)) {
            std::vector<recomp::Achievement> merged;
            merged.reserve(natives.size() + defs.size());
            for (const auto& n : natives) {
                recomp::Achievement a;
                a.id = n.id; a.native_id = n.id;
                a.title = n.title; a.description = n.description;
                a.points = gamerscorePoints(n.gamerscore);
                merged.push_back(std::move(a));
            }
            merged.insert(merged.end(), std::make_move_iterator(defs.begin()), std::make_move_iterator(defs.end()));
            defs = std::move(merged);
        } else {
            for (auto& a : defs) {
                const uint32_t nid = a.native_id ? a.native_id : a.id;
                for (const auto& n : natives) {
                    if (n.id != nid) continue;
                    if (a.title.empty()) a.title = n.title;
                    if (a.description.empty()) a.description = n.description;
                    if (a.points == 5 && n.gamerscore > 10) a.points = gamerscorePoints(n.gamerscore);
                    break;
                }
            }
        }
    }

    // 5. Gather unlocks from ReXGlue <TITLE_ID>.toml files and the local store.
    std::map<std::string, uint64_t> unlocked;
    const auto add = [&](const std::string& key, uint64_t at, std::string_view source) {
        auto [it, inserted] = unlocked.try_emplace(schemaKey(defs, key, source), at);
        if (!inserted && at && (!it->second || at < it->second)) it->second = at;
    };
    if (!out.title_id.empty()) {
        out.unlock_files = findUnlockFiles(target.install_folder, target.achievements_folder, out.title_id,
                                           target.search_user_roots, target.extra_roots);
        for (const auto& [id, at] : readRexUnlocks(out.unlock_files))
            add(std::to_string(id), at, "rexglue");
    }
    if (stored) for (const auto& [key, u] : stored->unlocks) add(key, u.at, u.source);

    out.definitions = std::move(defs);
    if (out.definitions.empty() && unlocked.empty()) return out;
    out.found = true;

    std::set<std::string> emitted;
    for (const auto& def : out.definitions) {
        const std::string id_key = std::to_string(def.id);
        SteamAchievement item;
        item.id = id_key;
        item.name = def.title.empty() ? local_achievements::readableId(def.event.empty() ? id_key : def.event) : def.title;
        item.description = def.description;
        if (const auto it = unlocked.find(id_key); it != unlocked.end()) {
            item.achieved = true;
            item.unlocked_at = it->second;
            emitted.insert(id_key);
        }
        out.achievements.items.push_back(std::move(item));
    }
    // Any unlocked IDs not yet in a schema still appear so earned unlocks are never lost.
    for (const auto& [key, at] : unlocked) {
        if (emitted.contains(key)) continue;
        SteamAchievement item;
        item.id = key;
        const std::string_view label = key.starts_with("event:") ? std::string_view(key).substr(6) : std::string_view(key);
        item.name = local_achievements::readableId(label);
        item.achieved = true;
        item.unlocked_at = at;
        out.achievements.items.push_back(std::move(item));
    }
    out.achievements.total = static_cast<uint32_t>(out.achievements.items.size());
    out.achievements.unlocked = static_cast<uint32_t>(std::count_if(out.achievements.items.begin(), out.achievements.items.end(),
        [](const SteamAchievement& item) { return item.achieved; }));
    out.achievements.complete = !out.definitions.empty();
    return out;
}
} // namespace recomp_achievements
