#include "romm.hpp"
#include "unpack.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <set>

namespace romm {
namespace {
namespace fs = std::filesystem;
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;

constexpr size_t page_size = 500, max_page = 48 * 1024 * 1024, max_name = 240;
constexpr uint64_t max_file = 200ull * 1024 * 1024 * 1024;

std::string text(const json::Value& object, std::string_view key) {
    const auto* value = object.get(key);
    return value && value->type == json::Value::Type::string ? value->text : std::string{};
}
double number(const json::Value& object, std::string_view key) {
    const auto* value = object.get(key);
    return value && value->type == json::Value::Type::number && std::isfinite(value->numeric) ? value->numeric : 0;
}
int64_t whole(const json::Value& object, std::string_view key) {
    const double value = number(object, key);
    return value >= 0 && value < 9e15 ? static_cast<int64_t>(value) : 0;
}
bool flag(const json::Value& object, std::string_view key) {
    const auto* value = object.get(key);
    return value && value->type == json::Value::Type::boolean && value->flag;
}
std::optional<json::Value> parsed(const HttpResponse& response, size_t limit) {
    return json::parse(std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()), limit);
}
std::wstring authorization(const Server& server) {
    return L"Authorization: Bearer " + wideLenient(server.token) + L"\r\nAccept: application/json\r\n";
}
Error failure(uint32_t status) {
    return status == 401 || status == 403 ? Error::refused : status == 404 ? Error::missing : Error::unreachable;
}
void escape(std::wstring& address, unsigned char c) {
    static constexpr wchar_t hex[] = L"0123456789ABCDEF";
    address += L'%'; address += hex[c >> 4]; address += hex[c & 15];
}
std::string coverOf(const json::Value& rom) {
    for (const char* key : {"path_cover_large", "path_cover_small"})
        if (auto path = text(rom, key); !path.empty() && path.size() < 1000) return "romm:" + (path.front() == '/' ? path : "/assets/romm/resources/" + path);
    const auto address = text(rom, "url_cover");
    return address.starts_with("https://") && address.size() < 1000 ? address : std::string{};
}
void sort(Library& library) {
    std::vector<std::pair<std::wstring, size_t>> keys(library.roms.size());
    for (size_t i = 0; i < keys.size(); ++i) {
        keys[i] = {library.roms[i].name, i};
        for (auto& c : keys[i].first) c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
    }
    std::sort(keys.begin(), keys.end());
    std::vector<Rom> sorted;
    sorted.reserve(keys.size());
    for (const auto& [key, index] : keys) sorted.push_back(std::move(library.roms[index]));
    library.roms = std::move(sorted);
}
}

const Platform* Library::platform(int id) const {
    const auto found = std::find_if(platforms.begin(), platforms.end(), [&](const auto& one) { return one.id == id; });
    return found == platforms.end() ? nullptr : &*found;
}
const Rom* Library::rom(int64_t id) const {
    const auto found = std::find_if(roms.begin(), roms.end(), [&](const auto& one) { return one.id == id; });
    return found == roms.end() ? nullptr : &*found;
}

std::wstring normalizedAddress(std::wstring_view typed) {
    while (!typed.empty() && std::iswspace(static_cast<wint_t>(typed.front()))) typed.remove_prefix(1);
    while (!typed.empty() && std::iswspace(static_cast<wint_t>(typed.back()))) typed.remove_suffix(1);
    if (typed.empty() || typed.size() > 300) return {};
    std::wstring scheme;
    if (const auto at = typed.find(L"://"); at != std::wstring_view::npos) {
        for (const wchar_t c : typed.substr(0, at)) scheme += static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
        typed.remove_prefix(at + 3);
        if (scheme != L"http" && scheme != L"https") return {};
    }
    while (!typed.empty() && typed.back() == L'/') typed.remove_suffix(1); // After the scheme: "http://" alone is no address.
    // A name and a password in the address would travel in the open; a query or a fragment is no server.
    if (typed.empty() || std::any_of(typed.begin(), typed.end(), [](wchar_t c) { return c <= L' ' || c == L'@' || c == L'?' || c == L'#' || c == L'\\' || c == L'"' || c == L'<' || c == L'>'; })) return {};
    const auto authority = typed.substr(0, typed.find(L'/'));
    const auto end = authority.starts_with(L'[') ? authority.find(L']') : authority.find(L':');
    const auto host = end == std::wstring_view::npos ? authority : authority.substr(0, authority.starts_with(L'[') ? end + 1 : end);
    if (host.empty()) return {};
    if (scheme.empty()) scheme = lanHost(host) ? L"http" : L"https";
    return scheme + L"://" + std::wstring(typed);
}

