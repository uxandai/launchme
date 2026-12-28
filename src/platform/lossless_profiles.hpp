#pragma once
// A game's profile in Lossless Scaling's own Settings.xml: how it scales, whether it makes frames, whether it starts by
// itself. The program has no interface for it: it reads the file as it starts and writes it whole as it closes, so a
// change goes in only while it is closed (apply: closed the way its window's X does, never killed, and started again).
// It finds a game's profile by the path of the program in front, where * stands for anything. An unknown value makes it
// drop the whole file, so only values it already has in it, or that belong to the elements found there, are written.
#include "lossless_scaling.hpp"

namespace lossless_scaling {

struct Profile {
    std::string scaling = "Off";  // <ScalingType>: scaling_types, or what a newer version put there.
    std::string frames = "Off";   // <FrameGeneration>: "Off", "LSFG3", or an older generator the player chose there.
    bool adaptive = false;        // <LSFG3Mode1> ADAPTIVE: up to `target` frames a second, else `multiplier` times as many.
    int multiplier = 2, target = 60;
    bool automatic = false;       // <AutoScale>: as soon as the game is in front, without the shortcut.
    int flow = 100;               // <LSFGFlowScale>: the optical flow's resolution, 25 to 100 percent.
    bool light = false;           // <LSFGSize> PERFORMANCE: the smaller model.
    std::string sync = "DEFAULT"; // <SyncMode>: sync_modes.
    int latency = 3;              // <MaxFrameLatency>, 1 to 16.
    bool operator==(const Profile&) const = default;
};
struct ScalingType { const char* value; const wchar_t* name; };
inline constexpr ScalingType scaling_types[] = { // As its window names them; "Off" is said in the player's language.
    {"Off", L""}, {"LS1", L"LS1"}, {"FSR", L"FSR"}, {"NIS", L"NIS"}, {"SGSR", L"SGSR"}, {"BicubicCAS", L"Bicubic CAS"}, {"Anime4K", L"Anime4K"},
    {"XBR", L"xBR"}, {"SharpBilinear", L"Sharp Bilinear"}, {"Integer", L"Integer"}, {"Nearest", L"Nearest Neighbor"}};

inline constexpr const char* sync_modes[] = {"OFF", "DEFAULT", "VSYNC1", "VSYNC2", "VSYNC3", "VSYNC4"}; // In the library's order.

// The game a profile is for: its folder, and its program where it is known.
struct ProfileGame {
    std::wstring name;
    std::filesystem::path folder, program;
    bool usable() const; // A path the file can hold, and not a whole disk.
};
// The game's own profile, else the default one; nullopt: not settings this knows how to read and write.
std::optional<Profile> profileOf(std::string_view settings_xml, const ProfileGame& game);
// The settings with it, all else as it was; a game without a profile of its own gets a copy of the default one.
std::optional<std::string> withProfile(std::string_view settings_xml, const ProfileGame& game, const Profile& profile);
// One value of that profile as the file has it; empty: none.
std::string profileValue(std::string_view settings_xml, const ProfileGame& game, std::string_view name);
// <CloseToTray>: its window's X only hides it.
bool staysOnClose(std::string_view settings_xml);

enum class Applied { done, unreadable, running, not_written, not_started };
// On a worker; it waits for the program to close.
Applied apply(const Backend& backend, const ProfileGame& game, const Profile& profile);

} // namespace lossless_scaling
