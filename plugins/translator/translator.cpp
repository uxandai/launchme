#include "translator.hpp"
#include "../../src/net/json.hpp"
#include "../../src/platform/atomic_file.hpp"
#include "../../src/platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace screen_translator {
namespace {

uint64_t fnv1a64(std::string_view data, uint64_t h = 14695981039346656037ull) {
    for (unsigned char c : data) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string hex64(uint64_t value) {
    char buf[17]{};
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(value));
    return std::string(buf, 16);
}

std::string jsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: if (c >= 0x20) out.push_back(static_cast<char>(c)); break;
        }
    }
    return out;
}

std::string trim(std::string_view s) {
    while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
    while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
    return std::string(s);
}

std::string targetLanguageEnglish(std::string_view code) {
    if (code == "pl") return "Polish";
    if (code == "en") return "English";
    if (code == "de") return "German";
    if (code == "es") return "Spanish";
    if (code == "fr") return "French";
    if (code == "pt-br" || code == "pt-BR") return "Brazilian Portuguese";
    return "Polish";
}

HttpResponse defaultPost(const std::wstring& url, const std::wstring& headers, const std::string& body) {
    return httpApi(url, headers, &body, 256 * 1024, 20000);
}

} // namespace

std::vector<OcrBlock> groupLines(const std::vector<OcrBlock>& raw_lines) {
    std::vector<OcrBlock> sorted;
    for (const auto& l : raw_lines) {
        const auto cleaned = trim(l.text);
        if (cleaned.empty()) continue;
        OcrBlock copy = l;
        copy.text = cleaned;
        sorted.push_back(std::move(copy));
    }
    std::sort(sorted.begin(), sorted.end(), [](const OcrBlock& a, const OcrBlock& b) {
        if (std::abs(a.y - b.y) > 0.015f) return a.y < b.y;
        return a.x < b.x;
    });

    std::vector<OcrBlock> groups;
    for (const auto& line : sorted) {
        bool merged = false;
        for (auto& g : groups) {
            const float g_bottom = g.y + g.h;
            const float vgap = line.y - g_bottom;
            const float max_vgap = std::max(0.025f, std::max(g.h, line.h) * 0.95f);
            const float horiz_overlap = std::min(g.x + g.w, line.x + line.w) - std::max(g.x, line.x);
            const float min_w = std::min(g.w, line.w);
            const bool aligned = horiz_overlap > -0.04f && (min_w <= 0.0f || horiz_overlap >= -0.02f || std::abs(g.x - line.x) < 0.06f);
            if (vgap >= -0.015f && vgap <= max_vgap && aligned && g.text.size() + line.text.size() < 420) {
                const float x0 = std::min(g.x, line.x);
                const float y0 = std::min(g.y, line.y);
                const float x1 = std::max(g.x + g.w, line.x + line.w);
                const float y1 = std::max(g.y + g.h, line.y + line.h);
                g.x = x0; g.y = y0; g.w = x1 - x0; g.h = y1 - y0;
                g.text += " ";
                g.text += line.text;
                merged = true;
                break;
            }
        }
        if (!merged) groups.push_back(line);
    }
    if (groups.size() > 16) groups.resize(16);
    return groups;
}

std::string cacheKey(std::string_view source_lang, std::string_view target_lang, std::string_view text) {
    uint64_t h = fnv1a64(source_lang);
    h = fnv1a64("|", h);
    h = fnv1a64(target_lang, h);
    h = fnv1a64("|", h);
    h = fnv1a64(trim(text), h);
    return hex64(h);
}

std::string frameSignature(const std::vector<OcrBlock>& blocks) {
    uint64_t h = 14695981039346656037ull;
    for (const auto& b : blocks) {
        h = fnv1a64(b.text, h);
        h = fnv1a64("\n", h);
    }
    return hex64(h);
}

std::map<std::string, std::string> loadCache(const std::filesystem::path& file) {
    std::map<std::string, std::string> out;
    std::ifstream in(file, std::ios::binary);
    if (!in) return out;
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto parsed = json::parse(bytes);
    if (!parsed || parsed->type != json::Value::Type::object) return out;
    for (const auto& [k, v] : parsed->properties) {
        if (v.type == json::Value::Type::string && out.size() < 4000) out.emplace(k, v.text);
    }
    return out;
}

bool saveCache(const std::filesystem::path& file, const std::map<std::string, std::string>& cache) {
    std::ostringstream out;
    out << "{";
    size_t count = 0;
    for (const auto& [k, v] : cache) {
        if (count >= 4000) break;
        if (count++) out << ",";
        out << "\"" << jsonEscape(k) << "\":\"" << jsonEscape(v) << "\"";
    }
    out << "}";
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const std::string data = out.str();
    auto tmp = file;
    tmp += L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!f.good()) return false;
    }
    return atomic_file::replace(tmp, file);
}

