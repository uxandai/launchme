#include "companion_providers.hpp"
#include "ollama.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>

namespace companion::wire {
namespace {
std::string utf8(std::wstring_view text) { return text_encoding::utf8Lenient(text); }
std::optional<json::Value> parsed(const HttpResponse& response) {
    return json::parse(std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()), 8 * 1024 * 1024);
}
std::wstring withoutMark(std::wstring text) {
    std::erase(text, changing_mark);
    return text;
}
std::string number(double value) {
    char buffer[32];
    const int length = std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return std::string(buffer, static_cast<size_t>(std::max(0, length)));
}
// Each declaration of Gemini's functionDeclarations array.
std::vector<const json::Value*> declarationsOf(const json::Value& array) {
    std::vector<const json::Value*> result;
    if (array.type != json::Value::Type::array) return result;
    for (const auto& item : array.elements) if (item.get("name")) result.push_back(&item);
    return result;
}
// Reasoning models may write their thoughts inline: <think>…</think> is not her reply.
std::wstring withoutThoughts(std::wstring text) {
    for (auto open = text.find(L"<think>"); open != std::wstring::npos; open = text.find(L"<think>")) {
        const auto close = text.find(L"</think>", open);
        text.erase(open, close == std::wstring::npos ? std::wstring::npos : close + 8 - open);
    }
    return text;
}

// Temperature: only Claude 4.6 and older take one other than 1.
bool claudeTakesTemperature(std::string_view model) {
    return model.find("-4-6") != std::string_view::npos || model.find("-4-5") != std::string_view::npos || model.find("-4-1") != std::string_view::npos;
}
// A text block Claude keeps in its cache up to here (tools and system come before the messages): the next
// message of the conversation reads it back in a fraction of the time and price.
constexpr const char* cached = ",\"cache_control\":{\"type\":\"ephemeral\"}}";

std::string claudeBody(const Connection& connection, const Request& request) {
    std::string out = "{\"model\":" + json::quote(connection.model) + ",\"max_tokens\":" + std::to_string(std::clamp(request.limit, 16, 8192));
    if (claudeTakesTemperature(connection.model)) out += ",\"temperature\":" + number(std::clamp(request.temperature, 0.0f, 1.0f));
    if (request.stream) out += ",\"stream\":true";
    if (!request.plain && claudeThinks(connection.model)) out += ",\"output_config\":{\"effort\":\"low\"}"; // A chat line, not a proof.
    const auto mark = request.system.find(changing_mark);
    const std::wstring_view all = request.system, steady = all.substr(0, mark), changing = mark == all.npos ? std::wstring_view{} : all.substr(mark + 1);
    out += ",\"system\":[{\"type\":\"text\",\"text\":" + json::quote(utf8(steady)) + (changing.empty() ? "}" : cached);
    if (!changing.empty()) out += ",{\"type\":\"text\",\"text\":" + json::quote(utf8(changing)) + "}";
    out += "],\"messages\":[";
    bool first = true;
    for (const auto& turn : alternate(request.turns)) {
        if (!first) out += ',';
        first = false;
        out += std::string("{\"role\":\"") + (turn.user ? "user" : "assistant") + "\",\"content\":" + json::quote(utf8(turn.text)) + "}";
    }
    for (const auto& content : request.contents) { if (!first) out += ','; first = false; out += content; }
    out += "]";
    if (request.tools && !request.tools->declarations.empty())
        out += ",\"tools\":" + claudeTools(request.tools->declarations) + ",\"tool_choice\":{\"type\":\"" + (request.tools_off ? "none" : "auto") + "\"}";
    return out + "}";
}

std::string ollamaBody(const Connection& connection, const Request& request) {
    const auto system = utf8(withoutMark(request.system));
    size_t characters = request.system.size();
    std::string out = "{\"model\":" + json::quote(connection.model) + ",\"stream\":" + (request.stream ? "true" : "false") + ",\"messages\":[{\"role\":\"system\",\"content\":" + json::quote(system) + "}";
    for (const auto& turn : alternate(request.turns)) {
        out += std::string(",{\"role\":\"") + (turn.user ? "user" : "assistant") + "\",\"content\":" + json::quote(utf8(turn.text)) + "}";
        characters += turn.text.size();
    }
    for (const auto& content : request.contents) { out += "," + content; characters += content.size(); }
    out += "]";
    if (request.tools && !request.tools->declarations.empty() && !request.tools_off) {
        const auto tools = ollamaTools(request.tools->declarations);
        out += ",\"tools\":" + tools;
        characters += tools.size();
    }
    // Thoughts are not part of a chat: a thinking model answers at once instead of after half a minute.
    if (request.can_think && !request.plain) out += alwaysThinks(connection.model) ? ",\"think\":\"low\"" : ",\"think\":false";
    if (!connection.keep_alive.empty()) out += ",\"keep_alive\":" + json::quote(connection.keep_alive);
    out += ",\"options\":{\"temperature\":" + number(std::clamp(request.temperature, 0.0f, 2.0f)) + ",\"num_predict\":" + std::to_string(std::clamp(request.limit, 16, 16384)) +
           ",\"num_ctx\":" + std::to_string(contextFor(connection.model, characters, request.limit)) + "}";
    return out + "}";
}

// The Responses API (Grok): instructions and turns as input items; reasoning cannot be switched off,
// so it runs at its lowest effort (a chat line, not a proof) and nothing is stored server-side.
std::string responsesBody(const Connection& connection, const Request& request) {
    std::string out = "{\"model\":" + json::quote(connection.wireModel()) + ",\"store\":false" + (request.stream ? ",\"stream\":true" : "") + ",\"reasoning\":{\"effort\":\"low\"},\"max_output_tokens\":" +
                      std::to_string(std::clamp(request.limit, 16, 16384)) + ",\"temperature\":" + number(std::clamp(request.temperature, 0.0f, 2.0f)) +
                      ",\"input\":[{\"role\":\"system\",\"content\":" + json::quote(utf8(withoutMark(request.system))) + "}";
    for (const auto& turn : alternate(request.turns))
        out += std::string(",{\"role\":\"") + (turn.user ? "user" : "assistant") + "\",\"content\":" + json::quote(utf8(turn.text)) + "}";
    for (const auto& content : request.contents) out += "," + content;
    out += "]";
    if (request.tools && !request.tools->declarations.empty())
        out += ",\"tools\":" + responsesTools(request.tools->declarations) + ",\"tool_choice\":\"" + (request.tools_off ? "none" : "auto") + "\"";
    return out + "}";
}
const json::Value* outputOf(const json::Value& root) {
    const auto* output = root.get("output");
    return output && output->type == json::Value::Type::array ? output : nullptr;
}
}

