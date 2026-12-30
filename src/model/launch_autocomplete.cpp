#include "launch_autocomplete.hpp"
#include "launch_options_catalog.hpp"
#include "launch_variables.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace launch_autocomplete {
namespace {
using launch_variables::cachy;
using launch_variables::every;
using launch_variables::ge;
using launch_variables::valve;

struct Entry {
    std::string insert;
    std::string label;
    std::wstring detail;
    std::wstring tag;
    uint8_t known = every;
    bool is_variable = true;
    bool add_space = true;
    int caret_back = 0;
    int priority = 0; // Higher ranks earlier on equal match quality.
};

std::string toLowerAscii(std::string_view text) {
    std::string out(text);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::wstring wide(std::string_view text) { return text_encoding::wideLenient(text); }
std::string narrow(std::wstring_view text) { return text_encoding::utf8(text); }

bool isSpace(char ch) { return ch == ' ' || ch == '\t'; }

std::wstring runnerTag(uint8_t known) {
    if (known == cachy) return L"CachyOS";
    if (known == ge) return L"GE-Proton";
    if (known == (ge | cachy)) return L"CachyOS / GE";
    if (known == valve) return L"Valve";
    return {};
}

// Extract the shell-like token surrounding `caret` in UTF-8 text.
struct TokenSpan {
    size_t start = 0, end = 0;
    size_t command_pos = std::string::npos; // Start of `%command%`, or npos.
    std::string prev_word;                  // Word right before this token (e.g. "gamescope").
    bool after_command = false;
    bool in_gamescope = false;
};

TokenSpan locateWineToken(std::string_view text, size_t caret) {
    caret = std::min(caret, text.size());
    TokenSpan span;
    struct Word { size_t start, end; };
    std::vector<Word> words;
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && isSpace(text[i])) ++i;
        if (i >= text.size()) break;
        const size_t start = i;
        char quote = 0;
        for (; i < text.size(); ++i) {
            const char ch = text[i];
            if (quote) {
                if (ch == '\\' && quote == '"' && i + 1 < text.size()) ++i;
                else if (ch == quote) quote = 0;
            } else if (ch == '\\' && i + 1 < text.size()) ++i;
            else if (ch == '"' || ch == '\'') quote = ch;
            else if (isSpace(ch)) break;
        }
        words.push_back({start, i});
        if (text.substr(start, i - start) == "%command%" && span.command_pos == std::string::npos)
            span.command_pos = start;
    }

    size_t idx = words.size();
    for (size_t w = 0; w < words.size(); ++w) {
        if (caret >= words[w].start && caret <= words[w].end) {
            idx = w;
            span.start = words[w].start;
            span.end = words[w].end;
            break;
        }
        if (caret < words[w].start) {
            idx = w;
            span.start = span.end = caret;
            break;
        }
    }
    if (idx == words.size()) span.start = span.end = caret;

    if (span.command_pos != std::string::npos && span.start > span.command_pos) span.after_command = true;
    // Check if an earlier word before `--` / `%command%` was `gamescope`.
    for (size_t w = 0; w < idx && w < words.size(); ++w) {
        const auto word = text.substr(words[w].start, words[w].end - words[w].start);
        if (word == "gamescope") span.in_gamescope = true;
        else if (word == "--" || word == "%command%") span.in_gamescope = false;
        span.prev_word = std::string(word);
    }
    return span;
}

// Match score: 0 = no match, higher = better.
int matchScore(std::string_view query_lower, std::string_view candidate, std::wstring_view detail) {
    if (query_lower.empty()) return 10;
    const auto cand_lower = toLowerAscii(candidate);
    if (cand_lower == query_lower) return 120;
    if (cand_lower.starts_with(query_lower)) return 100 - static_cast<int>(std::min<size_t>(cand_lower.size(), 40));
    // Word-boundary match after '_' or '-' (e.g. "wayland" -> PROTON_ENABLE_WAYLAND=1, "fsr4" -> PROTON_FSR4_UPGRADE=1).
    for (size_t p = 0; p < cand_lower.size(); ++p) {
        if (p > 0 && cand_lower[p - 1] != '_' && cand_lower[p - 1] != '-' && cand_lower[p - 1] != '=') continue;
        if (cand_lower.substr(p).starts_with(query_lower)) return 80 - static_cast<int>(std::min<size_t>(p, 30));
    }
    if (cand_lower.find(query_lower) != std::string::npos) return 55;
    // Match against Polish/English detail text as fallback.
    const auto detail_lower = toLowerAscii(narrow(detail));
    if (detail_lower.find(query_lower) != std::string::npos) return 35;
    return 0;
}

