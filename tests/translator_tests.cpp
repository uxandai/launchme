#include "../plugins/translator/service.hpp"
#include "../src/plugins/manifest.hpp"
#include "../src/platform/text_encoding.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    using namespace screen_translator;
    using namespace plugins::wire;
    using json::number;

    // 1. SDK 6 manifest validation: accepts game_companion + hostTranslate on sdk 6, rejects on sdk 5.
    {
        const std::string arch = std::string(plugins::host_architecture);
        const std::string ext = std::string(plugins::library_extension);
        const std::string valid_manifest = R"({
            "apiVersion": 1, "sdk": 6, "architecture": ")" + arch + R"(",
            "id": "launchme.translator", "version": "1.0.0", "entry": "translator)" + ext + R"(",
            "hostTranslate": true,
            "name": {"pl": "Tłumacz", "en": "Translator"},
            "contributions": [
                {"id": "comp", "kind": "game_companion", "title": {"pl": "Tłumacz w grze", "en": "In-game Translator"}, "command": "translate"}
            ]
        })";
        const auto m = plugins::parseManifest(valid_manifest);
        if (m.sdk != 6 || !m.host_translate || m.contributions.size() != 1 || m.contributions[0].kind != "game_companion") return 1;

        const std::string bad_sdk5 = R"({
            "apiVersion": 1, "sdk": 5, "architecture": ")" + arch + R"(",
            "id": "launchme.bad", "version": "1.0.0", "entry": "bad)" + ext + R"(",
            "hostTranslate": true,
            "name": "Bad"
        })";
        bool rejected = false;
        try { (void)plugins::parseManifest(bad_sdk5); } catch (...) { rejected = true; }
        if (!rejected) return 2;

        // Validate the real shipped plugins/translator/plugin.json manifest against the host validator.
        const auto manifest_path = std::filesystem::path(__FILE__).parent_path().parent_path() / "plugins" / "translator" / "plugin.json";
        std::ifstream mf(manifest_path, std::ios::binary);
        if (!mf) return 3;
        std::string shipped((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
        const auto replaceAll = [](std::string& s, std::string_view from, std::string_view to) {
            for (size_t pos = 0; (pos = s.find(from, pos)) != std::string::npos; pos += to.size())
                s.replace(pos, from.size(), to);
        };
        replaceAll(shipped, "\"windows-x64\"", "\"" + arch + "\"");
        replaceAll(shipped, "\"translator.dll\"", "\"translator" + ext + "\"");
        const auto parsed_shipped = plugins::parseManifest(shipped);
        if (parsed_shipped.id != "launchme.translator" || parsed_shipped.sdk != 6 || !parsed_shipped.host_translate) return 4;
    }

    // 2. OCR line grouping merges nearby dialogue lines and separates distant HUD blocks.
    {
        const std::vector<OcrBlock> raw = {
            {"Welcome to", 0.10f, 0.72f, 0.35f, 0.04f},
            {"the hidden village.", 0.10f, 0.77f, 0.42f, 0.04f},
            {"HP 100", 0.82f, 0.05f, 0.12f, 0.04f},
        };
        const auto grouped = groupLines(raw);
        if (grouped.size() != 2) return 10;
        if (grouped[0].text != "HP 100") return 11;
        if (grouped[1].text != "Welcome to the hidden village.") return 12;
    }

    // 3. Cache persistence round-trip.
    const auto temp_dir = std::filesystem::temp_directory_path() / L"launchme-translator-test";
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(dir, ec); }
    } cleanup{temp_dir};
    std::filesystem::create_directories(temp_dir);

    {
        std::map<std::string, std::string> cache;
        cache[cacheKey("en", "pl", "Hello hero")] = "Witaj bohaterze";
        if (!saveCache(temp_dir / L"cache.json", cache)) return 15;
        const auto loaded = loadCache(temp_dir / L"cache.json");
        if (loaded.size() != 1 || loaded.at(cacheKey("en", "pl", "Hello hero")) != "Witaj bohaterze") return 16;
    }

    // 4. Service flow: host_deepl 2-round proxy + cache hit on repeat + missing key handling.
    {
        int custom_calls = 0;
        Service svc([&](const std::wstring&, const std::wstring&, const std::string&) -> HttpResponse {
            ++custom_calls;
            return {200, {}};
        });

        auto activate_req = object();
        activate_req.properties["method"] = string("activate");
        activate_req.properties["locale"] = string("pl");
        auto act_params = object();
        act_params.properties["dataDirectory"] = string(text_encoding::utf8Lenient(temp_dir.wstring()));
        activate_req.properties["params"] = std::move(act_params);
        activate_req.properties["settings"] = object();
        (void)svc.dispatch(activate_req);

        auto settings = object();
        settings.properties["provider"] = string("host_deepl");
        settings.properties["source_lang"] = string("en");
        settings.properties["target_lang"] = string("pl");
        settings.properties["overlay_style"] = string("dark_pill");
        settings.properties["cache_enabled"] = boolean(true);

        // Missing DeepL key in host -> friendly guidance message.
        {
            auto req = object();
            req.properties["method"] = string("translateScreen");
            req.properties["locale"] = string("pl");
            req.properties["settings"] = settings;
            auto p = object();
            p.properties["mode"] = string("screenshot");
            p.properties["hostDeeplAvailable"] = boolean(false);
            auto lines = json::array();
            auto l = object();
            l.properties = {{"text", string("Press Start")}, {"x", number(0.2)}, {"y", number(0.8)}, {"w", number(0.3)}, {"h", number(0.05)}};
            lines.elements.push_back(std::move(l));
            p.properties["ocrLines"] = std::move(lines);
            req.properties["params"] = std::move(p);
            const auto ans = svc.dispatch(req);
            if (text(ans, "message").find("DeepL") == std::string::npos) return 20;
        }

        // Round 1 with hostDeeplAvailable == true -> returns translateRequests.
        json::Value round1;
        {
            auto req = object();
            req.properties["method"] = string("translateScreen");
            req.properties["locale"] = string("pl");
            req.properties["settings"] = settings;
            auto p = object();
            p.properties["mode"] = string("screenshot");
            p.properties["hostDeeplAvailable"] = boolean(true);
            auto lines = json::array();
            auto l = object();
            l.properties = {{"text", string("Press Start")}, {"x", number(0.2)}, {"y", number(0.8)}, {"w", number(0.3)}, {"h", number(0.05)}};
            lines.elements.push_back(std::move(l));
            p.properties["ocrLines"] = std::move(lines);
            req.properties["params"] = std::move(p);
            round1 = svc.dispatch(req);
            const auto* treqs = round1.get("translateRequests");
            if (!treqs || treqs->elements.size() != 1 || text(treqs->elements[0], "text") != "Press Start") return 21;
        }

        // Round 2 with host's translateResponses -> returns overlayBoxes and caches result.
        {
            auto req = object();
            req.properties["method"] = string("translateScreen");
            req.properties["locale"] = string("pl");
            req.properties["settings"] = settings;
            auto p = object();
            p.properties["mode"] = string("screenshot");
            p.properties["state"] = *round1.get("state");
            auto resps = json::array();
            auto r = object();
            r.properties = {{"id", string("0")}, {"ok", boolean(true)}, {"text", string("Naciśnij Start")}};
            resps.elements.push_back(std::move(r));
            p.properties["translateResponses"] = std::move(resps);
            req.properties["params"] = std::move(p);
            const auto round2 = svc.dispatch(req);
            const auto* boxes = round2.get("overlayBoxes");
            if (!boxes || boxes->elements.size() != 1 || text(boxes->elements[0], "text") != "Naciśnij Start") return 22;
        }

        // Repeat same OCR line -> served straight from cache (NO translateRequests)!
        {
            auto req = object();
            req.properties["method"] = string("translateScreen");
            req.properties["locale"] = string("pl");
            req.properties["settings"] = settings;
            auto p = object();
            p.properties["mode"] = string("screenshot");
            p.properties["hostDeeplAvailable"] = boolean(true);
            auto lines = json::array();
            auto l = object();
            l.properties = {{"text", string("Press Start")}, {"x", number(0.2)}, {"y", number(0.8)}, {"w", number(0.3)}, {"h", number(0.05)}};
            lines.elements.push_back(std::move(l));
            p.properties["ocrLines"] = std::move(lines);
            req.properties["params"] = std::move(p);
            const auto cached_ans = svc.dispatch(req);
            if (cached_ans.get("translateRequests") != nullptr) return 23;
            const auto* boxes = cached_ans.get("overlayBoxes");
            if (!boxes || boxes->elements.size() != 1 || text(boxes->elements[0], "text") != "Naciśnij Start") return 24;
        }

        // Live Mode duplicate frame skipped.
        {
            auto req = object();
            req.properties["method"] = string("translateScreen");
            req.properties["locale"] = string("pl");
            req.properties["settings"] = settings;
            auto p = object();
            p.properties["mode"] = string("live");
            p.properties["hostDeeplAvailable"] = boolean(true);
            auto lines = json::array();
            auto l = object();
            l.properties = {{"text", string("Press Start")}, {"x", number(0.2)}, {"y", number(0.8)}, {"w", number(0.3)}, {"h", number(0.05)}};
            lines.elements.push_back(std::move(l));
            p.properties["ocrLines"] = std::move(lines);
            req.properties["params"] = std::move(p);
            const auto live_dup = svc.dispatch(req);
            if (live_dup.get("overlayBoxes") != nullptr || live_dup.get("translateRequests") != nullptr) return 25;
        }
        if (custom_calls != 0) return 26;
    }

    // 5. Custom providers: custom_deepl, gemini, openai.
    {
        auto mock_http = [](const std::wstring& url, const std::wstring&, const std::string&) -> HttpResponse {
            std::string body;
            if (url.find(L"deepl.com") != std::wstring::npos) {
                body = R"({"translations":[{"text":"Miecz światła"}]})";
            } else if (url.find(L"generativelanguage.googleapis.com") != std::wstring::npos) {
                body = R"({"candidates":[{"content":{"parts":[{"text":"Nowa gra"}]}}]})";
            } else {
                body = R"({"choices":[{"message":{"content":"Wczytaj zapis"}}]})";
            }
            return {200, std::vector<uint8_t>(body.begin(), body.end())};
        };

        Config c1; c1.provider = "custom_deepl"; c1.deepl_key = "test-key:fx"; c1.target_lang = "pl";
        const auto r1 = translateCustom(c1, "Sword of Light", mock_http);
        if (!r1.ok || r1.text != "Miecz światła") return 30;

        Config c2; c2.provider = "gemini"; c2.ai_key = "gem-key"; c2.target_lang = "pl";
        const auto r2 = translateCustom(c2, "New Game", mock_http);
        if (!r2.ok || r2.text != "Nowa gra") return 31;

        Config c3; c3.provider = "openai"; c3.ai_key = "sk-key"; c3.target_lang = "pl";
        const auto r3 = translateCustom(c3, "Load Save", mock_http);
        if (!r3.ok || r3.text != "Wczytaj zapis") return 32;
    }

    std::cout << "Screen Translator plugin and SDK 6 tests passed\n";
    return 0;
}
