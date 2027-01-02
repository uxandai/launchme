#include "sunshine.hpp"
#include "json.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <sstream>

namespace sunshine {
namespace {

std::string jsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: if (c >= 0x20) out.push_back(static_cast<char>(c)); break;
        }
    }
    return out;
}

std::wstring trimSlash(std::wstring url) {
    while (!url.empty() && url.back() == L'/') url.pop_back();
    return url;
}

Reply defaultTransport(const Request& req) {
    const std::wstring method_w = text_encoding::wideLenient(req.method.empty() ? "GET" : req.method);
    const std::string* body_ptr = (req.method == "POST" || req.method == "PUT") ? &req.body : nullptr;
    const auto resp = httpLanService(method_w.c_str(), req.url, req.headers, body_ptr, 2u * 1024 * 1024, 10000);
    Reply out;
    out.status = resp.status;
    out.body.assign(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
    out.set_cookie = resp.set_cookie;
    return out;
}

std::wstring authHeader(const Session& session) {
    if (session.kind == HostKind::apollo && !session.cookie.empty()) {
        return L"Cookie: " + text_encoding::wideLenient(session.cookie) + L"\r\nContent-Type: application/json\r\n";
    }
    const std::string cred = session.login.username + ":" + session.login.password;
    return L"Authorization: Basic " + text_encoding::wideLenient(base64Encode(cred)) + L"\r\nContent-Type: application/json\r\n";
}

} // namespace

std::string base64Encode(std::string_view bytes) {
    static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const uint32_t b0 = static_cast<unsigned char>(bytes[i]);
        const uint32_t b1 = i + 1 < bytes.size() ? static_cast<unsigned char>(bytes[i + 1]) : 0;
        const uint32_t b2 = i + 2 < bytes.size() ? static_cast<unsigned char>(bytes[i + 2]) : 0;
        const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(table[(triple >> 18) & 0x3F]);
        out.push_back(table[(triple >> 12) & 0x3F]);
        out.push_back(i + 1 < bytes.size() ? table[(triple >> 6) & 0x3F] : '=');
        out.push_back(i + 2 < bytes.size() ? table[triple & 0x3F] : '=');
    }
    return out;
}

Session connect(const std::wstring& base_url, const Login& login, Transport transport) {
    Session s;
    s.base_url = trimSlash(base_url);
    if (!s.base_url.empty() && s.base_url.find(L"://") == std::wstring::npos) {
        s.base_url = L"https://" + s.base_url;
    }
    s.login = login;
    if (s.base_url.empty()) { s.error = "Empty Sunshine/Apollo URL"; return s; }
    const auto send = transport ? transport : Transport(defaultTransport);

    // 1. Try Sunshine Basic Auth directly against /api/apps.
    s.kind = HostKind::sunshine;
    const auto probe = send({"GET", s.base_url + L"/api/apps", authHeader(s), {}});
    if (probe.status == 200) {
        // Newer Apollo builds also accept Basic auth; detect via UUIDs in /api/apps if present.
        if (const auto root = json::parse(probe.body)) {
            if (const auto* apps = root->get("apps"); apps && apps->type == json::Value::Type::array) {
                for (const auto& item : apps->elements) {
                    if (const auto* u = item.get("uuid"); u && u->type == json::Value::Type::string && !u->text.empty()) {
                        s.kind = HostKind::apollo;
                        break;
                    }
                }
            }
        }
        return s;
    }

    // 2. Fallback: Apollo session login at POST /api/login.
    if (probe.status == 401 || probe.status == 403 || probe.status == 302) {
        const std::string payload = "{\"username\":\"" + jsonEscape(login.username) +
                                    "\",\"password\":\"" + jsonEscape(login.password) + "\"}";
        const auto login_reply = send({"POST", s.base_url + L"/api/login", L"Content-Type: application/json\r\n", payload});
        if (login_reply.status == 200 && !login_reply.set_cookie.empty()) {
            s.kind = HostKind::apollo;
            s.cookie = login_reply.set_cookie;
            if (const size_t semi = s.cookie.find(';'); semi != std::string::npos) s.cookie.resize(semi);
            return s;
        }
        s.kind = HostKind::unknown;
        s.error = "Authentication refused by Sunshine/Apollo (HTTP " + std::to_string(login_reply.status ? login_reply.status : probe.status) + ")";
        return s;
    }

    s.kind = HostKind::unknown;
    s.error = "Host unreachable (HTTP " + std::to_string(probe.status) + ")";
    return s;
}

