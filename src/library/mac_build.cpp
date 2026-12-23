#include "mac_build.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mac_build {
namespace {
namespace fs = std::filesystem;
constexpr uint32_t cpu_arm64 = 0x0100000C, cpu_x86_64 = 0x01000007, cpu_x86 = 7;

uint32_t big(const uint8_t* p) { return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3]; }
uint32_t little(const uint8_t* p) { return uint32_t{p[3]} << 24 | uint32_t{p[2]} << 16 | uint32_t{p[1]} << 8 | p[0]; }
MacBuild ofCpu(uint32_t cpu) {
    return cpu == cpu_arm64 ? MacBuild::apple_silicon : cpu == cpu_x86_64 ? MacBuild::intel : cpu == cpu_x86 ? MacBuild::intel32 : MacBuild::unknown;
}
// The better of two: a native program beside a Windows one is what runs.
MacBuild better(MacBuild a, MacBuild b) {
    const auto rank = [](MacBuild build) { return build == MacBuild::apple_silicon ? 4 : build == MacBuild::intel ? 3 : build == MacBuild::windows ? 2 : build == MacBuild::intel32 ? 1 : 0; };
    return rank(b) > rank(a) ? b : a;
}
bool named(const fs::path& path, std::string_view extension) {
    auto text = path.extension().string();
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch); });
    return text == extension;
}
}

MacBuild ofFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::array<uint8_t, 8 + 20 * 8> head{};
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    const auto size = static_cast<size_t>(in.gcount());
    if (size < 8) return MacBuild::unknown;
    if (head[0] == 'M' && head[1] == 'Z') return MacBuild::windows;
    if (little(head.data()) == 0xFEEDFACF || little(head.data()) == 0xFEEDFACE) return ofCpu(little(head.data() + 4));
    const auto magic = big(head.data());
    if (magic != 0xCAFEBABE && magic != 0xCAFEBABF) return MacBuild::unknown;
    // Universal: its architectures. (A Java class starts the same; its version number is no small count.)
    const auto count = big(head.data() + 4);
    const size_t entry = magic == 0xCAFEBABF ? 32 : 20;
    if (!count || count > 8) return MacBuild::unknown;
    auto result = MacBuild::unknown;
    for (uint32_t i = 0; i < count && 8 + i * entry + 4 <= size; ++i) result = better(result, ofCpu(big(head.data() + 8 + i * entry)));
    return result;
}

