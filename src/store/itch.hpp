#pragma once
// itch.io API v2 client (https://api.itch.io):
// - Authenticated with the user's API key (Authorization header, stored encrypted via protected_file).
// - Paginated owned-keys library fetch (bounded to prevent runaway pagination).
// - Upload listing and best-upload selection for Windows or Linux (with Windows fallback for Proton).
// - Distinguishes 401 unauthorized (invalid/revoked key) from 403 scope_denied (key valid, endpoint
//   lacks scope such as game sessions) so callers degrade gracefully without signing the user out.
#include "../net/http.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace itch {

inline constexpr const wchar_t* api_base = L"https://api.itch.io";
inline constexpr size_t max_pages = 500;

struct ApiError {
    uint32_t status = 0;
    std::string message;
    bool unauthorized = false; // 401: bad/revoked API key
    bool scope_denied = false; // 403: valid key missing endpoint scope
    bool rate_limited = false; // 429
    bool ok() const { return status >= 200 && status < 300; }
};

struct OwnedGame {
    uint64_t game_id = 0;
    uint64_t download_key_id = 0;
    std::wstring title;
    std::wstring url;
    std::wstring cover_url;
    std::wstring short_text;
    bool p_windows = false;
    bool p_linux = false;
    bool p_osx = false;
};

struct Upload {
    uint64_t id = 0;
    std::wstring filename;
    std::wstring display_name;
    uint64_t size = 0;
    bool p_windows = false;
    bool p_linux = false;
    bool p_osx = false;
    std::string channel_name;
};

struct HttpCall {
    std::string method; // "GET" or "POST"
    std::wstring url;
    std::wstring headers;
    std::string body;
};

using Transport = std::function<HttpResponse(const HttpCall&)>;

// Fetches all owned games from /profile/owned-keys (paginated).
std::vector<OwnedGame> fetchOwnedGames(const std::string& api_key, ApiError& error, Transport transport = nullptr);

// Fetches available downloadable uploads for a game.
std::vector<Upload> fetchUploads(const std::string& api_key, uint64_t game_id, uint64_t download_key_id,
                                 ApiError& error, Transport transport = nullptr);

// Picks the best upload for the current OS (prefers native builds; on Linux falls back to Windows for Proton).
std::optional<Upload> selectBestUpload(const std::vector<Upload>& uploads, bool target_windows);

// Resolves a short-lived signed download URL for an upload without following external redirects automatically.
std::wstring resolveDownloadUrl(const std::string& api_key, uint64_t upload_id, uint64_t download_key_id,
                                ApiError& error, Transport transport = nullptr);

// Records a completed game session for playtime sync (degrades cleanly on 403 scope_denied).
bool recordGameSession(const std::string& api_key, uint64_t game_id, uint64_t duration_seconds,
                       ApiError& error, Transport transport = nullptr);

} // namespace itch