std::string normalizedCode(std::wstring_view typed) {
    std::string code;
    for (const wchar_t c : typed) {
        if (c == L'-' || std::iswspace(static_cast<wint_t>(c))) continue;
        if (c >= L'a' && c <= L'z') code += static_cast<char>(c - L'a' + 'A');
        else if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) code += static_cast<char>(c);
        else return {};
    }
    return code.size() >= 4 && code.size() <= 32 ? code : std::string{};
}

std::wstring pack(const Server& server) { return server.connected() ? wideLenient(server.token) + L" " + server.address : std::wstring{}; }
Server unpack(std::wstring_view secret) {
    const auto space = secret.find(L' ');
    if (space == std::wstring_view::npos || !space) return {};
    Server server{normalizedAddress(secret.substr(space + 1)), utf8Lenient(secret.substr(0, space))};
    if (server.address.empty()) return {};
    return server;
}

std::vector<std::wstring> systemNames(const Platform& platform) {
    // RomM's names of the consoles that the ROM folder knows by another one.
    static constexpr std::pair<std::string_view, std::array<const wchar_t*, 2>> names[]{
        {"ngc", {L"gc"}}, {"switch-2", {L"switch2"}}, {"3ds", {L"n3ds"}}, {"new-nintendo-3ds", {L"n3ds"}}, {"nintendo-dsi", {L"nds"}}, {"sfam", {L"sfc", L"snes"}},
        {"famicom", {L"famicom", L"nes"}}, {"ps", {L"psx"}}, {"ps1", {L"psx"}}, {"vita", {L"psvita"}}, {"psp-minis", {L"psp"}}, {"sms", {L"mastersystem"}},
        {"genesis", {L"megadrive", L"genesis"}}, {"genesis-slash-megadrive", {L"megadrive", L"genesis"}}, {"sega32", {L"sega32x"}}, {"dc", {L"dreamcast"}},
        {"amiga-cd32", {L"amigacd32"}}, {"fba", {L"fbneo"}}, {"mame-advmame", {L"mame"}}, {"tg16", {L"tg16", L"pcengine"}}, {"turbografx-cd", {L"pcenginecd"}},
        {"pc-fx", {L"pcfx"}}, {"lynx", {L"atarilynx"}}, {"jaguar", {L"atarijaguar"}}, {"wonderswan-color", {L"wonderswancolor"}}, {"neo-geo-pocket", {L"ngp"}},
        {"neo-geo-pocket-color", {L"ngpc"}}, {"zxs", {L"zxspectrum"}}, {"pico", {L"pico8"}}, {"neogeoaes", {L"fbneo", L"arcade"}}, {"neogeomvs", {L"fbneo", L"arcade"}},
    };
    std::vector<std::wstring> result;
    const auto add = [&](std::wstring name) { if (!name.empty() && std::find(result.begin(), result.end(), name) == result.end()) result.push_back(std::move(name)); };
    const auto known = [&](const std::string& id) {
        for (const auto& [slug, systems] : names) if (slug == id) for (const auto* name : systems) if (name) add(name);
    };
    // The console first: a folder may be called anything.
    known(platform.slug);
    add(wideLenient(platform.slug));
    known(platform.folder);
    add(wideLenient(platform.folder));
    return result;
}

Services systemServices() {
    Services services;
    services.call = [](const std::wstring& url, const std::wstring& headers, const std::string* body, size_t max_bytes) { return httpService(url, headers, body, max_bytes, 45000); };
    services.download = [](const std::wstring& url, const std::wstring& headers, const fs::path& file, uint64_t max_bytes, const std::function<bool(uint64_t)>& arrived) {
        return httpServiceFile(url, headers, file, max_bytes, 12u * 60 * 60 * 1000, arrived);
    };
    return services;
}

