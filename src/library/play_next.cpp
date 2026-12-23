#include "play_next.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <map>
#include <unordered_map>

namespace play_next {
namespace {
constexpr float alike = 0.16f;            // Below it two games share little more than a genre.
constexpr uint32_t brief_minutes = 10 * 60;
constexpr int loved_percent = 90;
constexpr uint32_t loved_reviews = 500;
constexpr uint64_t long_wait = 365ull * 24 * 3600;

// 0..1, the same for a game all day (FNV-1a).
float turn(std::string_view key, int day) {
    uint32_t hash = 2166136261u;
    const auto mix = [&](unsigned char c) { hash = (hash ^ c) * 16777619u; };
    for (const char c : key) mix(static_cast<unsigned char>(c));
    for (int i = 0; i < 4; ++i) mix(static_cast<unsigned char>(day >> (i * 8)));
    hash ^= hash >> 15; hash *= 2246822519u; hash ^= hash >> 13;
    return static_cast<float>(hash & 0xffff) / 65535.0f;
}
int yearOf(uint64_t seconds) {
    const auto time = static_cast<std::time_t>(seconds);
    std::tm parts{};
#ifdef _WIN32
    if (gmtime_s(&parts, &time)) return 0;
#else
    if (!gmtime_r(&time, &parts)) return 0;
#endif
    return parts.tm_year + 1900;
}
}

std::vector<Pick> choose(const game_index::Index& index, const std::vector<Candidate>& candidates, const std::vector<std::string>& recent,
                         int day, uint64_t now, size_t most) {
    // How much each game is like one of the last few played, and which.
    struct Match { float score = 0; const game_index::Record* of = nullptr; };
    std::unordered_map<std::string, Match> matches;
    float weight = 1;
    for (size_t i = 0; i < recent.size() && i < 4; ++i, weight -= 0.12f) {
        const auto* played = index.get(recent[i]);
        if (!played || played->title.empty()) continue;
        for (const auto& [record, score] : index.similar(recent[i], 60)) {
            auto& match = matches[record->key];
            if (score * weight > match.score) match = {score * weight, played};
        }
    }
    struct Scored { Pick pick; float score = 0; std::vector<Pick> other; };
    std::vector<Scored> all;
    for (const auto& candidate : candidates) {
        const auto* record = index.get(candidate.key);
        if (record && record->played()) continue;
        Scored entry;
        entry.score = 0.30f * turn(candidate.key, day) + (candidate.installed ? 0.12f : 0.0f);
        // Every reason that holds, the strongest first; the row mixes them below.
        if (record) {
            if (const auto found = matches.find(candidate.key); found != matches.end() && found->second.score >= alike) {
                entry.score += std::min(1.0f, found->second.score * 1.6f);
                entry.other.push_back({candidate.key, Reason::like, found->second.of->title, 0});
            }
            if (const float rating = game_index::ratingScore(*record); rating >= 0) entry.score += 0.5f * rating / 100.0f;
            if (record->review_percent && *record->review_percent >= loved_percent && record->review_count.value_or(0) >= loved_reviews)
                entry.other.push_back({candidate.key, Reason::loved, {}, *record->review_percent});
            if (record->hltb_main && *record->hltb_main >= 30 && *record->hltb_main <= brief_minutes) {
                entry.score += 0.08f;
                entry.other.push_back({candidate.key, Reason::brief, {}, static_cast<int>(*record->hltb_main)});
            }
            if (record->first_seen && now > record->first_seen + long_wait)
                if (const int year = yearOf(record->first_seen); year > 2000) entry.other.push_back({candidate.key, Reason::waiting, {}, year});
        }
        entry.other.push_back({candidate.key, Reason::unplayed, {}, 0});
        all.push_back(std::move(entry));
    }
    std::sort(all.begin(), all.end(), [](const Scored& a, const Scored& b) { return a.score != b.score ? a.score > b.score : a.other.front().key < b.other.front().key; });
    // One reason (and one game compared to) does not fill the row: the next one that holds is said instead.
    std::vector<Pick> result;
    std::map<Reason, size_t> said;
    std::map<std::wstring, size_t> compared;
    for (auto& entry : all) {
        if (result.size() >= most) break;
        const auto fits = [&](const Pick& pick) {
            return pick.reason == Reason::unplayed || (said[pick.reason] < 3 && (pick.reason != Reason::like || compared[pick.like] < 2));
        };
        auto pick = *std::find_if(entry.other.begin(), entry.other.end(), fits);
        ++said[pick.reason];
        if (pick.reason == Reason::like) ++compared[pick.like];
        result.push_back(std::move(pick));
    }
    return result;
}

std::wstring text(const Pick& pick) {
    switch (pick.reason) {
    case Reason::like: return tr(L"Podobne do: ") + pick.like;
    case Reason::brief: {
        const int hours = std::max(1, (pick.value + 30) / 60);
        return tr(L"Główny wątek: ok. ") + std::to_wstring(hours) + tr(L" godz.");
    }
    case Reason::loved: return tr(L"Pozytywne opinie: ") + std::to_wstring(pick.value) + L"%";
    case Reason::waiting: return tr(L"Czeka w bibliotece od ") + std::to_wstring(pick.value);
    case Reason::unplayed: break;
    }
    return {};
}
}
