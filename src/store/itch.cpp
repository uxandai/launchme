#include "itch.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

namespace itch {
namespace {

HttpResponse defaultTransport(const HttpCall& call) {
    const std::string* body = call.method == "POST" ? &call.body : nullptr;
    return httpApi(call.url, call.headers, body, 8u * 1024 * 1024, 20000);
}

std::wstring authHeaders(const std::string& api_key, bool json_body = false) {
    std::wstring h = L"Authorization: " + text_encoding::wideLenient(api_key) + L"\r\nAccept: application/json\r\n";
    if (json_body) h += L"Content-Type: application/json\r\n";
    return h;
}

void classifyError(const HttpResponse& resp, ApiError& err) {
    err = {};
    err.status = resp.status;
    if (resp.status == 401) err.unauthorized = true;
    else if (resp.status == 403) err.scope_denied = true;
    else if (resp.status == 429) err.rate_limited = true;
    if (!resp.body.empty()) {
        const std::string text(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
        if (const auto root = json::parse(text)) {
            if (const auto* errs = root->get("errors"); errs && errs->type == json::Value::Type::array && !errs->elements.empty()) {
                if (errs->elements.front().type == json::Value::Type::string) err.message = errs->elements.front().text;
            }
        }
    }
    if (err.message.empty() && !err.ok()) err.message = "HTTP " + std::to_string(resp.status);
}

uint64_t numField(const json::Value& obj, const char* key) {
    const auto* v = obj.get(key);
    return v && v->type == json::Value::Type::number && v->numeric >= 0 ? static_cast<uint64_t>(v->numeric) : 0;
}

std::wstring strField(const json::Value& obj, const char* key) {
    const auto* v = obj.get(key);
    return v && v->type == json::Value::Type::string ? text_encoding::wideLenient(v->text) : std::wstring{};
}

bool boolField(const json::Value& obj, const char* key) {
    const auto* v = obj.get(key);
    return v && v->type == json::Value::Type::boolean && v->flag;
}

bool traitHas(const json::Value& obj, std::string_view trait) {
    const auto* traits = obj.get("traits");
    if (!traits || traits->type != json::Value::Type::array) return false;
    for (const auto& t : traits->elements) {
        if (t.type == json::Value::Type::string && t.text == trait) return true;
    }
    return false;
}

} // namespace

std::vector<OwnedGame> fetchOwnedGames(const std::string& api_key, ApiError& error, Transport transport) {
    error = {};
    if (api_key.empty()) { error.status = 401; error.unauthorized = true; error.message = "Missing API key"; return {}; }
    const auto send = transport ? transport : Transport(defaultTransport);
    std::vector<OwnedGame> out;

    for (size_t page = 1; page <= max_pages; ++page) {
        const std::wstring url = std::wstring(api_base) + L"/profile/owned-keys?page=" + std::to_wstring(page);
        const auto resp = send({"GET", url, authHeaders(api_key), {}});
        classifyError(resp, error);
        if (!error.ok()) return out;

        const std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
        const auto root = json::parse(body);
        if (!root) { error.status = 500; error.message = "Invalid JSON"; return out; }
        const auto* keys = root->get("owned_keys");
        if (!keys || keys->type != json::Value::Type::array || keys->elements.empty()) break;

        for (const auto& entry : keys->elements) {
            const auto* game = entry.get("game");
            if (!game || game->type != json::Value::Type::object) continue;
            OwnedGame g;
            g.download_key_id = numField(entry, "id");
            g.game_id = numField(*game, "id");
            g.title = strField(*game, "title");
            g.url = strField(*game, "url");
            g.cover_url = strField(*game, "cover_url");
            g.short_text = strField(*game, "short_text");
            g.p_windows = boolField(*game, "p_windows") || traitHas(*game, "p_windows");
            g.p_linux = boolField(*game, "p_linux") || traitHas(*game, "p_linux");
            g.p_osx = boolField(*game, "p_osx") || traitHas(*game, "p_osx");
            if (g.game_id && !g.title.empty()) out.push_back(std::move(g));
        }

        const uint64_t per_page = numField(*root, "per_page");
        if (per_page > 0 && keys->elements.size() < per_page) break;
    }
    return out;
}

std::vector<Upload> fetchUploads(const std::string& api_key, uint64_t game_id, uint64_t download_key_id,
                                 ApiError& error, Transport transport) {
    error = {};
    const auto send = transport ? transport : Transport(defaultTransport);
    std::wstring url = std::wstring(api_base) + L"/games/" + std::to_wstring(game_id) + L"/uploads";
    if (download_key_id) url += L"?download_key_id=" + std::to_wstring(download_key_id);
    const auto resp = send({"GET", url, authHeaders(api_key), {}});
    classifyError(resp, error);
    if (!error.ok()) return {};

    const std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
    const auto root = json::parse(body);
    if (!root) return {};
    const auto* uploads = root->get("uploads");
    if (!uploads || uploads->type != json::Value::Type::array) return {};

    std::vector<Upload> out;
    for (const auto& item : uploads->elements) {
        if (item.type != json::Value::Type::object) continue;
        Upload u;
        u.id = numField(item, "id");
        u.filename = strField(item, "filename");
        u.display_name = strField(item, "display_name");
        u.size = numField(item, "size");
        u.p_windows = boolField(item, "p_windows") || traitHas(item, "p_windows");
        u.p_linux = boolField(item, "p_linux") || traitHas(item, "p_linux");
        u.p_osx = boolField(item, "p_osx") || traitHas(item, "p_osx");
        if (const auto* ch = item.get("channel_name"); ch && ch->type == json::Value::Type::string) u.channel_name = ch->text;
        if (u.id) out.push_back(std::move(u));
    }
    return out;
}

std::optional<Upload> selectBestUpload(const std::vector<Upload>& uploads, bool target_windows) {
    if (uploads.empty()) return std::nullopt;
    auto score = [&](const Upload& u) -> int {
        int s = 0;
        const std::string low = ascii_text::lower(text_encoding::utf8Lenient(u.filename));
        if (target_windows) {
            if (u.p_windows) s += 100;
            else if (u.p_linux || u.p_osx) s -= 100;
        } else {
            if (u.p_linux) s += 120;
            else if (u.p_windows) s += 60; // Playable via Proton/Wine.
            else if (u.p_osx) s -= 100;
        }
        if (low.find("64") != std::string::npos || low.find("x86_64") != std::string::npos) s += 15;
        if (low.ends_with(".zip") || low.ends_with(".tar.gz") || low.ends_with(".exe") || low.ends_with(".appimage")) s += 10;
        if (low.find("ost") != std::string::npos || low.find("soundtrack") != std::string::npos || low.ends_with(".pdf")) s -= 80;
        return s;
    };
    const auto best = std::max_element(uploads.begin(), uploads.end(), [&](const Upload& a, const Upload& b) {
        return score(a) < score(b);
    });
    return *best;
}

std::wstring resolveDownloadUrl(const std::string& api_key, uint64_t upload_id, uint64_t download_key_id,
                                ApiError& error, Transport transport) {
    error = {};
    const auto send = transport ? transport : Transport(defaultTransport);
    std::wstring url = std::wstring(api_base) + L"/uploads/" + std::to_wstring(upload_id) + L"/download";
    if (download_key_id) url += L"?download_key_id=" + std::to_wstring(download_key_id);
    const auto resp = send({"GET", url, authHeaders(api_key), {}});
    if ((resp.status == 301 || resp.status == 302 || resp.status == 303 || resp.status == 307) && !resp.location.empty()) {
        error.status = 200;
        return resp.location;
    }
    classifyError(resp, error);
    if (!error.ok()) return {};
    const std::string body(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
    if (const auto root = json::parse(body)) {
        return strField(*root, "url");
    }
    return {};
}

bool recordGameSession(const std::string& api_key, uint64_t game_id, uint64_t duration_seconds,
                       ApiError& error, Transport transport) {
    error = {};
    if (api_key.empty() || !game_id || !duration_seconds) return false;
    const auto send = transport ? transport : Transport(defaultTransport);
    const std::wstring url = std::wstring(api_base) + L"/profile/game-sessions";
    const std::string payload = "{\"game_id\":" + std::to_string(game_id) +
                                ",\"seconds_run\":" + std::to_string(duration_seconds) + "}";
    const auto resp = send({"POST", url, authHeaders(api_key, true), payload});
    classifyError(resp, error);
    return error.ok();
}

} // namespace itch
