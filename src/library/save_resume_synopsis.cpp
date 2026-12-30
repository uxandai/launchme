#include "save_resume_synopsis.hpp"

#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <vector>

namespace save_resume::synopsis {
namespace {

constexpr size_t max_cache_entries = 256;
constexpr size_t max_cache_bytes = 2u * 1024u * 1024u;
constexpr size_t max_synopsis_chars = 260;

std::wstring languageName(i18n::Language lang) {
    switch (lang) {
    case i18n::Language::pl: return L"Polish";
    case i18n::Language::de: return L"German";
    case i18n::Language::es: return L"Spanish";
    case i18n::Language::fr: return L"French";
    case i18n::Language::pt_br: return L"Brazilian Portuguese";
    default: return L"English";
    }
}

} // namespace

std::string languageCode(i18n::Language lang) {
    switch (lang) {
    case i18n::Language::pl: return "pl";
    case i18n::Language::de: return "de";
    case i18n::Language::es: return "es";
    case i18n::Language::fr: return "fr";
    case i18n::Language::pt_br: return "pt-BR";
    default: return "en";
    }
}

std::string CacheKey::serialize() const {
    return game_id + "|" + std::to_string(saved_at) + "|" + std::to_string(save_size) + "|" + lang;
}

CacheKey keyFor(const Entry& entry, i18n::Language lang) {
    return CacheKey{entry.game_id, entry.saved_at, entry.save_size, languageCode(lang)};
}

bool Cache::load(const std::filesystem::path& file) {
    entries_.clear();
    const auto bytes = file_io::readBytes(file, max_cache_bytes);
    if (bytes.empty()) return false;
    const auto doc = json::parse(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), max_cache_bytes);
    if (!doc || doc->type != json::Value::Type::object) return false;
    const auto* arr = doc->get("entries");
    if (!arr || arr->type != json::Value::Type::array) return false;
    for (const auto& item : arr->elements) {
        if (item.type != json::Value::Type::object) continue;
        CacheEntry e;
        if (const auto* v = item.get("game_id")) e.game_id = v->stringOr();
        if (const auto* v = item.get("saved_at"); v && v->type == json::Value::Type::number && v->numeric >= 0) e.saved_at = static_cast<uint64_t>(v->numeric);
        if (const auto* v = item.get("save_size"); v && v->type == json::Value::Type::number && v->numeric >= 0) e.save_size = static_cast<uint64_t>(v->numeric);
        if (const auto* v = item.get("lang")) e.lang = v->stringOr();
        if (const auto* v = item.get("text")) e.text = text_encoding::wideLenient(v->stringOr());
        if (const auto* v = item.get("generated_at"); v && v->type == json::Value::Type::number && v->numeric >= 0) e.generated_at = static_cast<uint64_t>(v->numeric);
        if (e.game_id.empty() || e.lang.empty() || e.text.empty()) continue;
        CacheKey k{e.game_id, e.saved_at, e.save_size, e.lang};
        entries_[k.serialize()] = std::move(e);
    }
    return true;
}

bool Cache::save(const std::filesystem::path& file) const {
    std::vector<const CacheEntry*> ordered;
    ordered.reserve(entries_.size());
    for (const auto& [_, e] : entries_) ordered.push_back(&e);
    std::sort(ordered.begin(), ordered.end(), [](const CacheEntry* a, const CacheEntry* b) {
        return a->generated_at > b->generated_at;
    });
    if (ordered.size() > max_cache_entries) ordered.resize(max_cache_entries);

    json::Value root = json::object();
    root.properties["schema"] = json::number(1);
    json::Value arr = json::array();
    for (const CacheEntry* e : ordered) {
        json::Value item = json::object();
        item.properties["game_id"] = json::string(e->game_id);
        item.properties["saved_at"] = json::number(static_cast<double>(e->saved_at));
        item.properties["save_size"] = json::number(static_cast<double>(e->save_size));
        item.properties["lang"] = json::string(e->lang);
        item.properties["text"] = json::string(text_encoding::utf8(e->text));
        item.properties["generated_at"] = json::number(static_cast<double>(e->generated_at));
        arr.elements.push_back(std::move(item));
    }
    root.properties["entries"] = std::move(arr);
    const std::string payload = json::serialize(root);
    return atomic_file::write(file, payload);
}

