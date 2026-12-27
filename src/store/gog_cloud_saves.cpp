#include "gog_cloud_saves.hpp"
#include "../net/json.hpp"
#include "../net/url_encoding.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"
#include <miniz.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>

namespace gog_cloud {
namespace fs = std::filesystem;
using namespace cloud_saves;
namespace {
constexpr size_t max_file = 256u * 1024 * 1024;
// What stands in place of a deleted file: an empty one, gzipped.
constexpr std::string_view deleted_hash = "aadd86936a80ee8a369579c3926f1b3c";
// The storage serves Galaxy's communication service; heroic-gogdl names itself so too.
constexpr const wchar_t* galaxy_agent =
    L"User-Agent: GOGGalaxyCommunicationService/2.0.13.27 (Windows_32bit) dont_sync_marker/true installation_source/gog\r\n"
    L"X-Object-Meta-User-Agent: GOGGalaxyCommunicationService/2.0.13.27 (Windows_32bit) dont_sync_marker/true installation_source/gog\r\n";

std::string md5(std::string_view bytes) {
    return hashing::bytesHex(hashing::Algorithm::md5, {reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()});
}
std::string_view view(const std::vector<uint8_t>& bytes) { return {reinterpret_cast<const char*>(bytes.data()), bytes.size()}; }
std::string field(const json::Value& value, const char* key) { const auto* found = value.get(key); return found ? found->stringOr() : std::string{}; }
bool digits(std::string_view text) { return !text.empty() && text.size() <= 32 && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }); }
bool alphanumeric(std::string_view text) {
    return !text.empty() && text.size() <= 128 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
}
std::optional<std::string> inflated(std::string_view bytes, int flags) {
    size_t size = 0;
    void* data = tinfl_decompress_mem_to_heap(bytes.data(), bytes.size(), &size, flags);
    if (!data) return {};
    std::optional<std::string> result;
    if (size <= max_file) result.emplace(static_cast<const char*>(data), size);
    mz_free(data);
    return result;
}
std::wstring encodedPath(std::string_view name) {
    std::wstring result;
    for (size_t at = 0; at <= name.size();) {
        const auto end = std::min(name.find('/', at), name.size());
        if (at) result += L'/';
        result += url_encoding::component(name.substr(at, end - at));
        at = end + 1;
    }
    return result;
}

struct Local { std::string name; fs::path path; std::string hash; int64_t time = 0; };
struct Placed { std::string name; fs::path folder; }; // A location with its folder here.

std::optional<Baseline> readBaseline(const fs::path& file, const std::string& owner) {
    std::istringstream lines(file_io::readText(file, 16 * 1024 * 1024));
    std::string line;
    if (!std::getline(lines, line) || line != "launchme-gog-saves-1" || !std::getline(lines, line) || line != owner) return {};
    Baseline result;
    while (std::getline(lines, line)) {
        const auto first = line.find('\t'), second = first == line.npos ? first : line.find('\t', first + 1);
        if (second != line.npos) result[line.substr(0, first)] = {line.substr(first + 1, second - first - 1), line.substr(second + 1)};
    }
    return result;
}
bool writeBaseline(const fs::path& file, const std::string& owner, const Baseline& baseline) {
    std::string text = "launchme-gog-saves-1\n" + owner + '\n';
    for (const auto& [name, seen] : baseline) text += name + '\t' + seen.local + '\t' + seen.cloud + '\n';
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    return atomic_file::write(file, text);
}
}

HttpResponse send(const wchar_t* method, const std::wstring& url, const std::wstring& headers, const std::string* body) {
    return httpStore(method, url, headers, body, max_file, 120000);
}

