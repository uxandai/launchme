#include "description_translation.hpp"
#include "../i18n/i18n.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <unordered_map>

namespace description_translation {
namespace {
struct Info { Language language; std::string_view code; const wchar_t* native; const wchar_t* english; std::string_view deepl; };
constexpr std::array<Info, 6> infos{{
    {Language::pl, "pl", L"Polski", L"Polish", "PL"},
    {Language::en, "en", L"English", L"English", "EN-US"},
    {Language::de, "de", L"Deutsch", L"German", "DE"},
    {Language::es, "es", L"Español", L"Spanish", "ES"},
    {Language::fr, "fr", L"Français", L"French", "FR"},
    {Language::pt_br, "pt-BR", L"Português (Brasil)", L"Brazilian Portuguese", "PT-BR"},
}};
const Info& info(Language language) {
    for (const auto& item : infos) if (item.language == language) return item;
    return infos[0];
}

// Short words only one of the languages uses this often (shared ones, like "de" or "a", are left out).
const std::unordered_map<std::wstring, Language>& markers() {
    static const auto words = [] {
        std::unordered_map<std::wstring, Language> map;
        const auto add = [&](Language language, std::initializer_list<const wchar_t*> list) { for (const auto* word : list) map.emplace(word, language); };
        add(Language::en, {L"the", L"and", L"of", L"is", L"you", L"your", L"with", L"for", L"that", L"it", L"this", L"are", L"from", L"be",
                           L"will", L"by", L"their", L"its", L"can", L"into", L"they", L"has", L"have", L"or", L"which", L"through"});
        add(Language::pl, {L"i", L"w", L"z", L"się", L"nie", L"jest", L"że", L"jak", L"oraz", L"od", L"po", L"przez", L"dla", L"ich", L"jego",
                           L"jej", L"który", L"która", L"które", L"aby", L"czy", L"tym", L"tak", L"gry", L"gra", L"swoje", L"ze", L"są",
                           L"będzie", L"można"});
        add(Language::de, {L"der", L"die", L"das", L"und", L"ist", L"du", L"mit", L"den", L"ein", L"eine", L"einen", L"zu", L"von", L"nicht",
                           L"auf", L"für", L"sich", L"dem", L"des", L"im", L"auch", L"als", L"wird", L"werden", L"oder", L"deine", L"dein",
                           L"sie", L"bei", L"aus", L"nach"});
        add(Language::es, {L"el", L"los", L"las", L"una", L"con", L"es", L"del", L"su", L"sus", L"al", L"lo", L"pero", L"más", L"y", L"juego",
                           L"muy", L"también", L"nuevo", L"nueva", L"cada", L"hay"});
        add(Language::fr, {L"le", L"les", L"des", L"et", L"une", L"est", L"du", L"dans", L"pour", L"qui", L"vous", L"sur", L"au", L"avec",
                           L"pas", L"votre", L"vos", L"aux", L"ce", L"cette", L"ses", L"jeu", L"sont", L"plus", L"leur", L"il", L"elle"});
        add(Language::pt_br, {L"os", L"dos", L"das", L"um", L"uma", L"em", L"com", L"na", L"você", L"seu", L"sua", L"seus", L"suas", L"não",
                              L"mais", L"ao", L"pelo", L"pela", L"jogo", L"é", L"e", L"também", L"isso", L"essa", L"esse"});
        return map;
    }();
    return words;
}
// Letters that give a language away (half a word each).
std::optional<Language> letterOf(wchar_t ch) {
    switch (ch) {
    case L'ą': case L'ć': case L'ę': case L'ł': case L'ń': case L'ś': case L'ź': case L'ż':
    case L'Ą': case L'Ć': case L'Ę': case L'Ł': case L'Ń': case L'Ś': case L'Ź': case L'Ż': return Language::pl;
    case L'ä': case L'ö': case L'ü': case L'ß': case L'Ä': case L'Ö': case L'Ü': return Language::de;
    case L'ñ': case L'¿': case L'¡': return Language::es;
    case L'è': case L'ê': case L'œ': case L'ù': return Language::fr;
    case L'ã': case L'õ': return Language::pt_br;
    default: return std::nullopt;
    }
}
bool letter(wchar_t ch) { return (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= 0xC0 && ch != 0xD7 && ch != 0xF7); }
wchar_t lower(wchar_t ch) {
    if (ch >= L'A' && ch <= L'Z') return static_cast<wchar_t>(ch - L'A' + L'a');
    switch (ch) { // The capitals the marker words start with (towlower may know only ASCII).
    case L'Ł': return L'ł'; case L'Ś': return L'ś'; case L'Ż': return L'ż'; case L'É': return L'é';
    default: return static_cast<wchar_t>(std::towlower(ch));
    }
}
std::wstring_view trimmed(std::wstring_view text) { return ascii_text::trim(text); }
} // namespace

std::string_view code(Language language) { return info(language).code; }
std::optional<Language> fromCode(std::string_view value) {
    for (const auto& item : infos) if (item.code == value) return item.language;
    return std::nullopt;
}
const wchar_t* nativeName(Language language) { return info(language).native; }
const wchar_t* englishName(Language language) { return info(language).english; }
std::string_view deeplTarget(Language language) { return info(language).deepl; }

std::optional<Language> detect(std::wstring_view text) {
    std::array<double, all.size()> score{};
    const auto at = [](Language language) { return static_cast<size_t>(std::find(all.begin(), all.end(), language) - all.begin()); };
    size_t words = 0;
    std::wstring word;
    const auto flush = [&] {
        if (word.empty()) return;
        ++words;
        if (const auto found = markers().find(word); found != markers().end()) score[at(found->second)] += 1;
        word.clear();
    };
    for (const wchar_t ch : text) {
        if (const auto language = letterOf(ch)) score[at(*language)] += 0.5;
        if (letter(ch)) word += lower(ch); else flush();
        if (words > 600) break; // Enough to tell.
    }
    flush();
    if (words < 6) return std::nullopt;
    size_t best = 0, second = 1;
    if (score[second] > score[best]) std::swap(best, second);
    for (size_t i = 2; i < score.size(); ++i) {
        if (score[i] > score[best]) { second = best; best = i; }
        else if (score[i] > score[second]) second = i;
    }
    if (score[best] < std::max(3.0, static_cast<double>(words) * 0.06) || score[best] < score[second] * 1.5) return std::nullopt;
    return all[best];
}

bool needsTranslation(std::wstring_view text, Language target) {
    const auto body = trimmed(text);
    if (body.size() < 40) return false; // A word or two: nothing worth a request.
    return detect(body) != target;
}

std::string fingerprint(std::wstring_view text) {
    uint64_t hash = 1469598103934665603ull;
    for (const unsigned char byte : text_encoding::utf8Lenient(trimmed(text))) { hash ^= byte; hash *= 1099511628211ull; }
    static constexpr char digits[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) { out[static_cast<size_t>(i)] = digits[hash & 15]; hash >>= 4; }
    return out;
}

std::filesystem::path cacheFile(const std::filesystem::path& folder, Language target, std::wstring_view text) {
    return folder / std::filesystem::path(std::string(code(target))) / std::filesystem::path(fingerprint(text) + ".txt");
}
std::optional<std::wstring> load(const std::filesystem::path& folder, Language target, std::wstring_view text) {
    const auto stored = file_io::readText(cacheFile(folder, target, text), 256 * 1024);
    if (stored.empty()) return std::nullopt;
    auto value = text_encoding::wideLenient(stored);
    if (value.empty()) return std::nullopt;
    return value;
}
bool save(const std::filesystem::path& folder, Language target, std::wstring_view text, std::wstring_view translation) {
    if (trimmed(translation).empty()) return false;
    const auto file = cacheFile(folder, target, text);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    return atomic_file::write(file, text_encoding::utf8Lenient(translation));
}

size_t cachedCount(const std::filesystem::path& folder, Language target) {
    std::error_code ec;
    size_t count = 0;
    for (std::filesystem::directory_iterator it(folder / std::filesystem::path(std::string(code(target))), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == L".txt") ++count;
    return count;
}

std::wstring deeplUsageEndpoint(std::wstring_view key) {
    return key.ends_with(L":fx") ? L"https://api-free.deepl.com/v2/usage" : L"https://api.deepl.com/v2/usage";
}
std::optional<Usage> deeplUsageRead(const HttpResponse& response) {
    if (response.status != 200 || response.body.empty()) return std::nullopt;
    const auto parsed = json::parse(std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()));
    const auto* used = parsed ? parsed->get("character_count") : nullptr;
    const auto* limit = parsed ? parsed->get("character_limit") : nullptr;
    if (!used || !limit || used->type != json::Value::Type::number || limit->type != json::Value::Type::number || limit->numeric <= 0) return std::nullopt;
    return Usage{static_cast<uint64_t>(std::max(0.0, used->numeric)), static_cast<uint64_t>(limit->numeric)};
}

std::wstring deeplEndpoint(std::wstring_view key) {
    return key.ends_with(L":fx") ? L"https://api-free.deepl.com/v2/translate" : L"https://api.deepl.com/v2/translate";
}
std::wstring deeplHeaders(std::wstring_view key) {
    return L"Authorization: DeepL-Auth-Key " + std::wstring(trimmed(key)) + L"\r\nContent-Type: application/json\r\nAccept: application/json\r\n";
}
std::string deeplBody(std::wstring_view text, Language target) {
    return "{\"text\":[" + json::quote(text_encoding::utf8Lenient(trimmed(text))) + "],\"target_lang\":" + json::quote(deeplTarget(target)) +
           ",\"preserve_formatting\":true}";
}
Result deeplRead(const HttpResponse& response, std::wstring_view original, Language target) {
    Result result;
    result.status = response.status;
    if (response.status == 403) { result.error = tr(L"DeepL odrzucił klucz. Sprawdź go w Ustawieniach → Media i dane → Klucze usług."); return result; }
    if (response.status == 456) { result.error = tr(L"Miesięczny limit znaków DeepL jest wyczerpany."); return result; }
    if (response.status == 429) { result.error = tr(L"DeepL: za dużo zapytań naraz. Spróbuję później."); return result; }
    if (response.status != 200 || response.body.empty()) { result.error = tr(L"DeepL nie odpowiada. Spróbuję później."); return result; }
    const auto parsed = json::parse(std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()));
    const auto* list = parsed ? parsed->get("translations") : nullptr;
    if (!list || list->type != json::Value::Type::array || list->elements.empty()) { result.error = tr(L"DeepL nie odpowiada. Spróbuję później."); return result; }
    const auto& first = list->elements.front();
    const auto* text = first.get("text");
    const auto* detected = first.get("detected_source_language");
    // Already in the target language (DeepL tells which it read): the original, untouched.
    const auto base = [](std::string_view value) { return value.substr(0, value.find('-')); };
    if (detected && base(detected->stringOr()) == base(deeplTarget(target))) { result.ok = true; result.text = std::wstring(trimmed(original)); return result; }
    result.text = text ? text_encoding::wideLenient(text->stringOr()) : std::wstring{};
    result.ok = !trimmed(result.text).empty();
    if (!result.ok) result.error = tr(L"DeepL nie odpowiada. Spróbuję później.");
    return result;
}