Error pair(const std::wstring& address, const std::string& code, Server& server, const Services& services) {
    // RomM first: a code is not given to whatever else answers there.
    const auto beat = services.call(address + L"/api/heartbeat", L"Accept: application/json\r\n", nullptr, 1024 * 1024);
    if (!beat.status) return Error::unreachable;
    const auto about = beat.status == 200 ? parsed(beat, 1024 * 1024) : std::nullopt;
    const auto* system = about ? about->get("SYSTEM") : nullptr;
    if (!system || text(*system, "VERSION").empty()) return Error::not_romm;
    const std::string body = "{\"code\":" + json::quote(code) + "}";
    const auto reply = services.call(address + L"/api/client-tokens/exchange", L"Content-Type: application/json\r\nAccept: application/json\r\n", &body, 256 * 1024);
    if (!reply.status) return Error::unreachable;
    if (reply.status == 404 || reply.status == 400 || reply.status == 422) return Error::code;
    if (reply.status < 200 || reply.status >= 300) return failure(reply.status);
    const auto given = parsed(reply, 256 * 1024);
    const auto token = given ? text(*given, "raw_token") : std::string{};
    if (token.empty() || token.size() > 512 || std::any_of(token.begin(), token.end(), [](unsigned char c) { return c <= ' ' || c > '~'; })) return Error::damaged;
    server = {address, token};
    return Error::none;
}

Error fetch(const Server& server, Library& library, const Services& services, const Cancelled& cancelled) {
    Library result;
    const auto headers = authorization(server);
    if (const auto beat = services.call(server.address + L"/api/heartbeat", L"Accept: application/json\r\n", nullptr, 1024 * 1024); beat.status == 200)
        if (const auto about = parsed(beat, 1024 * 1024)) if (const auto* system = about->get("SYSTEM")) result.version = text(*system, "VERSION").substr(0, 40);
    const auto consoles = services.call(server.address + L"/api/platforms", headers, nullptr, 8 * 1024 * 1024);
    if (consoles.status != 200) return failure(consoles.status);
    const auto list = parsed(consoles, 8 * 1024 * 1024);
    if (!list || list->type != json::Value::Type::array) return Error::damaged;
    for (const auto& one : list->elements) {
        Platform platform{static_cast<int>(whole(one, "id")), text(one, "slug"), text(one, "fs_slug"), wideLenient(text(one, "display_name"))};
        if (platform.name.empty()) platform.name = wideLenient(text(one, "name"));
        if (platform.id && !platform.name.empty() && platform.name.size() <= max_name) result.platforms.push_back(std::move(platform));
    }
    std::set<int64_t> seen;
    for (size_t offset = 0; offset < max_roms; offset += page_size) {
        if (cancelled && cancelled()) return Error::cancelled;
        const auto page = services.call(server.address + L"/api/roms?order_by=name&with_char_index=false&with_rom_id_index=false&with_provider_metadata=false&limit=" +
                                            std::to_wstring(page_size) + L"&offset=" + std::to_wstring(offset), headers, nullptr, max_page);
        if (page.status != 200) return failure(page.status);
        const auto value = page.truncated ? std::nullopt : parsed(page, max_page);
        const auto* items = value ? value->get("items") : nullptr;
        if (!items || items->type != json::Value::Type::array) return Error::damaged;
        for (const auto& one : items->elements) {
            Rom rom;
            rom.id = whole(one, "id"); rom.platform = static_cast<int>(whole(one, "platform_id"));
            rom.file = safeFile(wideLenient(text(one, "fs_name")));
            rom.name = wideLenient(text(one, "name"));
            if (rom.name.empty()) rom.name = wideLenient(text(one, "fs_name_no_tags"));
            if (rom.name.empty()) rom.name = rom.file;
            if (rom.name.size() > max_name) rom.name.resize(max_name);
            rom.size = static_cast<uint64_t>(whole(one, "fs_size_bytes"));
            rom.cover = coverOf(one);
            rom.updated = text(one, "updated_at").substr(0, 32);
            if (!rom.id || rom.file.empty() || flag(one, "missing_from_fs") || flag(one, "is_physical") || !seen.insert(rom.id).second) continue;
            result.roms.push_back(std::move(rom));
        }
        if (items->elements.size() < page_size) break;
    }
    sort(result);
    library = std::move(result);
    return Error::none;
}

