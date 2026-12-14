#include "store_updates.hpp"
#include "../net/json.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cctype>

namespace store_updates {
namespace {
// Ids and versions as the stores write them: printable ASCII, no separators of our files.
bool token(std::string_view text, size_t limit) {
    return !text.empty() && text.size() <= limit &&
           std::all_of(text.begin(), text.end(), [](unsigned char c) { return c > 0x20 && c < 0x7f; });
}
bool versionText(std::string_view text) {
    return !text.empty() && text.size() <= 256 &&
           std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x20 && c != 0x7f; });
}
// amzn1.adg.product.<uuid>, as amazon::validProductId (kept here: this file is in the Linux core, amazon.cpp not).
bool amazonProduct(std::string_view id) {
    constexpr std::string_view prefix = "amzn1.adg.product.";
    if (!id.starts_with(prefix)) return false;
    const auto rest = id.substr(prefix.size());
    return rest.size() >= 8 && rest.size() <= 64 &&
           std::all_of(rest.begin(), rest.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; });
}
bool gogProduct(std::string_view id) {
    return !id.empty() && id.size() <= 32 && id.find_first_not_of("0123456789") == std::string_view::npos;
}
}

std::map<std::string, std::string> epicBuilds(std::string_view text) {
    std::map<std::string, std::string> builds;
    const auto root = json::parse(text, 32 * 1024 * 1024);
    if (!root || root->type != json::Value::Type::array || root->elements.size() > 100000) return builds;
    for (const auto& item : root->elements) {
        if (item.type != json::Value::Type::object) continue;
        const auto app = item.get("appName"), build = item.get("buildVersion"), label = item.get("labelName");
        if (!app || !build || app->type != json::Value::Type::string || build->type != json::Value::Type::string) continue;
        // The Live label only (Legendary asks for it; a sidecar label could carry another build).
        if (label && label->type == json::Value::Type::string && !label->text.empty() && !label->text.starts_with("Live")) continue;
        if (token(app->text, 128) && versionText(build->text)) builds[app->text] = build->text;
    }
    return builds;
}

std::set<std::string> epicUpdates(const std::map<std::string, std::string>& installed, const std::map<std::string, std::string>& builds) {
    std::set<std::string> updates;
    for (const auto& [app, version] : installed) {
        const auto current = builds.find(app);
        if (!version.empty() && current != builds.end() && !current->second.empty() && current->second != version) updates.insert(app);
    }
    return updates;
}

std::wstring gogProductsUrl(std::string_view product) {
    return L"https://api.gog.com/products/" + text_encoding::wide(product) + L"?expand=downloads";
}

std::filesystem::path gogVersionFile(const std::filesystem::path& config, std::string_view product) {
    return config / L"installed" / L"gog" / (text_encoding::wide(product) + L".version");
}

std::optional<GogInstalled> readGogInstalled(const std::filesystem::path& config, std::string_view product) {
    if (!gogProduct(product)) return {};
    const auto text = file_io::readText(gogVersionFile(config, product), 1024);
    const auto newline = text.find('\n');
    if (newline == std::string::npos) return {};
    GogInstalled installed{text.substr(0, newline), text.substr(newline + 1)};
    while (!installed.version.empty() && (installed.version.back() == '\n' || installed.version.back() == '\r')) installed.version.pop_back();
    if (!token(installed.variant, 128) || !versionText(installed.version)) return {};
    return installed;
}

bool writeGogInstalled(const std::filesystem::path& config, std::string_view product, const GogInstalled& installed) {
    if (!gogProduct(product) || !token(installed.variant, 128)) return false;
    std::error_code ec;
    // No version from GOG (null): no marker, so no update is ever guessed for it.
    if (!versionText(installed.version)) { std::filesystem::remove(gogVersionFile(config, product), ec); return true; }
    return atomic_file::write(gogVersionFile(config, product), installed.variant + "\n" + installed.version + "\n");
}

bool gogUpdate(const GogInstalled& installed, const std::vector<gog::InstallerVariant>& variants) {
    if (installed.version.empty()) return false;
    const auto same = std::find_if(variants.begin(), variants.end(), [&](const gog::InstallerVariant& v) { return v.choice.id == installed.variant; });
    if (same == variants.end() || same->choice.version.empty()) return false;
    return text_encoding::utf8(same->choice.version) != installed.version;
}

std::set<std::string> amazonUpdates(std::string_view output) {
    std::set<std::string> ids;
    // Nile logs on stderr; stdout holds the array (the last line that is one, to be safe).
    for (size_t end = output.size(); end > 0;) {
        const auto start = output.rfind('\n', end - 1);
        const auto from = start == std::string_view::npos ? 0 : start + 1;
        auto line = output.substr(from, end - from);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        if (line.starts_with('[')) {
            const auto root = json::parse(line);
            if (root && root->type == json::Value::Type::array && root->elements.size() <= 10000) {
                for (const auto& item : root->elements)
                    if (item.type == json::Value::Type::string && amazonProduct(item.text)) ids.insert(item.text);
                return ids;
            }
        }
        if (start == std::string_view::npos) break;
        end = start;
    }
    return ids;
}

std::string key(std::string_view store, std::string_view id) { return std::string(store) + ":" + std::string(id); }
}
