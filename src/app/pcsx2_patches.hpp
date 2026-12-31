#pragma once
#include "../library/emulator_mods.hpp"
#include "../platform/unicode_text.hpp"

namespace pcsx2_ui {
enum class Kind { wide, fps, other };
inline Kind kind(const emulator_mods::Option& option) {
    const auto name = unicode_text::lower(option.name);
    if (name.find(L"16:9") != name.npos) return Kind::wide;
    for (auto pos = name.find(L"60"); pos != name.npos; pos = name.find(L"60", pos + 2)) {
        if (pos && name[pos - 1] >= L'0' && name[pos - 1] <= L'9') continue;
        const auto next = name.find_first_not_of(L" -", pos + 2);
        if (next != name.npos && name.compare(next, 3, L"fps") == 0) return Kind::fps;
    }
    return Kind::other;
}
}
