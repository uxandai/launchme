#include "service.hpp"
#include "../../src/platform/text_encoding.hpp"

#include <algorithm>

namespace screen_translator {
using namespace plugins::wire;
using json::number;

Service::Service(HttpFn transport) : transport_(std::move(transport)) {}

Config Service::readConfig(const json::Value& settings) const {
    Config cfg;
    if (const auto v = text(settings, "provider"); !v.empty()) cfg.provider = v;
    cfg.deepl_key = text(settings, "deepl_key");
    cfg.ai_key = text(settings, "ai_key");
    if (const auto v = text(settings, "ai_endpoint"); !v.empty()) cfg.ai_endpoint = v;
    if (const auto v = text(settings, "ai_model"); !v.empty()) cfg.ai_model = v;
    if (const auto v = text(settings, "source_lang"); !v.empty()) cfg.source_lang = v;
    if (const auto v = text(settings, "target_lang"); !v.empty()) cfg.target_lang = v;
    if (const auto v = text(settings, "overlay_style"); !v.empty()) cfg.overlay_style = v;
    if (const auto* c = settings.get("cache_enabled"); c && c->type == json::Value::Type::boolean) cfg.cache_enabled = c->flag;
    return cfg;
}

void Service::recordHistory(const std::string& original, const std::string& translated, const std::string& target_lang) {
    if (original.empty() || translated.empty()) return;
    if (!history_.empty() && history_.front().original == original && history_.front().translated == translated) return;
    history_.push_front({original, translated, target_lang});
    while (history_.size() > 60) history_.pop_back();
}

void Service::persistCache() const {
    if (data_dir_.empty()) return;
    saveCache(data_dir_ / L"cache.json", cache_);
}

json::Value Service::buildHistoryPage(bool polish) const {
    auto page = object();
    page.properties["title"] = string(polish ? "Tłumacz ekranu · Historia i pamięć" : "Screen Translator · History & cache");
    page.properties["status"] = string((polish ? "W pamięci podręcznej: " : "Cached entries: ") + std::to_string(cache_.size()));

    auto sections = json::array();
    {
        auto sec = object();
        sec.properties["title"] = string(polish ? "Akcje" : "Actions");
        auto items = json::array();
        {
            auto it = object();
            it.properties["title"] = string(polish ? "Przetłumacz aktywny ekran teraz" : "Translate active screen now");
            it.properties["command"] = string("translate_now");
            it.properties["icon"] = string("play");
            items.elements.push_back(std::move(it));
        }
        {
            auto it = object();
            it.properties["title"] = string(polish ? "Ukryj nakładkę tłumaczenia" : "Hide translation overlay");
            it.properties["command"] = string("clear_overlay");
            it.properties["icon"] = string("cross");
            items.elements.push_back(std::move(it));
        }
        {
            auto it = object();
            it.properties["title"] = string(polish ? "Wyczyść pamięć podręczną" : "Clear translation cache");
            it.properties["subtitle"] = string(std::to_string(cache_.size()));
            it.properties["command"] = string("clear_cache");
            it.properties["icon"] = string("trash");
            items.elements.push_back(std::move(it));
        }
        sec.properties["items"] = std::move(items);
        sections.elements.push_back(std::move(sec));
    }
    {
        auto sec = object();
        sec.properties["title"] = string(polish ? "Ostatnie tłumaczenia" : "Recent translations");
        sec.properties["empty"] = string(polish ? "Brak przetłumaczonych tekstów w tej sesji." : "No translated lines yet in this session.");
        auto items = json::array();
        for (const auto& h : history_) {
            auto it = object();
            it.properties["title"] = string(h.translated.substr(0, 240));
            it.properties["subtitle"] = string(h.original.substr(0, 240));
            items.elements.push_back(std::move(it));
        }
        sec.properties["items"] = std::move(items);
        sections.elements.push_back(std::move(sec));
    }
    page.properties["sections"] = std::move(sections);
    auto out = object();
    out.properties["page"] = std::move(page);
    return out;
}

json::Value Service::handleTranslateScreen(const json::Value& params, const Config& cfg, bool polish) {
    const std::string mode = text(params, "mode");
    // Round 2: host returned `translateResponses` for our `host_deepl` proxy request.
    if (const auto* responses = params.get("translateResponses"); responses && responses->type == json::Value::Type::array) {
        const auto* state = params.get("state");
        auto boxes = json::array();
        std::map<std::string, std::string> translated_map;
        std::string first_err;
        for (const auto& r : responses->elements) {
            const std::string id = text(r, "id");
            if (field(r, "ok").flag) {
                translated_map[id] = text(r, "text");
            } else if (first_err.empty()) {
                first_err = text(r, "error");
            }
        }
        bool cache_dirty = false;
        if (state && state->type == json::Value::Type::object) {
            if (const auto* pending = state->get("blocks"); pending && pending->type == json::Value::Type::array) {
                for (size_t i = 0; i < pending->elements.size(); ++i) {
                    const auto& b = pending->elements[i];
                    const std::string orig = text(b, "text");
                    std::string tr_text = text(b, "cached");
                    if (tr_text.empty()) {
                        if (const auto it = translated_map.find(std::to_string(i)); it != translated_map.end()) {
                            tr_text = it->second;
                            if (cfg.cache_enabled && !tr_text.empty()) {
                                cache_[cacheKey(cfg.source_lang, cfg.target_lang, orig)] = tr_text;
                                cache_dirty = true;
                            }
                        }
                    }
                    if (tr_text.empty()) continue;
                    recordHistory(orig, tr_text, cfg.target_lang);
                    auto box = object();
                    box.properties["x"] = field(b, "x");
                    box.properties["y"] = field(b, "y");
                    box.properties["w"] = field(b, "w");
                    box.properties["h"] = field(b, "h");
                    box.properties["text"] = string(tr_text);
                    box.properties["original"] = string(orig);
                    box.properties["style"] = string(cfg.overlay_style);
                    boxes.elements.push_back(std::move(box));
                }
            }
        }
        if (cache_dirty) persistCache();
        auto out = object();
        out.properties["overlayBoxes"] = std::move(boxes);
        if (out.properties["overlayBoxes"].elements.empty() && !first_err.empty()) {
            out.properties["message"] = string(first_err);
        }
        return out;
    }

    // Round 1: parse OCR lines from host.
    std::vector<OcrBlock> raw;
    if (const auto* lines = params.get("ocrLines"); lines && lines->type == json::Value::Type::array) {
        for (const auto& l : lines->elements) {
            if (l.type != json::Value::Type::object) continue;
            raw.push_back({
                text(l, "text"),
                static_cast<float>(field(l, "x").numeric),
                static_cast<float>(field(l, "y").numeric),
                static_cast<float>(field(l, "w").numeric),
                static_cast<float>(field(l, "h").numeric)
            });
        }
    }
    const auto blocks = groupLines(raw);
    if (blocks.empty()) {
        auto out = object();
        const auto ocr_err = text(params, "ocrError");
        if (mode != "live") {
            out.properties["message"] = string(!ocr_err.empty() ? ocr_err
                : (polish ? "Nie wykryto tekstu na ekranie gry." : "No text detected on screen."));
        }
        return out;
    }

    // Live Mode frame deduplication: skip redundant API calls when text hasn't changed.
    const std::string sig = frameSignature(blocks);
    if (mode == "live" && sig == last_live_signature_) {
        return object();
    }
    last_live_signature_ = sig;

    // Resolve cache hits first.
    std::vector<std::string> resolved(blocks.size());
    std::vector<size_t> missing;
    for (size_t i = 0; i < blocks.size(); ++i) {
        if (cfg.cache_enabled) {
            const auto key = cacheKey(cfg.source_lang, cfg.target_lang, blocks[i].text);
            if (const auto it = cache_.find(key); it != cache_.end()) {
                resolved[i] = it->second;
                continue;
            }
        }
        missing.push_back(i);
    }

    // If provider is Launchme's saved DeepL key and we have cache misses, ask host via SDK 6 translateRequests.
    if (cfg.provider == "host_deepl" && !missing.empty()) {
        if (!field(params, "hostDeeplAvailable").flag) {
            auto out = object();
            out.properties["message"] = string(polish
                ? "Brak klucza DeepL w Launchme. Dodaj go w Ustawieniach → Klucze usług albo wpisz własny klucz w opcjach pluginu."
                : "No DeepL API key in Launchme. Add one in Settings → Service keys or set a custom key in plugin options.");
            return out;
        }
        auto treqs = json::array();
        for (size_t idx : missing) {
            auto r = object();
            r.properties["id"] = string(std::to_string(idx));
            r.properties["text"] = string(blocks[idx].text);
            r.properties["source"] = string(cfg.source_lang);
            r.properties["target"] = string(cfg.target_lang);
            treqs.elements.push_back(std::move(r));
        }
        auto st_blocks = json::array();
        for (size_t i = 0; i < blocks.size(); ++i) {
            auto b = object();
            b.properties["text"] = string(blocks[i].text);
            b.properties["cached"] = string(resolved[i]);
            b.properties["x"] = number(blocks[i].x);
            b.properties["y"] = number(blocks[i].y);
            b.properties["w"] = number(blocks[i].w);
            b.properties["h"] = number(blocks[i].h);
            st_blocks.elements.push_back(std::move(b));
        }
        auto state = object();
        state.properties["blocks"] = std::move(st_blocks);
        auto out = object();
        out.properties["translateRequests"] = std::move(treqs);
        out.properties["state"] = std::move(state);
        return out;
    }

    // Custom provider (or 100% cache hit): translate missing entries directly.
    bool cache_dirty = false;
    std::string first_err;
    for (size_t idx : missing) {
        const auto res = translateCustom(cfg, blocks[idx].text, transport_);
        if (res.ok && !res.text.empty()) {
            resolved[idx] = res.text;
            if (cfg.cache_enabled) {
                cache_[cacheKey(cfg.source_lang, cfg.target_lang, blocks[idx].text)] = res.text;
                cache_dirty = true;
            }
        } else if (first_err.empty()) {
            first_err = res.error;
        }
    }
    if (cache_dirty) persistCache();

    auto boxes = json::array();
    for (size_t i = 0; i < blocks.size(); ++i) {
        if (resolved[i].empty()) continue;
        recordHistory(blocks[i].text, resolved[i], cfg.target_lang);
        auto box = object();
        box.properties["x"] = number(blocks[i].x);
        box.properties["y"] = number(blocks[i].y);
        box.properties["w"] = number(blocks[i].w);
        box.properties["h"] = number(blocks[i].h);
        box.properties["text"] = string(resolved[i]);
        box.properties["original"] = string(blocks[i].text);
        box.properties["style"] = string(cfg.overlay_style);
        boxes.elements.push_back(std::move(box));
    }
    auto out = object();
    out.properties["overlayBoxes"] = std::move(boxes);
    if (out.properties["overlayBoxes"].elements.empty() && !first_err.empty()) {
        out.properties["message"] = string(first_err);
    }
    return out;
}

json::Value Service::handleCommand(const json::Value& params, const Config&, bool polish) {
    const std::string cmd = text(params, "command");
    if (cmd == "translate_now" || cmd == "translate") {
        auto out = object();
        out.properties["triggerTranslateScreen"] = boolean(true);
        out.properties["text"] = string(polish ? "Tłumaczenie ekranu…" : "Translating screen…");
        return out;
    }
    if (cmd == "clear_overlay") {
        last_live_signature_.clear();
        auto out = object();
        out.properties["clearOverlay"] = boolean(true);
        out.properties["message"] = string(polish ? "Ukryto nakładkę tłumaczenia." : "Translation overlay hidden.");
        return out;
    }
    if (cmd == "clear_cache") {
        cache_.clear();
        history_.clear();
        last_live_signature_.clear();
        persistCache();
        auto out = buildHistoryPage(polish);
        out.properties["message"] = string(polish ? "Wyczyszczono pamięć podręczną tłumaczeń." : "Translation cache cleared.");
        return out;
    }
    return buildHistoryPage(polish);
}

json::Value Service::handleWidget(const json::Value& params, const Config& cfg, bool polish) {
    const auto* game = params.get("game");
    const bool has_game = game && !text(*game, "key").empty();
    auto out = object();
    if (!has_game) {
        out.properties["text"] = string(polish ? "Brak aktywnej gry" : "No active game");
    } else {
        const std::string label = polish
            ? ("Przetłumacz → " + cfg.target_lang)
            : ("Translate → " + cfg.target_lang);
        out.properties["text"] = string(label);
    }
    return out;
}

json::Value Service::dispatch(const json::Value& request) {
    const std::string method = text(request, "method");
    const bool polish = text(request, "locale") == "pl";
    const auto& params = field(request, "params");
    const auto cfg = readConfig(field(request, "settings"));

    if (method == "activate") {
        const auto dir = text(params, "dataDirectory");
        if (!dir.empty()) {
            data_dir_ = std::filesystem::path(text_encoding::wideLenient(dir));
            if (!cache_loaded_) {
                cache_ = loadCache(data_dir_ / L"cache.json");
                cache_loaded_ = true;
            }
        }
        return object();
    }
    if (method == "deactivate") {
        persistCache();
        return object();
    }
    if (method == "translateScreen") return handleTranslateScreen(params, cfg, polish);
    if (method == "command") return handleCommand(params, cfg, polish);
    if (method == "widget") return handleWidget(params, cfg, polish);
    return object();
}

} // namespace screen_translator
