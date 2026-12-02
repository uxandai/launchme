#include "game_log.hpp"
#include "../platform/system.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <vector>

namespace game_log {
namespace {
std::mutex& lock() { static std::mutex value; return value; }
std::wstring stamp(bool file_name) {
    const auto now = system_info::localTime();
    wchar_t text[64]{};
    if (file_name) swprintf(text, std::size(text), L"%04d-%02d-%02d_%02d-%02d-%02d", now.year, now.month, now.day, now.hour, now.minute, now.second);
    else swprintf(text, std::size(text), L"%04d-%02d-%02d %02d:%02d:%02d", now.year, now.month, now.day, now.hour, now.minute, now.second);
    return text;
}
}

std::string slug(std::wstring_view title, std::string_view key) {
    const auto make = [](std::wstring_view text) {
        std::string result;
        bool dash = false;
        for (const wchar_t ch : unicode_text::lower(unicode_text::decomposeCompatible(text))) {
            wchar_t plain = ch;
            if (ch == L'ł') plain = L'l';
            else if (ch == L'ø') plain = L'o';
            else if (ch == L'æ') plain = L'a';
            if ((plain >= L'a' && plain <= L'z') || (plain >= L'0' && plain <= L'9')) {
                if (dash && !result.empty()) result += '-';
                dash = false;
                result += static_cast<char>(plain);
            } else if (!unicode_text::isMark(ch) && ch != L'\'' && ch != L'’') dash = true;
            if (result.size() >= 64) break;
        }
        while (!result.empty() && result.back() == '-') result.pop_back();
        return result.substr(0, 64);
    };
    auto result = make(title);
    if (result.empty()) result = make(text_encoding::wideLenient(key));
    return result.empty() ? std::string("game") : result;
}

std::filesystem::path folder(const std::filesystem::path& data, std::wstring_view title, std::string_view key, std::wstring_view kind) {
    auto where = data / L"logs" / L"games" / text_encoding::wideLenient(slug(title, key));
    if (!kind.empty()) where /= std::wstring(kind);
    return where;
}

std::filesystem::path begin(const std::filesystem::path& data, std::wstring_view title, std::string_view key, std::wstring_view kind) {
    try {
        const auto where = folder(data, title, key, kind);
        std::error_code error;
        std::filesystem::create_directories(where, error);
        if (error) return {};
        std::vector<std::filesystem::path> logs;
        for (std::filesystem::directory_iterator it(where, error), end; !error && it != end; it.increment(error))
            if (it->is_regular_file(error) && it->path().extension() == L".log") logs.push_back(it->path());
        std::sort(logs.begin(), logs.end()); // Named by their time: oldest first.
        for (size_t i = 0; i + max_files <= logs.size(); ++i) std::filesystem::remove(logs[i], error);
        auto file = where / (stamp(true) + L".log");
        for (int n = 2; std::filesystem::exists(file, error) && n < 100; ++n) file = where / (stamp(true) + L"-" + std::to_wstring(n) + L".log");
        return file;
    } catch (...) { return {}; }
}

void append(const std::filesystem::path& file, std::string_view bytes) {
    if (file.empty() || bytes.empty()) return;
    try {
        std::lock_guard guard(lock());
        std::ofstream output(file, std::ios::binary | std::ios::app);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    } catch (...) {}
}

void write(const std::filesystem::path& file, std::wstring_view line) {
    std::string text = text_encoding::utf8Lenient(stamp(false)) + "  " + text_encoding::utf8Lenient(line);
    for (auto& ch : text) if (ch == '\r' || ch == '\n') ch = ' ';
    append(file, text + "\n");
}

std::string readTail(const std::filesystem::path& file, size_t max_bytes) {
    if (file.empty() || !max_bytes) return {};
    try {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        if (!in) return {};
        const auto total = static_cast<size_t>(in.tellg());
        const size_t start = total > max_bytes ? total - max_bytes : 0;
        in.seekg(static_cast<std::streamoff>(start), std::ios::beg);
        std::string buf(total - start, '\0');
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        buf.resize(static_cast<size_t>(in.gcount()));
        // Skip up to 3 leading UTF-8 continuation bytes (10xxxxxx) if we cut mid-codepoint.
        size_t skip = 0;
        while (skip < buf.size() && skip < 4 && (static_cast<unsigned char>(buf[skip]) & 0xC0u) == 0x80u) ++skip;
        if (skip) buf.erase(0, skip);
        return buf;
    } catch (...) { return {}; }
}

std::string redact(std::string_view text, std::string_view home, std::string_view user) {
    std::string out(text);
    const auto replaceAllCI = [&](std::string_view needle, std::string_view replacement) {
        if (needle.empty()) return;
        std::string low_out = out, low_needle(needle);
        for (char& c : low_out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        for (char& c : low_needle) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        size_t pos = 0;
        while ((pos = low_out.find(low_needle, pos)) != std::string::npos) {
            out.replace(pos, needle.size(), replacement);
            low_out.replace(pos, needle.size(), replacement);
            pos += replacement.size();
        }
    };
    if (!home.empty()) {
        std::string h1(home), h2(home);
        for (char& c : h1) if (c == '/') c = '\\';
        for (char& c : h2) if (c == '\\') c = '/';
        while (h1.size() > 3 && h1.back() == '\\') h1.pop_back();
        while (h2.size() > 1 && h2.back() == '/') h2.pop_back();
        replaceAllCI(h1, "<HOME>");
        if (h2 != h1) replaceAllCI(h2, "<HOME>");
    }
    if (!user.empty() && user.size() >= 2) {
        replaceAllCI(std::string("Users\\") + std::string(user), "Users\\<USER>");
        replaceAllCI(std::string("Users/") + std::string(user), "Users/<USER>");
        replaceAllCI(std::string("/home/") + std::string(user), "/home/<USER>");
    }
    // Redact common bearer tokens and query/header secrets.
    const auto maskAfter = [&](std::string_view prefix) {
        std::string low_out = out, low_pre(prefix);
        for (char& c : low_out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        for (char& c : low_pre) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        size_t pos = 0;
        while ((pos = low_out.find(low_pre, pos)) != std::string::npos) {
            const size_t start = pos + prefix.size();
            size_t end = start;
            while (end < out.size() && out[end] != ' ' && out[end] != '\t' && out[end] != '\r' &&
                   out[end] != '\n' && out[end] != '&' && out[end] != '"' && out[end] != '\'' && out[end] != '}') {
                ++end;
            }
            if (end > start) {
                out.replace(start, end - start, "<REDACTED>");
                low_out.replace(start, end - start, "<redacted>");
                pos = start + 10;
            } else pos = start;
        }
    };
    maskAfter("Bearer ");
    maskAfter("api_key=");
    maskAfter("access_token=");
    maskAfter("token=");
    maskAfter("Authorization: ");
    return out;
}

std::wstring redactWide(std::wstring_view text, std::wstring_view home, std::wstring_view user) {
    return text_encoding::wideLenient(redact(text_encoding::utf8Lenient(text),
                                             text_encoding::utf8Lenient(home),
                                             text_encoding::utf8Lenient(user)));
}
}
