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
        if (const auto* md5 = item.get("md5_hash"); md5 && md5->type == json::Value::Type::string && md5->text.size() == 32 &&
            md5->text.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) u.md5 = ascii_text::lower(md5->text);
        u.build = numField(item, "build_id");
        if (u.id) out.push_back(std::move(u));
    }
    return out;
}

int uploadScore(const Upload& upload, GameSystem host) {
    const bool native = host == GameSystem::mac ? upload.p_osx : host == GameSystem::gnu_linux ? upload.p_linux : upload.p_windows;
    const bool any = upload.p_windows || upload.p_linux || upload.p_osx;
    const std::string low = ascii_text::lower(text_encoding::utf8Lenient(upload.filename));
    const auto has = [&](std::string_view part) { return low.find(part) != std::string::npos; };
    int score = native ? 120 : upload.p_windows ? 60 : any ? -200 : low.ends_with(".exe") ? 40 : 5; // Not labelled: perhaps.
    if (host == GameSystem::mac ? has("arm64") || has("silicon") || has("universal") : has("64")) score += 15;
    if (host != GameSystem::mac && (has("arm64") || has("aarch64"))) score -= 30;
    if (low.ends_with(".zip") || low.ends_with(".tar.gz") || low.ends_with(".tar.xz") || low.ends_with(".exe") || low.ends_with(".appimage") || low.ends_with(".dmg")) score += 10;
    // Beside the game rather than the game: music, books, packages of the system, setup programs.
    for (const auto* ending : {".pdf", ".mp3", ".ogg", ".flac", ".wav", ".png", ".jpg", ".txt", ".epub", ".apk", ".deb", ".rpm", ".html"}) if (low.ends_with(ending)) score -= 300;
    for (const auto* part : {"soundtrack", "artbook", "wallpaper", "manual", "source code"}) if (has(part)) score -= 300;
    for (const auto* word : {"ost", "music"}) // Whole words: "lost", "frost" are games.
        for (size_t at = low.find(word); at != std::string::npos; at = low.find(word, at + 1)) {
            const auto letter = [&](size_t i) { return i < low.size() && low[i] >= 'a' && low[i] <= 'z'; };
            if (!(at && letter(at - 1)) && !letter(at + std::string_view(word).size())) { score -= 300; break; }
        }
    if (has("setup") || has("installer")) score -= 35;
    if (has("demo")) score -= 20;
    return score;
}

std::optional<Upload> selectBestUpload(const std::vector<Upload>& uploads, GameSystem host) {
    const auto best = std::max_element(uploads.begin(), uploads.end(), [&](const Upload& a, const Upload& b) {
        return uploadScore(a, host) < uploadScore(b, host);
    });
    if (best == uploads.end() || uploadScore(*best, host) <= 0) return std::nullopt;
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
