#include "sunshine.hpp"
#include "json.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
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
    const std::string* body_ptr = req.method == "POST" ? &req.body : nullptr;
    const auto resp = httpService(req.url, req.headers, body_ptr, 2u * 1024 * 1024, 8000);
    Reply out;
    out.status = resp.status;
    out.body.assign(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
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
    s.login = login;
    if (s.base_url.empty()) { s.error = "Empty Sunshine/Apollo URL"; return s; }
    const auto send = transport ? transport : Transport(defaultTransport);

    // 1. Try Sunshine Basic Auth directly against /api/apps.
    s.kind = HostKind::sunshine;
    const auto probe = send({"GET", s.base_url + L"/api/apps", authHeader(s), {}});
    if (probe.status == 200) {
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
        out.push_back(std::move(app));
    }
    return out;
}

SyncPlan buildSyncPlan(const std::vector<AppEntry>& existing,
                       const std::vector<AppEntry>& desired,
                       const std::set<std::wstring>& previously_managed_names) {
    SyncPlan plan;
    std::set<std::wstring> desired_names;
    for (auto app : desired) {
        desired_names.insert(app.name);
        // Match existing entry by name to preserve its index/uuid for in-place update.
        auto it = std::find_if(existing.begin(), existing.end(), [&](const AppEntry& e) { return e.name == app.name; });
        if (it != existing.end()) {
            app.index = it->index;
            app.uuid = it->uuid;
            if (it->cmd == app.cmd && it->working_dir == app.working_dir && it->image_path == app.image_path) {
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
        << "\"detached\":[]"
        << "}";
    return out.str();
}

int applySyncPlan(const Session& session, const SyncPlan& plan, Transport transport, std::string* error) {
    if (!session.ok()) { if (error) *error = session.error; return -1; }
    const auto send = transport ? transport : Transport(defaultTransport);
    int applied = 0;
    for (const auto& app : plan.to_upsert) {
        const auto reply = send({"POST", session.base_url + L"/api/apps", authHeader(session), serializeAppPayload(app, session.kind)});
        if (reply.status < 200 || reply.status >= 300) {
            if (error) *error = "Failed to upsert app (HTTP " + std::to_string(reply.status) + ")";
            return -1;
        }
        ++applied;
    }
    for (const auto& app : plan.to_remove) {
        const std::wstring target = session.kind == HostKind::apollo && !app.uuid.empty()
            ? (session.base_url + L"/api/apps/" + text_encoding::wideLenient(app.uuid))
            : (session.base_url + L"/api/apps/" + std::to_wstring(app.index));
        const auto reply = send({"DELETE", target, authHeader(session), {}});
        if (reply.status < 200 || reply.status >= 300) {
            if (error) *error = "Failed to delete app (HTTP " + std::to_string(reply.status) + ")";
            return -1;
        }
        ++applied;
    }
    return applied;
}

} // namespace sunshine
