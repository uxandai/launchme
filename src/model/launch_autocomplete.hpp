#pragma once
// Context-aware autocomplete for Linux / Proton / Wine launch options (Steam-style
// "VAR=value wrapper %command% args" and WINEDLLOVERRIDES) used both by the floating
// popup under physical keyboards (TV & Desktop) and by the on-screen keyboard strip.
// Portable: compiles and tests identically on Windows and Linux.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace launch_autocomplete {
enum class Mode : uint8_t {
    wine_options, // VAR=value wrapper %command% args
    dll_overrides // dll1=n,b;dll2=n
};

struct Context {
    Mode mode = Mode::wine_options;
    uint8_t runner = 0xFF; // launch_variables::runner(name) bitmask
    bool mac = false;
    bool force_empty = false; // Show curated entries even when the token under the caret is empty.
    std::vector<std::string> detected_dlls; // Lowercase DLL base names found in the game's folder.
};

struct Suggestion {
    std::wstring insert;   // Exact replacement for the token under the caret.
    std::wstring label;    // Primary text shown in the popup / OSK pill.
    std::wstring detail;   // Short localized description.
    std::wstring tag;      // Short badge ("CachyOS", "GE", "wykryto", ...).
    bool is_variable = false; // Variable or wrapper before %command% (ensures %command% on apply).
    bool add_space = true;    // Append separator (' ' or ';') after insertion when needed.
    int caret_back = 0;       // Pull caret left N chars after insertion (e.g. inside quotes).
};

struct Applied {
    std::wstring text;
    size_t caret = 0;
};

// Ranked suggestions for the token under `caret` in `text` (at most `limit`).
std::vector<Suggestion> suggest(std::wstring_view text, size_t caret, const Context& ctx, size_t limit = 6);

// Substitute the active token under `caret` with `suggestion`.
Applied apply(std::wstring_view text, size_t caret, const Suggestion& suggestion, Mode mode);
} // namespace launch_autocomplete
