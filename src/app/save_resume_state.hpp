#pragma once
#include "../library/save_resume.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct SaveResumeState {
    // Supported game id ("hollow_knight", "silksong", "esoteric_ebb") -> parsed progress (nullopt: checked, no save).
    std::map<std::string, std::optional<save_resume::Entry>> entries;
    std::set<std::string> pending;
    uint32_t generation = 0;
    bool catalog_scanned = false;
    bool catalog_scanning = false;
    // Injectable reader: tests leave this empty (never touching the real user's disk) or provide a stand-in.
    using Reader = std::function<std::optional<save_resume::Entry>(std::string_view)>;
#ifdef LAUNCHME_UI_TEST
    Reader reader;
#else
    Reader reader = [](std::string_view id) { return save_resume::readForGame(id); };
#endif
};
