#pragma once

#include "../library/storage.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace launcher_state {

struct StorageDuplicate {
    std::string group_id;
    std::string primary_key;
    std::wstring name;
    std::wstring platforms;
    size_t installed_copies = 0;
    uint64_t total_bytes = 0;
};

struct StorageState {
    storage::Cache cache;
    std::vector<storage::DriveInfo> drives;
    std::vector<storage::GameSizeEntry> games;
    std::vector<StorageDuplicate> duplicates;
    std::vector<storage::CacheBucket> caches;
    std::set<std::string> clearing; // Caches being emptied now (a cache's slug).
    std::unordered_map<std::string, int> cover_slots; // gameKey -> Renderer::storage_covers_ slot.
    uint64_t total_games_bytes = 0;
    uint64_t total_cache_bytes = 0;
    // Drill-down (Page::storage_games):
    // sort_mode: 0 = size desc, 1 = size asc, 2 = oldest/never played first, 3 = most recently played first.
    int sort_mode = 0;
    std::wstring drive_filter; // Empty = all drives, else e.g. L"D:\\".
    std::string confirm_delete_key; // Two-press confirmation key for the red Uninstall / Delete pill.
    uint64_t installed_signature = 0; // Hash of installed games; triggers auto-refresh when a game is installed or uninstalled.
    bool measured = false;
    bool scanning = false;
    size_t scan_done = 0;
    size_t scan_total = 0;
    uint64_t generation = 0;
    uint64_t cover_generation = 0;
    std::shared_ptr<std::atomic_bool> cancel;
};

} // namespace launcher_state