bool containsDetected(const std::vector<std::string>& detected, std::string_view dlls) {
    if (detected.empty()) return false;
    while (!dlls.empty()) {
        const auto comma = std::min(dlls.find(','), dlls.size());
        const auto name = toLowerAscii(dlls.substr(0, comma));
        if (std::find(detected.begin(), detected.end(), name) != detected.end()) return true;
        dlls.remove_prefix(std::min(comma + 1, dlls.size()));
    }
    return false;
}

std::vector<Entry> buildWineCatalog(bool mac) {
    std::vector<Entry> list;
    std::set<std::string> seen;
    const auto add = [&](Entry e) {
        const auto eq = e.insert.find('=');
        const auto key = toLowerAscii(eq == std::string::npos ? e.insert : e.insert.substr(0, eq));
        if (!seen.insert(key).second) return;
        if (e.label.empty()) e.label = e.insert;
        list.push_back(std::move(e));
    };

    if (mac) {
        for (const auto& card : launch_variables::macCards()) {
            const std::string val = card.value ? card.value : "1";
            const std::string ins = !card.picks.empty() && card.picks.size() > 1 && card.picks[1].variable
                ? std::string(card.picks[1].variable) + "=" + (card.picks[1].value ? card.picks[1].value : "1")
                : std::string(card.name) + "=" + val;
            add({ins, ins, tr(card.title), {}, every, true, true, 0, 20});
        }
        add({"%command%", "%command%", tr(L"Komenda uruchamiająca grę"), {}, every, false, true, 0, 5});
        return list;
    }

    // Curated CachyOS Gaming / Proton-CachyOS + GE-Proton + Valve top options.
    for (const auto& card : launch_variables::protonCards()) {
        if (!card.value) {
            add({card.name, card.name, tr(card.title), runnerTag(card.known), card.known, true, true, 0, 26});
        } else if (!card.picks.empty() && card.picks.size() > 1 && card.picks[1].variable) {
            const std::string ins = std::string(card.picks[1].variable) + "=" + (card.picks[1].value ? card.picks[1].value : "1");
            add({ins, ins, tr(card.title), runnerTag(card.known), card.known, true, true, 0, 24});
        } else {
            const std::string ins = std::string(card.name) + "=" + (std::string_view(card.value).empty() ? "\"\"" : std::string(card.value));
            add({ins, ins, tr(card.title), runnerTag(card.known), card.known, true, true, 0, 24});
        }
    }

    // High-value CachyOS Gaming Wiki & Proton-CachyOS additions.
    struct Extra { const char* insert; const wchar_t* detail; uint8_t known; bool add_space; int caret_back; int prio; };
    static constexpr Extra extras[] = {
        {"WINEDLLOVERRIDES=\"\"", trKey(L"Nadpisania DLL (BepInEx, ReShade, ASI)"), every, false, 1, 28},
        {"PROTON_ENABLE_HDR=1", trKey(L"Natywny HDR (Wayland)"), ge | cachy, true, 0, 25},
        {"PROTON_FORCE_HDR=1", trKey(L"Wymuś HDR (Wayland)"), ge | cachy, true, 0, 20},
        {"PROTON_FSR4_RDNA3_UPGRADE=1", trKey(L"Ulepsz do FSR 4 (RDNA 3 / RX 7000)"), cachy, true, 0, 23},
        {"PROTON_FSR4_INDICATOR=1", trKey(L"Znak wodny FSR 4"), cachy, true, 0, 16},
        {"PROTON_MLFG_UPGRADE=1", trKey(L"Generowanie klatek FSR 4 (MLFG)"), cachy, true, 0, 18},
        {"PROTON_DLSS_INDICATOR=1", trKey(L"Wskaźnik wersji DLSS"), ge | cachy, true, 0, 16},
        {"PROTON_XESS_UPGRADE=1", trKey(L"Ulepsz biblioteki Intel XeSS"), ge | cachy, true, 0, 19},
        {"PROTON_USE_OPTISCALER=1", trKey(L"Wstrzyknij OptiScaler (menu Insert)"), cachy, true, 0, 22},
        {"PROTON_USE_NTSYNC=1", trKey(L"Wymuś NTSync (kernel 6.14+)"), cachy, true, 0, 23},
        {"PROTON_VKD3D_LOWLATENCY=1", trKey(L"VKD3D z niskim opóźnieniem (Reflex)"), cachy, true, 0, 20},
        {"LOW_LATENCY_LAYER=1", trKey(L"Warstwa niskiego opóźnienia Vulkan"), cachy, true, 0, 17},
        {"PROTON_LOCAL_SHADER_CACHE=1", trKey(L"Własna pamięć shaderów gry"), cachy, true, 0, 19},
        {"PROTON_ENABLE_NVAPI=1", trKey(L"Włącz DXVK-NVAPI (DLSS / Reflex)"), every, true, 0, 21},
        {"PROTON_NVIDIA_LIBS=1", trKey(L"Biblioteki NVIDIA (PhysX, CUDA)"), cachy, true, 0, 18},
        {"PROTON_USE_XALIA=1", trKey(L"Obsługa padów w launcherach (Xalia)"), cachy, true, 0, 17},
        {"PROTON_NO_WM_DECORATION=1", trKey(L"Bez ramek okna"), cachy, true, 0, 15},
        {"PROTON_DISABLE_HIDRAW=1", trKey(L"Pady bez hidraw"), every, true, 0, 15},
        {"PROTON_HIDE_NVIDIA_GPU=1", trKey(L"Ukryj kartę NVIDIA przed grą"), every, true, 0, 14},
        {"PROTON_FORCE_LARGE_ADDRESS_AWARE=1", trKey(L"4 GB pamięci dla gier 32-bit"), every, true, 0, 14},
        {"PROTON_USE_WOW64=1", trKey(L"Tryb WoW64 (32-bit bez lib32)"), ge | cachy, true, 0, 15},
        {"ENABLE_HDR_WSI=1", trKey(L"Warstwa HDR WSI (Wayland)"), every, true, 0, 19},
        {"DXVK_ENABLE_NVAPI=1", trKey(L"Włącz NVAPI w DXVK"), every, true, 0, 18},
        {"DXVK_FRAME_RATE=60", trKey(L"Limit klatek DXVK / VKD3D"), every, true, 0, 18},
        {"DXVK_ASYNC=1", trKey(L"Asynchroniczne shadery DXVK"), every, true, 0, 14},
        {"VKD3D_CONFIG=dxr", trKey(L"Ray tracing DX12 w VKD3D"), every, true, 0, 17},
        {"VKD3D_FEATURE_LEVEL=12_2", trKey(L"Poziom funkcji DX12 (12_2)"), every, true, 0, 14},
        {"MESA_SHADER_CACHE_MAX_SIZE=12G", trKey(L"Większa pamięć shaderów Mesa"), every, true, 0, 16},
        {"RADV_PERFTEST=gpl", trKey(L"RADV: szybsza kompilacja shaderów"), every, true, 0, 15},
        {"gamescope", trKey(L"Mikrokompozytor Gamescope (skalowanie, HDR)"), every, true, 0, 22},
        {"prime-run", trKey(L"Uruchom na karcie NVIDIA (Prime)"), every, true, 0, 16},
        {"obs-gamecapture", trKey(L"Przechwytywanie OBS (Vulkan)"), every, true, 0, 14},
        {"%command%", trKey(L"Komenda uruchamiająca grę"), every, true, 0, 10},
    };
    for (const auto& ex : extras)
        add({ex.insert, ex.insert, tr(ex.detail), runnerTag(ex.known), ex.known, std::string_view(ex.insert) != "%command%", ex.add_space, ex.caret_back, ex.prio});

    // Pull remaining variable options from the full LaunchOptions catalog and variable presets.
    for (const auto& opt : launch_options_catalog::options()) {
        if (!opt.variable || !*opt.variable) continue;
        const std::string val = opt.variable_on && *opt.variable_on ? opt.variable_on : "1";
        add({std::string(opt.variable) + "=" + val, std::string(opt.variable) + "=" + val, launch_options_catalog::text(opt.label), {}, every, true, true, 0, 12});
    }
    for (const auto& vp : launch_options_catalog::variablePresets()) {
        const std::string ins = std::string(vp.name) + "=" + vp.value;
        add({ins, ins, launch_options_catalog::text(vp.label), {}, every, true, true, 0, 13});
    }
    return list;
}

