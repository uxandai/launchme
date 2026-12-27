#include "steam_appinfo.hpp"
#include "../platform/file_io.hpp"
#include "binary_kv.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <cwctype>
#include <fstream>

namespace steam_appinfo {
namespace {
constexpr uint32_t v27 = 0x07564427, v28 = 0x07564428, v29 = 0x07564429, v30 = 0x0756442a;

std::vector<uint8_t> bytes(const std::filesystem::path& path, size_t limit) { return file_io::readBytes(path, limit); }
std::wstring wide(const binary_kv::Node* node) {
    return node && !node->object ? text_encoding::wideLenient(node->text) : std::wstring{};
}
int64_t integer(const binary_kv::Node* node) { return node ? node->integer() : -1; }
// {"0": "1", "1": "25"}: the values in index order.
std::vector<uint32_t> ids(const binary_kv::Node* node) {
    std::vector<std::pair<int64_t, uint32_t>> ordered;
    if (!node || !node->object) return {};
    for (const auto& entry : node->children) {
        const auto value = entry.integer();
        if (value <= 0 || value > UINT32_MAX) continue;
        int64_t index = 0;
        const auto [end, error] = std::from_chars(entry.name.data(), entry.name.data() + entry.name.size(), index);
        ordered.emplace_back(error == std::errc{} && end == entry.name.data() + entry.name.size() ? index : static_cast<int64_t>(ordered.size()) + 100000,
                             static_cast<uint32_t>(value));
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<uint32_t> result;
    for (const auto& [index, value] : ordered)
        if (std::find(result.begin(), result.end(), value) == result.end()) result.push_back(value);
    return result;
}
void addUnique(std::vector<std::wstring>& list, std::wstring value) {
    while (!value.empty() && value.back() == L' ') value.pop_back();
    if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end() && list.size() < 8) list.push_back(std::move(value));
}
// "Valve, Hidden Path" (the older extended/developer strings).
void addList(std::vector<std::wstring>& list, const std::wstring& text) {
    size_t start = 0;
    while (start < text.size()) {
        auto end = text.find(L',', start);
        if (end == std::wstring::npos) end = text.size();
        auto item = text.substr(start, end - start);
        const auto first = item.find_first_not_of(L' ');
        addUnique(list, first == std::wstring::npos ? std::wstring{} : item.substr(first));
        start = end + 1;
    }
}
App decode(uint32_t id, const binary_kv::Node& root) {
    App app;
    app.app_id = id;
    const auto* info = root.child("appinfo");
    if (!info) info = &root;
    const auto* common = info->child("common");
    if (!common) return app;
    app.name = wide(common->child("name"));
    app.type = wide(common->child("type"));
    for (auto& ch : app.type) ch = static_cast<wchar_t>(std::towlower(ch));
    if (const auto value = integer(common->child("steam_release_date")); value > 0) app.steam_release = static_cast<uint64_t>(value);
    if (const auto value = integer(common->child("original_release_date")); value > 0) app.original_release = static_cast<uint64_t>(value);
    if (const auto value = integer(common->child("review_percentage")); value >= 0 && value <= 100) app.review_percent = static_cast<int>(value);
    if (const auto value = integer(common->child("review_score")); value >= 1 && value <= 9) app.review_score = static_cast<int>(value);
    if (const auto value = integer(common->child("metacritic_score")); value > 0 && value <= 100) app.metacritic = static_cast<int>(value);
    app.genres = ids(common->child("genres"));
    app.tags = ids(common->child("store_tags"));
    if (app.tags.size() > 20) app.tags.resize(20);
    if (const auto value = integer(common->child("primary_genre")); value > 0 && value <= UINT32_MAX) app.primary_genre = static_cast<uint32_t>(value);
    if (const auto* category = common->child("category"); category && category->object)
        for (const auto& entry : category->children) {
            // "category_2": "1"
            if (!entry.name.starts_with("category_") || entry.integer() <= 0) continue;
            uint32_t number = 0;
            const auto* text = entry.name.data() + 9;
            const auto [end, error] = std::from_chars(text, entry.name.data() + entry.name.size(), number);
            if (error == std::errc{} && end == entry.name.data() + entry.name.size() && number) app.categories.push_back(number);
        }
    if (const auto* associations = common->child("associations"); associations && associations->object)
        for (const auto& entry : associations->children) {
            const auto type = entry.child("type") ? entry.child("type")->text : std::string{};
            auto name = wide(entry.child("name"));
            if (type == "developer") addUnique(app.developers, std::move(name));
            else if (type == "publisher") addUnique(app.publishers, std::move(name));
            else if (type == "franchise") addUnique(app.franchises, std::move(name));
        }
    if (const auto* extended = info->child("extended")) {
        if (app.developers.empty()) addList(app.developers, wide(extended->child("developer")));
        if (app.publishers.empty()) addList(app.publishers, wide(extended->child("publisher")));
    }
    app.controller_support = wide(common->child("controller_support"));
    if (const auto* deck = common->child("steam_deck_compatibility"))
        if (const auto value = integer(deck->child("category")); value >= 0 && value <= 3) app.deck = static_cast<int>(value);
    if (const auto parent = integer(common->child("parent")); parent > 0 && parent <= UINT32_MAX)
        app.parent_app_id = static_cast<uint32_t>(parent);
    if (const auto* config = info->child("config"))
        app.install_dir = wide(config->child("installdir"));
    if (const auto* depots = info->child("depots"); depots && depots->object)
        for (const auto& entry : depots->children) {
            if (!entry.object || entry.name.empty() || entry.name.find_first_not_of("0123456789") != std::string::npos) continue; // "branches", "baselanguages".
            if (entry.child("dlcappid") || entry.child("sharedinstall") || integer(entry.child("optional")) > 0) continue;
            const auto* manifests = entry.child("manifests");
            const auto* branch = manifests ? manifests->child("public") : nullptr;
            if (!branch || !branch->object) continue; // The old form names only the manifest.
            const auto disk = integer(branch->child("size")), download = integer(branch->child("download"));
            constexpr int64_t most = 1ll << 50; // A petabyte: a torn number, not a game.
            if (disk <= 0 || disk > most) continue;
            App::Depot depot;
            depot.disk = static_cast<uint64_t>(disk);
            depot.download = download > 0 && download <= most ? static_cast<uint64_t>(download) : 0;
            if (const auto* rules = entry.child("config")) {
                if (integer(rules->child("lowviolence")) > 0) continue;
                const auto text = [&](const char* key) { const auto* node = rules->child(key); return node && !node->object ? node->text : std::string{}; };
                depot.systems = text("oslist"); depot.language = text("language");
                if (const auto* arch = rules->child("osarch")) depot.arch = arch->numeric ? std::to_string(arch->number) : arch->text;
            }
            app.depots.push_back(std::move(depot));
        }
    return app;
}
}

std::optional<std::vector<App>> parse(std::span<const uint8_t> data, const std::function<bool(uint32_t)>& wanted) {
    if (data.size() < 8) return std::nullopt;
    const auto u32 = [&](size_t at) { uint32_t n; std::memcpy(&n, data.data() + at, 4); return n; };
    const auto magic = u32(0);
    if (magic == v30) {
        if (data.size() < 44) return std::nullopt;
        const auto count = u32(16);
        const auto idx_bytes = u32(20);
        const auto str_count = u32(24);
        const auto str_bytes = u32(28);
        const auto data_bytes = u32(32);
        if (count > 1'000'000 || str_count > 1'000'000) return std::nullopt;
        if (idx_bytes > data.size() - 44) return std::nullopt;
        if (str_bytes > data.size() - 44 - idx_bytes) return std::nullopt;
        if (data_bytes > data.size() - 44 - idx_bytes - str_bytes) return std::nullopt;
        if (count == 0) return std::vector<App>{};
        if (idx_bytes % count != 0) return std::nullopt;
        const size_t entry_size = idx_bytes / count;
        if (entry_size < 12) return std::nullopt;
        const size_t str_start = 44 + static_cast<size_t>(idx_bytes);
        const size_t str_end = str_start + static_cast<size_t>(str_bytes);
        std::vector<std::string> table;
        table.reserve(str_count);
        size_t at = str_start;
        for (uint32_t i = 0; i < str_count; ++i) {
            if (at >= str_end) return std::nullopt;
            const auto* start = data.data() + at;
            const auto* stop = static_cast<const uint8_t*>(std::memchr(start, 0, str_end - at));
            if (!stop) return std::nullopt;
            table.emplace_back(reinterpret_cast<const char*>(start), static_cast<size_t>(stop - start));
            at += static_cast<size_t>(stop - start) + 1;
        }
        const size_t data_start = str_end;
        std::vector<App> apps;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t off = 44 + static_cast<size_t>(i) * entry_size;
            const auto id = u32(off);
            const auto data_off = u32(off + 4);
            const auto data_sz = u32(off + 8);
            if (data_off > data_bytes || data_sz > data_bytes - data_off) return std::nullopt;
            if (id && wanted && wanted(id) && data_sz > 20) {
                const auto payload = data.subspan(data_start + data_off + 20, data_sz - 20);
                if (const auto root = binary_kv::parse(payload, &table)) {
                    auto app = decode(id, *root);
                    if (!app.name.empty()) apps.push_back(std::move(app));
                }
            }
        }
        return apps;
    }
    if (magic != v27 && magic != v28 && magic != v29) return std::nullopt;
    size_t cursor = 8, end = data.size();
    std::vector<std::string> table;
    if (magic == v29) {
        if (data.size() < 16) return std::nullopt;
        uint64_t offset = 0;
        std::memcpy(&offset, data.data() + 8, 8);
        // Subtracted, not added: an offset near UINT64_MAX would wrap `offset + 4` past the check.
        if (offset < 20 || offset > data.size() || data.size() - offset < 4) return std::nullopt;
        end = static_cast<size_t>(offset);
        cursor = 16;
        const auto count = u32(end);
        // Each name takes at least its NUL: a count the rest of the file cannot hold reserves nothing.
        if (count > 1'000'000 || count > data.size() - end - 4) return std::nullopt;
        table.reserve(count);
        size_t at = end + 4;
        for (uint32_t i = 0; i < count; ++i) {
            const auto* start = data.data() + at;
            const auto* stop = static_cast<const uint8_t*>(std::memchr(start, 0, data.size() - at));
            if (!stop) return std::nullopt;
            table.emplace_back(reinterpret_cast<const char*>(start), static_cast<size_t>(stop - start));
            at += static_cast<size_t>(stop - start) + 1;
        }
    }
    const size_t header = magic == v27 ? 40 : 60;
    std::vector<App> apps;
    while (cursor <= end && end - cursor >= 4) {
        const auto id = u32(cursor);
        cursor += 4;
        if (!id) return cursor == end ? std::optional(std::move(apps)) : std::nullopt;
        if (end - cursor < 4) return std::nullopt;
        const auto size = u32(cursor);
        cursor += 4;
        if (size <= header || size > end - cursor) return std::nullopt;
        if (wanted && wanted(id)) {
            const auto payload = data.subspan(cursor + header, size - header);
            if (const auto root = binary_kv::parse(payload, magic == v29 ? &table : nullptr)) {
                auto app = decode(id, *root);
                if (!app.name.empty()) apps.push_back(std::move(app));
            }
        }
        cursor += size;
    }
    return std::nullopt;
}

