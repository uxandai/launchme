#pragma once
// A RomM server (https://github.com/rommapp/romm): the player's own ROM library on another machine. launchme
// signs in with the pairing code RomM shows for a client token, lists the games and brings one into the ROM
// folder, where the emulation library finds it. Nothing is ever changed on the server. Worker threads only.
#include "../net/http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace romm {
inline constexpr size_t max_roms = 60000;

struct Server {
    std::wstring address; // "http://nas:8080", without a slash at the end.
    std::string token;
    bool connected() const { return !address.empty() && !token.empty(); }
};
// "nas:8080" -> "http://nas:8080" (https outside the home network); empty for what is no address.
std::wstring normalizedAddress(std::wstring_view typed);
// "js7z-awzw " -> "JS7ZAWZW"; empty for what is no code.
std::string normalizedCode(std::wstring_view typed);
// Both kept as one secret.
std::wstring pack(const Server& server);
Server unpack(std::wstring_view secret);

struct Platform {
    int id = 0;
    std::string slug, folder; // RomM's name of the console and its folder there.
    std::wstring name;
};
struct Rom {
    int64_t id = 0;
    int platform = 0;
    std::wstring file, name; // Its file, or the folder of a game in several files.
    uint64_t size = 0;
    std::string cover;       // "romm:<path on the server>" or an https address; empty: none.
    std::string updated;
};
struct Library {
    std::string version;
    std::vector<Platform> platforms;
    std::vector<Rom> roms;   // By name.
    const Platform* platform(int id) const;
    const Rom* rom(int64_t id) const;
};

// The ROM folder's names ("psx") a console may have, the likeliest first.
std::vector<std::wstring> systemNames(const Platform& platform);

enum class Error { none, unreachable, not_romm, code, refused, missing, damaged, space, storage, cancelled };

using Cancelled = std::function<bool()>;
struct Services {
    std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, const std::string* body, size_t max_bytes)> call;
    // Streams a file; `arrived` hears of every piece and stops the transfer by returning false.
    std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, const std::filesystem::path& file, uint64_t max_bytes,
                               const std::function<bool(uint64_t)>& arrived)> download;
};
Services systemServices();

// Trades the pairing code for a token of launchme's own.
Error pair(const std::wstring& address, const std::string& code, Server& server, const Services& services);
Error fetch(const Server& server, Library& library, const Services& services, const Cancelled& cancelled = {});
std::string serialize(const Library& library, const Server& server);
// The copy kept for a server that is away now; nullopt for another server's or a damaged one.
std::optional<Library> parse(std::string_view text, const Server& server);

// A file name from the server as one safe component of a path; empty when nothing of it can be used.
std::wstring safeFile(std::wstring_view name);
// Where the game lies once it is here.
std::filesystem::path target(const std::filesystem::path& folder, const Rom& rom);
struct Progress { uint64_t done = 0, total = 0; bool unpacking = false; };
// The game's file, or its folder when it has several, into `folder` (the console's in the ROM folder).
Error download(const Server& server, const Rom& rom, const std::filesystem::path& folder, const Services& services,
               const Cancelled& cancelled, const std::function<void(const Progress&)>& progress);
// A cover: JPEG or PNG bytes, empty when there is none.
std::vector<uint8_t> picture(const Server& server, const std::string& cover, const Services& services);
}
