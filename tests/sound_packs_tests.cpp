// Custom interface sound sets (src/platform/sound_packs.hpp): which folders count as a set, which file
// plays each cue (.wav, .mp3, .flac in any case), and the README the guide window leaves in the folder.
#include "../src/net/audioloader.hpp"
#include "../src/platform/sound_packs.hpp"
#include "../src/platform/zip_archive.hpp"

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
    // AudioLoader's themes: Steam's names, "mappings" (the first file that exists), "ignore", and no way out of the folder.
    {
        const auto theme = [&](const wchar_t* name, std::string_view pack, std::initializer_list<const wchar_t*> files) {
            for (const auto* file : files) if (!touch(sounds / name / file)) return false;
            std::ofstream(sounds / name / L"pack.json", std::ios::binary) << pack;
            return true;
        };
        if (!theme(L"Deck", R"({"name":"Deck","author":"Somebody","manifest_version":2,"mappings":{"deck_ui_launch_game.wav":["gone.wav","sub/go.wav"],"deck_ui_toast.wav":["../Retro/start.flac"]},"ignore":["deck_ui_show_modal.wav"]})",
                   {L"deck_ui_navigation.wav", L"deck_ui_achievement_toast.wav", L"deck_ui_show_modal.wav", L"deck_ui_side_menu_fly_in.wav", L"deck_ui_hide_modal.wav", L"sub/go.wav"}) ||
            !theme(L"Tunes", R"({"name":"Tunes","music":true})", {L"menu_music.mp3", L"deck_ui_navigation.wav"}) ||
            !theme(L"Silent", R"({"name":"Silent"})", {L"deck_ui_toast.wav"})) return 13;
        const auto deck = sound_packs::find(sounds, L"Deck");
        if (!deck || deck->author != L"Somebody" || deck->file(Cue::focus).filename() != L"deck_ui_navigation.wav" ||
            deck->file(Cue::open).filename() != L"deck_ui_side_menu_fly_in.wav" || deck->file(Cue::back).filename() != L"deck_ui_hide_modal.wav" ||
            deck->file(Cue::start).filename() != L"go.wav" || !deck->file(Cue::notification).empty() ||
            deck->file(Cue::achievement).filename() != L"deck_ui_achievement_toast.wav") return 14;
        if (sound_packs::find(sounds, L"Tunes") || sound_packs::find(sounds, L"Silent")) return 15;
    }
    // The list and the download: only interface sounds, the page after it, and an archive that brings more than sounds.
    {
        const auto page = audioloader::parse(R"({"total":120,"items":[{"id":"aa-1","displayName":"Loud: \"One\"","target":"Audio","version":"v2","specifiedAuthor":"X","download":{"id":"bb-2","downloadCount":1200}},
            {"id":"cc-3","displayName":"Song","target":"Music","download":{"id":"dd-4"}},{"id":"../x","displayName":"Bad","target":"Audio","download":{"id":"ee-5"}}]})", 1);
        if (!page.available || page.themes.size() != 1 || page.next != 2 || page.themes[0].downloads != 1200) return 16;
        const auto& one = page.themes[0];
        if (audioloader::folderName(one) != L"Loud One" || audioloader::archiveUrl(one) != L"https://api.deckthemes.com/blobs/bb-2") return 17;
        if (audioloader::parse("nothing", 1).available || audioloader::load(1, [](const std::wstring&, size_t) { return HttpResponse{503}; }).available) return 18;
        const auto file = base / L"theme.zip";
        zip_archive::Writer writer;
        if (!writer.open(file) || !writer.add("Loud/pack.json", R"({"name":"Loud"})") || !writer.add("Loud/deck_ui_navigation.wav", "RIFF") ||
            !writer.add("Loud/run.exe", "MZ") || !writer.add("other.wav", "RIFF") || !writer.finish()) return 19;
        const auto get = [&](const std::wstring&, size_t) {
            std::ifstream input(file, std::ios::binary);
            HttpResponse reply; reply.status = 200; reply.body.assign(std::istreambuf_iterator<char>(input), {});
            return reply;
        };
        for (int again = 0; again < 2; ++again) // Twice: the second replaces the first.
            if (audioloader::install(one, sounds, get) != audioloader::Error::none) return 20;
        const auto here = sound_packs::find(sounds, L"Loud One");
        if (!here || fs::exists(sounds / L"Loud One" / L"run.exe") || fs::exists(sounds / L"Loud One" / L"other.wav")) return 21;
        for (const auto& item : fs::directory_iterator(sounds)) if (item.path().filename().wstring().starts_with(L".")) return 22; // Nothing left behind.
        if (audioloader::install(one, sounds, [](const std::wstring&, size_t) { return HttpResponse{404}; }) != audioloader::Error::network || !sound_packs::find(sounds, L"Loud One")) return 23;
    }
    std::cout << "Custom sound sets: folders, cue files, formats, README and AudioLoader themes passed\n";
    return 0;
}
