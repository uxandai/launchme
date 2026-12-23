#include "steam_screenshots.hpp"

#include "../net/json.hpp"
#include "../platform/text_encoding.hpp"

namespace steam_screenshots {
namespace {
bool secure(std::string_view url) { return url.starts_with("https://") && url.size() < 1024; }

// "steam/apps/570/ss_ab.jpg?t=1" with its size before the extension, as the store's own pages ask for it.
std::wstring sized(std::string_view file, std::string_view size) {
    const auto query = file.find('?');
    const auto dot = file.substr(0, query).rfind('.');
    if (dot == std::string_view::npos || file.starts_with('/') || file.find("..") != std::string_view::npos ||
        file.find("://") != std::string_view::npos || file.size() > 512) return {};
    std::string url = "https://shared.akamai.steamstatic.com/store_item_assets/";
    url.append(file.substr(0, dot)).append(1, '.').append(size).append(file.substr(dot));
    return text_encoding::wideLenient(url);
}
}

std::wstring detailsUrl(uint32_t app) {
    return L"https://store.steampowered.com/api/appdetails?appids=" + std::to_wstring(app) + L"&filters=screenshots";
}

std::wstring browseUrl(uint32_t app) {
    // {"ids":[{"appid":N}],"context":{"language":"english","country_code":"US"},"data_request":{"include_screenshots":true}}
    return L"https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=%7B%22ids%22%3A%5B%7B%22appid%22%3A" + std::to_wstring(app) +
           L"%7D%5D%2C%22context%22%3A%7B%22language%22%3A%22english%22%2C%22country_code%22%3A%22US%22%7D%2C"
           L"%22data_request%22%3A%7B%22include_screenshots%22%3Atrue%7D%7D";
}

std::optional<std::vector<Shot>> parseDetails(std::string_view body, uint32_t app, size_t most) {
    const auto root = json::parse(body);
    const auto* entry = root ? root->get(std::to_string(app)) : nullptr;
    const auto* success = entry ? entry->get("success") : nullptr;
    if (!success || !success->flag) return {};
    std::vector<Shot> shots;
    const auto* data = entry->get("data"); // An empty array when the app has no screenshots.
    const auto* list = data ? data->get("screenshots") : nullptr;
    if (!list || list->type != json::Value::Type::array) return shots;
    for (const auto& item : list->elements) {
        if (shots.size() >= most) break;
        const auto* thumbnail = item.get("path_thumbnail");
        const auto* full = item.get("path_full");
        if (!thumbnail || !full || !secure(thumbnail->stringOr()) || !secure(full->stringOr())) continue;
        shots.push_back({text_encoding::wideLenient(thumbnail->stringOr()), text_encoding::wideLenient(full->stringOr())});
    }
    return shots;
}

std::optional<std::vector<Shot>> parseBrowse(std::string_view body, uint32_t app, size_t most) {
    const auto root = json::parse(body);
    const auto* response = root ? root->get("response") : nullptr;
    const auto* items = response ? response->get("store_items") : nullptr;
    if (!items || items->type != json::Value::Type::array) return {};
    for (const auto& item : items->elements) {
        const auto* id = item.get("appid");
        const auto* success = item.get("success");
        if (!id || id->numeric != app || !success || success->numeric != 1) continue;
        std::vector<Shot> shots;
        const auto* groups = item.get("screenshots");
        const auto* list = groups ? groups->get("all_ages_screenshots") : nullptr;
        if (!list || list->type != json::Value::Type::array) return shots;
        for (const auto& shot : list->elements) {
            if (shots.size() >= most) break;
            const auto* file = shot.get("filename");
            if (!file) continue;
            Shot found{sized(file->stringOr(), "600x338"), sized(file->stringOr(), "1920x1080")};
            if (!found.thumbnail.empty()) shots.push_back(std::move(found));
        }
        return shots;
    }
    return {};
}

std::optional<std::vector<Shot>> parse(std::string_view body, uint32_t app, size_t most) {
    if (auto shots = parseDetails(body, app, most)) return shots;
    return parseBrowse(body, app, most);
}
} // namespace steam_screenshots
