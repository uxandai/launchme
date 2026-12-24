#include "ollama.hpp"
#include "http.hpp"
#include "json.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/ascii_text.hpp"

#include <algorithm>

namespace companion::ollama {
namespace {
std::optional<json::Value> parsed(const HttpResponse& response) {
    if (response.status != 200) return std::nullopt;
    return json::parse(std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()), 8 * 1024 * 1024);
}
uint64_t bytesOf(const json::Value& item, const char* name) {
    const auto* value = item.get(name);
    return value && value->type == json::Value::Type::number && value->numeric > 0 ? static_cast<uint64_t>(value->numeric) : 0;
}
std::string nameOf(const json::Value& item) {
    const auto* name = item.get("name");
    if (!name || name->stringOr().empty()) name = item.get("model");
    return name ? name->stringOr() : std::string{};
}
bool has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }
// Older servers say nothing of capabilities: families known to think before they answer.
bool thinkingFamily(std::string_view name) {
    for (const auto* family : {"qwen3", "gemma4", "deepseek-r1", "deepseek-v3", "gpt-oss", "magistral", "phi4-reasoning", "smollm3"})
        if (has(name, family)) return true;
    return false;
}
std::string request(std::string_view model, std::string_view keep_alive) {
    return "{\"model\":" + json::quote(model) + ",\"stream\":false,\"keep_alive\":" + std::string(keep_alive) + "}";
}
} // namespace

bool sameModel(std::string_view a, std::string_view b) {
    const auto bare = [](std::string_view name) { return name.ends_with(":latest") ? name.substr(0, name.size() - 7) : name; };
    return !a.empty() && ascii_text::lower(bare(a)) == ascii_text::lower(bare(b));
}
const Model* Server::find(std::string_view name) const {
    const auto found = std::find_if(installed.begin(), installed.end(), [&](const Model& model) { return sameModel(model.name, name); });
    return found == installed.end() ? nullptr : &*found;
}
const Loaded* Server::inMemory(std::string_view name) const {
    const auto found = std::find_if(loaded.begin(), loaded.end(), [&](const Loaded& model) { return sameModel(model.name, name); });
    return found == loaded.end() ? nullptr : &*found;
}

std::vector<Model> readModels(const HttpResponse& tags) {
    std::vector<Model> out;
    const auto root = parsed(tags);
    const auto* list = root ? root->get("models") : nullptr;
    if (!list || list->type != json::Value::Type::array) return out;
    for (const auto& item : list->elements) {
        Model model;
        model.name = nameOf(item);
        if (model.name.empty()) continue;
        model.bytes = bytesOf(item, "size");
        const auto name = ascii_text::lower(model.name);
        model.cloud = name.ends_with("-cloud") || name.ends_with(":cloud");
        const auto* abilities = item.get("capabilities");
        if (abilities && abilities->type == json::Value::Type::array && !abilities->elements.empty()) {
            const auto able = [&](std::string_view what) {
                return std::any_of(abilities->elements.begin(), abilities->elements.end(), [&](const json::Value& one) { return one.stringOr() == what; });
            };
            model.chat = able("completion"); model.tools = able("tools"); model.thinks = able("thinking");
        } else {
            model.chat = !has(name, "embed") && !has(name, "minilm") && !name.starts_with("bge-");
            model.thinks = thinkingFamily(name);
        }
        out.push_back(std::move(model));
    }
    return out;
}

std::vector<Loaded> readLoaded(const HttpResponse& ps) {
    std::vector<Loaded> out;
    const auto root = parsed(ps);
    const auto* list = root ? root->get("models") : nullptr;
    if (!list || list->type != json::Value::Type::array) return out;
    for (const auto& item : list->elements)
        if (auto name = nameOf(item); !name.empty()) out.push_back({std::move(name), bytesOf(item, "size"), bytesOf(item, "size_vram")});
    return out;
}

Server look(const Connection& connection, const Post& transport) {
    Server server;
    if (connection.host.empty()) return server;
    const auto tags = transport(connection.host + L"api/tags", connection.headers(), {});
    server.answered = tags.status == 200;
    if (!server.answered) return server;
    server.installed = readModels(tags);
    server.loaded = readLoaded(transport(connection.host + L"api/ps", connection.headers(), {}));
    return server;
}

bool here(const std::wstring& host) {
    auto at = host.find(L"://");
    if (at == std::wstring::npos) return false;
    const auto rest = std::wstring_view(host).substr(at + 3);
    const auto name = rest.starts_with(L"[") ? rest.substr(0, rest.find(L']') + 1) : rest.substr(0, rest.find_first_of(L":/"));
    return name == L"127.0.0.1" || name == L"localhost" || name == L"[::1]" || name == L"0.0.0.0";
}

bool home(const Connection& connection) {
    if (connection.provider != Provider::ollama || !connection.token.empty()) return false;
    if (here(connection.host)) return true;
    const auto at = connection.host.find(L"://");
    if (at == std::wstring::npos) return false;
    const auto rest = std::wstring_view(connection.host).substr(at + 3);
    return lanHost(rest.substr(0, rest.find_first_of(L":/")));
}

