#pragma once
// Tłumacz opisy gier in Launcher (src/app/description_translation.cpp, src/library/description_translation.hpp).
#include "../net/http.hpp"
#include "../library/description_translation.hpp"
#include "../platform/user_config.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace launcher_state {
struct DescriptionTranslationState {
    // "<language>:<fingerprint>" → the text to show (the original when it needs no translation);
    // nullopt: being translated, or it failed in this run (not asked again until the settings change).
    std::unordered_map<std::string, std::optional<std::wstring>> known;
    std::deque<std::pair<std::string, std::wstring>> waiting; // Id and original, asked one at a time.
    bool busy = false;           // A text is with the worker (even one of an older generation: one at a time).
    bool stopped = false;        // A failure (no key, a refused key, the limit, no network): nothing more this run.
    uint32_t generation = 0;     // Settings changed: answers still on their way are dropped.
    // What translatedDescription answered last for a few texts (the details, Krótki opis, the pane are drawn
    // every frame): its answer stands until a translation arrives or the settings change (revision).
    struct Answer { std::wstring text, shown; description_translation::Language target{}; uint32_t revision = 0; bool valid = false; };
    std::array<Answer, 4> answers;
    size_t next_answer = 0;
    uint32_t revision = 0;
    // DeepL's transport; tests replace it (nothing reaches DeepL from a test).
    std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, const std::string& body)> post =
        [](const std::wstring& url, const std::wstring& headers, const std::string& body) { return httpPostPrivate(url, headers, body, 1024 * 1024); };
    std::function<std::wstring()> key = [] { return userSecret(L"DEEPL_API_KEY", L"deepl_api_key.txt"); }; // Read on the worker.
    std::function<HttpResponse(const std::wstring& url, const std::wstring& headers)> get =
        [](const std::wstring& url, const std::wstring& headers) { return httpGetPrivate(url, headers, 64 * 1024); };
    std::chrono::steady_clock::time_point prefetch_at{}; // The games around the focus, looked at now and then.
    // Media i dane's figures: translations on disk and DeepL's month (read on a worker every 20 s at most).
    size_t cached = 0;
    std::optional<description_translation::Usage> usage;
    bool stats_busy = false;
    std::chrono::steady_clock::time_point stats_at{};
};
} // namespace launcher_state