std::string claudeTools(const std::string& declarations) {
    const auto parsed_declarations = json::parse(declarations);
    auto tools = json::array();
    if (parsed_declarations)
        for (const auto* item : declarationsOf(*parsed_declarations)) {
            auto tool = json::object();
            tool.properties["name"] = *item->get("name");
            if (const auto* description = item->get("description")) tool.properties["description"] = *description;
            const auto* parameters = item->get("parameters");
            tool.properties["input_schema"] = parameters ? *parameters : [] { auto empty = json::object(); empty.properties["type"] = json::string("object"); return empty; }();
            tools.elements.push_back(std::move(tool));
        }
    return json::serialize(tools);
}

std::string ollamaTools(const std::string& declarations) {
    const auto parsed_declarations = json::parse(declarations);
    auto tools = json::array();
    if (parsed_declarations)
        for (const auto* item : declarationsOf(*parsed_declarations)) {
            auto tool = json::object();
            tool.properties["type"] = json::string("function");
            tool.properties["function"] = *item;
            tools.elements.push_back(std::move(tool));
        }
    return json::serialize(tools);
}

std::string responsesTools(const std::string& declarations) {
    const auto parsed_declarations = json::parse(declarations);
    auto tools = json::array();
    if (parsed_declarations)
        for (const auto* item : declarationsOf(*parsed_declarations)) {
            auto tool = *item; // Flat: name, description and parameters beside the type.
            tool.properties["type"] = json::string("function");
            tools.elements.push_back(std::move(tool));
        }
    return json::serialize(tools);
}