std::vector<Suggestion> suggestDllToken(std::string_view full_dll_text, size_t caret, const Context& ctx, size_t limit) {
    caret = std::min(caret, full_dll_text.size());
    size_t start = full_dll_text.rfind(';', caret == 0 ? 0 : caret - 1);
    start = (start == std::string_view::npos || caret == 0) ? 0 : start + 1;
    size_t end = full_dll_text.find(';', caret);
    if (end == std::string_view::npos) end = full_dll_text.size();
    while (start < end && isSpace(full_dll_text[start])) ++start;
    const auto token = full_dll_text.substr(start, caret > start ? caret - start : 0);

    // After '=': suggest Wine override modes.
    if (const auto eq = token.find('='); eq != std::string_view::npos) {
        const auto dll_part = token.substr(0, eq);
        const auto mode_q = toLowerAscii(token.substr(eq + 1));
        struct ModeItem { const char* mode; const wchar_t* detail; };
        static constexpr ModeItem modes[] = {
            {"n,b", trKey(L"Z gry, w razie braku z Wine (zalecane)")},
            {"n", trKey(L"Tylko z gry (natywna)")},
            {"b", trKey(L"Tylko wbudowana w Wine")},
            {"b,n", trKey(L"Z Wine, w razie braku z gry")},
            {"", trKey(L"Wyłączona (nie ładuj DLL)")},
        };
        std::vector<Suggestion> out;
        for (const auto& m : modes) {
            if (!mode_q.empty() && !std::string_view(m.mode).starts_with(mode_q)) continue;
            const std::string ins = std::string(dll_part) + "=" + m.mode;
            out.push_back({wide(ins), wide(ins), tr(m.detail), {}, false, false, 0});
            if (out.size() >= limit) break;
        }
        return out;
    }

    const auto q = toLowerAscii(token);
    if (q.empty() && !ctx.force_empty && ctx.detected_dlls.empty()) return {};

    struct Ranked { int score; Suggestion s; };
    std::vector<Ranked> ranked;
    for (const auto& preset : launch_options_catalog::dllPresets()) {
        if (launch_options_catalog::presetSet(full_dll_text, preset)) continue;
        const std::string ins = std::string(preset.dlls) + "=" + preset.mode;
        const std::wstring detail = launch_options_catalog::text(preset.label);
        const bool detected = containsDetected(ctx.detected_dlls, preset.dlls);
        int score = matchScore(q, preset.dlls, detail);
        if (q.empty() && !ctx.force_empty && !detected) continue;
        if (!score) continue;
        if (detected) score += 50;
        ranked.push_back({score, {wide(ins), wide(ins), detail, detected ? std::wstring(tr(L"wykryto")) : std::wstring{}, false, false, 0}});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) { return a.score > b.score; });
    std::vector<Suggestion> out;
    for (size_t i = 0; i < ranked.size() && out.size() < limit; ++i) out.push_back(std::move(ranked[i].s));
    return out;
}