std::string property(const fs::path& bundle, std::string_view key) {
    std::ifstream plist(bundle / "Contents" / "Info.plist", std::ios::binary);
    std::string text(256 * 1024, '\0');
    plist.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(plist.gcount()));
    const auto at = text.find("<key>" + std::string(key) + "</key>");
    if (at == std::string::npos) return {};
    const auto start = text.find("<string>", at), next = text.find("<key>", at + 5), end = text.find("</string>", at);
    if (start == std::string::npos || end == std::string::npos || start + 8 > end || (next != std::string::npos && next < start)) return {}; // Not a text.
    auto value = text.substr(start + 8, end - start - 8);
    static constexpr std::pair<std::string_view, std::string_view> names[]{{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
    for (const auto& [name, sign] : names) for (size_t i = 0; (i = value.find(name, i)) != std::string::npos; i += sign.size()) value.replace(i, name.size(), sign);
    return value;
}

bool wrapped(const fs::path& bundle) { std::error_code ec; return named(bundle, ".app") && fs::is_directory(bundle / "WrappedBundle", ec); }

fs::path programOf(const fs::path& bundle) {
    std::error_code ec;
    const auto programs = bundle / "Contents" / "MacOS";
    if (const fs::path name(property(bundle, "CFBundleExecutable")); !name.empty() && !name.has_parent_path() && fs::is_regular_file(programs / name, ec)) return programs / name;
    int seen = 0;
    for (fs::directory_iterator item(programs, fs::directory_options::skip_permission_denied, ec), end; !ec && item != end && ++seen <= 32; item.increment(ec))
        if (item->is_regular_file(ec) && ofFile(item->path()) != MacBuild::unknown) return item->path();
    return {};
}

bool application(const fs::path& path) {
#ifdef __APPLE__
    std::error_code ec;
    return named(path, ".app") && fs::is_directory(path, ec);
#else
    (void)path;
    return false;
#endif
}

fs::path launchable(const fs::path& picked) {
    if (!application(picked)) return picked;
    auto program = programOf(picked);
    return program.empty() ? picked : program;
}

std::wstring displayName(const fs::path& bundle) {
    for (const auto* key : {"CFBundleDisplayName", "CFBundleName"})
        if (auto name = text_encoding::wideLenient(property(bundle, key)); !name.empty() && name.find(L'$') == std::wstring::npos) return name;
    return bundle.stem().wstring();
}

bool likelyGame(const fs::path& bundle) {
    if (const auto category = property(bundle, "LSApplicationCategoryType"); !category.empty()) return category.find("games") != std::string::npos;
    return bundle.parent_path().filename() != "Applications";
}

fs::path programIn(const fs::path& folder) {
    std::vector<fs::path> bundles, deeper;
    const auto gather = [&](const fs::path& where, std::vector<fs::path>* folders) {
        std::error_code ec;
        int seen = 0;
        for (fs::directory_iterator item(where, fs::directory_options::skip_permission_denied, ec), end; !ec && item != end && ++seen <= 400; item.increment(ec)) {
            std::error_code one;
            if (!item->is_directory(one)) continue;
            if (named(item->path(), ".app")) bundles.push_back(item->path()); else if (folders) folders->push_back(item->path());
        }
    };
    gather(folder, &deeper);
    if (bundles.empty()) for (const auto& inner : deeper) gather(inner, nullptr);
    std::sort(bundles.begin(), bundles.end());
    fs::path second;
    for (const auto& bundle : bundles) {
        const auto program = wrapped(bundle) ? bundle : programOf(bundle);
        if (program.empty()) continue;
        auto name = bundle.stem().string();
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch); });
        if (name.find("uninstall") == name.npos && name.find("helper") == name.npos && name.find("updater") == name.npos) return program;
        if (second.empty()) second = program;
    }
    return second;
}

MacBuild ofBundle(const fs::path& bundle) {
    std::error_code ec;
    const auto programs = wrapped(bundle) ? bundle / "WrappedBundle" : bundle / "Contents" / "MacOS"; // An iPad app keeps its program at its top.
    if (const fs::path name(property(bundle, "CFBundleExecutable")); !name.empty() && !name.has_parent_path())
        if (const auto build = ofFile(programs / name); build != MacBuild::unknown) return build;
    // A binary plist, or a launcher script beside the real program.
    auto result = MacBuild::unknown;
    int seen = 0;
    for (fs::directory_iterator item(programs, fs::directory_options::skip_permission_denied, ec), end; !ec && item != end && ++seen <= 32; item.increment(ec))
        if (item->is_regular_file(ec)) result = better(result, ofFile(item->path()));
    return result;
}

MacBuild ofInstallation(const fs::path& executable, const fs::path& folder) {
    std::error_code ec;
    if (!executable.empty()) {
        if (named(executable, ".app")) return ofBundle(executable);
        // A program inside a bundle is judged by itself.
        if (const auto build = ofFile(executable); build != MacBuild::unknown) return build;
    }
    if (folder.empty()) return MacBuild::unknown;
    if (named(folder, ".app")) return ofBundle(folder);
    auto result = MacBuild::unknown;
    int seen = 0;
    const auto look = [&](const fs::directory_entry& item) {
        if (named(item.path(), ".app")) result = better(result, ofBundle(item.path()));
        else if (item.is_regular_file(ec) && (named(item.path(), ".exe") || !item.path().has_extension())) result = better(result, ofFile(item.path()));
    };
    std::vector<fs::path> deeper;
    for (fs::directory_iterator item(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && item != end && ++seen <= 400; item.increment(ec)) {
        look(*item);
        if (item->is_directory(ec) && !named(item->path(), ".app")) deeper.push_back(item->path());
    }
    if (result == MacBuild::apple_silicon || result == MacBuild::intel) return result;
    for (const auto& inner : deeper) {
        std::error_code inner_ec;
        for (fs::directory_iterator item(inner, fs::directory_options::skip_permission_denied, inner_ec), end; !inner_ec && item != end && ++seen <= 2000; item.increment(inner_ec))
            look(*item);
        if (result == MacBuild::apple_silicon) break;
    }
    return result;
}
}
