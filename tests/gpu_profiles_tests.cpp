// The commands that switch a graphics card's profile for a game (src/platform/gpu_profiles.hpp).
#include "../src/platform/gpu_profiles.hpp"
#include "../src/platform/cooling.hpp"
#include <chrono>
#include <fstream>
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "gpu profiles: line " << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

int main() {
    using namespace gpu_profiles;
    const Tool lact{Kind::lact, L"/usr/bin/lact"}, afterburner{Kind::afterburner, L"C:\\It's here\\MSIAfterburner.exe"};
    CHECK(listCommand(lact) == L"'/usr/bin/lact' cli profile list" && currentCommand(lact) == L"'/usr/bin/lact' cli profile get");
    CHECK(applyCommand(lact, "Gaming") == L"'/usr/bin/lact' cli profile set 'Gaming'");
    CHECK(applyCommand(lact, "Kid's; rm x") == L"'/usr/bin/lact' cli profile set 'Kid'\\''s; rm x'"); // Stays one word.
    CHECK(applyCommand(lact, "").empty() && applyCommand(lact, "--help").empty() && applyCommand(lact, "a\nb").empty());
    CHECK(applyCommand(afterburner, "2") == L"Start-Process -FilePath 'C:\\It''s here\\MSIAfterburner.exe' -ArgumentList '-Profile2'");
    CHECK(applyCommand(afterburner, "6").empty() && applyCommand(afterburner, "1'; x").empty() && listCommand(afterburner).empty() && currentCommand(afterburner).empty());
    CHECK((parseList("Default\r\nGaming\n\nQuiet mode \nGaming\n") == std::vector<std::string>{"Default", "Gaming", "Quiet mode"}));
    CHECK(fixedList(Kind::afterburner).size() == 5 && fixedList(Kind::lact).empty() && applyCommand({}, "1").empty());
#ifdef _WIN32
    { // Discovery of portable Fan Control presets does not start the program.
        namespace fs = std::filesystem;
        const auto folder = fs::temp_directory_path() / ("launchme-fans-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        CHECK(fs::create_directory(folder));
        CHECK(fs::create_directory(folder / L"Folder.json"));
        for (const auto* name : {L"Quiet PC.json", L"Gaming.json", L"Gaming.json.bak", L"-m.json"})
            std::ofstream(folder / name) << "{}";
        const auto profiles = cooling::configurations(folder);
        fs::remove_all(folder);
        CHECK(profiles.provider == "fancontrol");
        CHECK((profiles.names == std::vector<std::string>{"Gaming", "Quiet PC"}));
        CHECK(cooling::configurations(folder).names.empty());
    }
#endif
    // The local daemon is faked. One profile has unrelated TDP and controls,
    // a second has no fan data and a third would inherit a partial manual curve.
    std::string state = R"({"tdp":{"asus":{"fan":{"mode":"disabled"}}}})";
    const auto original = state;
    const std::string gaming = R"({"tdp":{"asus":{"tdp_v2":{"mode":"turbo"},"fan":{"mode":"manual","manual":{"st30":5,"st40":10,"st50":20,"st60":35,"st70":55,"st80":75,"st90":80,"st100":95,"reset":true}}}},"controller":42})";
    int writes = 0;
    const cooling::Request request = [&](const std::string& path, const std::string& body) -> std::string {
        if (path == "state") {
            if (!body.empty()) { state = body; ++writes; }
            return state;
        }
        if (path == "profile/list") return R"(["Game & PC","Other","Incomplete"])";
        if (path == "profile/get?profile=Game%20%26%20PC") return gaming;
        if (path == "profile/get?profile=Incomplete") return R"({"tdp":{"asus":{"fan":{"mode":"manual","manual":{"st40":10}}}}})";
        return "{}";
    };
    CHECK(cooling::hhdProfiles(request).names == std::vector<std::string>{"Game & PC"} && writes == 0);
    CHECK(!cooling::hhdApply(request, "Incomplete", {}).ok && !writes);
    const auto changed = cooling::hhdApply(request, "Game & PC", {});
    CHECK(changed.ok && changed.previous == original && writes == 1 && state.find("st100") != std::string::npos);
    CHECK(state.find("tdp_v2") == std::string::npos && state.find("controller") == std::string::npos && state.find("reset") == std::string::npos);
    CHECK(cooling::hhdApply(request, {}, changed.previous).ok && writes == 2 && state == original);
    CHECK(!cooling::hhdApply(request, {}, gaming.substr(1)).ok && writes == 2);
    std::cout << "Graphics card profiles: commands and names passed\n";
    return 0;
}
