#include "../src/net/sunshine.hpp"

#include <iostream>

int main() {
    using namespace sunshine;

    // 1. Base64 helper.
    if (base64Encode("admin:secret") != "YWRtaW46c2VjcmV0") return 1;

    // 2. Sunshine Basic Auth probe + non-destructive sync diff (preserves foreign apps).
    {
        std::vector<Request> sent;
        auto mock = [&](const Request& req) -> Reply {
            sent.push_back(req);
            if (req.method == "GET" && req.url.ends_with(L"/api/apps")) {
                return {200, R"({"apps":[
                    {"name":"Desktop","cmd":"","working-dir":"","image-path":""},
                    {"name":"Launchme TV","cmd":"old.exe","working-dir":"","image-path":""},
                    {"name":"Removed Game","cmd":"x.exe","working-dir":"","image-path":""}
                ]})", {}};
            }
            return {200, R"({"status":"true"})", {}};
        };

        const auto session = connect(L"https://127.0.0.1:47990", {"admin", "secret"}, mock);
        if (!session.ok() || session.kind != HostKind::sunshine) return 2;
        const auto existing = listApps(session, mock);
        if (!existing || existing->size() != 3) return 3;

        const std::vector<AppEntry> desired = {
            {"tv", "", -1, L"Launchme TV", L"launchme.exe --tv", L"C:\\Launchme", L"C:\\Launchme\\tv.png", {}, false},
            {"g1", "", -1, L"Hades II", L"launchme.exe --launch steam:1145350", L"C:\\Launchme", L"", {L"steam://rungameid/1145350"}, true},
        };
        const std::set<std::wstring> managed = {L"Launchme TV", L"Removed Game"};
        const auto plan = buildSyncPlan(*existing, desired, managed);
        // Desktop (foreign) is untouched; Launchme TV updated at index 1; Hades II added (-1); Removed Game deleted (index 2).
        if (plan.to_upsert.size() != 2 || plan.to_upsert[0].index != 1 || plan.to_upsert[1].index != -1) return 4;
        if (plan.to_remove.size() != 1 || plan.to_remove[0].name != L"Removed Game" || plan.to_remove[0].index != 2) return 5;

        const std::string payload = serializeAppPayload(plan.to_upsert[1], HostKind::apollo);
        if (payload.find("\"virtual-display\":true") == std::string::npos) return 6;
        if (payload.find("steam://rungameid/1145350") == std::string::npos) return 7;

        const int applied = applySyncPlan(session, plan, mock);
        if (applied != 3) return 8;
    }

    // 3. Apollo fallback: Basic returns 401 -> POST /api/login returns session cookie -> UUID delete.
    {
        auto apollo_mock = [&](const Request& req) -> Reply {
            if (req.method == "GET" && req.headers.find(L"Authorization: Basic") != std::wstring::npos) {
                return {401, {}, {}};
            }
            if (req.method == "POST" && req.url.ends_with(L"/api/login")) {
                return {200, R"({"status":"true"})", "apollo_sid=abc123; HttpOnly"};
            }
            if (req.method == "POST" && req.url.ends_with(L"/api/apps/delete") &&
                req.body.find("\"uuid\":\"uuid-777\"") != std::string::npos &&
                req.headers.find(L"Cookie: apollo_sid=abc123") != std::wstring::npos) {
                return {200, R"({"status":true})", {}};
            }
            if (req.method == "POST" && req.url.ends_with(L"/api/pin")) {
                if (req.body.find("\"pin\":\"4829\"") != std::string::npos) return {200, R"({"status":true})", {}};
                return {200, R"({"status":false})", {}};
            }
            if (req.method == "GET" && req.url.ends_with(L"/api/clients/list")) {
                return {200, R"({"named_certs":[{"uuid":"c-1","name":"Artemis Phone"},{"uuid":"c-2","name":"Steam Deck"}]})", {}};
            }
            if (req.method == "POST" && req.url.ends_with(L"/api/clients/unpair") &&
                req.body.find("\"uuid\":\"c-1\"") != std::string::npos) {
                return {200, R"({"status":true})", {}};
            }
            return {400, {}, {}};
        };
        const auto session = connect(L"https://127.0.0.1:47990", {"user", "pass"}, apollo_mock);
        if (!session.ok() || session.kind != HostKind::apollo || session.cookie != "apollo_sid=abc123") return 10;

        SyncPlan del_plan;
        del_plan.to_remove.push_back({"k", "uuid-777", 0, L"Old", L"", L"", L"", {}, false});
        if (applySyncPlan(session, del_plan, apollo_mock) != 1) return 11;

        std::string err;
        if (pairPin(session, "12", "Phone", apollo_mock, &err)) return 12; // Must reject non-4-digit PIN.
        if (!pairPin(session, "4829", "Artemis Phone", apollo_mock, &err)) return 13;
        if (pairPin(session, "0000", "Bad", apollo_mock, &err)) return 14; // Host rejected PIN.

        const auto clients = listClients(session, apollo_mock);
        if (!clients || clients->size() != 2 || (*clients)[0].uuid != "c-1" || (*clients)[1].name != L"Steam Deck") return 15;
        if (!unpairClient(session, "c-1", apollo_mock, &err)) return 16;
    }

    // 4. Apollo over Basic auth detected via UUIDs in /api/apps.
    {
        auto apollo_basic = [&](const Request& req) -> Reply {
            if (req.method == "GET" && req.url.ends_with(L"/api/apps")) {
                return {200, R"({"apps":[{"uuid":"u-1","name":"Desktop","cmd":""}]})", {}};
            }
            return {400, {}, {}};
        };
        const auto s = connect(L"https://192.168.1.10:47990/", {"admin", "pass"}, apollo_basic);
        if (!s.ok() || s.kind != HostKind::apollo) return 17;
    }

    // 5. Cover upload (POST /api/covers/upload) and localhost URL detection.
    {
        if (!isLocalHostUrl(L"https://127.0.0.1:47990") || !isLocalHostUrl(L"https://LOCALHOST:47990/") ||
            !isLocalHostUrl(L"https://[::1]:47990") || isLocalHostUrl(L"https://192.168.1.50:47990")) return 18;

        Session s;
        s.base_url = L"https://192.168.1.50:47990";
        s.kind = HostKind::apollo;
        s.cookie = "apollo_sid=xyz";

        const uint8_t fake_png[] = {0x89, 'P', 'N', 'G'};
        std::string captured_body;
        auto upload_mock = [&](const Request& req) -> Reply {
            if (req.method == "POST" && req.url == L"https://192.168.1.50:47990/api/covers/upload" &&
                req.headers.find(L"Cookie: apollo_sid=xyz") != std::wstring::npos) {
                captured_body = req.body;
                return {200, R"({"path":"C:\\Program Files\\Apollo\\config/covers/launchme_steam_42.png","status":true})", {}};
            }
            return {400, {}, {}};
        };
        std::string err;
        const auto uploaded = uploadCover(s, "launchme:steam/42", fake_png, upload_mock, &err);
        if (!uploaded || *uploaded != L"C:\\Program Files\\Apollo\\config/covers/launchme_steam_42.png") return 19;
        if (captured_body.find("\"key\":\"launchme_steam_42\"") == std::string::npos ||
            captured_body.find("\"data\":\"" + base64Encode(std::string_view("\x89PNG", 4)) + "\"") == std::string::npos) return 20;

        auto reject_mock = [](const Request&) -> Reply { return {200, R"({"status":false})", {}}; };
        if (uploadCover(s, "launchme_test", fake_png, reject_mock, &err).has_value()) return 21;
    }

    std::cout << "Sunshine/Apollo sync, cover upload, PIN pairing, and client list tests passed\n";
    return 0;
}
