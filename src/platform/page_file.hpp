#pragma once
#include <cstdint>
#include <optional>
#include <string>

// Where Windows keeps memory that does not fit in RAM. Nothing elsewhere.
namespace page_file {
struct Info {
    std::wstring files;  // "C:\pagefile.sys", several with ", ".
    uint64_t bytes = 0;  // All of them now; Windows makes them larger when needed, up to its own setting.
};
std::optional<Info> query();
}
