#include "host_requests.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <system_error>

namespace plugins::host_requests {
using namespace wire;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
bool fileName(std::string_view name) { return packagePath(name) && name.find('/') == name.npos; }
}

bool allowed(std::string_view url, const std::vector<std::string>& hosts) {
    constexpr std::string_view scheme = "https://";
    if (!url.starts_with(scheme) || url.size() > 2048 || std::any_of(url.begin(), url.end(), [](unsigned char c) { return c <= 32 || c >= 127 || c == '"' || c == '\\'; })) return false;
    const auto rest = url.substr(scheme.size());
    std::string host(rest.substr(0, rest.find_first_of("/?#")));
    if (host.empty() || host.find_first_of("@:[]") != host.npos) return false;
    for (char& c : host) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return std::any_of(hosts.begin(), hosts.end(), [&](const std::string& one) { return host == one || (host.size() > one.size() && host.ends_with(one) && host[host.size() - one.size() - 1] == '.'); });
}

Batch parse(const json::Value& response, const Manifest& manifest) {
    Batch out;
    const auto* list = response.get("requests");
    if (!list) return out;
    require(list->type == json::Value::Type::array && !list->elements.empty() && list->elements.size() <= max_requests, "Invalid requests");
    std::set<std::string> ids, files;
    for (const auto& item : list->elements) {
        Request one{text(item, "id"), text(item, "url"), text(item, "body"), text(item, "file"), text(item, "sha256")};
        const auto method = text(item, "method");
        require(identifier(one.id) && ids.insert(one.id).second, "Invalid request ID");
        require(method.empty() || method == "GET" || method == "POST", "Invalid request method");
        one.post = method == "POST";
        require(allowed(one.url, manifest.network), "Address not in the plugin's network list");
        require(one.body.size() <= 64 * 1024 && (one.post || one.body.empty()), "Invalid request body");
        require(one.file.empty() || (!one.post && fileName(one.file) && files.insert(one.file).second), "Invalid file name");
        require(one.sha256.empty() || (one.sha256.size() == 64 && !one.file.empty()), "Invalid checksum");
        if (const auto& size = field(item, "size"); size.type == json::Value::Type::number) {
            require(size.numeric >= 1 && size.numeric <= static_cast<double>(max_file) && std::floor(size.numeric) == size.numeric, "Invalid size");
            one.size = static_cast<uint64_t>(size.numeric);
        }
        out.requests.push_back(std::move(one));
    }
    out.state = field(response, "state");
    require(encode(out.state).size() <= 64 * 1024, "State is too large");
    out.status = text_encoding::wideLenient(text(response, "status")).substr(0, 256);
    return out;
}

json::Value perform(const Batch& batch, const std::filesystem::path& data, const Transport& transport, const std::function<void(uint64_t, uint64_t)>& progress) {
    auto responses = json::array();
    uint64_t whole = 0, done = 0;
    for (const auto& one : batch.requests) whole += one.size;
    for (const auto& one : batch.requests) {
        auto answer = object();
        answer.properties["id"] = string(one.id);
        bool ok = false;
        if (one.file.empty()) {
            const auto [status, body] = transport.text(one);
            ok = status >= 200 && status < 300;
            answer.properties["status"] = json::number(status);
            const bool readable = body.size() <= max_text && (body.empty() || !text_encoding::wide(body).empty());
            answer.properties["body"] = string(readable ? body : std::string{});
            ok = ok && readable;
        } else {
            const auto file = data / std::filesystem::path(one.file); // ASCII (packagePath).
            std::error_code ec;
            const auto part = std::filesystem::path(file).concat(".part"); // Of another download under the same name: never continued.
            std::filesystem::remove(file, ec);
            std::filesystem::remove(part, ec);
            ok = transport.file(one, file, [&](uint64_t arrived) { if (progress) progress(done + std::min(arrived, one.size ? one.size : arrived), whole); });
            const auto size = std::filesystem::file_size(file, ec);
            ok = ok && !ec && (!one.size || size == one.size) && size <= max_file &&
                (one.sha256.empty() || hashing::fileHex(hashing::Algorithm::sha256, file) == one.sha256);
            if (!ok) { std::filesystem::remove(file, ec); std::filesystem::remove(part, ec); }
            answer.properties["file"] = string(one.file);
        }
        done += one.size;
        answer.properties["ok"] = boolean(ok);
        responses.elements.push_back(std::move(answer));
    }
    return responses;
}
} // namespace plugins::host_requests