std::wstring modelPrompt(Language target) {
    const std::wstring name = englishName(target);
    return L"You translate video game descriptions into " + name + L". Translate the whole text the user sends, faithfully and naturally, "
           L"as a game store would write it in " + name + L". Keep game titles, names of characters and places, and trademarks as they are. "
           L"Keep the paragraphs and line breaks. If the text is already in " + name + L", return it unchanged. "
           L"Answer with the translation only: no comments, no quotes, no Markdown.";
}
int modelTokens(std::wstring_view text) {
    return std::clamp(static_cast<int>(text.size() / 2) + 256, 512, 4096);
}
Result modelRead(std::wstring_view answer, std::wstring_view original) {
    Result result;
    auto text = trimmed(answer);
    // A code fence around it (```text ... ```): what is inside.
    if (text.starts_with(L"```")) {
        const auto line = text.find(L'\n');
        text = line == std::wstring_view::npos ? std::wstring_view{} : text.substr(line + 1);
        if (const auto end = text.rfind(L"```"); end != std::wstring_view::npos) text = text.substr(0, end);
        text = trimmed(text);
    }
    // Quotes around the whole answer, when the original had none.
    const auto quoted = [&](wchar_t open, wchar_t close) {
        return text.size() >= 2 && text.front() == open && text.back() == close && !(trimmed(original).starts_with(open));
    };
    if (quoted(L'"', L'"') || quoted(L'“', L'”') || quoted(L'„', L'”')) text = trimmed(text.substr(1, text.size() - 2));
    result.text = std::wstring(text);
    result.ok = !result.text.empty();
    if (!result.ok) result.error = tr(L"Asystentka nie przetłumaczyła opisu.");
    return result;
}

} // namespace description_translation
