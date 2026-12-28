#include "fullscreen_compat.hpp"
#include "unicode_text.hpp"

#ifdef _WIN32
#include <Windows.h>
#endif

#include <algorithm>
#include <vector>

namespace fullscreen_compat {
namespace {
std::vector<std::wstring_view> words(std::wstring_view value) {
    std::vector<std::wstring_view> list;
    for (size_t at = 0; at < value.size();) {
        const auto start = value.find_first_not_of(L" \t", at);
        if (start == std::wstring_view::npos) break;
        const auto end = std::min(value.find_first_of(L" \t", start), value.size());
        list.push_back(value.substr(start, end - start));
        at = end;
    }
    return list;
}
bool isToken(std::wstring_view word) { return unicode_text::equalIgnoreCase(word, token); }
} // namespace

Answer judge(const Look& look) {
    if (!look.shell) return Answer::no;
    if (look.trace == Trace::absent) return Answer::yes;
    if (look.trace == Trace::waiting || look.legacy + look.other <= 0) return Answer::unknown;
    return look.legacy > look.other ? Answer::yes : Answer::no;
}

void Watch::look(const Look& look, uint64_t now) {
    if (!seen_ || look.shell != shell_) { seen_ = true; shell_ = look.shell; settled_ = false; held_ = Answer::unknown; edge_ = now; }
    const auto answer = judge(look);
    if (answer == Answer::unknown) return; // Says nothing: neither for nor against.
    if (answer != held_) { held_ = answer; since_ = now; }
    if (now - since_ < steady_ms) return;
    answer_ = held_;
    settled_ = true;
}

bool Watch::wantsTrace(bool shell, uint64_t now) const {
    return shell && (!seen_ || !shell_ || (!settled_ && now - edge_ < trace_ms));
}

bool optimizationsOff(std::wstring_view value) {
    for (const auto word : words(value)) if (isToken(word)) return true;
    return false;
}

std::wstring withoutToken(std::wstring_view value) {
    std::wstring left;
    for (const auto word : words(value)) if (!isToken(word)) left += (left.empty() ? L"" : L" ") + std::wstring(word);
    return left == L"~" ? std::wstring{} : left; // "~" only opens the list.
}

std::wstring withToken(std::wstring_view value) {
    if (optimizationsOff(value)) return std::wstring(value);
    return (value.empty() ? std::wstring(L"~") : std::wstring(value)) + L" " + std::wstring(token);
}

bool repairable(const Layers& layers, const std::wstring& program) {
    if (!layers.read || !layers.write || program.empty()) return false;
    const auto value = layers.read(program);
    return value && optimizationsOff(*value);
}

std::optional<std::wstring> repair(const Layers& layers, const std::wstring& program) {
    if (!repairable(layers, program)) return std::nullopt;
    const auto value = layers.read(program);
    if (!value || !optimizationsOff(*value)) return std::nullopt;
    const auto left = withoutToken(*value);
    if (!layers.write(program, left.empty() ? std::nullopt : std::optional<std::wstring>(left))) return std::nullopt;
    return value;
}

bool restore(const Layers& layers, const std::wstring& program, const std::wstring& previous) {
    if (!layers.read || !layers.write || program.empty() || !optimizationsOff(previous)) return false;
    const auto now = layers.read(program).value_or(std::wstring{});
    if (optimizationsOff(now)) return true; // Somebody has put it back already.
    return layers.write(program, now == withoutToken(previous) ? previous : withToken(now));
}

#ifdef _WIN32
Layers windowsLayers() {
    Layers layers;
    layers.read = [](const std::wstring& program) -> std::optional<std::wstring> {
        for (DWORD bytes = 1024; bytes <= 64 * 1024;) {
            std::wstring text(bytes / sizeof(wchar_t), L'\0');
            DWORD got = static_cast<DWORD>(text.size() * sizeof(wchar_t));
            const auto status = RegGetValueW(HKEY_CURRENT_USER, layers_key, program.c_str(), RRF_RT_REG_SZ, nullptr, text.data(), &got);
            if (status == ERROR_MORE_DATA) { bytes *= 4; continue; }
            if (status != ERROR_SUCCESS) return std::nullopt;
            text.resize(wcsnlen(text.c_str(), text.size()));
            return text;
        }
        return std::nullopt;
    };
    layers.write = [](const std::wstring& program, const std::optional<std::wstring>& value) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, layers_key, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS &&
            (!value || RegCreateKeyExW(HKEY_CURRENT_USER, layers_key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)) return false;
        const auto status = value ? RegSetValueExW(key, program.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(value->c_str()),
                                                   static_cast<DWORD>((value->size() + 1) * sizeof(wchar_t)))
                                  : RegDeleteValueW(key, program.c_str());
        RegCloseKey(key);
        return status == ERROR_SUCCESS;
    };
    return layers;
}
#else
Layers windowsLayers() { return {}; }
#endif

} // namespace fullscreen_compat
