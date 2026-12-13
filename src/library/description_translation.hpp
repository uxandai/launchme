#pragma once
// Tłumacz opisy gier: a game's description, as its sources wrote it, in one of the interface's languages.
// DeepL (a free API key) translates it, or the assistant's model when the player lets her
// (src/app/description_translation.cpp). Each text is translated once per language: the answer is kept
// on disk under the text's fingerprint, so the same description (another copy of the game, the next
// start) is never sent again; a text already in that language is not sent at all. Pure apart from
// the cache files.
#include "../net/http.hpp"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace description_translation {

enum class Language { pl, en, de, es, fr, pt_br };
inline constexpr std::array<Language, 6> all{Language::pl, Language::en, Language::de, Language::es, Language::fr, Language::pt_br};

std::string_view code(Language language);             // "pl", "en", "de", "es", "fr", "pt-BR" (settings, cache folders).
std::optional<Language> fromCode(std::string_view code);
const wchar_t* nativeName(Language language);         // "Polski", "English", ... (the settings' list).
const wchar_t* englishName(Language language);        // "Polish", ... (the model's instruction).
std::string_view deeplTarget(Language language);      // DeepL's target_lang: "PL", "EN-US", "PT-BR", ...

// The text's language by its most common short words; nullopt when it cannot tell.
std::optional<Language> detect(std::wstring_view text);
// Worth sending: some words long, and not (as far as detect() can tell) in `target` already.
bool needsTranslation(std::wstring_view text, Language target);
// 16 hex digits naming the text (FNV-1a 64 of its UTF-8, outer spaces ignored).
std::string fingerprint(std::wstring_view text);

// The disk cache: <folder>/<code>/<fingerprint>.txt holding the translation (UTF-8).
std::filesystem::path cacheFile(const std::filesystem::path& folder, Language target, std::wstring_view text);
std::optional<std::wstring> load(const std::filesystem::path& folder, Language target, std::wstring_view text);
bool save(const std::filesystem::path& folder, Language target, std::wstring_view text, std::wstring_view translation);
size_t cachedCount(const std::filesystem::path& folder, Language target); // Translations kept for this language.

struct Result {
    bool ok = false;
    std::wstring text;     // ok: the translation (the original when it was already in the target language).
    std::wstring error;    // !ok: a short reason for the player.
    uint32_t status = 0;   // HTTP status of a failed request (0: no answer).
};

// DeepL API: a Free key (ending in ":fx") goes to api-free.deepl.com, a Pro key to api.deepl.com.
std::wstring deeplEndpoint(std::wstring_view key);
std::wstring deeplHeaders(std::wstring_view key);
std::string deeplBody(std::wstring_view text, Language target);
Result deeplRead(const HttpResponse& response, std::wstring_view original, Language target);
// The month's characters (GET /v2/usage): used and the key's limit (500 000 on a Free key).
struct Usage { uint64_t used = 0, limit = 0; };
std::wstring deeplUsageEndpoint(std::wstring_view key);
std::optional<Usage> deeplUsageRead(const HttpResponse& response);

// The assistant's model: its instruction, and its answer cleaned of quotes and code fences.
std::wstring modelPrompt(Language target);
int modelTokens(std::wstring_view text); // Room for the answer.
Result modelRead(std::wstring_view answer, std::wstring_view original);

} // namespace description_translation
