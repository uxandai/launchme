#pragma once
// An Ollama server next to the launcher: what it has installed, what sits in memory and how much of
// it, freeing that memory before a game, loading the model back, and fetching a new one with its
// progress. Requests go through companion::Post / companion::Stream, so tests answer them.
// API: /api/tags, /api/ps, /api/generate (keep_alive 0 unloads), /api/pull (JSON lines).
#include "companion.hpp"

namespace companion::ollama {
struct Model {
    std::string name;
    uint64_t bytes = 0;            // On disk.
    // From the server's "capabilities"; an older server does not list them: guessed from the name.
    bool chat = true, tools = true, thinks = false;
    bool cloud = false;            // Runs on ollama.com, not here.
};
struct Loaded {
    std::string name;
    uint64_t bytes = 0, vram = 0;  // Whole size in memory, and the part of it on the graphics card.
};
struct Server {
    bool answered = false;         // Something at the address speaks Ollama's API.
    std::vector<Model> installed;
    std::vector<Loaded> loaded;
    const Model* find(std::string_view name) const; // "qwen3" is "qwen3:latest" too.
    const Loaded* inMemory(std::string_view name) const;
};
bool sameModel(std::string_view a, std::string_view b);
std::vector<Model> readModels(const HttpResponse& tags);
std::vector<Loaded> readLoaded(const HttpResponse& ps);
Server look(const Connection& connection, const Post& transport);
// This very computer (its memory is what a game needs), not another machine or the cloud.
bool here(const std::wstring& host);
// This computer or one in the home network, with no key to it: a player's own, usually small, model.
bool home(const Connection& connection);
// Out of memory now / into memory now. A model in the middle of an answer finishes it first.
bool release(const Connection& connection, std::string_view model, const Post& transport);
bool load(const Connection& connection, std::string_view model, const Post& transport);

// Models worth offering for the assistant, small to large. `vram_mb`: memory its answers need to stay
// on the graphics card (weights, context and some room); `gb` is the download.
struct Offer {
    const char* name;
    const wchar_t* label;
    float gb;
    uint32_t vram_mb;
    const wchar_t* note;           // A key for tr().
};
const std::vector<Offer>& offers();
enum class Fit { good, tight, heavy }; // On the card; partly in ordinary memory (slower); more than this PC should take.
struct Memory { uint32_t ram_mb = 0, vram_mb = 0; bool shared = false; }; // shared: one memory for both (Apple silicon).
Fit fit(const Offer& offer, const Memory& memory);
// The largest that fits well; the smallest of all when none does.
const Offer& recommended(const Memory& memory);
// The installed model to answer when the player named none: an offered one first (the largest
// installed that fits), else the first that can chat.
std::string pick(const std::vector<Model>& installed, const Memory& memory = {});

// The progress of /api/pull, told line by line.
struct Progress { uint64_t done = 0, total = 0; bool finished = false; std::string error; };
class PullReader {
public:
    const Progress& feed(std::string_view bytes);
    const Progress& finish();
private:
    void line(const std::string& text);
    std::string buffer_;
    std::vector<std::pair<std::string, std::pair<uint64_t, uint64_t>>> layers_; // Digest → done, total.
    Progress progress_;
};
std::string pullBody(std::string_view model);
// The production transport for /api/pull: gigabytes over an ordinary connection, so no time limit worth the name.
HttpResponse postPull(const std::wstring& url, const std::wstring& headers, const std::string& body, const Stream::Piece& piece);
}