std::vector<Suggestion> suggestVarValue(std::string_view name, std::string_view value_typed, const Context& ctx, size_t limit) {
    // Strip leading quote if user is inside WINEDLLOVERRIDES="..."
    std::string quote_prefix;
    std::string_view inner = value_typed;
    if (!inner.empty() && (inner.front() == '"' || inner.front() == '\'')) {
        quote_prefix.assign(1, inner.front());
        inner.remove_prefix(1);
    }
    if (name == "WINEDLLOVERRIDES") {
        // Suggest DLL overrides inside WINEDLLOVERRIDES="..."
        Context dll_ctx = ctx;
        dll_ctx.mode = Mode::dll_overrides;
        dll_ctx.force_empty = true;
        auto dlls = suggestDllToken(inner, inner.size(), dll_ctx, limit);
        const size_t semi = inner.rfind(';');
        const std::string before = semi == std::string_view::npos ? std::string{} : std::string(inner.substr(0, semi + 1));
        for (auto& s : dlls) {
            const std::string full = std::string(name) + "=" + quote_prefix + before + narrow(s.insert) + (quote_prefix.empty() ? "" : quote_prefix);
            s.insert = wide(full);
            s.is_variable = true;
            s.add_space = true;
            s.caret_back = quote_prefix.empty() ? 0 : 1; // Keep caret inside quotes for chaining more DLLs.
        }
        return dlls;
    }

    struct ValOpt { const char* val; const wchar_t* detail; };
    std::vector<ValOpt> vals;
    if (name == "DXVK_HUD") {
        vals = {{"fps,version,devinfo", trKey(L"FPS, wersja DXVK i GPU")}, {"fps", trKey(L"Tylko licznik FPS")},
                {"fps,frametimes,gpuload", trKey(L"FPS, czas klatki i obciążenie GPU")}, {"full", trKey(L"Pełna diagnostyka DXVK")}, {"compiler", trKey(L"Kompilacja shaderów")}};
    } else if (name == "VKD3D_CONFIG") {
        vals = {{"dxr", trKey(L"Ray tracing (DXR)")}, {"dxr11", trKey(L"Ray tracing DXR 1.1")}, {"no_upload_hvv", trKey(L"Wyłącz upload HVV")}, {"force_static_cbv", trKey(L"Wymuś statyczne CBV")}};
    } else if (name == "MANGOHUD_CONFIG") {
        vals = {{"fps_limit=60", trKey(L"Limit 60 FPS")}, {"fps_limit=120", trKey(L"Limit 120 FPS")}, {"horizontal", trKey(L"Poziomy pasek u góry")}, {"read_cfg", trKey(L"Wczytaj plik konfiguracyjny")}};
    } else if (name == "DXVK_FRAME_RATE") {
        vals = {{"60", trKey(L"Limit 60 FPS")}, {"120", trKey(L"Limit 120 FPS")}, {"144", trKey(L"Limit 144 FPS")}, {"0", trKey(L"Bez limitu")}};
    } else if (name == "PULSE_LATENCY_MSEC") {
        vals = {{"60", trKey(L"Zalecany bufor (60 ms)")}, {"30", trKey(L"Mniejszy bufor (30 ms)")}, {"90", trKey(L"Większy bufor (90 ms)")}};
    } else if (name.starts_with("PROTON_") || name.starts_with("DXVK_") || name.starts_with("ENABLE_") || name == "SteamDeck") {
        vals = {{"1", trKey(L"Włączone")}, {"0", trKey(L"Wyłączone")}};
    }

    const auto q = toLowerAscii(inner);
    std::vector<Suggestion> out;
    for (const auto& v : vals) {
        if (!q.empty() && !toLowerAscii(v.val).starts_with(q)) continue;
        const std::string ins = std::string(name) + "=" + v.val;
        out.push_back({wide(ins), wide(ins), tr(v.detail), {}, true, true, 0});
        if (out.size() >= limit) break;
    }
    return out;
}