std::string body(const Connection& connection, const Request& request) {
    switch (connection.dialect()) {
    case Dialect::claude: return claudeBody(connection, request);
    case Dialect::ollama: return ollamaBody(connection, request);
    case Dialect::responses: return responsesBody(connection, request);
    default: {
        RequestOptions options;
        options.contents = request.contents;
        options.tools = request.tools;
        options.tools_off = request.tools_off;
        options.thinking = request.thinking;
        return requestBody(withoutMark(request.system), request.turns, request.limit, request.temperature, options);
    }
    }
}

std::optional<Calls> calls(Dialect dialect, const HttpResponse& response) {
    if (dialect == Dialect::gemini) return functionCalls(response);
    if (response.status != 200) return std::nullopt;
    const auto root = parsed(response);
    if (!root) return std::nullopt;
    Calls result;
    if (dialect == Dialect::responses) {
        const auto* output = outputOf(*root);
        if (!output) return std::nullopt;
        for (const auto& item : output->elements) {
            if (!item.get("type") || item.get("type")->stringOr() != "function_call") continue;
            FunctionCall call;
            if (const auto* id = item.get("call_id")) call.id = id->stringOr();
            if (const auto* name = item.get("name")) call.name = name->stringOr();
            const auto* arguments = item.get("arguments");
            call.args = arguments && arguments->type == json::Value::Type::string ? json::parse(arguments->text).value_or(json::object()) :
                        arguments && arguments->type == json::Value::Type::object ? *arguments : json::object();
            if (call.args.type != json::Value::Type::object) call.args = json::object();
            if (!call.name.empty()) result.calls.push_back(std::move(call));
        }
        if (result.calls.empty()) return std::nullopt;
        // Every output item goes back as it came (its encrypted reasoning too), before the answers.
        for (const auto& item : output->elements) {
            if (!result.content.empty()) result.content += ',';
            result.content += json::serialize(item);
        }
        return result;
    }
    if (dialect == Dialect::claude) {
        const auto* content = root->get("content");
        if (!content || content->type != json::Value::Type::array) return std::nullopt;
        for (const auto& block : content->elements) {
            if (!block.get("type") || block.get("type")->stringOr() != "tool_use") continue;
            FunctionCall call;
            if (const auto* id = block.get("id")) call.id = id->stringOr();
            if (const auto* name = block.get("name")) call.name = name->stringOr();
            const auto* input = block.get("input");
            call.args = input && input->type == json::Value::Type::object ? *input : json::object();
            if (!call.name.empty()) result.calls.push_back(std::move(call));
        }
        if (result.calls.empty()) return std::nullopt;
        // Her whole turn goes back as it came (text and tool_use blocks).
        auto turn = json::object();
        turn.properties["role"] = json::string("assistant");
        turn.properties["content"] = *content;
        result.content = json::serialize(turn);
        return result;
    }
    const auto* message = root->get("message");
    const auto* tool_calls = message ? message->get("tool_calls") : nullptr;
    if (!tool_calls || tool_calls->type != json::Value::Type::array) return std::nullopt;
    for (const auto& item : tool_calls->elements) {
        const auto* function = item.get("function");
        if (!function) continue;
        FunctionCall call;
        if (const auto* id = item.get("id")) call.id = id->stringOr();
        if (const auto* name = function->get("name")) call.name = name->stringOr();
        const auto* arguments = function->get("arguments");
        if (arguments && arguments->type == json::Value::Type::object) call.args = *arguments;
        else if (arguments && arguments->type == json::Value::Type::string) call.args = json::parse(arguments->text).value_or(json::object());
        else call.args = json::object();
        if (call.args.type != json::Value::Type::object) call.args = json::object();
        if (!call.name.empty()) result.calls.push_back(std::move(call));
    }
    if (result.calls.empty()) return std::nullopt;
    auto turn = *message;
    turn.properties["role"] = json::string("assistant");
    result.content = json::serialize(turn);
    return result;
}

