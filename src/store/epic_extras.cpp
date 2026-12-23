#include "epic_extras.hpp"
#include "epic_account.hpp"
#include "../net/json.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <set>

namespace epic {
namespace {
using Type = json::Value::Type;
const json::Value* object(const json::Value* value, const char* key) {
    const auto* found = value ? value->get(key) : nullptr;
    return found && found->type == Type::object ? found : nullptr;
}
const json::Value* array(const json::Value* value, const char* key) {
    const auto* found = value ? value->get(key) : nullptr;
    return found && found->type == Type::array ? found : nullptr;
}
std::string text(const json::Value* value, const char* key) {
    const auto* found = value ? value->get(key) : nullptr;
    return found ? found->stringOr() : std::string{};
}
bool set(const json::Value* value, const char* key) {
    const auto* found = value ? value->get(key) : nullptr;
    return found && found->type == Type::boolean && found->flag;
}
uint64_t bytes(const json::Value* value, const char* key) {
    const auto* found = value ? value->get(key) : nullptr;
    return found && found->type == Type::number && found->numeric > 0 && found->numeric < 1e15 ? static_cast<uint64_t>(found->numeric) : 0;
}
bool within(const std::vector<std::string>& part, const std::vector<std::string>& whole) {
    return std::all_of(part.begin(), part.end(), [&](const auto& tag) { return std::find(whole.begin(), whole.end(), tag) != whole.end(); });
}
// Another part whose files are all in this one, and not the same ones.
bool holds(const Extra& whole, const Extra& part) {
    return !part.dlc && !whole.dlc && part.tags.size() < whole.tags.size() && within(part.tags, whole.tags);
}
std::wstring readable(std::string_view tag) {
    auto name = text_encoding::wideLenient(tag);
    std::replace(name.begin(), name.end(), L'_', L' ');
    return name;
}
}
bool extraTag(std::string_view tag) {
    return tag.size() <= 128 && std::all_of(tag.begin(), tag.end(), [](unsigned char c) {
        return (c < 128 && isalnum(c)) || c == '_' || c == '-' || c == '.' || c == '+' || c == ' ' || c == ':' || c == '/';
    }) && (tag.empty() || (tag.front() != ' ' && tag.back() != ' '));
}
std::optional<Extras> readExtras(std::string_view info, std::string_view names, const json::Value* installed, const std::string& app, std::string_view language) {
    const auto root = json::parse(info);
    if (!root || root->type != Type::object) return {};
    const auto* game = object(&*root, "game");
    const auto* manifest = object(&*root, "manifest");
    if (!game && !manifest) return {};
    Extras out;
    const auto* here = object(installed, app.c_str());
    out.installed = here != nullptr;
    const auto latest = text(game, "version"), version = text(here, "version");
    out.outdated = here && !latest.empty() && !version.empty() && latest != version;

    std::vector<std::string> tags; // The build's own; "" always stands for the files without one.
    bool usable = true;
    if (const auto* list = array(manifest, "install_tags"))
        for (const auto& value : list->elements) {
            const auto tag = value.stringOr();
            if (value.type != Type::string || !extraTag(tag) || tags.size() >= 512) { usable = false; break; }
            if (!tag.empty() && std::find(tags.begin(), tags.end(), tag) == tags.end()) tags.push_back(tag);
        }
    for (const auto& [key, field] : {std::pair{"tag_disk_size", &ExtraSizes::disk}, std::pair{"tag_download_size", &ExtraSizes::download}})
        if (const auto* list = array(manifest, key))
            for (const auto& value : list->elements) out.sizes[text(&value, "tag")].*field = bytes(&value, "size");
    if (!usable || tags.empty()) { // One indivisible build.
        out.sizes.clear();
        out.sizes[""] = {bytes(manifest, "disk_size"), bytes(manifest, "download_size")};
        tags.clear();
    }
    if (!tags.empty()) {
        out.required.push_back({});
        std::set<std::string> known;
        const auto add = [&](Extra item) {
            for (const auto& tag : item.tags) { item.disk += out.sizes[tag].disk; item.download += out.sizes[tag].download; }
            out.items.push_back(std::move(item));
        };
        const auto list = names.empty() ? std::nullopt : json::parse(names);
        if (list && list->type == Type::object) for (const auto& [key, value] : list->properties) {
            Extra item;
            item.id = key;
            if (const auto* own = array(&value, "tags"))
                for (const auto& tag : own->elements) {
                    const auto name = tag.stringOr();
                    if (name.empty() || std::find(tags.begin(), tags.end(), name) == tags.end()) continue; // Not in this build.
                    known.insert(name);
                    item.tags.push_back(name);
                }
            if (key == "__required") { out.required.insert(out.required.end(), item.tags.begin(), item.tags.end()); continue; }
            if (item.tags.empty()) continue;
            constexpr std::wstring_view pack = L"(Language Pack) ";
            item.name = text_encoding::wideLenient(text(&value, "name")).substr(0, 200);
            if (item.name.starts_with(pack)) { item.name.erase(0, pack.size()); item.language = true; item.note = tr(L"Dodatkowy język"); }
            else if (key == "high_assets") { item.name = tr(L"Tekstury wysokiej jakości"); item.note = tr(L"Bez nich gra dociąga je w trakcie grania"); }
            else if (key == "epic_assets") { item.name = tr(L"Tekstury epickiej jakości"); item.note = tr(L"Bez nich gra dociąga je w trakcie grania"); }
            else item.note = text_encoding::wideLenient(text(&value, "description")).substr(0, 300);
            if (item.name.empty()) item.name = readable(key);
            item.on = item.language && !language.empty() && (key == language || key == "lang_" + std::string(language));
            add(std::move(item));
        }
        std::vector<std::string> rest;
        for (const auto& tag : tags) if (!known.contains(tag)) rest.push_back(tag);
        if (known.empty()) {
            // No list for this game: the build's own names, everything chosen. When all its files have a tag
            // nobody can tell which are the game itself, so there is nothing to choose.
            if (!out.sizes[""].disk) out.required.insert(out.required.end(), rest.begin(), rest.end());
            else for (const auto& tag : rest) { Extra item; item.id = tag; item.name = readable(tag); item.tags = {tag}; item.on = true; add(std::move(item)); }
        } else if (!rest.empty()) { // Newer than the list: installed unless the player says otherwise.
            Extra item;
            item.id = "__other"; item.name = tr(L"Pozostałe pliki"); item.note = tr(L"Części gry, których nie ma jeszcze na liście");
            item.tags = std::move(rest); item.on = true;
            add(std::move(item));
        }
    }
    if (here) {
        std::vector<std::string> chosen;
        if (const auto* list = array(here, "install_tags")) for (const auto& tag : list->elements) chosen.push_back(tag.stringOr());
        for (auto& item : out.items) item.on = chosen.empty() || within(item.tags, chosen); // None written down: everything is there.
    }
    if (const auto* list = array(game, "owned_dlc"))
        for (const auto& value : list->elements) {
            Extra item;
            item.id = text(&value, "app_name");
            const auto* files = value.get("installable");
            if (!identifier(item.id) || !files || files->type == Type::null_value || (files->type == Type::boolean && !files->flag)) continue; // Nothing to download: part of the game already.
            if (std::any_of(out.items.begin(), out.items.end(), [&](const Extra& other) { return other.dlc && other.id == item.id; }) || out.items.size() >= 1024) continue;
            item.name = text_encoding::wideLenient(text(&value, "title")).substr(0, 200);
            if (item.name.empty()) item.name = text_encoding::wide(item.id);
            item.note = L"DLC";
            item.dlc = true;
            const auto* own = object(installed, item.id.c_str());
            item.on = here ? own && set(own, "is_dlc") : true;
            if (own) item.disk = bytes(own, "install_size");
            out.items.push_back(std::move(item));
        }
    std::sort(out.items.begin(), out.items.end(), [](const Extra& a, const Extra& b) {
        const auto rank = [](const Extra& item) { return item.dlc ? 0 : item.id == "__other" ? 3 : item.language ? 2 : 1; };
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        if (a.name != b.name && a.tags.size() == b.tags.size()) return a.name < b.name;
        return a.tags.size() != b.tags.size() ? a.tags.size() < b.tags.size() : a.id < b.id;
    });
    return out;
}
void toggleExtra(Extras& extras, size_t index) {
    if (index >= extras.items.size()) return;
    auto& item = extras.items[index];
    item.on = !item.on;
    for (auto& other : extras.items) {
        if (item.on && holds(item, other)) other.on = true;
        if (!item.on && holds(other, item)) other.on = false;
    }
}
ExtraSizes chosenSizes(const Extras& extras) {
    std::set<std::string> tags(extras.required.begin(), extras.required.end());
    ExtraSizes sum;
    tags.insert("");
    for (const auto& item : extras.items) if (item.on) { tags.insert(item.tags.begin(), item.tags.end()); if (item.dlc) sum.disk += item.disk; }
    for (const auto& tag : tags) if (const auto found = extras.sizes.find(tag); found != extras.sizes.end()) {
        sum.disk += found->second.disk;
        sum.download += found->second.download;
    }
    return sum;
}
gog::ExtrasChoice extrasChoice(const Extras& extras) {
    gog::ExtrasChoice out;
    std::set<std::string> tags(extras.required.begin(), extras.required.end());
    for (const auto& item : extras.items) {
        if (item.dlc) { if (item.on) out.dlc.push_back(item.id); }
        else if (item.on) tags.insert(item.tags.begin(), item.tags.end());
    }
    out.tags.assign(tags.begin(), tags.end());
    return out;
}
}
