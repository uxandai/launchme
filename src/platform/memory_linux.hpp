#pragma once
// Shared by the Linux sensor reader, Quick Resume and the game switcher.
#include "memory_usage.hpp"

#include <filesystem>
#include <map>
#include <set>
#include <utility>

namespace linux_memory {
using Clients = std::set<std::pair<std::string, uint64_t>>;
uint64_t resident(const std::filesystem::path& process);
void addDrm(const std::filesystem::path& process, Clients& seen, MemoryUsage& usage);
using Processes = std::map<uint32_t, uint64_t>;
Processes nvidiaProcesses();
// The largest awake card (used and total MiB). Skip small shared pools for warnings.
std::optional<std::pair<int, int>> warningCard();
}