std::vector<Suggestion> suggestGamescopeFlags(std::string_view token, size_t limit) {
    struct Flag { const char* flag; const wchar_t* detail; };
    static constexpr Flag flags[] = {
        {"-W 1920 -H 1080", trKey(L"Rozdzielczość wyjściowa 1080p")},
        {"-W 2560 -H 1440", trKey(L"Rozdzielczość wyjściowa 1440p")},
        {"-W 3840 -H 2160", trKey(L"Rozdzielczość wyjściowa 4K")},
        {"-w 1280 -h 720", trKey(L"Rozdzielczość gry 720p")},
        {"-r 120", trKey(L"Limit odświeżania / FPS")},
        {"-f", trKey(L"Pełny ekran")},
        {"-b", trKey(L"Okno bez ramki")},
        {"--hdr-enabled", trKey(L"Włącz HDR w Gamescope")},
        {"-F fsr", trKey(L"Skalowanie AMD FSR")},
        {"--adaptive-sync", trKey(L"VRR / FreeSync / G-Sync")},
        {"--force-grab-cursor", trKey(L"Przechwytuj kursor w oknie")},
        {"-- %command%", trKey(L"Zakończ opcje Gamescope")},
    };
    const auto q = toLowerAscii(token);
    std::vector<Suggestion> out;
    for (const auto& f : flags) {
        if (!q.empty() && !toLowerAscii(f.flag).starts_with(q) && toLowerAscii(f.flag).find(q) == std::string::npos) continue;
        out.push_back({wide(f.flag), wide(f.flag), tr(f.detail), L"Gamescope", std::string_view(f.flag) != "-- %command%", true, 0});
        if (out.size() >= limit) break;
    }
    return out;
}

