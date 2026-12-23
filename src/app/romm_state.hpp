#pragma once
// RomM (src/app/romm.cpp): the connected server, its games, the page's filter and what is on its way here.
#include "../library/emulation_platforms.hpp"
#include "../library/romm.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace romm_ui {
// The game behind a row of Pobierania ("romm:12"); 0: another source's.
inline int64_t idOf(std::string_view source_id) {
    int64_t id = 0;
    if (!source_id.starts_with("romm:")) return 0;
    source_id.remove_prefix(5);
    const auto end = source_id.data() + source_id.size();
    const auto [at, error] = std::from_chars(source_id.data(), end, id);
    return error == std::errc{} && at == end ? id : 0;
}
// A console's own colour, as on its shelf.
inline uint32_t tone(std::wstring_view platform) {
    for (const auto& one : emulation_platforms) if (one.name == platform) {
        const auto part = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return part(one.red) << 16 | part(one.green) << 8 | part(one.blue);
    }
    return 0x3A5BA0;
}
}

namespace launcher_state {
struct Romm {
    romm::Server server;
    bool read = false;              // The kept connection was looked for.
    std::wstring address, status;   // Typed before the code; what the last connection said.
    bool connecting = false;
    std::shared_ptr<const romm::Library> library;
    bool loading = false, again = false, failed = false;
    romm::Error error = romm::Error::none;
    uint64_t loaded_at = 0;
    uint32_t generation = 0;        // Another server's answers are dropped.
    std::set<int64_t> here;         // Games already in the ROM folder.
    bool looking = false, look_again = false;
    enum class Sort { name, added, size };
    struct Filter {
        std::wstring query;
        int platform = 0;
        bool here = false;
        Sort sort = Sort::name;
        int active() const { return (platform ? 1 : 0) + (here ? 1 : 0) + (sort != Sort::name ? 1 : 0); }
    } filter;
    uint64_t query_at = 0;
    struct Job {
        romm::Rom rom;
        std::wstring platform;
        std::filesystem::path folder;
        std::shared_ptr<std::atomic_bool> cancel = std::make_shared<std::atomic_bool>(false);
        romm::Progress progress;
        uint32_t number = 0;
    };
    std::optional<Job> job;
    std::deque<Job> queue;
    uint32_t next_number = 0;
};
}