std::string gzip(std::span<const uint8_t> bytes) {
    size_t size = 0;
    void* data = tdefl_compress_mem_to_heap(bytes.empty() ? static_cast<const void*>("") : bytes.data(), bytes.size(), &size, static_cast<int>(tdefl_create_comp_flags_from_zip_params(6, -MZ_DEFAULT_WINDOW_BITS, MZ_DEFAULT_STRATEGY)));
    if (!data) return {};
    std::string result("\x1f\x8b\x08\0\0\0\0\0\0\xff", 10);
    result.append(static_cast<const char*>(data), size);
    mz_free(data);
    const auto word = [&](uint32_t value) { for (int i = 0; i < 4; ++i) result += static_cast<char>(value >> (8 * i) & 255); };
    word(static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, bytes.data(), bytes.size())));
    word(static_cast<uint32_t>(bytes.size()));
    return result;
}

std::optional<std::string> gunzip(std::string_view bytes) {
    if (bytes.size() < 18 || bytes.substr(0, 3) != "\x1f\x8b\x08") return {};
    const auto flags = static_cast<unsigned char>(bytes[3]);
    size_t at = 10;
    if (flags & 4) { at += 2 + static_cast<unsigned char>(bytes[10]) + 256u * static_cast<unsigned char>(bytes[11]); }
    for (const int text : {8, 16}) if (flags & text) { // The file's name, a comment.
        if (at >= bytes.size() || (at = bytes.find('\0', at)) == bytes.npos) return {};
        ++at;
    }
    if (flags & 2) at += 2;
    if (at + 8 > bytes.size()) return {};
    if (bytes.substr(bytes.size() - 8) == std::string_view("\0\0\0\0\0\0\0\0", 8)) return std::string{}; // miniz gives nothing for an empty file.
    auto result = inflated(bytes.substr(at, bytes.size() - at - 8), 0);
    if (!result) return {};
    uint32_t crc = 0;
    for (int i = 0; i < 4; ++i) crc |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[bytes.size() - 8 + static_cast<size_t>(i)])) << (8 * i);
    return mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const uint8_t*>(result->data()), result->size()) == crc ? result : std::nullopt;
}

std::optional<int64_t> parseTime(std::string_view iso) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, used = 0;
    const std::string text(iso.substr(0, 64));
    if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &s, &used) != 6) return {};
    const std::chrono::year_month_day day{std::chrono::year(y), std::chrono::month(static_cast<unsigned>(mo)), std::chrono::day(static_cast<unsigned>(d))};
    if (!day.ok()) return {};
    int64_t time = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::sys_days(day).time_since_epoch()).count() + h * 3600 + mi * 60 + s;
    auto rest = std::string_view(text).substr(static_cast<size_t>(used));
    if (!rest.empty() && rest.front() == '.') rest.remove_prefix(std::min(rest.find_first_not_of("0123456789", 1), rest.size()));
    if (!rest.empty() && (rest.front() == '+' || rest.front() == '-')) {
        int oh = 0, om = 0;
        const std::string offset(rest.substr(1));
        if (std::sscanf(offset.c_str(), "%2d:%2d", &oh, &om) < 1) return {};
        time -= (rest.front() == '-' ? -1 : 1) * (oh * 3600 + om * 60);
    }
    return time;
}
std::string isoTime(int64_t seconds) {
    const std::chrono::sys_seconds time{std::chrono::seconds(seconds)};
    const auto day = std::chrono::floor<std::chrono::days>(time);
    const std::chrono::year_month_day date(day);
    const auto rest = (time - day).count();
    char text[40];
    std::snprintf(text, sizeof(text), "%04d-%02u-%02uT%02d:%02d:%02d+00:00", static_cast<int>(date.year()), static_cast<unsigned>(date.month()),
                  static_cast<unsigned>(date.day()), static_cast<int>(rest / 3600), static_cast<int>(rest / 60 % 60), static_cast<int>(rest % 60));
    return text;
}