std::vector<Suggestion> suggestGameArgs(std::string_view token, size_t limit) {
    struct Arg { const char* arg; const wchar_t* detail; };
    static constexpr Arg args[] = {
        {"-dx11", trKey(L"Wymuś DirectX 11")},
        {"-dx12", trKey(L"Wymuś DirectX 12")},
        {"-vulkan", trKey(L"Wymuś Vulkan")},
        {"-skipintro", trKey(L"Pomiń intro przy starcie")},
        {"-novid", trKey(L"Pomiń filmy startowe")},
        {"-windowed", trKey(L"Uruchom w oknie")},
        {"-borderless", trKey(L"Okno bez ramki")},
        {"-fullscreen", trKey(L"Pełny ekran")},
        {"--launcher-skip", trKey(L"Pomiń launcher gry")},
    };
    const auto q = toLowerAscii(token);
    std::vector<Suggestion> out;
    for (const auto& a : args) {
        if (!q.empty() && toLowerAscii(a.arg).find(q) == std::string::npos) continue;
        out.push_back({wide(a.arg), wide(a.arg), tr(a.detail), {}, false, true, 0});
        if (out.size() >= limit) break;
    }
    return out;
}

// Convert UTF-16 caret index into UTF-8 byte offset.
size_t utf8Caret(std::wstring_view text, size_t wide_caret) {
    return narrow(text.substr(0, std::min(wide_caret, text.size()))).size();
}
} // namespace