TranslateOutcome translateCustom(const Config& cfg, std::string_view text, HttpFn transport) {
    const auto send = transport ? transport : HttpFn(defaultPost);
    const std::string cleaned = trim(text);
    if (cleaned.empty()) return {true, "", ""};

    if (cfg.provider == "custom_deepl") {
        if (cfg.deepl_key.empty()) return {false, "", "Custom DeepL API key is empty"};
        const bool free_key = cfg.deepl_key.size() >= 3 && cfg.deepl_key.substr(cfg.deepl_key.size() - 3) == ":fx";
        const std::wstring url = free_key ? L"https://api-free.deepl.com/v2/translate" : L"https://api.deepl.com/v2/translate";
        const std::wstring headers = L"Authorization: DeepL-Auth-Key " + text_encoding::wideLenient(cfg.deepl_key) +
                                     L"\r\nContent-Type: application/json\r\n";
        std::string target = cfg.target_lang.empty() ? "PL" : cfg.target_lang;
        for (char& ch : target) if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
        const std::string body = "{\"text\":[\"" + jsonEscape(cleaned) + "\"],\"target_lang\":\"" + jsonEscape(target) + "\"}";
        const auto resp = send(url, headers, body);
        if (resp.status != 200) return {false, "", "DeepL HTTP " + std::to_string(resp.status)};
        const std::string raw(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
        const auto root = json::parse(raw);
        if (!root) return {false, "", "Invalid DeepL JSON"};
        if (const auto* items = root->get("translations"); items && items->type == json::Value::Type::array && !items->elements.empty()) {
            if (const auto* t = items->elements[0].get("text"); t && t->type == json::Value::Type::string) {
                return {true, trim(t->text), ""};
            }
        }
        return {false, "", "Empty DeepL response"};
    }

    if (cfg.provider == "gemini") {
        if (cfg.ai_key.empty()) return {false, "", "Gemini API key is empty"};
        const std::string model = cfg.ai_model.empty() ? "gemini-2.0-flash" : cfg.ai_model;
        const std::wstring url = L"https://generativelanguage.googleapis.com/v1beta/models/" +
                                 text_encoding::wideLenient(model) + L":generateContent";
        const std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: " +
                                     text_encoding::wideLenient(cfg.ai_key) + L"\r\n";
        const std::string prompt = "Translate this game dialogue/UI text to " + targetLanguageEnglish(cfg.target_lang) +
                                   ". Reply with ONLY the natural translation, no quotes or notes:\n" + cleaned;
        const std::string body = "{\"contents\":[{\"parts\":[{\"text\":\"" + jsonEscape(prompt) + "\"}]}]}";
        const auto resp = send(url, headers, body);
        if (resp.status != 200) return {false, "", "Gemini HTTP " + std::to_string(resp.status)};
        const std::string raw(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
        const auto root = json::parse(raw);
        if (!root) return {false, "", "Invalid Gemini JSON"};
        if (const auto* cands = root->get("candidates"); cands && cands->type == json::Value::Type::array && !cands->elements.empty()) {
            if (const auto* content = cands->elements[0].get("content")) {
                if (const auto* parts = content->get("parts"); parts && parts->type == json::Value::Type::array && !parts->elements.empty()) {
                    if (const auto* t = parts->elements[0].get("text"); t && t->type == json::Value::Type::string) {
                        return {true, trim(t->text), ""};
                    }
                }
            }
        }
        return {false, "", "Empty Gemini response"};
    }

    if (cfg.provider == "openai") {
        if (cfg.ai_key.empty()) return {false, "", "OpenAI API key is empty"};
        const std::wstring url = text_encoding::wideLenient(
            cfg.ai_endpoint.empty() ? "https://api.openai.com/v1/chat/completions" : cfg.ai_endpoint);
        const std::wstring headers = L"Content-Type: application/json\r\nAuthorization: Bearer " +
                                     text_encoding::wideLenient(cfg.ai_key) + L"\r\n";
        const std::string model = cfg.ai_model.empty() ? "gpt-4o-mini" : cfg.ai_model;
        const std::string sys = "Translate the user's game UI/dialogue text into " + targetLanguageEnglish(cfg.target_lang) +
                                ". Output only the translation.";
        const std::string body = "{\"model\":\"" + jsonEscape(model) +
                                 "\",\"messages\":[{\"role\":\"system\",\"content\":\"" + jsonEscape(sys) +
                                 "\"},{\"role\":\"user\",\"content\":\"" + jsonEscape(cleaned) + "\"}]}";
        const auto resp = send(url, headers, body);
        if (resp.status != 200) return {false, "", "OpenAI HTTP " + std::to_string(resp.status)};
        const std::string raw(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
        const auto root = json::parse(raw);
        if (!root) return {false, "", "Invalid OpenAI JSON"};
        if (const auto* choices = root->get("choices"); choices && choices->type == json::Value::Type::array && !choices->elements.empty()) {
            if (const auto* msg = choices->elements[0].get("message")) {
                if (const auto* content = msg->get("content"); content && content->type == json::Value::Type::string) {
                    return {true, trim(content->text), ""};
                }
            }
        }
        return {false, "", "Empty OpenAI response"};
    }

    return {false, "", "Unsupported provider: " + cfg.provider};
}

} // namespace screen_translator
