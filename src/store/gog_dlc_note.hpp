#pragma once
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"

#include <filesystem>
#include <string>

// What GOG said about a game's DLC the last time it was asked, beside the game's other notes (installed/gog/<id>.path).
// Header-only: the library scan reads it too, and has no installer to link.
namespace gog {
inline std::filesystem::path extrasFile(const std::filesystem::path& config, const std::string& product) {
    return config / L"installed" / L"gog" / (text_encoding::wide(product) + L".extras");
}
// Whether "Game add-ons…" is worth a place in an installed game's menu: it has DLC, or nobody asked yet.
inline bool mayHaveDlc(const std::filesystem::path& config, const std::string& product) {
    return file_io::readText(extrasFile(config, product), 16) != "0";
}
}
