// The commands that switch a graphics card's profile for a game (src/platform/gpu_profiles.hpp).
#include "../src/platform/gpu_profiles.hpp"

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
    std::cout << "Graphics card profiles: commands and names passed\n";
    return 0;
}
