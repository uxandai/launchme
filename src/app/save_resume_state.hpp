#pragma once
#include "../library/save_resume.hpp"
#include "../library/save_resume_synopsis.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct SaveResumeState {
    // Supported game id ("hollow_knight", "disco_elysium", ...) -> parsed progress (nullopt: checked, no save).
    std::map<std::string, std::optional<save_resume::Entry>> entries;
    std::set<std::string> pending;
    std::set<std::string> synopsis_pending;
    struct Retry { unsigned failures = 0; uint64_t next_at = 0; };
    std::map<std::string, Retry> synopsis_retries;
    save_resume::synopsis::Cache synopsis_cache;
    bool synopsis_cache_loaded = false;
    bool catalog_user_loaded = false;
    uint32_t generation = 0;
    bool catalog_scanned = false;
    bool catalog_scanning = false;

    // Injectable save reader: tests leave this empty (never touching the real user's disk) or provide a stand-in.
    using Reader = std::function<std::optional<save_resume::Entry>(std::string_view)>;
    // Injectable AI synopsis generator: receives (game_name, entry, language), returns 1-2 sentence recap.
    using SynopsisGenerator = std::function<std::optional<std::wstring>(
        const std::wstring&, const save_resume::Entry&, i18n::Language)>;
    Reader reader;
    SynopsisGenerator synopsis_generator;

    Reader readerFor([[maybe_unused]] uint64_t account) const {
#ifndef LAUNCHME_UI_TEST
        if (!reader) return [account](std::string_view id) { return save_resume::readForGame(id, {}, account); };
#endif
        return reader;
    }

    void resetReads() {
        ++generation;
        entries.clear();
        pending.clear();
        synopsis_pending.clear();
        synopsis_retries.clear();
        catalog_scanned = catalog_scanning = false;
    }
};
