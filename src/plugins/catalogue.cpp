#include "catalogue.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>

namespace plugins::catalogue {
using namespace wire;
namespace {
Text label(const json::Value& value) {
    Text out;
    if (value.type == json::Value::Type::string) out.pl = out.en = text_encoding::wideLenient(value.text);
    else { out.pl = text_encoding::wideLenient(text(value, "pl")); out.en = text_encoding::wideLenient(text(value, "en")); }
    if (out.pl.empty()) out.pl = out.en;
    for (auto* one : {&out.pl, &out.en}) if (one->size() > 512) one->resize(512);
    return out;
}
bool page(const std::string& url) {
    return url.starts_with("https://") && url.size() <= 500 && std::none_of(url.begin(), url.end(), [](unsigned char c) { return c <= 32 || c == '"' || c == '\\' || c >= 127; });
}
bool digest(const std::string& value) { return value.size() == 64 && std::all_of(value.begin(), value.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }
std::vector<uint32_t> numbers(std::string_view version) {
    std::vector<uint32_t> out;
    while (!version.empty()) {
        uint32_t value = 0;
        const auto read = std::from_chars(version.data(), version.data() + version.size(), value);
        if (read.ec != std::errc{}) return {};
        out.push_back(value);
        version.remove_prefix(static_cast<size_t>(read.ptr - version.data()));
        if (version.empty() || version.front() == '-') break; // "-beta" says nothing about the order here.
        if (version.front() != '.') return {};
        version.remove_prefix(1);
    }
    while (!out.empty() && !out.back()) out.pop_back(); // 1.0 is 1.0.0.
    return out;
}
} // namespace

std::optional<std::vector<Entry>> parse(std::string_view document, std::string_view system) {
    const auto root = json::parse(document);
    if (!root || field(*root, "format").numeric != 1) return std::nullopt;
    const auto& list = field(*root, "plugins");
    if (list.type != json::Value::Type::array) return std::nullopt;
    std::vector<Entry> out;
    for (const auto& item : list.elements) {
        if (out.size() >= 500) break;
        Entry entry;
        entry.id = text(item, "id"); entry.version = text(item, "version");
        entry.name = label(field(item, "name")); entry.description = label(field(item, "description"));
        entry.author = text_encoding::wideLenient(text(item, "author"));
        entry.license = text(item, "license"); entry.homepage = text(item, "homepage");
        if (!page(entry.homepage)) entry.homepage.clear();
        entry.sdk = field(item, "sdk").type == json::Value::Type::number ? static_cast<int>(std::clamp(field(item, "sdk").numeric, 1.0, 1000.0)) : 1;
        if (!identifier(entry.id) || entry.version.empty() || entry.version.size() > 40 || entry.name.en.empty() ||
            std::any_of(out.begin(), out.end(), [&](const auto& other) { return other.id == entry.id; })) continue;
        for (const auto& language : field(item, "languages").elements) if (entry.languages.size() < 20 && language.stringOr().size() <= 8 && !language.stringOr().empty()) entry.languages.push_back(language.text);
        for (const auto& credit : field(item, "credits").elements) {
            Credit one{text_encoding::wideLenient(text(credit, "name")), text(credit, "url")};
            if (entry.credits.size() < 8 && !one.name.empty() && one.name.size() <= 120 && page(one.url)) entry.credits.push_back(std::move(one));
        }
        for (const auto& site : field(item, "network").elements) if (entry.network.size() < 16 && !site.stringOr().empty() && site.stringOr().size() <= 200) entry.network.push_back(site.text);
        entry.image = text(item, "image");
        if (!page(entry.image) || !entry.image.starts_with(pictures) || entry.image.find("..") != entry.image.npos || !(entry.image.ends_with(".png") || entry.image.ends_with(".jpg"))) entry.image.clear();
        struct System { const wchar_t* name; std::string_view begins; };
        for (const auto& known : {System{L"Windows", "windows-"}, System{L"Linux", "linux-"}, System{L"macOS", "macos-"}})
            for (const auto& [key, value] : field(item, "packages").properties)
                if (key.starts_with(known.begins)) { entry.systems.emplace_back(known.name); break; }
        const auto& package = field(field(item, "packages"), system);
        const auto& size = field(package, "size");
        const auto url = text(package, "url"), sum = text(package, "sha256");
        if (page(url) && url.starts_with(packages) && url.ends_with(".zip") && url.find("..") == url.npos && digest(sum) &&
            size.type == json::Value::Type::number && size.numeric >= 1 && size.numeric <= static_cast<double>(max_package) && std::floor(size.numeric) == size.numeric) {
            entry.url = url; entry.sha256 = sum; entry.size = static_cast<uint64_t>(size.numeric);
        }
        out.push_back(std::move(entry));
    }
    return out;
}

bool newer(std::string_view offered, std::string_view installed) {
    const auto a = numbers(offered), b = numbers(installed);
    return !a.empty() && !b.empty() && a > b;
}

Error download(const Entry& entry, const std::filesystem::path& file, const Fetch& fetch) {
    std::error_code ec;
    if (!entry.usable()) return Error::changed;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (ec) return Error::disk;
    std::filesystem::remove(file, ec);
    if (!fetch(text_encoding::wideLenient(entry.url), file, entry.size)) { std::filesystem::remove(file, ec); return Error::network; }
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size != entry.size || hashing::fileHex(hashing::Algorithm::sha256, file) != entry.sha256) { std::filesystem::remove(file, ec); return Error::changed; }
    return Error::none;
}
} // namespace plugins::catalogue