std::optional<std::wstring> Cache::find(const CacheKey& key) const {
    const auto it = entries_.find(key.serialize());
    if (it == entries_.end() || it->second.text.empty()) return std::nullopt;
    return it->second.text;
}

void Cache::put(const CacheKey& key, std::wstring text, uint64_t now) {
    if (key.game_id.empty() || key.lang.empty() || text.empty()) return;
    // Drop stale entries for the same game+language so cache stays compact when saves advance.
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->second.game_id == key.game_id && it->second.lang == key.lang &&
            (it->second.saved_at != key.saved_at || it->second.save_size != key.save_size)) {
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
    entries_[key.serialize()] = CacheEntry{key.game_id, key.saved_at, key.save_size, key.lang, std::move(text), now};
}

void Cache::clear() { entries_.clear(); }

Prompt buildPrompt(std::wstring_view game_name, const Entry& entry, i18n::Language lang) {
    Prompt p;
    p.system = L"You write a brief 'Previously on...' / 'Where you left off' recap for a game launcher in " +
               languageName(lang) + L". "
               L"Write 1 to 2 crisp, natural sentences (max 220 characters total): summarize what the player "
               L"recently achieved or where their hero is now, and what immediate goal awaits next. "
               L"Stay strictly grounded in the supplied save facts, never spoil future plot events, "
               L"and output plain text only (no markdown, no headings, no quotes, no bullet points).";

    p.user = L"Game: " + std::wstring(game_name) + L"\n";
    if (!entry.title.empty()) p.user += L"Current location / mission: " + entry.title + L"\n";
    if (!entry.detail.empty()) p.user += L"Active subtitle / objective: " + entry.detail + L"\n";
    if (!entry.stats.empty()) {
        p.user += L"Stats: ";
        for (size_t i = 0; i < entry.stats.size(); ++i) {
            if (i > 0) p.user += L", ";
            p.user += entry.stats[i];
        }
        p.user += L"\n";
    }
    if (!entry.facts.empty()) {
        p.user += L"Save facts:\n";
        for (const auto& fact : entry.facts) p.user += L"- " + fact + L"\n";
    }
    return p;
}

std::wstring cleanReply(std::wstring_view raw) {
    std::wstring out;
    out.reserve(raw.size());
    bool prev_space = true;
    for (wchar_t ch : raw) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
        if (ch == L'*' || ch == L'_' || ch == L'`' || ch == L'#') continue;
        if (ch == L' ') {
            if (!prev_space) { out.push_back(L' '); prev_space = true; }
            continue;
        }
        out.push_back(ch);
        prev_space = false;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    if (out.size() >= 2 && ((out.front() == L'"' && out.back() == L'"') ||
                            (out.front() == L'\u201E' && out.back() == L'\u201D'))) {
        out = out.substr(1, out.size() - 2);
    }
    if (out.size() > max_synopsis_chars) {
        // Prefer cutting at a sentence boundary within the budget.
        size_t cut = std::wstring::npos;
        for (size_t i = max_synopsis_chars; i-- > 80;) {
            if (out[i] == L'.' || out[i] == L'!' || out[i] == L'?') { cut = i + 1; break; }
        }
        if (cut != std::wstring::npos) {
            out.resize(cut);
        } else {
            size_t sp = out.rfind(L' ', max_synopsis_chars - 1);
            out.resize(sp != std::wstring::npos && sp > 80 ? sp : max_synopsis_chars - 1);
            out.push_back(L'\u2026');
        }
    }
    return out;
}

} // namespace save_resume::synopsis
