#pragma once
// Sunshine / Apollo streaming host sync client:
// - Talks to Sunshine (HTTP Basic Auth, index-based /api/apps) or Apollo (/api/login session cookie,
//   UUID-based apps) over local/LAN HTTPS (self-signed certs allowed strictly on loopback/LAN).
// - Computes a non-destructive sync diff (only touches apps tracked as Launchme-managed, leaving
//   all manual user apps in Sunshine/Apollo untouched).
// - Supports PIN pairing (/api/pin) and paired client management (/api/clients/list, /api/clients/unpair).
#include "http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sunshine {

enum class HostKind { unknown, sunshine, apollo };

struct Login {
    std::string username;
    std::string password;
};

struct AppEntry {
    std::string id;        // Launchme stable key (e.g. "launchme:tv" or gameKey)
    std::string uuid;      // Apollo UUID (empty on Sunshine)
    int index = -1;        // Sunshine array index
    std::wstring name;
    std::wstring cmd;
    std::wstring working_dir;
    std::wstring image_path;
    std::vector<std::wstring> detached; // Detached commands (URIs / store clients).
    bool virtual_display = false;       // Apollo virtual display flag.
};

struct ClientEntry {
    std::string uuid;
    std::wstring name;
};

struct Request {
    std::string method; // "GET", "POST", "DELETE"
    std::wstring url;
    std::wstring headers;
    std::string body;
};

struct Reply {
    uint32_t status = 0;
    std::string body;
    std::string set_cookie;
};

using Transport = std::function<Reply(const Request&)>;

struct Session {
    std::wstring base_url; // e.g. L"https://127.0.0.1:47990"
    HostKind kind = HostKind::unknown;
    Login login;
    std::string cookie;    // Apollo session cookie when kind == apollo
    std::string error;
    bool ok() const { return kind != HostKind::unknown && error.empty(); }
};

struct SyncPlan {
    std::vector<AppEntry> to_upsert;
    bool conflict = false;
    std::vector<AppEntry> to_remove; // Only previously Launchme-managed apps removed from selection.
};

std::string base64Encode(std::string_view bytes);

// Connects and probes Basic auth (Sunshine) vs /api/login cookie (Apollo).
Session connect(const std::wstring& base_url, const Login& login, Transport transport = nullptr);

// Lists existing apps from /api/apps.
std::optional<std::vector<AppEntry>> listApps(const Session& session, Transport transport = nullptr);

// Computes non-destructive sync diff: preserves every foreign app already on the host.
SyncPlan buildSyncPlan(const std::vector<AppEntry>& existing,
                       const std::vector<AppEntry>& desired,
                       const std::set<std::wstring>& previously_managed_names);

// Serializes an AppEntry to Sunshine/Apollo's /api/apps POST JSON payload.
std::string serializeAppPayload(const AppEntry& app, HostKind kind);

// Executes a SyncPlan (upserts then removes managed apps). Returns number of applied operations.
int applySyncPlan(const Session& session, const SyncPlan& plan, Transport transport = nullptr, std::string* error = nullptr);

inline constexpr char shortcut_conflict[] = "Shortcut name in use or changed on the host";
inline constexpr char shortcut_list_error[] = "Cannot read the host application list";

// Only change an entry whose host and saved identity match this shortcut.
// An empty desired list means removal. Returns an error message on failure.
std::string syncShortcut(const Session& session, const std::filesystem::path& directory,
                         const std::string& id, const std::wstring& name,
                         const std::vector<AppEntry>& desired, Transport transport = nullptr);

// Pairs a Moonlight / Artemis client with the host via POST /api/pin.
bool pairPin(const Session& session, const std::string& pin, const std::string& client_name = {},
             Transport transport = nullptr, std::string* error = nullptr);

// Lists currently paired clients (GET /api/clients/list).
std::optional<std::vector<ClientEntry>> listClients(const Session& session, Transport transport = nullptr);

// Unpairs a client by UUID (POST /api/clients/unpair).
bool unpairClient(const Session& session, const std::string& uuid, Transport transport = nullptr, std::string* error = nullptr);

// Uploads a PNG cover to the host via POST /api/covers/upload and returns the host-side file path.
std::optional<std::wstring> uploadCover(const Session& session, const std::string& key,
                                        std::span<const uint8_t> png_bytes,
                                        Transport transport = nullptr, std::string* error = nullptr);

// True when base_url targets the local machine (127.0.0.1, localhost, ::1).
bool isLocalHostUrl(std::wstring_view base_url);

} // namespace sunshine
