#pragma once
// What a plugin asks Launchme to fetch for it (SDK 2, docs/plugins/API.md "Requests"): its answer carries `requests` instead of a
// result, Launchme performs them on a worker of its own and calls the same command again with `responses`. So a plugin
// needs no network code, no large download holds up the other plugins, and it reaches only the sites its manifest names.
#include "manifest.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace plugins::host_requests {
inline constexpr size_t max_requests = 8, max_text = 1024 * 1024;
inline constexpr uint64_t max_file = 8ull * 1024 * 1024 * 1024;
inline constexpr int max_rounds = 8;

struct Request {
    std::string id, url, body, file, sha256; // file: a name in the plugin's own folder; empty: the answer as text.
    uint64_t size = 0;                       // Known beforehand: the progress is shown and another size refused.
    bool post = false;
};
struct Batch {
    std::vector<Request> requests;
    json::Value state;   // Given back as it is.
    std::wstring status; // Shown meanwhile.
    bool empty() const { return requests.empty(); }
};
// Throws (a protocol error, as every other broken answer) for a site not in the manifest, a path out of the folder, too many…
Batch parse(const json::Value& response, const Manifest& manifest);
bool allowed(std::string_view url, const std::vector<std::string>& hosts); // https, one of the hosts or below it, no port, no name in it.

struct Transport {
    // The answer's text and status; a file of `size` (0: unknown) into `file`, `arrived` heard as it comes.
    std::function<std::pair<int, std::string>(const Request&)> text;
    std::function<bool(const Request&, const std::filesystem::path& file, const std::function<void(uint64_t)>& arrived)> file;
};
// `responses`: [{"id","ok","status","body"|"file"}].
json::Value perform(const Batch& batch, const std::filesystem::path& data, const Transport& transport, const std::function<void(uint64_t now, uint64_t whole)>& progress = {});
} // namespace plugins::host_requests
