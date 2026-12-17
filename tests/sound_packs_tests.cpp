// Custom interface sound sets (src/platform/sound_packs.hpp): which folders count as a set, which file
// plays each cue (.wav, .mp3, .flac in any case), and the README the guide window leaves in the folder.
#include "../src/platform/sound_packs.hpp"

#include <chrono>
#include <fstream>
#include <iostream>

namespace {
bool touch(const std::filesystem::path& file) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file, std::ios::binary);
    output << "RIFF";
    return static_cast<bool>(output);
}
} // namespace

int main() {
    namespace fs = std::filesystem;
    const auto base = fs::temp_directory_path() /
                      (L"launchme-sound-packs-" + std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto sounds = sound_packs::root(base);
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code error; fs::remove_all(path, error); } } cleanup{base};

    // No folder yet: no sets, and find() of anything is nothing.
    if (!sound_packs::list(sounds).empty() || sound_packs::find(sounds, L"Retro")) return 1;

    // A full set in mixed case and formats; .wav wins over .mp3 for the same cue whatever the order.
    for (const auto* name : {L"FOCUS.WAV", L"open.mp3", L"Back.Wav", L"start.flac", L"notification.mp3", L"notification.wav", L"cover.png", L"focus.ogg"})
        if (!touch(sounds / L"Retro" / name)) return 2;
    // Only focus: still a set. Without focus: not a set. Loose files in sounds/: ignored.
    if (!touch(sounds / L"minimal" / L"focus.mp3") || !touch(sounds / L"Broken" / L"open.wav") || !touch(sounds / L"focus.wav")) return 3;

    const auto packs = sound_packs::list(sounds);
    if (packs.size() != 2 || packs[0].name != L"minimal" || packs[1].name != L"Retro") return 4; // By name, case-insensitive.
    const auto& retro = packs[1];
    using sound_packs::Cue;
    if (retro.file(Cue::focus).filename() != L"FOCUS.WAV" || retro.file(Cue::open).filename() != L"open.mp3" ||
        retro.file(Cue::back).filename() != L"Back.Wav" || retro.file(Cue::start).filename() != L"start.flac" ||
        retro.file(Cue::notification).filename() != L"notification.wav" || retro.count() != 5) return 5;
    const auto& minimal = packs[0];
    if (minimal.count() != 1 || !minimal.file(Cue::open).empty() || !minimal.file(Cue::notification).empty()) return 6;

    // find(): by folder name; no paths, no parent folder, no set without focus.
    if (!sound_packs::find(sounds, L"Retro") || sound_packs::find(sounds, L"Broken") || sound_packs::find(sounds, L"..") ||
        sound_packs::find(sounds, L"Retro\\..\\minimal") || sound_packs::find(sounds, L"") || sound_packs::find(sounds, L"Missing")) return 7;

    // prepare(): the folder and one README with the tree; an edited README is kept.
    const auto fresh = sound_packs::root(base / L"other");
    if (!sound_packs::prepare(fresh) || !fs::is_regular_file(fresh / L"README.txt")) return 8;
    {
        std::ifstream input(fresh / L"README.txt", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(input)), {});
        if (text.find("focus.wav") == std::string::npos || text.find("notification.wav") == std::string::npos ||
            text.find("\r\n") == std::string::npos) return 9;
    }
    { std::ofstream edited(fresh / L"README.txt", std::ios::binary); edited << "mine"; }
    if (!sound_packs::prepare(fresh)) return 10;
    {
        std::ifstream input(fresh / L"README.txt", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(input)), {});
        if (text != "mine") return 11;
    }
    if (sound_packs::guide(fresh).find(fresh.wstring()) == std::wstring::npos) return 12;
    std::cout << "Custom sound sets: folders, cue files, formats and README passed\n";
    return 0;
}
