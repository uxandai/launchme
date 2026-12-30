// Controllers retain hardware ownership. Never apply the unrelated parts of an HHD preset.
#include "cooling.hpp"
#include "text_encoding.hpp"
#include "../net/json.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#elif defined(__linux__)
#include <curl/curl.h>
#endif

namespace cooling {
namespace fs = std::filesystem;
namespace {
bool valid(const std::string& name) {
    return !name.empty() && name.size() <= 512 && name.find_first_of("\r\n\0", 0, 3) == std::string::npos;
}
std::string urlName(const std::string& name) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : name) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// Unknown devices and partial manual curves must not inherit points from another game.
std::string fanOnly(const std::string& body) {
    const auto doc = json::parse(body);
    const auto* node = doc ? &*doc : nullptr;
    for (const char* key : {"tdp", "asus", "fan"}) if (node) node = node->get(key);
    if (!node || !node->get("mode")) return {};
    const auto mode = node->get("mode")->stringOr();
    auto fan = json::object();
    if (mode == "manual") {
        const auto* curve = node->get("manual");
        if (!curve) return {};
        auto points = json::object();
        for (int t = 30; t <= 100; t += 10) {
            const auto key = "st" + std::to_string(t);
            const auto* v = curve->get(key);
            if (!v || v->type != json::Value::Type::number || v->numeric < 0 || v->numeric > 100 || std::floor(v->numeric) != v->numeric) return {};
            points.properties[key] = *v;
        }
        fan.properties["manual"] = std::move(points);
    } else if (mode != "disabled") return {};
    fan.properties["mode"] = json::string(mode);
    return R"({"tdp":{"asus":{"fan":)" + json::serialize(fan) + "}}}";
}
std::string hhdProfile(const Request& request, const std::string& name) {
    return valid(name) ? fanOnly(request("profile/get?profile=" + urlName(name), {})) : std::string{};
}
#ifdef __linux__
std::string hhd(const std::string& path, const std::string& body) {
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    if (!curl) return {};
    auto* handle = curl.get();
    const auto url = "http://localhost/api/v1/" + path;
    if (curl_easy_setopt(handle, CURLOPT_UNIX_SOCKET_PATH, "/run/hhd/api") != CURLE_OK) return {};
    curl_easy_setopt(handle, CURLOPT_PROXY, "");
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 1800L);
    std::string out;
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, +[](char* data, size_t size, size_t n, void* dest) -> size_t {
        auto& text = *static_cast<std::string*>(dest);
        if (size * n > 2 * 1024 * 1024 - text.size()) return 0;
        text.append(data, size * n);
        return size * n;
    });
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(curl_slist_append(nullptr, "Content-Type: application/json"), curl_slist_free_all);
    if (!body.empty()) {
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers.get());
        curl_easy_setopt(handle, CURLOPT_POSTFIELDS, body.c_str());
    }
    long status = 0;
    if (curl_easy_perform(handle) != CURLE_OK || curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK || status != 200) return {};
    return out;
}
#elif defined(_WIN32)
// A running portable copy takes precedence over an installed one.
fs::path program() {
    wchar_t path[32768];
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
            if (_wcsicmp(entry.szExeFile, L"FanControl.exe")) continue;
            const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (!process) continue;
            DWORD length = static_cast<DWORD>(std::size(path));
            const bool found = QueryFullProcessImageNameW(process, 0, path, &length) != 0;
            CloseHandle(process);
            if (found) { CloseHandle(snapshot); return path; }
        }
        CloseHandle(snapshot);
    }
    for (const auto* key : {L"LAUNCHME_FANCONTROL", L"ProgramFiles", L"ProgramFiles(x86)", L"LOCALAPPDATA"}) {
        const auto length = GetEnvironmentVariableW(key, path, static_cast<DWORD>(std::size(path)));
        if (!length || length >= std::size(path)) continue;
        for (const auto* dir : {L"FanControl", L"Fan Control", L"Programs\\FanControl", L""}) {
            const auto file = fs::path(path) / dir / L"FanControl.exe";
            std::error_code ec;
            if (file.is_absolute() && fs::is_regular_file(file, ec)) return file;
        }
    }
    return {};
}
#endif
} // namespace

Catalog configurations(const fs::path& directory) {
    Catalog out{"fancontrol", {}};
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& file = it->path();
        if (file.extension() != ".json" || !it->is_regular_file(ec) || it->is_symlink(ec)) continue;
        const auto name = text_encoding::utf8Lenient(file.stem().wstring());
        if (valid(name) && name.front() != '-' && name.find_first_of("/\\\":") == std::string::npos) out.names.push_back(name);
    }
    std::sort(out.names.begin(), out.names.end());
    return out;
}

Catalog hhdProfiles(const Request& request) {
    Catalog out{"hhd", {}};
    if (fanOnly(request("state", {})).empty()) return out;
    const auto list = json::parse(request("profile/list", {}));
    if (!list) return out;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    for (const auto& entry : list->elements) {
        if (std::chrono::steady_clock::now() >= until || out.names.size() >= 128) break;
        const auto name = entry.stringOr();
        if (!hhdProfile(request, name).empty()) out.names.push_back(name);
    }
    return out;
}
Result hhdApply(const Request& request, const std::string& profile, const std::string& restore) {
    const auto before = fanOnly(request("state", {}));
    if (before.empty()) return {};
    const auto patch = restore.empty() ? hhdProfile(request, profile) : fanOnly(restore);
    if (patch.empty()) return {};
    return {before == patch || fanOnly(request("state", patch)) == patch, before};
}
Catalog discover() {
#ifdef _WIN32
    const auto file = program();
    if (!file.empty()) return configurations(file.parent_path() / L"Configurations");
#elif defined(__linux__)
    return hhdProfiles(hhd);
#endif
    return {};
}
Result apply(const Choice& choice, const std::string& restore) {
#ifdef _WIN32
    if (choice.provider != "fancontrol" || !restore.empty()) return {};
    const auto file = program();
    if (file.empty()) return {};
    const auto folder = file.parent_path();
    const auto names = configurations(folder / L"Configurations").names;
    if (std::find(names.begin(), names.end(), choice.during) == names.end()) return {};
    const auto args = L"-c \"" + text_encoding::wide(choice.during) + L".json\" -m";
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpFile = file.c_str(); info.lpParameters = args.c_str(); info.lpDirectory = folder.c_str();
    info.nShow = SW_SHOWMINNOACTIVE;
    return {ShellExecuteExW(&info) != 0, {}};
#elif defined(__linux__)
    if (choice.provider == "hhd") return hhdApply(hhd, choice.during, restore);
#endif
    return {};
}
} // namespace cooling