std::optional<Client> client(const std::string& product, bool mac, const Send& send, const Cancel& cancel) {
    if (!digits(product)) return {};
    const std::wstring json_only = L"Accept: application/json\r\n";
    const auto builds_answer = send(L"GET", L"https://content-system.gog.com/products/" + text_encoding::wide(product) + (mac ? L"/os/osx" : L"/os/windows") + L"/builds?generation=2", json_only, nullptr);
    if (cancel() || (builds_answer.status != 200 && builds_answer.status != 404)) return {};
    Client result;
    const auto builds = builds_answer.status == 200 ? json::parse(view(builds_answer.body), 8 * 1024 * 1024) : std::nullopt;
    const auto* items = builds ? builds->get("items") : nullptr;
    if (!items || items->elements.empty()) return result; // Never built for Galaxy.
    const auto link = field(items->elements.front(), "link");
    // The manifest lies on GOG's own servers.
    const auto host_end = link.starts_with("https://") ? link.find('/', 8) : link.npos;
    if (host_end == link.npos || !std::string_view(link).substr(0, host_end).ends_with(".gog.com") || link.find_first_of("@\\ \r\n") != link.npos) return {};
    const auto meta_answer = send(L"GET", text_encoding::wide(link), {}, nullptr);
    if (cancel() || meta_answer.status != 200) return {};
    auto meta_text = inflated(view(meta_answer.body), TINFL_FLAG_PARSE_ZLIB_HEADER);
    if (!meta_text) meta_text = std::string(view(meta_answer.body)); // Older ones are plain.
    const auto meta = json::parse(*meta_text, 32 * 1024 * 1024);
    if (!meta) return {};
    result.id = field(*meta, "clientId");
    result.secret = field(*meta, "clientSecret");
    if (!digits(result.id) || !alphanumeric(result.secret)) return Client{};
    const auto config_answer = send(L"GET", L"https://remote-config.gog.com/components/galaxy_client/clients/" + text_encoding::wide(result.id) + L"?component_version=2.0.45", json_only, nullptr);
    if (cancel() || (config_answer.status != 200 && config_answer.status != 404)) return {};
    const auto config = config_answer.status == 200 ? json::parse(view(config_answer.body), 8 * 1024 * 1024) : std::nullopt;
    const auto* content = config ? config->get("content") : nullptr;
    const auto* system = content ? content->get(mac ? "MacOS" : "Windows") : nullptr;
    const auto* storage = system ? system->get("cloudStorage") : nullptr;
    const auto* enabled = storage ? storage->get("enabled") : nullptr;
    result.enabled = enabled && enabled->type == json::Value::Type::boolean && enabled->flag;
    if (!result.enabled) return result;
    if (const auto* locations = storage->get("locations"))
        for (const auto& item : locations->elements) {
            Location location{field(item, "name"), field(item, "location")};
            if (!safeRelative(location.name) || location.name.find('/') != location.name.npos || location.folder.empty()) return {};
            result.locations.push_back(std::move(location));
        }
    if (result.locations.empty()) // Galaxy's own place for a game that names none.
        result.locations.push_back({"__default", mac ? "<?APPLICATION_SUPPORT?>/GOG.com/Galaxy/Applications/" + result.id + "/Storage"
                                                     : "%LocalAppData%/GOG.com/Galaxy/Applications/" + result.id + "/Storage/Shared/Files"});
    return result;
}

std::optional<std::vector<CloudFile>> parseList(std::string_view text) {
    const auto root = json::parse(text, 32 * 1024 * 1024);
    if (!root || root->type != json::Value::Type::array) return {};
    std::vector<CloudFile> files;
    for (const auto& item : root->elements) {
        CloudFile file{field(item, "name"), lowered(field(item, "hash")), parseTime(field(item, "last_modified")).value_or(0)};
        if (file.name.empty() || file.hash.empty()) return {};
        if (file.hash != deleted_hash) files.push_back(std::move(file));
    }
    return files;
}