std::string serialize(const Library& library, const Server& server) {
    auto root = json::object();
    root.properties["server"] = json::string(utf8Lenient(server.address));
    root.properties["version"] = json::string(library.version);
    auto platforms = json::array();
    for (const auto& platform : library.platforms) {
        auto one = json::object();
        one.properties["id"] = json::number(platform.id); one.properties["slug"] = json::string(platform.slug);
        one.properties["folder"] = json::string(platform.folder); one.properties["name"] = json::string(utf8Lenient(platform.name));
        platforms.elements.push_back(std::move(one));
    }
    auto roms = json::array();
    for (const auto& rom : library.roms) {
        auto one = json::object();
        one.properties["id"] = json::number(static_cast<double>(rom.id)); one.properties["platform"] = json::number(rom.platform);
        one.properties["file"] = json::string(utf8Lenient(rom.file)); one.properties["name"] = json::string(utf8Lenient(rom.name));
        one.properties["size"] = json::number(static_cast<double>(rom.size)); one.properties["cover"] = json::string(rom.cover);
        one.properties["updated"] = json::string(rom.updated);
        roms.elements.push_back(std::move(one));
    }
    root.properties["platforms"] = std::move(platforms);
    root.properties["roms"] = std::move(roms);
    return json::serialize(root);
}

std::optional<Library> parse(std::string_view source, const Server& server) {
    const auto root = json::parse(source, 64 * 1024 * 1024);
    if (!root || text(*root, "server") != utf8Lenient(server.address)) return std::nullopt;
    const auto* platforms = root->get("platforms");
    const auto* roms = root->get("roms");
    if (!platforms || !roms) return std::nullopt;
    Library library;
    library.version = text(*root, "version");
    for (const auto& one : platforms->elements)
        library.platforms.push_back({static_cast<int>(whole(one, "id")), text(one, "slug"), text(one, "folder"), wideLenient(text(one, "name"))});
    for (const auto& one : roms->elements) {
        Rom rom{whole(one, "id"), static_cast<int>(whole(one, "platform")), safeFile(wideLenient(text(one, "file"))), wideLenient(text(one, "name")),
                static_cast<uint64_t>(whole(one, "size")), text(one, "cover"), text(one, "updated")};
        if (rom.id && !rom.file.empty() && library.roms.size() < max_roms) library.roms.push_back(std::move(rom));
    }
    return library;
}

