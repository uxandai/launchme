#include "companion_stream.hpp"
#include "json.hpp"
#include "../platform/text_encoding.hpp"

#include <map>

namespace companion {
std::vector<std::string> EventReader::feed(std::string_view bytes) {
    for (const char ch : bytes) if (ch != '\r') buffer_ += ch;
    std::vector<std::string> events;
    for (auto end = buffer_.find("\n\n"); end != std::string::npos; end = buffer_.find("\n\n")) {
        const auto block = buffer_.substr(0, end);
        buffer_.erase(0, end + 2);
        std::string data;
        for (size_t start = 0; start <= block.size();) {
            auto stop = block.find('\n', start);
            if (stop == std::string::npos) stop = block.size();
            std::string_view line(block.data() + start, stop - start);
            if (line.starts_with("data:")) {
                line.remove_prefix(5);
                if (line.starts_with(" ")) line.remove_prefix(1);
                if (!data.empty()) data += '\n';
                data += line;
            }
            start = stop + 1;
        }
        if (!data.empty() && data != "[DONE]") events.push_back(std::move(data));
    }
    return events;
}

std::vector<std::string> EventReader::finish() {
    if (buffer_.empty()) return {};
    buffer_ += "\n\n";
    return feed({});
}

std::wstring streamWords(std::string_view chunk) {
    const auto root = json::parse(chunk);
    const auto* candidates = root ? root->get("candidates") : nullptr;
    if (!candidates || candidates->type != json::Value::Type::array || candidates->elements.empty()) return {};
    const auto* content = candidates->elements.front().get("content");
    const auto* parts = content ? content->get("parts") : nullptr;
    if (!parts || parts->type != json::Value::Type::array) return {};
    std::wstring words;
    for (const auto& part : parts->elements) {
        if (const auto* thought = part.get("thought"); thought && thought->flag) continue;
        if (part.get("functionCall")) continue;
        if (const auto* text = part.get("text"); text && text->type == json::Value::Type::string) words += text_encoding::wideLenient(text->text);
    }
    return words;
}

std::string joinStream(const std::vector<std::string>& chunks) {
    auto parts = json::array();
    std::string finish;
    std::optional<json::Value> usage;
    for (const auto& chunk : chunks) {
        const auto root = json::parse(chunk);
        if (!root || root->type != json::Value::Type::object) continue;
        if (const auto* metadata = root->get("usageMetadata")) usage = *metadata;
        const auto* candidates = root->get("candidates");
        if (!candidates || candidates->type != json::Value::Type::array || candidates->elements.empty()) continue;
        const auto& first = candidates->elements.front();
        if (const auto* reason = first.get("finishReason"); reason && !reason->stringOr().empty()) finish = reason->stringOr();
        const auto* content = first.get("content");
        const auto* list = content ? content->get("parts") : nullptr;
        if (!list || list->type != json::Value::Type::array) continue;
        for (const auto& part : list->elements) {
            if (const auto* thought = part.get("thought"); thought && thought->flag) continue;
            const auto* text = part.get("text");
            // Calls (with their thought signatures) and anything but words stay as they came.
            if (part.get("functionCall") || !text || text->type != json::Value::Type::string) { parts.elements.push_back(part); continue; }
            auto* last = parts.elements.empty() ? nullptr : &parts.elements.back();
            const bool words = last && !last->get("functionCall") && last->get("text") && last->get("text")->type == json::Value::Type::string;
            if (!words) { parts.elements.push_back(part); continue; }
            last->properties["text"].text += text->text;
            if (const auto* signature = part.get("thoughtSignature")) last->properties["thoughtSignature"] = *signature;
        }
    }
    auto content = json::object();
    content.properties["role"] = json::string("model");
    content.properties["parts"] = std::move(parts);
    auto candidate = json::object();
    candidate.properties["content"] = std::move(content);
    if (!finish.empty()) candidate.properties["finishReason"] = json::string(finish);
    auto candidates = json::array();
    candidates.elements.push_back(std::move(candidate));
    auto root = json::object();
    root.properties["candidates"] = std::move(candidates);
    if (usage) root.properties["usageMetadata"] = std::move(*usage);
    return json::serialize(root);
}

namespace wire {
namespace {
std::string typeOf(const json::Value& value) {
    const auto* type = value.get("type");
    return type ? type->stringOr() : std::string{};
}
// One event's words, and whether it tells of an error instead.
std::wstring wordsOf(Dialect dialect, const std::string& event, std::string& error) {
    if (dialect == Dialect::gemini) return streamWords(event);
    const auto root = json::parse(event);
    if (!root || root->type != json::Value::Type::object) return {};
    if (dialect == Dialect::ollama) {
        if (root->get("error")) { error = event; return {}; }
        const auto* message = root->get("message");
        const auto* content = message ? message->get("content") : nullptr;
        return content ? text_encoding::wideLenient(content->stringOr()) : std::wstring{};
    }
    const auto type = typeOf(*root);
    if (type == "error") { error = event; return {}; }
    if (dialect == Dialect::claude) {
        const auto* delta = type == "content_block_delta" ? root->get("delta") : nullptr;
        if (!delta || typeOf(*delta) != "text_delta" || !delta->get("text")) return {};
        return text_encoding::wideLenient(delta->get("text")->stringOr());
    }
    if (type == "response.failed") {
        const auto* response = root->get("response");
        const auto* reason = response ? response->get("error") : nullptr;
        error = reason && reason->type == json::Value::Type::object ? "{\"error\":" + json::serialize(*reason) + "}" : event;
        return {};
    }
    if (type != "response.output_text.delta" || !root->get("delta")) return {};
    return text_encoding::wideLenient(root->get("delta")->stringOr());
}

// Ollama: the message's words and thoughts joined, its calls in order, the last line's counters.
std::string joinLines(const std::vector<std::string>& lines) {
    auto whole = json::object();
    std::string words, thoughts;
    auto calls = json::array();
    for (const auto& line : lines) {
        const auto root = json::parse(line);
        if (!root || root->type != json::Value::Type::object) continue;
        for (const auto& [name, value] : root->properties) if (name != "message") whole.properties[name] = value;
        const auto* message = root->get("message");
        if (!message) continue;
        if (const auto* content = message->get("content")) words += content->stringOr();
        if (const auto* thinking = message->get("thinking")) thoughts += thinking->stringOr();
        if (const auto* list = message->get("tool_calls"); list && list->type == json::Value::Type::array)
            for (const auto& call : list->elements) calls.elements.push_back(call);
    }
    auto message = json::object();
    message.properties["role"] = json::string("assistant");
    message.properties["content"] = json::string(words);
    if (!thoughts.empty()) message.properties["thinking"] = json::string(thoughts);
    if (!calls.elements.empty()) message.properties["tool_calls"] = std::move(calls);
    whole.properties["message"] = std::move(message);
    return json::serialize(whole);
}

// Claude: message_start's message with its blocks filled in by their deltas (a call's input comes
// as pieces of JSON text), then message_delta's stop reason and its usage on top.
std::string joinMessage(const std::vector<std::string>& events) {
    auto message = json::object();
    std::map<int, json::Value> blocks;
    std::map<int, std::string> inputs;
    const auto append = [](json::Value& block, const char* name, const json::Value* piece) {
        if (!piece) return;
        auto& text = block.properties[name];
        if (text.type != json::Value::Type::string) text = json::string("");
        text.text += piece->stringOr();
    };
    for (const auto& event : events) {
        const auto root = json::parse(event);
        if (!root) continue;
        const auto type = typeOf(*root);
        const int index = root->get("index") ? static_cast<int>(root->get("index")->intOr()) : 0;
        if (type == "message_start") {
            if (const auto* start = root->get("message"); start && start->type == json::Value::Type::object) message = *start;
        } else if (type == "content_block_start") {
            if (const auto* block = root->get("content_block")) blocks[index] = *block;
        } else if (type == "content_block_delta") {
            const auto* delta = root->get("delta");
            const auto block = blocks.find(index);
            if (!delta || block == blocks.end()) continue;
            const auto kind = typeOf(*delta);
            if (kind == "text_delta") append(block->second, "text", delta->get("text"));
            else if (kind == "thinking_delta") append(block->second, "thinking", delta->get("thinking"));
            else if (kind == "signature_delta") append(block->second, "signature", delta->get("signature"));
            else if (kind == "input_json_delta" && delta->get("partial_json")) inputs[index] += delta->get("partial_json")->stringOr();
        } else if (type == "message_delta") {
            if (const auto* delta = root->get("delta"); delta && delta->type == json::Value::Type::object)
                for (const auto& [name, value] : delta->properties) message.properties[name] = value;
            if (const auto* usage = root->get("usage"); usage && usage->type == json::Value::Type::object) {
                auto& total = message.properties["usage"];
                if (total.type != json::Value::Type::object) total = json::object();
                for (const auto& [name, value] : usage->properties) total.properties[name] = value;
            }
        }
    }
    auto content = json::array();
    for (auto& [index, block] : blocks) {
        if (const auto input = inputs.find(index); input != inputs.end() && !input->second.empty())
            block.properties["input"] = json::parse(input->second).value_or(json::object());
        // An empty text block is refused when her turn goes back with a call's answer.
        if (typeOf(block) == "text" && (!block.get("text") || block.get("text")->stringOr().empty())) continue;
        content.elements.push_back(std::move(block));
    }
    message.properties["content"] = std::move(content);
    return json::serialize(message);
}

// The Responses API ends with the whole response in its last event; a stream cut before it keeps
// the words that came.
std::string joinResponse(const std::vector<std::string>& events) {
    std::string words;
    for (const auto& event : events) {
        const auto root = json::parse(event);
        if (!root) continue;
        const auto type = typeOf(*root);
        if (type == "response.output_text.delta" && root->get("delta")) words += root->get("delta")->stringOr();
        else if (type == "response.completed" || type == "response.incomplete") {
            if (const auto* response = root->get("response")) return json::serialize(*response);
        } else if (root->get("output")) return event; // Not a stream after all: one whole response.
    }
    return "{\"status\":\"incomplete\",\"output\":[{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":" + json::quote(words) + "}]}]}";
}
} // namespace

std::wstring StreamReader::take(std::vector<std::string> events) {
    std::wstring words;
    for (auto& event : events) {
        words += wordsOf(dialect_, event, error_);
        chunks_.push_back(std::move(event));
    }
    return words;
}

std::wstring StreamReader::feed(std::string_view bytes) {
    if (dialect_ != Dialect::ollama) return take(events_.feed(bytes));
    std::vector<std::string> lines;
    for (const char ch : bytes) {
        if (ch != '\n') { line_ += ch; continue; }
        if (line_.find('{') != std::string::npos) lines.push_back(std::move(line_));
        line_.clear();
    }
    return take(std::move(lines));
}

std::wstring StreamReader::finish() {
    if (dialect_ != Dialect::ollama) return take(events_.finish());
    std::vector<std::string> lines;
    if (line_.find('{') != std::string::npos) lines.push_back(std::move(line_));
    line_.clear();
    return take(std::move(lines));
}

std::string StreamReader::whole() const {
    switch (dialect_) {
    case Dialect::ollama: return joinLines(chunks_);
    case Dialect::claude: return joinMessage(chunks_);
    case Dialect::responses: return joinResponse(chunks_);
    default: return joinStream(chunks_);
    }
}
} // namespace wire
} // namespace companion
