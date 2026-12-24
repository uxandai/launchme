#pragma once
// A model's answer read as it arrives, in every dialect: Gemini's and Claude's server-sent events,
// the Responses API's events (Grok) and Ollama's JSON lines. Her new words come out of feed() at
// once; whole() is the one response the pieces add up to, as the same request without streaming
// would have answered, so everything after it (calls, reply, usage) reads one shape only.
#include "companion.hpp"

namespace companion::wire {
class StreamReader {
public:
    explicit StreamReader(Dialect dialect) : dialect_(dialect) {}
    std::wstring feed(std::string_view bytes); // Her new words in this piece of the body.
    std::wstring finish();                     // …and in what is left when the body ends.
    // Pieces that did not come as a stream (one whole answer, or a JSON array of them): her words.
    std::wstring take(std::vector<std::string> events);
    bool empty() const { return chunks_.empty(); }
    std::string whole() const;
    // An error told inside a stream that had already answered 200 (Claude's "error" event, Ollama's
    // {"error":…} line, a failed Grok response): its JSON, empty when there was none.
    const std::string& error() const { return error_; }
private:
    Dialect dialect_;
    EventReader events_;
    std::string line_;   // Ollama: the JSON line still arriving.
    std::vector<std::string> chunks_;
    std::string error_;
};
}
