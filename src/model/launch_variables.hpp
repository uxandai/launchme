#pragma once
// Właściwości gry → Uruchamianie → "Proton i zmienne" (macOS: "Wine i zmienne"): the launch variables players
// use most, a card each, over the one text Steam's launch options are ("VAR=value wrapper %command% arguments").
// A switch or a list writes its word there and leaves every other word as it was typed. Which ones: counted in
// ProtonDB's published reports and checked against the READMEs of Proton, GE-Proton and Proton-CachyOS; the
// rest stay in the full Proton / Wine settings (launch_options_catalog.hpp). Portable: both lists build everywhere.
#include "launch_options.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace launch_variables {
enum class Section : uint8_t { picture, speed, trouble, diagnostics, dll };
const wchar_t* title(Section section); // Polish key.

// Which Proton knows a variable.
inline constexpr uint8_t valve = 1, ge = 2, cachy = 4, every = 0xFF;
// The build by its id or name ("launchme:GE-Proton11-11", "Proton-CachyOS 11.0", "proton_9"); `every` when unknown.
uint8_t runner(std::string_view name);

// One of a list's values: the variable it sets (none: the runner decides).
struct Pick {
    const wchar_t* label;
    const char* variable = nullptr;
    const char* value = nullptr;
};
struct Card {
    const char* id;
    Section section;
    wchar_t icon;
    const wchar_t* title;  // Polish key, or a name.
    const wchar_t* detail; // Polish key.
    const char* name;      // The variable, or a wrapper before %command%.
    const char* value = "1"; // nullptr: a wrapper.
    uint8_t known = every;
    std::span<const Pick> picks{}; // Not empty: a list, `name` only shown.
    bool steam_only = false;       // Means something only where Steam starts the game.
};
std::span<const Card> protonCards();
std::span<const Card> macCards();

// The text's variables and wrappers. Without %command% the leading VAR=value words are variables, the rest arguments.
std::optional<std::string> value(std::string_view text, std::string_view name);
bool wrapped(std::string_view text, std::string_view wrapper);
// `value`: nullopt removes the variable. %command% appears when something stands before it and goes with the last of it.
std::string with(std::string_view text, std::string_view name, const std::optional<std::string>& value);
std::string withWrapper(std::string_view text, std::string_view wrapper, bool on);

struct Shown {
    bool on = false;
    int pick = 0;        // A list: which value (-1: one of the user's own).
    std::string custom;  // A value of the user's own ("310.2").
};
Shown shown(const Card& card, std::string_view text);
std::string toggled(const Card& card, std::string_view text, bool on, const std::string& custom = {});
std::string picked(const Card& card, std::string_view text, int pick);

// Quick WINEDLLOVERRIDES toggle inside Steam-style launch options text ("WINEDLLOVERRIDES=\"...\" %command%").
bool dllOn(std::string_view text, std::string_view dlls, std::string_view mode);
std::string toggleDll(std::string_view text, std::string_view dlls, std::string_view mode, bool on);

// The settings that have a field of their own in LaunchOptions, as the variables they stand for, and back: the
// page and the full Proton / Wine settings show the same thing. A value of the user's own stays a variable.
std::vector<LaunchOptions::Variable> fieldVariables(const LaunchOptions& options);
void clearFields(LaunchOptions& options); // Exactly those fieldVariables() reads.
void foldFields(LaunchOptions& options);  // Moves what `environment` holds of them into the fields.
} // namespace launch_variables