std::vector<std::string> answers(Dialect dialect, const Calls& calls, std::vector<json::Value> results) {
    results.resize(calls.calls.size(), json::object());
    for (auto& result : results) if (result.type != json::Value::Type::object) result = json::object();
    if (dialect == Dialect::responses) {
        std::vector<std::string> items;
        for (size_t i = 0; i < calls.calls.size(); ++i) {
            auto item = json::object();
            item.properties["type"] = json::string("function_call_output");
            item.properties["call_id"] = json::string(calls.calls[i].id);
            item.properties["output"] = json::string(json::serialize(results[i]));
            items.push_back(json::serialize(item));
        }
        return items;
    }
    if (dialect == Dialect::claude) {
        auto blocks = json::array();
        for (size_t i = 0; i < calls.calls.size(); ++i) {
            auto block = json::object();
            block.properties["type"] = json::string("tool_result");
            block.properties["tool_use_id"] = json::string(calls.calls[i].id);
            block.properties["content"] = json::string(json::serialize(results[i]));
            blocks.elements.push_back(std::move(block));
        }
        auto message = json::object();
        message.properties["role"] = json::string("user");
        message.properties["content"] = std::move(blocks);
        return {json::serialize(message)};
    }
    if (dialect == Dialect::ollama) {
        std::vector<std::string> messages;
        for (size_t i = 0; i < calls.calls.size(); ++i) {
            auto message = json::object();
            message.properties["role"] = json::string("tool");
            message.properties["tool_name"] = json::string(calls.calls[i].name);
            if (!calls.calls[i].id.empty()) message.properties["tool_call_id"] = json::string(calls.calls[i].id);
            message.properties["content"] = json::string(json::serialize(results[i]));
            messages.push_back(json::serialize(message));
        }
        return messages;
    }
    // Gemini: one user turn of functionResponse parts, each with its call's id.
    auto parts = json::array();
    for (size_t i = 0; i < calls.calls.size(); ++i) {
        auto answer = json::object();
        if (!calls.calls[i].id.empty()) answer.properties["id"] = json::string(calls.calls[i].id);
        answer.properties["name"] = json::string(calls.calls[i].name);
        answer.properties["response"] = std::move(results[i]);
        auto part = json::object();
        part.properties["functionResponse"] = std::move(answer);
        parts.elements.push_back(std::move(part));
    }
    auto message = json::object();
    message.properties["role"] = json::string("user");
    message.properties["parts"] = std::move(parts);
    return {json::serialize(message)};
}

Reply reply(Dialect dialect, const HttpResponse& response) {
    if (dialect == Dialect::gemini) return parseResponse(response);
    if (response.status != 200) return failedReply(response);
    const auto root = parsed(response);
    if (!root) { Reply failed; failed.status = response.status; failed.error = L"invalid JSON"; return failed; }
    std::wstring text;
    std::string reason;
    if (dialect == Dialect::responses) {
        // Her words: the output_text parts of the message items (reasoning items are not hers to say).
        if (const auto* output = outputOf(*root))
            for (const auto& item : output->elements) {
                if (!item.get("type") || item.get("type")->stringOr() != "message") continue;
                if (const auto* content = item.get("content"); content && content->type == json::Value::Type::array)
                    for (const auto& part : content->elements)
                        if (part.get("type") && part.get("type")->stringOr() == "output_text" && part.get("text")) text += text_encoding::wideLenient(part.get("text")->stringOr());
            }
        if (const auto* status = root->get("status")) reason = status->stringOr();
        const auto* details = root->get("incomplete_details");
        const bool cut = reason == "incomplete" && details && details->get("reason") && details->get("reason")->stringOr() == "max_output_tokens";
        return finishReply(std::move(text), cut, cut ? std::string("max_output_tokens") : reason);
    }
    if (dialect == Dialect::claude) {
        if (const auto* stop = root->get("stop_reason")) reason = stop->stringOr();
        if (const auto* content = root->get("content"); content && content->type == json::Value::Type::array)
            for (const auto& block : content->elements)
                if (block.get("type") && block.get("type")->stringOr() == "text" && block.get("text")) text += text_encoding::wideLenient(block.get("text")->stringOr());
        return finishReply(std::move(text), reason == "max_tokens", reason);
    }
    if (const auto* done = root->get("done_reason")) reason = done->stringOr();
    if (const auto* message = root->get("message"); message && message->get("content"))
        text = withoutThoughts(text_encoding::wideLenient(message->get("content")->stringOr()));
    return finishReply(std::move(text), reason == "length", reason);
}

