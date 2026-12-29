#include "steam_screenshot_add.hpp"
#include "ascii_text.hpp"
#include "file_io.hpp"
#include "helper_process.hpp"
#include "text_encoding.hpp"
#include "../library/steam.hpp"

#ifdef _WIN32
#include <Windows.h>
#endif

#include <charconv>
#include <cstring>
#include <tuple>

namespace steam_screenshot {
namespace {
constexpr size_t max_bytes = 256u << 20;

uint32_t number(const std::wstring& text) {
    const auto plain = text_encoding::utf8Lenient(text);
    uint32_t value = 0;
    const auto [end, error] = std::from_chars(plain.data(), plain.data() + plain.size(), value);
    return error == std::errc{} && end == plain.data() + plain.size() ? value : 0;
}
}

bool accepts(const std::filesystem::path& file) {
    const auto extension = ascii_text::lower(text_encoding::utf8Lenient(file.extension().wstring()));
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg";
}

std::pair<uint32_t, uint32_t> pictureSize(std::span<const uint8_t> bytes) {
    const auto at = [&](size_t i) { return static_cast<uint32_t>(bytes[i]); };
    const auto pair = [&](size_t i) { return at(i) << 8 | at(i + 1); };
    if (bytes.size() >= 24 && at(0) == 0x89 && at(1) == 'P' && at(2) == 'N' && at(3) == 'G')
        return {pair(16) << 16 | pair(18), pair(20) << 16 | pair(22)};
    if (bytes.size() < 4 || at(0) != 0xff || at(1) != 0xd8) return {};
    for (size_t i = 2; i + 9 <= bytes.size();) { // The markers of a JPEG up to its frame header.
        if (at(i) != 0xff) return {};
        const auto marker = at(i + 1);
        if (marker == 0xff) { ++i; continue; }
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc) return {pair(i + 7), pair(i + 5)};
        if (pair(i + 2) < 2) return {};
        i += 2 + pair(i + 2);
    }
    return {};
}

std::vector<std::wstring> arguments(const Request& request) {
    return {host_argument, std::to_wstring(request.app), std::to_wstring(request.width), std::to_wstring(request.height), request.file.wstring()};
}

Request parse(const std::vector<std::wstring>& arguments) {
    if (arguments.size() != 5 || arguments[0] != host_argument) return {};
    Request request{number(arguments[1]), number(arguments[2]), number(arguments[3]), arguments[4]};
    if (!request.app || request.app >= 0x80000000u || !request.width || !request.height || !request.file.is_absolute() || !accepts(request.file)) return {};
    return request;
}

#if defined(_WIN32) && defined(_M_X64)
bool supported() { return true; }

Result add(const Request& asked) {
    auto request = asked;
    if (!request.width || !request.height)
        if (const auto bytes = file_io::readBytes(request.file, max_bytes); !bytes.empty()) std::tie(request.width, request.height) = pictureSize(bytes);
    if (parse(arguments(request)).file.empty()) return Result::refused;
    wchar_t self[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    if (!length || length >= std::size(self)) return Result::failed;
    const auto app = std::to_wstring(request.app);
    const auto until = GetTickCount64() + 30000;
    const auto ran = helper_process::run(self, {}, arguments(request), {{L"SteamAppId", app}, {L"SteamGameId", app}}, [until] { return GetTickCount64() > until; });
    if (!ran.started) return Result::failed;
    switch (ran.exit_code) {
    case 0: return ran.ok ? Result::added : Result::failed;
    case 3: return Result::no_steam;
    case 4: return Result::not_owned;
    case 5: return Result::refused;
    default: return Result::failed;
    }
}

namespace {
// The slots below are of versioned public interfaces (Steamworks SDK): they never move within a version.
template <class Return, class... Args> Return invoke(void* object, size_t slot, Args... args) {
    using Method = Return(__thiscall*)(void*, Args...);
    return reinterpret_cast<Method>((*static_cast<void***>(object))[slot])(object, args...);
}
struct Callback { int user; int id; const uint8_t* data; int size; };
struct Ready { uint32_t handle; int32_t result; }; // ScreenshotReady_t
constexpr int ready_id = 2301;

struct Client {
    HMODULE module = nullptr;
    void* client = nullptr;
    int pipe = 0, user = 0;
    ~Client() {
        if (client && pipe && user) invoke<void>(client, 4, pipe, user);
        if (client && pipe) invoke<bool>(client, 1, pipe);
        if (module) FreeLibrary(module);
    }
};
}

int runHost(const std::vector<std::wstring>& arguments) {
    const auto code = [](Result result) { return static_cast<int>(result); };
    const auto request = parse(arguments);
    std::error_code error;
    if (request.file.empty() || !std::filesystem::is_regular_file(request.file, error)) return code(Result::refused);
    const auto root = findSteamRoot();
    if (!root.is_absolute()) return code(Result::no_steam);
    Client steam;
    steam.module = LoadLibraryExW((root / L"steamclient64.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!steam.module) return code(Result::no_steam);
    const auto factory = reinterpret_cast<void* (__cdecl*)(const char*, int*)>(GetProcAddress(steam.module, "CreateInterface"));
    const auto next = reinterpret_cast<bool (__cdecl*)(int, Callback*, int*)>(GetProcAddress(steam.module, "Steam_BGetCallback"));
    const auto done = reinterpret_cast<void (__cdecl*)(int)>(GetProcAddress(steam.module, "Steam_FreeLastCallback"));
    if (!factory || !next || !done || !(steam.client = factory("SteamClient021", nullptr))) return code(Result::failed);
    // No pipe: Steam is closed, or runs as administrator and this process does not.
    if (!(steam.pipe = invoke<int>(steam.client, 0)) || !(steam.user = invoke<int>(steam.client, 2, steam.pipe))) return code(Result::no_steam);
    auto* utils = invoke<void*>(steam.client, 9, steam.pipe, "SteamUtils010");
    auto* apps = invoke<void*>(steam.client, 15, steam.user, steam.pipe, "STEAMAPPS_INTERFACE_VERSION008");
    auto* shots = invoke<void*>(steam.client, 18, steam.user, steam.pipe, "STEAMSCREENSHOTS_INTERFACE_VERSION003");
    if (!utils || !apps || !shots) return code(Result::failed);
    if (!invoke<bool>(apps, 6, request.app)) return code(Result::not_owned);        // BIsSubscribedApp
    if (invoke<uint32_t>(utils, 9) != request.app) return code(Result::failed);      // GetAppID: never into another game's.
    const auto file = text_encoding::utf8Lenient(request.file.wstring());
    const auto handle = invoke<uint32_t>(shots, 1, file.c_str(), static_cast<const char*>(nullptr), // Steam makes the small picture.
                                         static_cast<int>(request.width), static_cast<int>(request.height));
    if (!handle) return code(Result::refused);
    for (const auto until = GetTickCount64() + 20000; GetTickCount64() < until; Sleep(50)) {
        Callback message{};
        int call = 0;
        while (next(steam.pipe, &message, &call)) {
            Ready ready{};
            const bool ours = message.id == ready_id && message.data && message.size >= static_cast<int>(sizeof(ready));
            if (ours) memcpy(&ready, message.data, sizeof(ready));
            done(steam.pipe);
            if (ours && ready.handle == handle) return code(ready.result == 1 ? Result::added : Result::refused);
        }
    }
    return code(Result::failed);
}
#else
bool supported() { return false; }
Result add(const Request&) { return Result::failed; }
int runHost(const std::vector<std::wstring>&) { return static_cast<int>(Result::failed); }
#endif
}
