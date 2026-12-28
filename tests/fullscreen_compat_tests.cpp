// True exclusive fullscreen told from the fullscreen that works, and the compatibility value repaired and put back
// (src/platform/fullscreen_compat.hpp). The registry is a map here: the real one is never written.
#include "../src/platform/fullscreen_compat.hpp"

#include <iostream>
#include <map>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "fullscreen: line " << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

using namespace fullscreen_compat;

namespace {
int decisions() {
    CHECK(judge({false, Trace::read, 60, 0}) == Answer::no); // In a window, whatever its frames say.
    CHECK(judge({true, Trace::absent, 0, 0}) == Answer::yes); // No trace: the shell's word is all there is.
    CHECK(judge({true, Trace::waiting, 0, 0}) == Answer::unknown && judge({true, Trace::read, 0, 0}) == Answer::unknown);
    CHECK(judge({true, Trace::read, 15, 0}) == Answer::yes);
    CHECK(judge({true, Trace::read, 0, 15}) == Answer::no);  // Flip model, fullscreen optimized: Guide shows over it.
    CHECK(judge({true, Trace::read, 3, 12}) == Answer::no && judge({true, Trace::read, 12, 3}) == Answer::yes); // While it changes over.

    Watch watch;
    CHECK(watch.answer() == Answer::unknown && watch.wantsTrace(true, 1000) && !watch.wantsTrace(false, 1000));
    const Look exclusive{true, Trace::read, 15, 0}, optimized{true, Trace::read, 0, 15}, windowed{false, Trace::waiting}, blind{true, Trace::waiting};
    watch.look(exclusive, 1000);
    watch.look(blind, 1250); // A look without frames is no objection.
    watch.look(exclusive, 1500);
    CHECK(watch.answer() == Answer::unknown && watch.wantsTrace(true, 1500)); // Not yet a second.
    watch.look(exclusive, 2000);
    CHECK(watch.answer() == Answer::yes && !watch.wantsTrace(true, 2250)); // Known: the trace may stop.
    watch.look(blind, 9000);
    CHECK(watch.answer() == Answer::yes);
    watch.look(windowed, 9250);
    CHECK(watch.answer() == Answer::yes); // One look out of fullscreen (Alt+Tab) is not the end of it.
    watch.look(windowed, 10250);
    CHECK(watch.answer() == Answer::no && watch.wantsTrace(true, 10500)); // Fullscreen again: traced again.
    watch.look(optimized, 10500);
    watch.look(optimized, 11500);
    CHECK(watch.answer() == Answer::no);
    watch.clear();
    CHECK(watch.answer() == Answer::unknown);
    for (uint64_t now = 1000; now <= 11000; now += 250) watch.look(blind, now); // A game that gives no frames to see.
    CHECK(watch.answer() == Answer::unknown && !watch.wantsTrace(true, 11000)); // Not traced for ever, and not reported.

    CHECK(ownDisplayChange(1000, 1000, false) && ownDisplayChange(1000, 2900, false) && !ownDisplayChange(1000, 3100, false));
    CHECK(ownDisplayChange(1000, 6000, true) && !ownDisplayChange(1000, 7100, true) && !ownDisplayChange(1000, 900, true));
    return 0;
}

int values() {
    CHECK(optimizationsOff(L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE") && optimizationsOff(L"disabledxmaximizedwindowedmode"));
    CHECK(!optimizationsOff(L"") && !optimizationsOff(L"~ HIGHDPIAWARE") && !optimizationsOff(L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE2"));
    CHECK(withoutToken(L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE").empty());
    CHECK(withoutToken(L"~ RUNASADMIN DISABLEDXMAXIMIZEDWINDOWEDMODE HIGHDPIAWARE") == L"~ RUNASADMIN HIGHDPIAWARE");
    CHECK(withoutToken(L"$ IgnoreFreeLibrary<x.dll>  DisableDXMaximizedWindowedMode") == L"$ IgnoreFreeLibrary<x.dll>");
    CHECK(withToken(L"") == L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE" && withToken(L"~ RUNASADMIN") == L"~ RUNASADMIN DISABLEDXMAXIMIZEDWINDOWEDMODE");
    CHECK(withToken(L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE") == L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE");
    return 0;
}

int repairs() {
    std::map<std::wstring, std::wstring> registry{{L"C:\\A.exe", L"~ RUNASADMIN DISABLEDXMAXIMIZEDWINDOWEDMODE"}, {L"C:\\B.exe", L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE"},
                                                  {L"C:\\C.exe", L"~ HIGHDPIAWARE"}};
    const auto untouched = registry[L"C:\\C.exe"];
    bool refuses = false;
    const Layers layers{[&](const std::wstring& program) { const auto at = registry.find(program); return at == registry.end() ? std::optional<std::wstring>{} : at->second; },
                        [&](const std::wstring& program, const std::optional<std::wstring>& value) {
                            if (refuses) return false;
                            if (value) registry[program] = *value; else registry.erase(program);
                            return true;
                        }};
    CHECK(repairable(layers, L"C:\\A.exe") && !repairable(layers, L"C:\\C.exe") && !repairable(layers, L"C:\\None.exe") && !repairable(layers, L"") && !repairable({}, L"C:\\A.exe"));
    CHECK(!repair(layers, L"C:\\C.exe") && registry[L"C:\\C.exe"] == untouched);
    const auto a = repair(layers, L"C:\\A.exe"), b = repair(layers, L"C:\\B.exe");
    CHECK(a == L"~ RUNASADMIN DISABLEDXMAXIMIZEDWINDOWEDMODE" && registry[L"C:\\A.exe"] == L"~ RUNASADMIN");
    CHECK(b == L"~ DISABLEDXMAXIMIZEDWINDOWEDMODE" && !registry.contains(L"C:\\B.exe")); // Nothing else in it: no value left behind.
    CHECK(!repair(layers, L"C:\\A.exe"));
    CHECK(restore(layers, L"C:\\A.exe", *a) && registry[L"C:\\A.exe"] == *a && restore(layers, L"C:\\B.exe", *b) && registry[L"C:\\B.exe"] == *b);
    registry[L"C:\\A.exe"] = L"~ HIGHDPIAWARE"; // The player's own change since: kept.
    CHECK(restore(layers, L"C:\\A.exe", *a) && registry[L"C:\\A.exe"] == L"~ HIGHDPIAWARE DISABLEDXMAXIMIZEDWINDOWEDMODE");
    CHECK(!restore(layers, L"C:\\C.exe", L"~ HIGHDPIAWARE") && registry[L"C:\\C.exe"] == untouched); // Nothing of ours to put back.
    refuses = true;
    CHECK(!repair(layers, L"C:\\A.exe") && optimizationsOff(registry[L"C:\\A.exe"]));
    return 0;
}
}

int main() {
    if (decisions() || values() || repairs()) return 1;
    std::cout << "Exclusive fullscreen: decisions and the repair passed\n";
    return 0;
}