std::wstring safeFile(std::wstring_view name) {
    std::wstring result;
    for (const wchar_t c : name) result += c < L' ' || c == 0x7f || std::wstring_view(L"/\\:*?\"<>|").find(c) != std::wstring_view::npos ? L'_' : c;
    // Windows drops dots and spaces at the end; at the start a dot would hide the game.
    while (!result.empty() && (result.back() == L' ' || result.back() == L'.')) result.pop_back();
    while (!result.empty() && (result.front() == L' ' || result.front() == L'.')) result.erase(result.begin());
    if (result.size() > max_name) return {};
    auto stem = result.substr(0, result.find(L'.'));
    for (auto& c : stem) c = static_cast<wchar_t>(std::towupper(static_cast<wint_t>(c)));
    const bool numbered = stem.size() == 4 && (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) && stem[3] >= L'0' && stem[3] <= L'9';
    if (numbered || stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL") return {}; // Windows' devices.
    return result;
}

fs::path target(const fs::path& folder, const Rom& rom) { return folder / rom.file; }

Error download(const Server& server, const Rom& rom, const fs::path& folder, const Services& services,
               const Cancelled& cancelled, const std::function<void(const Progress&)>& progress) {
    const auto stopped = [&] { return cancelled && cancelled(); };
    // What it is made of now: the list may be old.
    const auto about = services.call(server.address + L"/api/roms/" + std::to_wstring(rom.id), authorization(server), nullptr, 16 * 1024 * 1024);
    if (about.status != 200) return failure(about.status);
    const auto detail = parsed(about, 16 * 1024 * 1024);
    const auto* files = detail ? detail->get("files") : nullptr;
    if (!files || files->elements.empty()) return Error::missing;
    const bool several = files->elements.size() > 1;
    uint64_t total = 0;
    for (const auto& file : files->elements) total += static_cast<uint64_t>(whole(file, "file_size_bytes"));
    const auto single = several ? std::wstring{} : safeFile(wideLenient(text(files->elements.front(), "file_name")));
    if (!several && single.empty()) return Error::damaged;

    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) return Error::storage;
    if (const auto space = fs::space(folder, ec); !ec && total > space.available / (several ? 2 : 1)) { fs::remove(folder, ec); return Error::space; } // Unpacking needs room for both.
    // Beside the games, under a name no emulator takes for one; a broken transfer goes on from here.
    const auto waiting = folder / L".launchme-romm";
    const auto archive = waiting / (std::to_wstring(rom.id) + L".download");
    fs::create_directories(waiting, ec);
    if (ec) return Error::storage;
    const auto tidy = [&] { std::error_code gone; fs::remove(waiting, gone); }; // Only when it is empty.
    const auto drop = [&] { std::error_code gone; fs::remove(archive, gone); fs::remove(archive.wstring() + L".part", gone); tidy(); };
    const auto name = utf8Lenient(rom.file);
    std::wstring escaped;
    for (const unsigned char c : name) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.') escaped += static_cast<wchar_t>(c);
        else escape(escaped, c);
    }
    if (progress) progress({0, total, false});
    const auto reply = services.download(server.address + L"/api/roms/" + std::to_wstring(rom.id) + L"/content/" + escaped,
        L"Authorization: Bearer " + wideLenient(server.token) + L"\r\n", archive, max_file, [&](uint64_t done) {
            if (stopped()) return false;
            if (progress) progress({total ? std::min(done, total) : done, total, false});
            return true;
        });
    if (stopped()) { drop(); return Error::cancelled; }
    if (reply.status != 200) { tidy(); return failure(reply.status); }
    if (!several) {
        if (const auto size = fs::file_size(archive, ec); ec || (total && size != total)) { drop(); return Error::damaged; }
        // A game that is one file in a folder of its own keeps that folder.
        auto place = target(folder, rom);
        if (flag(*detail, "has_nested_single_file") && single != rom.file) { fs::create_directories(place, ec); place /= single; }
        if (!atomic_file::replace(archive, place)) { drop(); return Error::storage; }
        tidy();
        return Error::none;
    }
    if (progress) progress({total, total, true});
    const auto unpacked = waiting / std::to_wstring(rom.id);
    fs::remove_all(unpacked, ec);
    fs::create_directories(unpacked, ec);
    const bool whole_game = !ec && unpack::zip(archive, {}, unpacked, stopped);
    const auto place = target(folder, rom);
    bool done = false;
    if (whole_game && !stopped()) {
        if (fs::exists(place, ec)) done = unpack::merge(unpacked, place);
        else { fs::rename(unpacked, place, ec); done = !ec; }
    }
    fs::remove_all(unpacked, ec);
    drop();
    return done ? Error::none : stopped() ? Error::cancelled : whole_game ? Error::storage : Error::damaged;
}

std::vector<uint8_t> picture(const Server& server, const std::string& cover, const Services& services) {
    if (!cover.starts_with("romm:/") || !server.connected()) return {};
    std::wstring path;
    for (const unsigned char c : std::string_view(cover).substr(5)) { if (c <= ' ' || c > '~') escape(path, c); else path += static_cast<wchar_t>(c); }
    const auto reply = services.call(server.address + path, L"Authorization: Bearer " + wideLenient(server.token) + L"\r\nAccept: image/png,image/jpeg\r\n", nullptr, 8 * 1024 * 1024);
    if (reply.status != 200 || reply.truncated || reply.body.size() < 128) return {};
    const bool known = (reply.body[0] == 0x89 && reply.body[1] == 'P') || (reply.body[0] == 0xff && reply.body[1] == 0xd8);
    return known ? reply.body : std::vector<uint8_t>{};
}
}