std::vector<Suggestion> suggest(std::wstring_view text, size_t caret, const Context& ctx, size_t limit) {
    if (!limit) return {};
    const std::string utf8 = narrow(text);
    const size_t byte_caret = utf8Caret(text, caret);

    if (ctx.mode == Mode::dll_overrides) return suggestDllToken(utf8, byte_caret, ctx, limit);

    const auto span = locateWineToken(utf8, byte_caret);
    const std::string_view token = std::string_view(utf8).substr(span.start, byte_caret > span.start ? byte_caret - span.start : 0);

    if (span.after_command) {
        if (token.empty() && !ctx.force_empty) return {};
        return suggestGameArgs(token, limit);
    }

    if (span.in_gamescope && (token.starts_with("-") || (token.empty() && ctx.force_empty)))
        return suggestGamescopeFlags(token, limit);

    // After '=' inside a variable: suggest values (or DLLs for WINEDLLOVERRIDES=).
    if (const auto eq = token.find('='); eq != std::string_view::npos && eq > 0) {
        const auto name = token.substr(0, eq);
        const auto val = token.substr(eq + 1);
        return suggestVarValue(name, val, ctx, limit);
    }

    if (token.empty() && !ctx.force_empty) return {};
    const auto q = toLowerAscii(token);
    const auto catalog = buildWineCatalog(ctx.mac);

    struct Ranked { int score; Suggestion s; };
    std::vector<Ranked> ranked;
    for (const auto& entry : catalog) {
        // Skip variables/wrappers already present elsewhere in the command line.
        const auto eq = entry.insert.find('=');
        const std::string_view var_name = eq == std::string::npos ? std::string_view(entry.insert) : std::string_view(entry.insert).substr(0, eq);
        if (entry.is_variable) {
            if (eq != std::string::npos && var_name != "WINEDLLOVERRIDES" && launch_variables::value(utf8, var_name).has_value() && toLowerAscii(var_name) != q)
                continue;
            if (eq == std::string::npos && launch_variables::wrapped(utf8, var_name) && toLowerAscii(var_name) != q)
                continue;
        }
        int score = matchScore(q, entry.insert, entry.detail);
        if (!score) continue;
        score += entry.priority;
        if (ctx.runner != every) {
            if (entry.known & ctx.runner) score += 12;
            else score -= 30;
        }
        ranked.push_back({score, {wide(entry.insert), wide(entry.label), entry.detail, entry.tag, entry.is_variable, entry.add_space, entry.caret_back}});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) { return a.score > b.score; });

    std::vector<Suggestion> out;
    for (size_t i = 0; i < ranked.size() && out.size() < limit; ++i) out.push_back(std::move(ranked[i].s));
    return out;
}

Applied apply(std::wstring_view text, size_t caret, const Suggestion& suggestion, Mode mode) {
    const std::string utf8 = narrow(text);
    const size_t byte_caret = utf8Caret(text, caret);
    const std::string insert = narrow(suggestion.insert);

    if (mode == Mode::dll_overrides) {
        size_t start = utf8.rfind(';', byte_caret == 0 ? 0 : byte_caret - 1);
        start = (start == std::string::npos || byte_caret == 0) ? 0 : start + 1;
        size_t end = utf8.find(';', byte_caret);
        if (end == std::string::npos) end = utf8.size();
        std::string next = utf8.substr(0, start) + insert + utf8.substr(end);
        size_t next_byte_caret = start + insert.size();
        if (suggestion.caret_back > 0 && next_byte_caret >= static_cast<size_t>(suggestion.caret_back))
            next_byte_caret -= static_cast<size_t>(suggestion.caret_back);
        const std::wstring wtext = wide(next);
        const size_t wcaret = wide(next.substr(0, next_byte_caret)).size();
        return {wtext, wcaret};
    }

    const auto span = locateWineToken(utf8, byte_caret);
    // Keep any suffix after the token, ensuring a space separator when appropriate.
    std::string prefix = utf8.substr(0, span.start);
    std::string suffix = utf8.substr(span.end);
    std::string inserted = insert;
    size_t caret_offset = inserted.size();
    if (suggestion.caret_back > 0 && caret_offset >= static_cast<size_t>(suggestion.caret_back))
        caret_offset -= static_cast<size_t>(suggestion.caret_back);

    if (suggestion.add_space && suggestion.caret_back == 0 && (suffix.empty() || !isSpace(suffix.front()))) {
        inserted += ' ';
        ++caret_offset;
    }

    std::string next = prefix + inserted + suffix;
    size_t next_byte_caret = prefix.size() + caret_offset;

    // If a variable/wrapper was inserted and `%command%` isn't in the line yet, append `%command%` cleanly.
    if (suggestion.is_variable && next.find("%command%") == std::string::npos) {
        if (!next.empty() && !isSpace(next.back())) next += ' ';
        next += "%command%";
    }

    const std::wstring wtext = wide(next);
    const size_t wcaret = wide(next.substr(0, std::min(next_byte_caret, next.size()))).size();
    return {wtext, wcaret};
}
} // namespace launch_autocomplete
