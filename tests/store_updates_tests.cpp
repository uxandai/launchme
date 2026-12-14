// Game updates of Epic, GOG and Amazon installs (src/store/store_updates.*, epic::installedVersions):
// what each store answers against what is installed, with fixture files. No network, no account.
#include "../src/store/store_updates.hpp"
#include "../src/store/epic_legendary.hpp"
#include "../src/model/key_codec.hpp"
#include "../src/platform/atomic_file.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/net/json.hpp"
#include <Windows.h>
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "Store updates check " << __LINE__ << ": " << #x << '\n'; return __LINE__; } } while (false)

namespace {
constexpr auto amazon_a = "amzn1.adg.product.0b1d1c6e-3f1a-4a6b-9e0f-1c2d3e4f5a6b";
constexpr auto amazon_b = "amzn1.adg.product.9a8b7c6d-5e4f-4a3b-8c2d-1e0f9a8b7c6d";

gog::InstallerVariant variant(std::string id, std::wstring version) {
    gog::InstallerVariant v; v.choice.id = std::move(id); v.choice.version = std::move(version); v.choice.language = L"English"; return v;
}
}

int main() {
    using namespace store_updates;
#ifdef _WIN32
    wchar_t temp[MAX_PATH]{}; GetTempPathW(MAX_PATH, temp);
    const auto root = std::filesystem::path(temp) / (L"launchme-store-updates-" + std::to_wstring(GetCurrentProcessId()));
#else
    const auto root = std::filesystem::temp_directory_path() / (L"launchme-store-updates-" + std::to_wstring(GetCurrentProcessId()));
#endif
    std::error_code ec; std::filesystem::remove_all(root, ec); std::filesystem::create_directories(root, ec);
    struct Cleanup { std::filesystem::path p; ~Cleanup() { std::error_code e; std::filesystem::remove_all(p, e); } } cleanup{root};

    // Epic: the Live builds by app; other labels, broken items and a non-array answer are ignored.
    const auto builds = epicBuilds(R"([
        {"appName":"Fern","labelName":"Live","buildVersion":"++Fortnite+Release-30.10-CL-1-Windows","namespace":"x"},
        {"appName":"Moss","labelName":"Live-Windows","buildVersion":"2.0.1"},
        {"appName":"Moss","labelName":"Staging","buildVersion":"9.9.9"},
        {"appName":"Bad name","buildVersion":"1"},
        {"appName":"Reed","buildVersion":7},
        "noise"])");
    CHECK(builds.size() == 2 && builds.at("Fern") == "++Fortnite+Release-30.10-CL-1-Windows" && builds.at("Moss") == "2.0.1");
    CHECK(epicBuilds("{}").empty() && epicBuilds("not json").empty());
    // Installed vs current: a different build is an update; the same, an unknown app or an empty version is not.
    const std::map<std::string, std::string> installed{{"Fern", "++Fortnite+Release-30.00-CL-0-Windows"}, {"Moss", "2.0.1"}, {"Lone", "1.0"}};
    CHECK(epicUpdates(installed, builds) == std::set<std::string>{"Fern"});
    CHECK(epicUpdates({{"Fern", ""}}, builds).empty());

    // Epic installs Launchme made (its marker in the same folder), Windows, not DLC: their versions.
    {
        const auto profile = root / L"epic" / L"legendary";
        const auto folder = root / L"Games" / L"Epic-Fern";
        std::filesystem::create_directories(folder, ec);
        const auto path = json::quote(text_encoding::utf8(folder.wstring()));
        CHECK(atomic_file::write(profile / L"installed.json", std::string(R"({
            "Fern":{"app_name":"Fern","title":"Fern","platform":"Windows","version":"1.2","install_path":)") + path + R"(},
            "Moss":{"app_name":"Moss","title":"Moss","platform":"Windows","version":"2.0","install_path":)" + path + R"(},
            "Dlc":{"app_name":"Dlc","title":"Dlc","platform":"Windows","version":"1","is_dlc":true,"install_path":)" + path + R"(},
            "Mac":{"app_name":"Mac","title":"Mac","platform":"Mac","version":"1","install_path":)" + path + "}}"));
        for (const auto* app : {"Fern", "Dlc", "Mac"})
            CHECK(atomic_file::write(root / L"installed" / L"epic" / (key_codec::encode(app) + ".path"), text_encoding::utf8(folder.wstring())));
        // Moss has no marker: Legendary knows it, Launchme did not install it.
        CHECK(epic::installedVersions(root) == (std::map<std::string, std::string>{{"Fern", "1.2"}}));
    }

    // GOG: the installer's id and version next to the installation marker, read back exactly.
    CHECK(gogProductsUrl("1207658924") == L"https://api.gog.com/products/1207658924?expand=downloads");
    CHECK(!readGogInstalled(root, "1207658924"));
    CHECK(writeGogInstalled(root, "1207658924", {"windows_en", "1.4.2 (gog-7)"}));
    const auto gog = readGogInstalled(root, "1207658924");
    CHECK(gog && gog->variant == "windows_en" && gog->version == "1.4.2 (gog-7)");
    CHECK(!writeGogInstalled(root, "../evil", {"windows_en", "1"}) && !readGogInstalled(root, "../evil"));
    // GOG gave no version (null): no marker at all, so no update is guessed later.
    CHECK(writeGogInstalled(root, "1207658924", {"windows_en", ""}) && !readGogInstalled(root, "1207658924"));
    // The same installer with another version is an update; another language's, or no version, is not.
    const GogInstalled mine{"windows_en", "1.4.2 (gog-7)"};
    CHECK(gogUpdate(mine, {variant("windows_de", L"1.4.2 (gog-7)"), variant("windows_en", L"1.5.0 (gog-9)")}));
    CHECK(!gogUpdate(mine, {variant("windows_en", L"1.4.2 (gog-7)")}));
    CHECK(!gogUpdate(mine, {variant("windows_de", L"2.0")}));
    CHECK(!gogUpdate(mine, {variant("windows_en", L"")}));
    CHECK(!gogUpdate({"windows_en", ""}, {variant("windows_en", L"2.0")}));

    // Amazon: the JSON array `nile list-updates --json` prints after its log lines; invalid ids dropped.
    CHECK(amazonUpdates(std::string("INFO [CLI]: Checking for updates\n[\"") + amazon_a + "\", \"" + amazon_b + "\", \"bogus\", 3]\r\n") ==
          (std::set<std::string>{amazon_a, amazon_b}));
    CHECK(amazonUpdates("[]\n").empty() && amazonUpdates("ERROR [CLI]: No games installed\n").empty() && amazonUpdates("").empty());

    CHECK(key("epic", "Fern") == "epic:Fern");
    std::cout << "store updates tests passed\n";
    return 0;
}