std::optional<std::vector<AppEntry>> listApps(const Session& session, Transport transport) {
    if (!session.ok()) return std::nullopt;
    const auto send = transport ? transport : Transport(defaultTransport);
    const auto reply = send({"GET", session.base_url + L"/api/apps", authHeader(session), {}});
    if (reply.status != 200) return std::nullopt;
    const auto root = json::parse(reply.body);
    if (!root) return std::nullopt;
    const auto* apps = root->get("apps");
    if (!apps || apps->type != json::Value::Type::array) return std::nullopt;

    std::vector<AppEntry> out;
    for (size_t i = 0; i < apps->elements.size(); ++i) {
        const auto& item = apps->elements[i];
        if (item.type != json::Value::Type::object) continue;
        AppEntry app;
        app.index = static_cast<int>(i);
        if (const auto* n = item.get("name"); n && n->type == json::Value::Type::string) app.name = text_encoding::wideLenient(n->text);
        if (const auto* c = item.get("cmd"); c && c->type == json::Value::Type::string) app.cmd = text_encoding::wideLenient(c->text);
        if (const auto* w = item.get("working-dir"); w && w->type == json::Value::Type::string) app.working_dir = text_encoding::wideLenient(w->text);
        if (const auto* img = item.get("image-path"); img && img->type == json::Value::Type::string) app.image_path = text_encoding::wideLenient(img->text);
        if (const auto* u = item.get("uuid"); u && u->type == json::Value::Type::string) app.uuid = u->text;
        if (const auto* d = item.get("detached"); d && d->type == json::Value::Type::array) {
            for (const auto& entry : d->elements)
                if (entry.type == json::Value::Type::string) app.detached.push_back(text_encoding::wideLenient(entry.text));
        }
        if (const auto* vd = item.get("virtual-display"); vd && vd->type == json::Value::Type::boolean) app.virtual_display = vd->flag;
        out.push_back(std::move(app));
    }
    return out;
}

SyncPlan buildSyncPlan(const std::vector<AppEntry>& existing,
                       const std::vector<AppEntry>& desired,
                       const std::set<std::wstring>& previously_managed_names) {
    SyncPlan plan;
    std::set<std::wstring> desired_names;
    std::set<std::wstring> existing_names;
    for (const auto& app : existing) {
        if (!existing_names.insert(app.name).second && previously_managed_names.contains(app.name)) {
            plan.conflict = true;
            return plan;
        }
    }
    for (auto app : desired) {
        if (!desired_names.insert(app.name).second ||
            (existing_names.contains(app.name) && !previously_managed_names.contains(app.name))) {
            plan.conflict = true;
            return plan;
        }
        // Match existing entry by name to preserve its index/uuid for in-place update.
        auto it = std::find_if(existing.begin(), existing.end(), [&](const AppEntry& e) { return e.name == app.name; });
        if (it != existing.end()) {
            app.index = it->index;
            app.uuid = it->uuid;
            if (it->cmd == app.cmd && it->working_dir == app.working_dir && it->image_path == app.image_path &&
                it->detached == app.detached && it->virtual_display == app.virtual_display) {
                continue; // Already up to date.
            }
        } else {
            app.index = -1;
        }
        plan.to_upsert.push_back(std::move(app));
    }
    // Remove only apps that Launchme previously created and are no longer desired; never touch user's own apps.
    for (const auto& e : existing) {
        if (previously_managed_names.contains(e.name) && !desired_names.contains(e.name)) {
            plan.to_remove.push_back(e);
        }
    }
    // Remove highest Sunshine indices first so earlier indices do not shift during deletion.
    std::sort(plan.to_remove.begin(), plan.to_remove.end(), [](const AppEntry& a, const AppEntry& b) { return a.index > b.index; });
    return plan;
}

