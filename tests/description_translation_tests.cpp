// Tłumacz opisy gier (src/library/description_translation.cpp): telling a text's language, the cache under its
// fingerprint, DeepL's request and answers, and the model's answer cleaned. No network.
// A run on the real DeepL (nothing is checked, the key comes from DEEPL_API_KEY):
//   description_translation_tests --live [pl|en|de|es|fr|pt-BR]
// and --store-key saves DEEPL_API_KEY as Launchme's DeepL key (Klucze usług).
#include "../src/library/description_translation.hpp"
#include "../src/platform/system.hpp"
#include "../src/platform/text_encoding.hpp"
#include "../src/platform/user_config.hpp"

#include <filesystem>
#include <iostream>
#include <string_view>

using namespace description_translation;

namespace {
int fail(int code, const char* what) { std::cerr << "description_translation_tests: " << what << '\n'; return code; }
HttpResponse reply(std::string body, uint32_t status = 200) {
    HttpResponse response;
    response.status = status;
    response.body.assign(body.begin(), body.end());
    return response;
}
constexpr const wchar_t* english =
    L"Explore a vast and dangerous land to help Link regain his memories following a 100-year slumber in this critically-acclaimed "
    L"open-air adventure. The kingdom of Hyrule is yours to explore, and you can climb towers and mountains in search of new destinations.";
constexpr const wchar_t* polish =
    L"Przemierzaj rozległą i niebezpieczną krainę, aby pomóc Linkowi odzyskać wspomnienia po stuletnim śnie. Królestwo Hyrule jest "
    L"twoje i możesz wspinać się na wieże oraz góry w poszukiwaniu nowych miejsc, które czekają na odkrycie.";
constexpr const wchar_t* german =
    L"Erkunde ein weites und gefährliches Land, um Link dabei zu helfen, seine Erinnerungen nach einem hundertjährigen Schlaf "
    L"zurückzugewinnen. Das Königreich Hyrule steht dir offen und du kannst auf Türme und Berge klettern.";
constexpr const wchar_t* spanish =
    L"Explora una tierra vasta y peligrosa para ayudar a Link a recuperar sus recuerdos tras un sueño de cien años. El reino de "
    L"Hyrule es tuyo y puedes escalar torres y montañas en busca de nuevos destinos con un mundo lleno de secretos.";
constexpr const wchar_t* french =
    L"Explorez une terre vaste et dangereuse pour aider Link à retrouver ses souvenirs après un sommeil de cent ans. Le royaume "
    L"d'Hyrule est à vous et vous pouvez escalader les tours et les montagnes pour trouver des destinations dans cette aventure.";
constexpr const wchar_t* portuguese =
    L"Explore uma terra vasta e perigosa para ajudar Link a recuperar suas memórias após um sono de cem anos. O reino de Hyrule é "
    L"seu para explorar, e você pode escalar torres e montanhas em busca de novos destinos com um mundo cheio de segredos.";

int live(int argc, char** argv) {
    const auto key = userSecret(L"DEEPL_API_KEY", L"deepl_api_key.txt");
    if (key.empty()) { std::cerr << "DEEPL_API_KEY is not set\n"; return 2; }
    const auto target = fromCode(argc > 2 ? argv[2] : "pl").value_or(Language::pl);
    if (const auto usage = deeplUsageRead(httpGetPrivate(deeplUsageEndpoint(key), deeplHeaders(key), 64 * 1024)))
        std::cout << "usage: " << usage->used << " / " << usage->limit << " characters this month\n";
    if (argc > 2 && std::string_view(argv[2]) == "--usage") return 0;
    for (const auto* text : {english, polish}) {
        if (!needsTranslation(text, target)) { std::cout << "skipped (already " << code(target) << ")\n"; continue; }
        const auto response = httpPostPrivate(deeplEndpoint(key), deeplHeaders(key), deeplBody(text, target), 1024 * 1024);
        const auto result = deeplRead(response, text, target);
        std::cout << "HTTP " << response.status << (result.ok ? " ok: " : " failed: ") << text_encoding::utf8Lenient(result.ok ? result.text : result.error) << '\n';
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::string_view(argv[1]) == "--live") return live(argc, argv);
    if (argc >= 2 && std::string_view(argv[1]) == "--store-key") {
        const auto value = system_info::environment(L"DEEPL_API_KEY", 1024);
        if (!value || value->empty()) { std::cerr << "DEEPL_API_KEY is not set\n"; return 2; }
        const bool saved = saveUserSecret(L"deepl_api_key.txt", *value);
        std::cout << (saved ? "saved\n" : "not saved\n");
        return saved ? 0 : 3;
    }
    // Codes and names.
    if (code(Language::pt_br) != "pt-BR" || fromCode("pt-BR") != Language::pt_br || fromCode("xx") || deeplTarget(Language::en) != "EN-US")
        return fail(1, "codes");
    // Telling the language.
    if (detect(english) != Language::en) return fail(2, "english");
    if (detect(polish) != Language::pl) return fail(3, "polish");
    if (detect(german) != Language::de) return fail(4, "german");
    if (detect(spanish) != Language::es) return fail(5, "spanish");
    if (detect(french) != Language::fr) return fail(6, "french");
    if (detect(portuguese) != Language::pt_br) return fail(7, "portuguese");
    if (detect(L"Zelda") || detect(L"")) return fail(8, "too short to tell");
    if (!needsTranslation(english, Language::pl) || needsTranslation(polish, Language::pl) || needsTranslation(L"Action, RPG", Language::pl))
        return fail(9, "needsTranslation");
    // One fingerprint per text, its outer spaces ignored.
    if (fingerprint(english).size() != 16 || fingerprint(english) != fingerprint(std::wstring(L"  ") + english + L"\n") || fingerprint(english) == fingerprint(polish))
        return fail(10, "fingerprint");
    // The cache: per language, under the text's fingerprint.
    {
        const auto folder = std::filesystem::temp_directory_path() / L"launchme-description-translation-tests";
        std::error_code ec;
        std::filesystem::remove_all(folder, ec);
        if (load(folder, Language::pl, english)) return fail(11, "empty cache");
        if (!save(folder, Language::pl, english, polish)) return fail(12, "save");
        const auto loaded = load(folder, Language::pl, english);
        if (!loaded || *loaded != polish || load(folder, Language::de, english)) return fail(13, "load");
        if (cacheFile(folder, Language::pl, english).parent_path().filename() != L"pl") return fail(14, "cache folder");
        if (cachedCount(folder, Language::pl) != 1 || cachedCount(folder, Language::de) != 0) return fail(26, "cached count");
        std::filesystem::remove_all(folder, ec);
    }
    // DeepL: the endpoint by the key, the body, and its answers.
    if (deeplEndpoint(L"abc:fx") != L"https://api-free.deepl.com/v2/translate" || deeplEndpoint(L"abc") != L"https://api.deepl.com/v2/translate")
        return fail(15, "endpoint");
    if (deeplHeaders(L"abc:fx").find(L"Authorization: DeepL-Auth-Key abc:fx\r\n") != 0) return fail(16, "headers");
    if (const auto body = deeplBody(L"Hi \"there\"", Language::pl); body.find(R"("text":["Hi \"there\""])") == std::string::npos || body.find(R"("target_lang":"PL")") == std::string::npos)
        return fail(17, "body");
    {
        const auto done = deeplRead(reply(R"({"translations":[{"detected_source_language":"EN","text":"Cześć"}]})"), english, Language::pl);
        if (!done.ok || done.text != L"Cześć") return fail(18, "translated");
        const auto same = deeplRead(reply(R"({"translations":[{"detected_source_language":"PL","text":"inne"}]})"), polish, Language::pl);
        if (!same.ok || same.text != polish) return fail(19, "already in the target language");
        const auto brazil = deeplRead(reply(R"({"translations":[{"detected_source_language":"PT","text":"x"}]})"), portuguese, Language::pt_br);
        if (!brazil.ok || brazil.text != portuguese) return fail(20, "PT-BR read as PT");
        if (deeplRead(reply("", 403), english, Language::pl).ok || deeplRead(reply("", 403), english, Language::pl).error.empty()) return fail(21, "refused key");
        if (deeplRead(reply("", 456), english, Language::pl).status != 456 || deeplRead(reply("{}"), english, Language::pl).ok) return fail(22, "limit, bad answer");
    }
    // DeepL's month: used and limit.
    {
        if (deeplUsageEndpoint(L"abc:fx") != L"https://api-free.deepl.com/v2/usage") return fail(27, "usage endpoint");
        const auto usage = deeplUsageRead(reply(R"({"character_count":12345,"character_limit":500000})"));
        if (!usage || usage->used != 12345 || usage->limit != 500000) return fail(28, "usage");
        if (deeplUsageRead(reply("", 403)) || deeplUsageRead(reply(R"({"character_count":1})"))) return fail(29, "usage refused or partial");
    }
    // The model: its instruction, and its answer without fences or quotes.
    if (modelPrompt(Language::de).find(L"into German") == std::wstring::npos) return fail(23, "prompt");
    if (modelTokens(english) < 512 || modelTokens(std::wstring(20000, L'a')) != 4096) return fail(24, "tokens");
    if (modelRead(L"```text\nCześć\n```", english).text != L"Cześć" || modelRead(L"„Cześć”", english).text != L"Cześć" ||
        modelRead(L"  Cześć  ", english).text != L"Cześć" || modelRead(L"  ", english).ok)
        return fail(25, "model answer");
    std::cout << "description_translation_tests: ok\n";
    return 0;
}
