#pragma once
#include "../model/game.hpp"
#include <vector>
#include <string_view>
namespace ubisoft_direct {
inline constexpr std::wstring_view helper_version = L"0.1.0";
inline constexpr uint64_t helper_bytes = 4774912;
inline constexpr std::string_view helper_digest = "f5bfd1b6d095fc8c4039c89034a5f7096f3684c0f8b0d6671558c407de84f3c7";
bool linked();
void merge(std::vector<Game>& games, const std::filesystem::path& root, bool direct);
}