std::string serializeAppPayload(const AppEntry& app, HostKind kind) {
    std::ostringstream out;
    out << "{";
    if (kind == HostKind::apollo && !app.uuid.empty()) out << "\"uuid\":\"" << jsonEscape(app.uuid) << "\",";
    else out << "\"index\":" << app.index << ",";
    out << "\"name\":\"" << jsonEscape(text_encoding::utf8Lenient(app.name)) << "\","
        << "\"cmd\":\"" << jsonEscape(text_encoding::utf8Lenient(app.cmd)) << "\","
        << "\"working-dir\":\"" << jsonEscape(text_encoding::utf8Lenient(app.working_dir)) << "\","
        << "\"image-path\":\"" << jsonEscape(text_encoding::utf8Lenient(app.image_path)) << "\","
        << "\"output\":\"\","
        << "\"detached\":[";
    for (size_t i = 0; i < app.detached.size(); ++i) {
        if (i) out << ",";
        out << "\"" << jsonEscape(text_encoding::utf8Lenient(app.detached[i])) << "\"";
    }
    out << "]";
    if (kind == HostKind::apollo || app.virtual_display) {
        out << ",\"virtual-display\":" << (app.virtual_display ? "true" : "false");
    }
    out << "}";
    return out.str();
}

int applySyncPlan(const Session& session, const SyncPlan& plan, Transport transport, std::string* error) {
    if (!session.ok()) { if (error) *error = session.error; return -1; }
    const auto send = transport ? transport : Transport(defaultTransport);
    if (plan.conflict) { if (error) *error = "Ambiguous or unmanaged shortcut name"; return -1; }
    const auto rejected = [](const Reply& reply) {
        if (reply.status < 200 || reply.status >= 300) return true;
        const auto root = json::parse(reply.body);
        const auto* status = root ? root->get("status") : nullptr;
        return status && ((status->type == json::Value::Type::boolean && !status->flag) ||
                          (status->type == json::Value::Type::string && status->text == "false"));
    };
    int applied = 0;
    for (const auto& app : plan.to_upsert) {
        const auto reply = send({"POST", session.base_url + L"/api/apps", authHeader(session), serializeAppPayload(app, session.kind)});
        if (rejected(reply)) {
            if (error) *error = "Failed to upsert app (HTTP " + std::to_string(reply.status) + ")";
            return -1;
        }
        ++applied;
    }
    for (const auto& app : plan.to_remove) {
        Reply reply;
        if (session.kind == HostKind::apollo && !app.uuid.empty()) {
            const std::string body = "{\"uuid\":\"" + jsonEscape(app.uuid) + "\"}";
            reply = send({"POST", session.base_url + L"/api/apps/delete", authHeader(session), body});
            if (reply.status == 404 || reply.status == 405) {
                reply = send({"DELETE", session.base_url + L"/api/apps/" + text_encoding::wideLenient(app.uuid), authHeader(session), {}});
            }
        } else {
            reply = send({"DELETE", session.base_url + L"/api/apps/" + std::to_wstring(app.index), authHeader(session), {}});
        }
        if (rejected(reply)) {
            if (error) *error = "Failed to delete app (HTTP " + std::to_string(reply.status) + ")";
            return -1;
        }
        ++applied;
    }
    return applied;
}

