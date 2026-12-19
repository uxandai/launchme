#pragma once
#include "game_mods.hpp"

namespace game_mods {
enum class Category { triggers, physx, dolphin, switch_pack, widescreen, patches };
struct Recommendation {
    uint32_t steam;
    std::wstring_view title, serial;
    Category category;
    std::wstring_view label, url;
};
std::vector<const Recommendation*> recommend(const Target& target, std::wstring_view serial);
bool localPhysX(const Target& target);
bool compatiblePhysX(const Target& target);
} // namespace game_mods
