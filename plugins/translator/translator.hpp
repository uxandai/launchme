#pragma once
// Core pure logic for the Screen Translator plugin (inspired by Decky-Translator):
// - Groups nearby OCR lines into coherent text blocks / dialogue boxes
// - Persistent FNV-1a disk cache to avoid re-translating identical lines
// - Frame fingerprint deduplication for Live Mode
// - Custom DeepL / Gemini / OpenAI HTTP request builders and response parsers
#include "../../src/net/http.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace screen_translator {

struct OcrBlock {
    std::string text;
    float x = 0, y = 0, w = 0, h = 0;
};

struct HistoryItem {
    std::string original;
    std::string translated;
    std::string target_lang;
};

struct Config {
    std::string provider = "host_deepl"; // host_deepl, custom_deepl, gemini, openai
    std::string deepl_key;
    std::string ai_key;
    std::string ai_endpoint = "https://api.openai.com/v1/chat/completions";
    std::string ai_model = "gemini-2.0-flash";
    std::string source_lang = "auto";
    std::string target_lang = "pl";
    std::string overlay_style = "dark_pill";
    bool cache_enabled = true;
};

using HttpFn = std::function<HttpResponse(const std::wstring& url, const std::wstring& headers, const std::string& body)>;

// Groups vertically adjacent, horizontally overlapping OCR lines into dialogue blocks.
std::vector<OcrBlock> groupLines(const std::vector<OcrBlock>& raw_lines);

// Computes a stable 16-hex-char FNV-1a fingerprint of source|target|text.
std::string cacheKey(std::string_view source_lang, std::string_view target_lang, std::string_view text);

// Computes a frame fingerprint across all blocks so Live Mode skips unchanged frames.
std::string frameSignature(const std::vector<OcrBlock>& blocks);

// Loads/saves local translation cache (JSON object: key -> translated UTF-8 string).
std::map<std::string, std::string> loadCache(const std::filesystem::path& file);
bool saveCache(const std::filesystem::path& file, const std::map<std::string, std::string>& cache);

struct TranslateOutcome {
    bool ok = false;
    std::string text;
    std::string error;
};

// Direct custom-provider translation (used when provider != host_deepl).
TranslateOutcome translateCustom(const Config& cfg, std::string_view text, HttpFn transport = nullptr);

} // namespace screen_translator
