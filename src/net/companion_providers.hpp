#pragma once
// Towarzyszka's model providers on the wire: one request body, the model's tool calls, the
// answers to them and her reply in words, for each dialect - Gemini (Google's
// API), Claude (Anthropic Messages API), Ollama (/api/chat) and the Responses API (Grok, from xAI). companion::ask() runs the same loop over all of them. Pure:
// building and reading JSON only.
#include "companion.hpp"

namespace companion::wire {
struct Request {
    std::wstring system;
    std::vector<Turn> turns;           // Alternating, starting with the player (alternate()).
    int limit = 400;                   // Output tokens.
    float temperature = 1.0f;
    std::vector<std::string> contents; // Raw messages after the turns: the model's calls, verbatim, and their answers.
    const Tools* tools = nullptr;
    bool tools_off = false;            // The last round: she must answer in words.
    Thinking thinking = Thinking::own; // Gemini: geminiThinking() of the model.
    bool stream = false;               // Answer piece by piece (Gemini: chosen by its address instead).
    bool can_think = false;            // Ollama: a model that would think first unless asked not to.
    bool plain = false;                // Without the fields that hurry it (effort, think): this model refused them.
};
std::string body(const Connection& connection, const Request& request);
std::optional<Calls> calls(Dialect dialect, const HttpResponse& response);
// The messages that answer `calls` (`results[i]` answers `calls.calls[i]`).
std::vector<std::string> answers(Dialect dialect, const Calls& calls, std::vector<json::Value> results);
Reply reply(Dialect dialect, const HttpResponse& response);

// The model to ask when the connection names none exactly: Claude's auto-<family> → the newest
// such model of GET /v1/models; Ollama's empty name → ollama::pick() of the installed ones
// (/api/tags, which also tells whether the model calls tools and thinks). The connection's own model
// otherwise; an empty name when none could be found. Remembered while the launcher runs.
struct Chosen { std::string name; bool tools = true, thinks = false; };
Chosen chooseModel(const Connection& connection, const Post& transport);
void forgetModels(); // After one was fetched or removed: look again.
// Claude 5 and later decide themselves how much to think, and count it against the limit.
bool claudeThinks(std::string_view model);
// Ollama models that cannot answer without thinking.
bool alwaysThinks(std::string_view model);
// The context window an Ollama request needs (its default of 4,096 tokens silently drops the start of a
// longer conversation): the smallest of 4k, 8k, 16k and 32k that holds the text and the answer. It only
// grows for a model, since another size means loading the model again.
int contextFor(std::string_view model, size_t characters, int answer);
// Tool declarations (Gemini's functionDeclarations array) in each dialect's form.
std::string claudeTools(const std::string& declarations);
std::string ollamaTools(const std::string& declarations);
std::string responsesTools(const std::string& declarations);
}