Result sync(const Request& request, const Send& send, const Cancel& cancel) {
    const auto& game = request.game;
    if (!game.enabled) return {Outcome::unsupported};
    if (!digits(request.user) || !digits(game.id) || request.token.empty()) return {Outcome::failed};
    std::vector<Placed> places;
    for (const auto& location : game.locations) {
        auto folder = gogLocation(location.folder, request.folders);
        if (folder.empty()) return {Outcome::unsupported}; // Half of a game's saves is worse than none.
        places.push_back({location.name, std::move(folder)});
    }
    if (places.empty()) return {Outcome::unsupported};
    const auto base = L"https://cloudstorage.gog.com/v1/" + text_encoding::wide(request.user) + L"/" + text_encoding::wide(game.id);
    const std::wstring headers = std::wstring(galaxy_agent) + L"Authorization: Bearer " + text_encoding::wide(request.token) + L"\r\n";
    const auto owner = request.user + ' ' + game.id;

    // ---- What each side holds ----
    enum class Listed { yes, unreachable };
    std::map<std::string, CloudFile> cloud;
    const auto list = [&] {
        const auto answer = send(L"GET", base, headers + L"Accept: application/json\r\n", nullptr);
        cloud.clear();
        if (answer.status == 404) return Listed::yes; // Nothing was ever stored.
        auto files = answer.status == 200 ? parseList(view(answer.body)) : std::nullopt;
        if (!files) return Listed::unreachable;
        for (auto& file : *files)
            for (const auto& place : places)
                if (file.name.starts_with(place.name + '/')) { auto key = lowered(file.name); cloud[std::move(key)] = std::move(file); break; }
        return Listed::yes;
    };
    if (list() != Listed::yes) return {cancel() ? Outcome::cancelled : Outcome::unreachable};
    for (const auto& [key, file] : cloud) if (!safeRelative(file.name) || file.name.find('\t') != file.name.npos) return {Outcome::failed};
    std::map<std::string, Local> local;
    for (const auto& place : places) {
        const auto files = localFiles(place.folder);
        if (!files) return {Outcome::failed};
        for (const auto& file : *files) {
            if (cancel()) return {Outcome::cancelled};
            if (!file.bytes) continue; // In the cloud an empty file means a deleted one.
            Local one{place.name + '/' + file.relative, file.path, hashing::fileHex(hashing::Algorithm::md5, file.path, cancel), file.time};
            if (one.hash.empty() || !safeRelative(one.name)) return {cancel() ? Outcome::cancelled : Outcome::failed};
            auto key = lowered(one.name);
            local[std::move(key)] = std::move(one);
        }
    }
    Result result{Outcome::synced};
    for (const auto& [key, file] : cloud) result.cloud_time = std::max(result.cloud_time, file.time);
    for (const auto& [key, file] : local) result.local_time = std::max(result.local_time, file.time);
    if (cloud.empty() && local.empty()) return request.expected_revision.empty() ? result : Result{Outcome::failed};

    // ---- Which side changed since the last sync ----
    const auto before = readBaseline(request.state, owner);
    bool here = false, there = false;
    if (before) {
        for (const auto& [key, file] : local) { const auto seen = before->find(key); here |= seen == before->end() || seen->second.local != file.hash; }
        for (const auto& [key, file] : cloud) { const auto seen = before->find(key); there |= seen == before->end() || seen->second.cloud != file.hash; }
        for (const auto& [key, seen] : *before) { here |= !local.contains(key); there |= !cloud.contains(key); }
    } else here = there = true;
    enum class Way { none, down, up, compare } way = Way::none;
    if (local.empty()) way = Way::down;       // A new computer, or the folder is gone: never a reason to delete the cloud's.
    else if (cloud.empty()) way = Way::up;    // And an empty cloud never deletes what is here.
    else if (here && there) way = Way::compare;
    else if (here) way = Way::up;
    else if (there) way = Way::down;
    if (way == Way::compare || !request.expected_revision.empty()) {
        std::string versions = owner + '\n';
        for (const auto& [key, file] : local) versions += key + '\t' + file.hash + '\n';
        versions += '\n';
        for (const auto& [key, file] : cloud) versions += key + '\t' + file.hash + '\n';
        result.revision = hashing::bytesHex(hashing::Algorithm::sha256, {reinterpret_cast<const uint8_t*>(versions.data()), versions.size()});
        if (result.revision.empty()) return {Outcome::failed};
        if (!request.expected_revision.empty()) {
            if (cloud.empty() || local.empty()) return {Outcome::failed};
            way = Way::compare;
        }
    }
    if (way == Way::none) return result;

    // ---- The cloud's files, whole, beside the saves before any of them is touched ----
    auto staging = request.state; staging += L".staging";
    struct Clean { fs::path path; ~Clean() { std::error_code ec; fs::remove_all(path, ec); } } clean{staging};
    std::error_code ec;
    fs::remove_all(staging, ec);
    std::map<std::string, Local> staged;
    const auto stage = [&](bool all) -> bool {
        for (const auto& [key, file] : cloud) {
            if (staged.contains(key)) continue;
            // The same as after the last sync, and so is the one here.
            if (!all && before) if (const auto seen = before->find(key), mine = before->end(); seen != mine && seen->second.cloud == file.hash)
                if (const auto own = local.find(key); own != local.end() && own->second.hash == seen->second.local) continue;
            if (cancel()) return false;
            const auto answer = send(L"GET", base + L"/" + encodedPath(file.name), headers, nullptr);
            if (answer.status != 200) return false;
            std::string bytes(view(answer.body));
            // As stored it is gzipped; a transport that undid that already says so.
            if (answer.gzipped || md5(bytes) == file.hash) {
                auto plain = gunzip(bytes);
                if (!plain) return false;
                bytes = std::move(*plain);
            }
            const auto path = staging / fs::path(text_encoding::wideLenient(file.name));
            fs::create_directories(path.parent_path(), ec);
            if (ec || !atomic_file::write(path, bytes)) return false;
            staged[key] = {file.name, path, md5(bytes), parseTime(text_encoding::utf8(answer.object_time)).value_or(file.time)};
        }
        return true;
    };
    if (way == Way::compare) {
        if (!stage(true)) return {cancel() ? Outcome::cancelled : Outcome::unreachable};
        const bool same = staged.size() == local.size() && std::all_of(staged.begin(), staged.end(), [&](const auto& item) {
            const auto own = local.find(item.first);
            return own != local.end() && own->second.hash == item.second.hash;
        });
        if (same) { // Galaxy or another launcher synced them meanwhile.
            Baseline baseline;
            for (const auto& [key, file] : cloud) baseline[key] = {local.at(key).hash, file.hash};
            writeBaseline(request.state, owner, baseline);
            return result;
        }
        // Prefer the save's modification time to the time it was uploaded. A different pair of
        // saves needs a new decision, even if the player already picked a side.
        if (request.side == Side::automatic || (!request.expected_revision.empty() && request.expected_revision != result.revision)) {
            result.cloud_time = 0;
            for (const auto& [key, file] : staged) result.cloud_time = std::max(result.cloud_time, file.time);
            result.outcome = Outcome::conflict;
            return result;
        }
        way = request.side == Side::cloud ? Way::down : Way::up;
        if (way == Way::up) { // The cloud's version about to be replaced stays beside (the last one).
            auto kept = request.state; kept += L".cloud";
            fs::remove_all(kept, ec);
            if (ec) return {Outcome::failed};
            fs::rename(staging, kept, ec);
            if (ec) return {Outcome::failed};
        }
    }

    if (way == Way::down) {
        if (!stage(false)) return {cancel() ? Outcome::cancelled : Outcome::unreachable};
        std::vector<fs::path> gone; // Deleted on the other computer.
        for (const auto& [key, file] : local) if (!cloud.contains(key)) gone.push_back(file.path);
        std::vector<std::pair<const Local*, fs::path>> moves;
        for (const auto& [key, file] : staged) {
            const auto own = local.find(key);
            if (own != local.end() && own->second.hash == file.hash) continue;
            fs::path target;
            if (own != local.end()) target = own->second.path;
            else for (const auto& place : places) if (file.name.starts_with(place.name + '/')) {
                target = asOnDisk(place.folder / fs::path(text_encoding::wideLenient(file.name.substr(place.name.size() + 1))));
                break;
            }
            if (target.empty()) return {Outcome::failed};
            moves.emplace_back(&file, std::move(target));
        }
        std::vector<fs::path> folders;
        for (const auto& place : places) if (fs::exists(place.folder, ec)) folders.push_back(place.folder);
        if (!local.empty() && (!moves.empty() || !gone.empty()) && (!request.safety.backup || !request.safety.backup(folders))) return {Outcome::failed};
        if (cancel()) return {Outcome::cancelled};
        bool ok = true;
        for (const auto& [file, target] : moves) {
            fs::create_directories(target.parent_path(), ec);
            auto part = target; part += L".launchme-part";
            ok = !ec && fs::copy_file(file->path, part, fs::copy_options::overwrite_existing, ec) && atomic_file::replace(part, target);
            if (!ok) { fs::remove(part, ec); break; }
            setFileTime(target, file->time);
        }
        if (ok) for (const auto& path : gone) if (!fs::remove(path, ec) && ec) { ok = false; break; }
        if (!ok) {
            if (!local.empty() && request.safety.undo) request.safety.undo();
            return {Outcome::failed};
        }
        Baseline baseline;
        for (const auto& [key, file] : cloud) {
            const auto got = staged.find(key);
            baseline[key] = {got != staged.end() ? got->second.hash : local.at(key).hash, file.hash};
        }
        writeBaseline(request.state, owner, baseline);
        result.outcome = Outcome::downloaded;
        result.files = static_cast<uint32_t>(moves.size() + gone.size());
        return result;
    }

    // ---- Up ----
    Baseline sent = before.value_or(Baseline{});
    bool ok = true;
    for (const auto& [key, file] : local) {
        const auto stored = cloud.find(key);
        if (const auto seen = sent.find(key); seen != sent.end() && seen->second.local == file.hash && stored != cloud.end() && stored->second.hash == seen->second.cloud) continue;
        if (cancel()) { ok = false; break; }
        std::ifstream input(file.path, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(input)), {});
        if (!input || md5(bytes) != file.hash) { ok = false; break; } // It changed since: the next sync takes it.
        const auto body = gzip({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()});
        const auto hash = md5(body);
        const auto answer = body.empty() ? HttpResponse{} : send(L"PUT", base + L"/" + encodedPath(stored == cloud.end() ? file.name : stored->second.name),
            headers + L"Content-Encoding: gzip\r\nEtag: " + text_encoding::wide(hash) + L"\r\nX-Object-Meta-LocalLastModified: " + text_encoding::wide(isoTime(file.time)) + L"\r\n", &body);
        if (answer.status < 200 || answer.status > 299) { ok = false; break; }
        sent[key] = {file.hash, hash};
        ++result.files;
    }
    if (ok) for (const auto& [key, file] : cloud) if (!local.contains(key)) { // Deleted here since the last sync, or the player chose this side.
        if (cancel()) { ok = false; break; }
        const auto answer = send(L"DELETE", base + L"/" + encodedPath(file.name), headers, nullptr);
        if ((answer.status < 200 || answer.status > 299) && answer.status != 404) { ok = false; break; }
        sent.erase(key);
        ++result.files;
    }
    if (ok) {
        std::erase_if(sent, [&](const auto& item) { return !local.contains(item.first); });
        // The hashes as the cloud lists them now: what the next comparison will see. Every file must be there.
        if (list() == Listed::yes) {
            for (auto& [key, seen] : sent) {
                const auto stored = cloud.find(key);
                if (stored == cloud.end()) { ok = false; break; }
                seen.cloud = stored->second.hash;
            }
        }
    }
    // What did get through is known; the rest differs from it and goes up next time.
    if (ok || before) writeBaseline(request.state, owner, sent);
    result.outcome = ok ? Outcome::uploaded : cancel() ? Outcome::cancelled : Outcome::unreachable;
    return result;
}
}
