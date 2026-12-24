#pragma once
// Her Ollama server in Launcher (src/app/companion_ollama.cpp, src/net/ollama.hpp): what it answered
// last, the model being downloaded, and whether her model was put out of memory for a game.
#include "../net/ollama.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace launcher_state {
struct CompanionOllamaState {
    companion::ollama::Server server;   // The last look at it.
    std::wstring host;                  // Whose answer that is; another address in Settings: asked again.
    bool looked = false, looking = false;
    companion::ollama::Memory memory;   // This computer's; zeros until read (with the first look).
    // One download at a time: its model, how far it is, and the switch that stops it.
    std::string pulling;
    companion::ollama::Progress progress;
    std::shared_ptr<std::atomic_bool> stop;
    std::wstring problem;               // Why the last download ended early.
    // A game is on (or starting): her model is out of memory until it ends.
    bool resting = false;
    std::string released;               // What was freed for it, to load again.
    // The production transport for downloads, which take as long as they take. Tests set their own.
#ifdef LAUNCHME_UI_TEST
    decltype(companion::Stream::transport) pull;
#else
    decltype(companion::Stream::transport) pull = companion::ollama::postPull;
#endif
    std::function<companion::ollama::Memory()> measure; // Empty: readHardwareProfile (tests set a computer).
};
} // namespace launcher_state