bool release(const Connection& connection, std::string_view model, const Post& transport) {
    if (model.empty() || connection.host.empty()) return false;
    return transport(connection.host + L"api/generate", connection.headers(), request(model, "0")).status == 200;
}
bool load(const Connection& connection, std::string_view model, const Post& transport) {
    if (model.empty() || connection.host.empty()) return false;
    return transport(connection.host + L"api/generate", connection.headers(), request(model, json::quote(connection.keep_alive))).status == 200;
}

const std::vector<Offer>& offers() {
    // Quantized builds. A server on a Mac swaps the plain tags for its own format (MLX) by itself; these
    // tags name one build, so the size is the same everywhere.
    static const std::vector<Offer> list{
        {"qwen3.5:2b-q4_K_M", L"Qwen 3.5 2B", 1.9f, 2900, trKey(L"Najlżejszy, na słabą kartę albo sam procesor. Po angielsku ujdzie, po polsku pisze słabo.")},
        {"ministral-3:3b", L"Ministral 3 3B", 3.0f, 3900, trKey(L"Lekki, na karty z 4 GB. Po polsku zdarzają mu się błędy.")},
        {"gemma4:e2b-it-qat", L"Gemma 4 E2B", 4.3f, 5400, trKey(L"Odpowiada najszybciej i dobrze trzyma się roli. Na karty z 6 GB.")},
        {"gemma4:e4b-it-qat", L"Gemma 4 E4B", 6.1f, 7600, trKey(L"Lepsza polszczyzna, nadal szybki. Na karty z 8 GB.")},
        {"gemma4:12b-it-qat", L"Gemma 4 12B", 7.2f, 10000, trKey(L"Większy i bystrzejszy. Na karty z 12 GB.")},
        {"gemma4:26b-a4b-it-qat", L"Gemma 4 26B", 16.0f, 19500, trKey(L"Największy na liście, na karty z 24 GB.")},
    };
    return list;
}

Fit fit(const Offer& offer, const Memory& memory) {
    if (memory.shared) { // The system and the game's own needs come out of the same memory.
        const uint32_t room = memory.ram_mb / 3 * 2;
        return offer.vram_mb <= room * 3 / 4 ? Fit::good : offer.vram_mb <= room ? Fit::tight : Fit::heavy;
    }
    if (offer.vram_mb <= memory.vram_mb) return Fit::good;
    return offer.vram_mb <= memory.vram_mb + memory.ram_mb / 3 ? Fit::tight : Fit::heavy;
}

const Offer& recommended(const Memory& memory) {
    const auto& list = offers();
    const Offer* best = &list.front();
    for (const auto& offer : list) if (fit(offer, memory) == Fit::good) best = &offer;
    return *best;
}

std::string pick(const std::vector<Model>& installed, const Memory& memory) {
    const bool known = memory.ram_mb || memory.vram_mb;
    std::string best;
    for (const auto& offer : offers()) {
        const auto found = std::find_if(installed.begin(), installed.end(), [&](const Model& model) { return model.chat && sameModel(model.name, offer.name); });
        if (found != installed.end() && (best.empty() || (known && fit(offer, memory) == Fit::good))) best = found->name;
    }
    if (!best.empty()) return best;
    for (const auto& model : installed) if (model.chat) return model.name;
    return {};
}

HttpResponse postPull(const std::wstring& url, const std::wstring& headers, const std::string& body, const Stream::Piece& piece) {
    return httpPostStream(url, headers, body, 64 * 1024 * 1024, 12 * 3600 * 1000, [&](const uint8_t* data, size_t size) {
        if (piece) piece(std::string_view(reinterpret_cast<const char*>(data), size));
    });
}
std::string pullBody(std::string_view model) { return "{\"model\":" + json::quote(model) + ",\"stream\":true}"; }

void PullReader::line(const std::string& text) {
    const auto root = json::parse(text);
    if (!root || root->type != json::Value::Type::object) return;
    if (const auto* error = root->get("error")) { progress_.error = error->stringOr("error"); return; }
    if (const auto* status = root->get("status"); status && status->stringOr() == "success") { progress_.finished = true; progress_.done = progress_.total; return; }
    const auto* digest = root->get("digest");
    if (!digest) return;
    const uint64_t total = bytesOf(*root, "total"), done = std::min(bytesOf(*root, "completed"), total);
    const auto key = digest->stringOr();
    const auto found = std::find_if(layers_.begin(), layers_.end(), [&](const auto& layer) { return layer.first == key; });
    if (found == layers_.end()) layers_.push_back({key, {done, total}});
    else found->second = {std::max(found->second.first, done), std::max(found->second.second, total)};
    progress_.done = progress_.total = 0;
    for (const auto& [name, layer] : layers_) { progress_.done += layer.first; progress_.total += layer.second; }
}
const Progress& PullReader::feed(std::string_view bytes) {
    for (const char ch : bytes) {
        if (ch != '\n') { if (buffer_.size() < 64 * 1024) buffer_ += ch; continue; }
        line(buffer_);
        buffer_.clear();
    }
    return progress_;
}
const Progress& PullReader::finish() {
    if (!buffer_.empty()) line(buffer_);
    buffer_.clear();
    if (!progress_.finished && progress_.error.empty()) progress_.error = "interrupted";
    return progress_;
}
}
