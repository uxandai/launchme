#include "ubisoft_prefix.hpp"
#include "installed_program.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include <algorithm>

namespace ubisoft {
namespace {
std::string lower(std::string_view text) {
    std::string result(text);
    for (char& ch : result) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    return result;
}
// A Windows path as a file here: the prefix's own dosdevices link names each drive.
std::filesystem::path unixPath(const std::filesystem::path& wine, std::string path) {
    if (path.size() < 3 || path[1] != ':') return {};
    std::replace(path.begin(), path.end(), '\\', '/');
    const auto drive = lower(path.substr(0, 2));
    std::error_code ec;
    auto root = std::filesystem::canonical(wine / "dosdevices" / drive, ec);
    if (ec) { if (drive != "c:") return {}; root = wine / "drive_c"; }
    const auto rest = path.substr(3);
    return rest.empty() ? root : installed_program::onDisk(root, rest);
}
}

std::vector<std::pair<std::string, std::string>> registryInstalls(std::string_view registry) {
    std::vector<std::pair<std::string, std::string>> result;
    constexpr std::string_view keys[] = {"software\\\\wow6432node\\\\ubisoft\\\\launcher\\\\installs\\\\", "software\\\\ubisoft\\\\launcher\\\\installs\\\\"};
    std::string id;
    for (size_t at = 0; at < registry.size() && result.size() < 4096;) {
        const auto end = std::min(registry.find('\n', at), registry.size());
        auto line = registry.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.starts_with('[')) {
            id.clear();
            if (line.size() > 160) continue;
            const auto name = lower(line.substr(1, line.find(']') == std::string_view::npos ? 0 : line.find(']') - 1));
            for (const auto key : keys)
                if (name.starts_with(key) && name.size() > key.size() && name.size() <= key.size() + 10 &&
                    std::all_of(name.begin() + static_cast<std::ptrdiff_t>(key.size()), name.end(), [](char ch) { return ch >= '0' && ch <= '9'; }))
                    id = name.substr(key.size());
            continue;
        }
        if (id.empty() || !lower(line.substr(0, 14)).starts_with("\"installdir\"=\"") || line.back() != '"') continue;
        std::string value;
        const auto text = line.substr(14, line.size() - 15);
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\\' && i + 1 < text.size()) ++i; // Wine writes "\\\\" for a backslash.
            value += text[i];
        }
        if (std::none_of(result.begin(), result.end(), [&](const auto& item) { return item.first == id; })) result.emplace_back(id, std::move(value));
    }
    return result;
}

PrefixClient prefixClient(const std::vector<std::filesystem::path>& prefixes) {
    std::error_code ec;
    for (const auto& prefix : prefixes) for (const auto& wine : {prefix, prefix / "pfx"}) {
        const auto folder = wine / "drive_c" / "Program Files (x86)" / "Ubisoft" / "Ubisoft Game Launcher";
        PrefixClient client;
        for (const auto* name : {"UbisoftConnect.exe", "upc.exe"})
            if (client.program.empty() && std::filesystem::is_regular_file(folder / name, ec)) client.program = folder / name;
        if (client.program.empty()) continue;
        size_t count = 0;
        for (std::filesystem::directory_iterator it(wine / "drive_c" / "users", ec), end; !ec && it != end && count++ < 64; it.increment(ec)) {
            const auto cache = it->path() / "AppData" / "Local" / "Ubisoft Game Launcher" / "cache";
            std::error_code missing;
            if (std::filesystem::is_directory(cache, missing)) client.caches.push_back(cache);
        }
        client.caches.push_back(folder / "cache");
        for (auto& [id, path] : registryInstalls(file_io::readText(wine / "system.reg", 256 * 1024 * 1024)))
            if (auto place = unixPath(wine, path); !place.empty()) client.installs.emplace_back(std::move(id), std::move(place));
        return client;
    }
    return {};
}
}