std::string syncShortcut(const Session& session, const std::filesystem::path& directory,
                         const std::string& id, const std::wstring& name,
                         const std::vector<AppEntry>& desired, Transport transport) {
    // Sunshine addresses apps by a mutable array index. Serialize the entire read/modify sequence.
    static std::mutex sync_mutex;
    std::lock_guard lock(sync_mutex);
    if (!session.ok() || id.empty() || name.empty() || directory.empty() || desired.size() > 1 ||
        (!desired.empty() && (desired.front().name != name || desired.front().id != id)))
        return "Invalid shortcut";
    const auto digest = [](const std::string& text) {
        return hashing::bytesHex(hashing::Algorithm::sha256,
            std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    };
    const auto owner = digest(json::quote(text_encoding::utf8Lenient(session.base_url)) + json::quote(id));
    if (owner.empty()) return "Cannot identify shortcut";
    const auto record = directory / (owner + ".txt");
    // Never persist launch arguments. The index may move when another shortcut is deleted.
    const auto identity = [&](AppEntry app) {
        app.index = -1;
        return digest(serializeAppPayload(app, session.kind));
    };
    const auto existing = listApps(session, transport);
    if (!existing) return shortcut_list_error;
    const auto saved = file_io::readText(record, 128);
    std::set<std::wstring> managed;
    for (const auto& app : *existing) {
        if (app.name != name) continue;
        if (saved.empty() || saved != identity(app) || !managed.insert(name).second)
            return shortcut_conflict;
    }
    // If the host no longer has the name, a removal only clears our local record.
    const auto plan = buildSyncPlan(*existing, desired, managed);
    std::string error;
    if (applySyncPlan(session, plan, transport, &error) < 0) return error;
    if (desired.empty()) {
        std::error_code ec;
        std::filesystem::remove(record, ec);
        return ec ? "Cannot clear shortcut ownership" : "";
    }
    if (plan.to_upsert.empty()) return {};
    auto written = plan.to_upsert.front();
    if (session.kind == HostKind::apollo && written.uuid.empty()) {
        // New Apollo apps receive their UUID on the server.
        const auto after = listApps(session, transport);
        if (!after) return "Cannot verify the new Apollo shortcut";
        for (const auto& app : *after) {
            if (app.name != name) continue;
            if (!written.uuid.empty() || app.uuid.empty()) return "Ambiguous Apollo shortcut";
            written.uuid = app.uuid;
            if (identity(app) != identity(written)) return "Apollo shortcut differs from the submitted entry";
        }
        if (written.uuid.empty()) return "Cannot find the new Apollo shortcut";
    }
    const auto signature = identity(written);
    if (signature.empty() || !atomic_file::write(record, signature)) return "Cannot save shortcut ownership";
    return {};
}

bool pairPin(const Session& session, const std::string& pin, const std::string& client_name,
             Transport transport, std::string* error) {
    if (!session.ok()) { if (error) *error = session.error; return false; }
    if (pin.size() != 4 || !std::all_of(pin.begin(), pin.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        if (error) *error = "PIN must be 4 digits";
        return false;
    }
    const auto send = transport ? transport : Transport(defaultTransport);
    std::string payload = "{\"pin\":\"" + pin + "\"";
    if (!client_name.empty()) payload += ",\"name\":\"" + jsonEscape(client_name) + "\"";
    payload += "}";
    const auto reply = send({"POST", session.base_url + L"/api/pin", authHeader(session), payload});
    if (reply.status < 200 || reply.status >= 300) {
        if (error) *error = "PIN pairing failed (HTTP " + std::to_string(reply.status) + ")";
        return false;
    }
    if (const auto root = json::parse(reply.body)) {
        if (const auto* st = root->get("status"); st && ((st->type == json::Value::Type::boolean && !st->flag) ||
                                                         (st->type == json::Value::Type::string && st->text == "false"))) {
            if (error) *error = "Host rejected PIN";
            return false;
        }
    }
    return true;
}

std::optional<std::vector<ClientEntry>> listClients(const Session& session, Transport transport) {
    if (!session.ok()) return std::nullopt;
    const auto send = transport ? transport : Transport(defaultTransport);
    const auto reply = send({"GET", session.base_url + L"/api/clients/list", authHeader(session), {}});
    if (reply.status != 200) return std::nullopt;
    const auto root = json::parse(reply.body);
    if (!root) return std::nullopt;
    const auto* clients = root->get("named_certs");
    if (!clients || clients->type != json::Value::Type::array) return std::vector<ClientEntry>{};
    std::vector<ClientEntry> out;
    for (const auto& item : clients->elements) {
        if (item.type != json::Value::Type::object) continue;
        ClientEntry c;
        if (const auto* u = item.get("uuid"); u && u->type == json::Value::Type::string) c.uuid = u->text;
        if (const auto* n = item.get("name"); n && n->type == json::Value::Type::string) c.name = text_encoding::wideLenient(n->text);
        if (!c.uuid.empty()) out.push_back(std::move(c));
    }
    return out;
}

bool unpairClient(const Session& session, const std::string& uuid, Transport transport, std::string* error) {
    if (!session.ok()) { if (error) *error = session.error; return false; }
    if (uuid.empty()) { if (error) *error = "Empty client UUID"; return false; }
    const auto send = transport ? transport : Transport(defaultTransport);
    const std::string payload = "{\"uuid\":\"" + jsonEscape(uuid) + "\"}";
    const auto reply = send({"POST", session.base_url + L"/api/clients/unpair", authHeader(session), payload});
    if (reply.status < 200 || reply.status >= 300) {
        if (error) *error = "Unpair failed (HTTP " + std::to_string(reply.status) + ")";
        return false;
    }
    return true;
}

std::optional<std::wstring> uploadCover(const Session& session, const std::string& key,
                                        std::span<const uint8_t> png_bytes,
                                        Transport transport, std::string* error) {
    if (!session.ok()) { if (error) *error = session.error; return std::nullopt; }
    if (png_bytes.empty()) { if (error) *error = "Empty cover image"; return std::nullopt; }
    std::string safe_key;
    safe_key.reserve(key.size());
    for (unsigned char c : key) {
        if (std::isalnum(c) || c == '_' || c == '-') safe_key.push_back(static_cast<char>(c));
        else if (!safe_key.empty() && safe_key.back() != '_') safe_key.push_back('_');
    }
    while (!safe_key.empty() && safe_key.back() == '_') safe_key.pop_back();
    if (safe_key.empty()) { if (error) *error = "Empty cover key"; return std::nullopt; }

    const auto send = transport ? transport : Transport(defaultTransport);
    const std::string encoded = base64Encode(std::string_view(reinterpret_cast<const char*>(png_bytes.data()), png_bytes.size()));
    const std::string payload = "{\"key\":\"" + jsonEscape(safe_key) + "\",\"data\":\"" + encoded + "\"}";
    const auto reply = send({"POST", session.base_url + L"/api/covers/upload", authHeader(session), payload});
    if (reply.status < 200 || reply.status >= 300) {
        if (error) *error = "Cover upload failed (HTTP " + std::to_string(reply.status) + ")";
        return std::nullopt;
    }
    const auto root = json::parse(reply.body);
    if (!root) {
        if (error) *error = "Invalid cover upload response";
        return std::nullopt;
    }
    if (const auto* st = root->get("status"); st && ((st->type == json::Value::Type::boolean && !st->flag) ||
                                                     (st->type == json::Value::Type::string && st->text == "false"))) {
        if (error) *error = "Host rejected cover upload";
        return std::nullopt;
    }
    const auto* path = root->get("path");
    if (!path || path->type != json::Value::Type::string || path->text.empty()) {
        if (error) *error = "Missing cover path in host response";
        return std::nullopt;
    }
    return text_encoding::wideLenient(path->text);
}

bool isLocalHostUrl(std::wstring_view base_url) {
    if (const size_t scheme = base_url.find(L"://"); scheme != std::wstring_view::npos) {
        base_url.remove_prefix(scheme + 3);
    }
    if (const size_t slash = base_url.find(L'/'); slash != std::wstring_view::npos) {
        base_url = base_url.substr(0, slash);
    }
    if (base_url.empty()) return true;
    std::wstring host;
    if (base_url.front() == L'[') {
        const size_t close = base_url.find(L']');
        host = std::wstring(close != std::wstring_view::npos ? base_url.substr(1, close - 1) : base_url.substr(1));
    } else {
        const size_t colon = base_url.find(L':');
        host = std::wstring(colon != std::wstring_view::npos ? base_url.substr(0, colon) : base_url);
    }
    for (wchar_t& c : host) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return host == L"localhost" || host == L"127.0.0.1" || host == L"::1";
}

} // namespace sunshine