bool claudeThinks(std::string_view model) {
    return model.starts_with("claude-") && model.find("-4-") == std::string_view::npos && model.find("-3-") == std::string_view::npos && !model.ends_with("-4");
}
bool alwaysThinks(std::string_view model) { return model.find("gpt-oss") != std::string_view::npos; }

int contextFor(std::string_view model, size_t characters, int answer) {
    static std::mutex mutex;
    static std::map<std::string, int, std::less<>> given;
    // Polish takes about three characters a token; a little less here, to be on the safe side.
    const size_t tokens = characters * 10 / 26 + static_cast<size_t>(std::max(0, answer)) + 256;
    int size = 4096;
    while (size < 32768 && static_cast<size_t>(size) < tokens) size *= 2;
    std::lock_guard lock(mutex);
    auto& kept = given[std::string(model)];
    return kept = std::max(kept, size);
}

namespace {
std::mutex chosen_mutex;
std::map<std::wstring, Chosen> chosen_models; // One look per server, key and name while the launcher runs.
}
void forgetModels() {
    std::lock_guard lock(chosen_mutex);
    chosen_models.clear();
}

Chosen chooseModel(const Connection& connection, const Post& transport) {
    const bool claude_auto = connection.provider == Provider::claude && connection.model.starts_with("auto-");
    if (!claude_auto && connection.provider != Provider::ollama) return {connection.model};
    const auto cache = connection.host + L"\n" + connection.token + L"\n" + text_encoding::wideLenient(connection.model);
    {
        std::lock_guard lock(chosen_mutex);
        if (const auto found = chosen_models.find(cache); found != chosen_models.end()) return found->second;
    }
    Chosen chosen;
    if (claude_auto) {
        const auto family = connection.model.substr(5);
        const auto response = transport(L"https://api.anthropic.com/v1/models?limit=100", connection.headers(), {});
        const auto root = response.status == 200 ? parsed(response) : std::nullopt;
        const auto* data = root ? root->get("data") : nullptr;
        // Newest first (the API's order); release dates break ties when given.
        std::vector<std::pair<std::string, std::string>> found;
        if (data && data->type == json::Value::Type::array)
            for (const auto& item : data->elements) {
                const auto id = item.get("id") ? item.get("id")->stringOr() : std::string{};
                if (id.find(family) != std::string::npos) found.emplace_back(item.get("created_at") ? item.get("created_at")->stringOr() : std::string{}, id);
            }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        if (!found.empty()) chosen.name = found.front().second;
    } else {
        const auto installed = ollama::readModels(transport(connection.host + L"api/tags", connection.headers(), {}));
        chosen.name = connection.model.empty() ? ollama::pick(installed) : connection.model;
        const auto known = std::find_if(installed.begin(), installed.end(), [&](const auto& model) { return ollama::sameModel(model.name, chosen.name); });
        if (known == installed.end()) return chosen; // Not there (yet): asked again next time.
        chosen.tools = known->tools; chosen.thinks = known->thinks;
    }
    if (!chosen.name.empty()) {
        std::lock_guard lock(chosen_mutex);
        chosen_models[cache] = chosen;
    }
    return chosen;
}
}