namespace {
struct Sources {
    std::filesystem::path legacy;
    std::filesystem::file_time_type legacy_mtime{};
    uintmax_t legacy_size = 0;
    bool has_legacy = false;
    struct Shard { std::filesystem::path path; std::filesystem::file_time_type mtime{}; uintmax_t size = 0; };
    std::vector<Shard> shards;
    std::filesystem::file_time_type newest_shard{};

    bool preferShards() const { return !shards.empty() && (!has_legacy || newest_shard >= legacy_mtime); }
};

Sources collectSources(const std::filesystem::path& steam_root) {
    Sources out;
    if (steam_root.empty()) return out;
    std::error_code ec;
    out.legacy = steam_root / L"appcache" / L"appinfo.vdf";
    if (std::filesystem::is_regular_file(out.legacy, ec)) {
        const auto mtime = std::filesystem::last_write_time(out.legacy, ec);
        const auto size = ec ? 0 : std::filesystem::file_size(out.legacy, ec);
        if (!ec && size) { out.has_legacy = true; out.legacy_mtime = mtime; out.legacy_size = size; }
    }
    ec.clear();
    const auto shard_dir = steam_root / L"appcache" / L"appinfo";
    if (std::filesystem::is_directory(shard_dir, ec)) {
        for (std::filesystem::directory_iterator it(shard_dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto name = it->path().filename().wstring();
            if (!name.starts_with(L"appinfo_") || !name.ends_with(L".vdf")) continue;
            std::error_code fec;
            const auto mtime = std::filesystem::last_write_time(it->path(), fec);
            const auto size = fec ? 0 : std::filesystem::file_size(it->path(), fec);
            if (fec || !size) continue;
            if (out.shards.empty() || mtime > out.newest_shard) out.newest_shard = mtime;
            out.shards.push_back({it->path(), mtime, size});
        }
        std::sort(out.shards.begin(), out.shards.end(), [](const auto& a, const auto& b) { return a.path.filename() < b.path.filename(); });
    }
    return out;
}
}

uint64_t stamp(const std::filesystem::path& steam_root) {
    const auto sources = collectSources(steam_root);
    if (!sources.has_legacy && sources.shards.empty()) return 0;
    uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&](uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
    if (sources.preferShards()) {
        mix(1);
        for (const auto& s : sources.shards) {
            for (const wchar_t c : s.path.filename().wstring()) mix(static_cast<uint64_t>(c));
            mix(static_cast<uint64_t>(s.size));
            mix(static_cast<uint64_t>(s.mtime.time_since_epoch().count()));
        }
    } else if (sources.has_legacy) {
        mix(2);
        mix(static_cast<uint64_t>(sources.legacy_size));
        mix(static_cast<uint64_t>(sources.legacy_mtime.time_since_epoch().count()));
    }
    return hash ? hash : 1;
}

std::optional<std::vector<App>> read(const std::filesystem::path& steam_root, const std::function<bool(uint32_t)>& wanted) {
    if (steam_root.empty()) return std::nullopt;
    const auto sources = collectSources(steam_root);
    const auto readShards = [&]() -> std::optional<std::vector<App>> {
        if (sources.shards.empty()) return std::nullopt;
        std::vector<App> combined;
        bool parsed_any = false;
        for (const auto& shard_file : sources.shards) {
            if (auto shard = parse(bytes(shard_file.path, 64ull * 1024 * 1024), wanted)) {
                parsed_any = true;
                for (auto& app : *shard) combined.push_back(std::move(app));
            }
        }
        return parsed_any ? std::optional(std::move(combined)) : std::nullopt;
    };
    const auto readLegacy = [&]() -> std::optional<std::vector<App>> {
        if (!sources.has_legacy) return std::nullopt;
        return parse(bytes(sources.legacy, 512ull * 1024 * 1024), wanted);
    };
    if (sources.preferShards()) {
        if (auto sharded = readShards()) return sharded;
        return readLegacy();
    }
    if (auto legacy = readLegacy()) return legacy;
    return readShards();
}

InstallSize installSize(const App& app, GameSystem system) {
    const auto pick = [&](std::string_view name) {
        const auto fits = [&](const App::Depot& depot) {
            return (depot.systems.empty() || depot.systems.find(name) != std::string::npos) && (depot.language.empty() || depot.language == "english");
        };
        const bool own = std::any_of(app.depots.begin(), app.depots.end(), [&](const auto& depot) { return depot.systems.find(name) != std::string::npos; });
        const bool wide = std::any_of(app.depots.begin(), app.depots.end(), [&](const auto& depot) { return fits(depot) && depot.arch == "64"; });
        InstallSize sum;
        bool known = true;
        for (const auto& depot : app.depots) {
            if (!fits(depot) || (wide && depot.arch == "32")) continue;
            sum.disk += depot.disk; sum.download += depot.download;
            known = known && depot.download;
        }
        if (!known) sum.download = 0; // A part of it would mislead.
        return std::pair{sum, own};
    };
    if (system == GameSystem::windows) return pick("windows").first;
    const auto [native, own] = pick(system == GameSystem::mac ? "macos" : "linux");
    return own ? native : pick("windows").first;
}

const wchar_t* genreName(uint32_t id) {
    switch (id) {
    case 1: return L"Action";
    case 2: return L"Strategy";
    case 3: return L"RPG";
    case 4: return L"Casual";
    case 9: return L"Racing";
    case 18: return L"Sports";
    case 23: return L"Indie";
    case 25: return L"Adventure";
    case 28: return L"Simulation";
    case 29: return L"Massively Multiplayer";
    case 37: return L"Free To Play";
    case 70: return L"Early Access";
    default: return nullptr; // Software, adult-content flags and the rest are not game genres.
    }
}
}
