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
            {"tv", "", -1, L"Launchme TV", L"launchme.exe --tv", L"C:\\Launchme", L"C:\\Launchme\\tv.png"},
            {"g1", "", -1, L"Hades II", L"launchme.exe --launch steam:1145350", L"C:\\Launchme", L""},
        };
        const std::set<std::wstring> managed = {L"Launchme TV", L"Removed Game"};
        const auto plan = buildSyncPlan(*existing, desired, managed);
        // Desktop (foreign) is untouched; Launchme TV updated at index 1; Hades II added (-1); Removed Game deleted (index 2).
        if (plan.to_upsert.size() != 2 || plan.to_upsert[0].index != 1 || plan.to_upsert[1].index != -1) return 4;
        if (plan.to_remove.size() != 1 || plan.to_remove[0].name != L"Removed Game" || plan.to_remove[0].index != 2) return 5;

        const int applied = applySyncPlan(session, plan, mock);
        if (applied != 3) return 6;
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
            if (req.method == "DELETE" && req.url.ends_with(L"/api/apps/uuid-777") &&
                req.headers.find(L"Cookie: apollo_sid=abc123") != std::wstring::npos) {
                return {200, R"({"status":"true"})", {}};
            }
            return {400, {}, {}};
        };
        const auto session = connect(L"https://127.0.0.1:47990", {"user", "pass"}, apollo_mock);
        if (!session.ok() || session.kind != HostKind::apollo || session.cookie != "apollo_sid=abc123") return 10;

        SyncPlan del_plan;
        del_plan.to_remove.push_back({"k", "uuid-777", 0, L"Old", L"", L"", L""});
        if (applySyncPlan(session, del_plan, apollo_mock) != 1) return 11;
    }

    std::cout << "Sunshine/Apollo sync tests passed\n";
    return 0;
}
