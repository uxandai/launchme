#pragma once
// Custom interface sound sets (Ustawienia → Dźwięk → Dźwięki interfejsu → Zestaw dźwięków): one folder
// per set under <config>/sounds, its cues named as the built-in UI SFX pack names them. Only focus is
// required: without open menus play focus, without back Back is silent, without start the launch plays
// the built-in tone, without notification the built-in notification sound plays.
//
//   sounds/
//     My set/
//       focus.wav          moving between items (required)
//       open.mp3           opening a menu or the drawer
//       back.wav           Back (Esc, B)
//       start.wav          starting a game
//       notification.mp3   notifications
//       achievement.mp3    an achievement earned (Ustawienia → System → Osiągnięcia → Z zestawu dźwięków)
//
// .wav, .mp3 and .flac are read (Media Foundation on Windows, FFmpeg elsewhere), names in any case.
//
// A theme made for AudioLoader (Decky's plugin on the Steam Deck, src/net/audioloader.hpp) is read as it is: a
// folder with pack.json, its sounds named as Steam's own (deck_ui_navigation.wav...) or renamed by "mappings".
#include "../i18n/i18n.hpp"
#include "../net/json.hpp"
#include "atomic_file.hpp"
#include "text_encoding.hpp"

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace sound_packs {

enum class Cue { focus, open, back, start, notification, achievement };
inline constexpr std::array<std::wstring_view, 6> stems{L"focus", L"open", L"back", L"start", L"notification", L"achievement"};
inline constexpr std::array<std::wstring_view, 3> extensions{L".wav", L".mp3", L".flac"}; // First found wins.
inline constexpr size_t max_packs = 64;
inline constexpr std::wstring_view guide_name = L"README.txt";

struct Pack {
    std::wstring name;            // The folder's name, as the settings list it and settings.ini keeps it.
    std::wstring author;          // An AudioLoader theme's; empty for the user's own set.
    std::filesystem::path folder;
    std::array<std::filesystem::path, stems.size()> files; // Empty: that cue is not in the set.
    const std::filesystem::path& file(Cue cue) const { return files[static_cast<size_t>(cue)]; }
    size_t count() const { return static_cast<size_t>(std::count_if(files.begin(), files.end(), [](const auto& f) { return !f.empty(); })); }
};

namespace detail {
inline std::wstring lower(std::wstring_view text) {
    std::wstring out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return out;
}
inline size_t formatOf(const std::filesystem::path& file) {
    return static_cast<size_t>(std::find(extensions.begin(), extensions.end(), lower(file.extension().wstring())) - extensions.begin());
}
} // namespace detail

// Steam's sounds that say the same as each of our cues, the best first.
inline constexpr std::array<std::array<std::string_view, 5>, stems.size()> steam_sounds{{
    {"deck_ui_navigation.wav"},
    {"deck_ui_show_modal.wav", "deck_ui_side_menu_fly_in.wav", "deck_ui_into_game_detail.wav", "deck_ui_default_activation.wav", "deck_ui_misc_10.wav"},
    {"deck_ui_hide_modal.wav", "deck_ui_side_menu_fly_out.wav", "deck_ui_out_of_game_detail.wav"},
    {"deck_ui_launch_game.wav"},
    {"deck_ui_toast.wav"},
    {"deck_ui_achievement_toast.wav"},
}};

// AudioLoader's pack.json: "ignore" names sounds left as they are, "mappings" gives a sound one or more other
// files (AudioLoader picks one at random; the first that exists plays here). Music packs are not interface sounds.
inline std::optional<Pack> readTheme(const std::filesystem::path& folder) {
    std::ifstream input(folder / L"pack.json", std::ios::binary);
    if (!input) return std::nullopt;
    std::string bytes(std::istreambuf_iterator<char>(input), {});
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.erase(0, 3);
    const auto data = json::parse(bytes);
    using Type = json::Value::Type;
    if (!data || data->type != Type::object) return std::nullopt;
    if (const auto* music = data->get("music"); music && music->type == Type::boolean && music->flag) return std::nullopt;
    Pack pack;
    pack.name = folder.filename().wstring();
    pack.folder = folder;
    if (const auto* author = data->get("author"); author && author->type == Type::string) pack.author = text_encoding::wideLenient(author->text);
    const auto* ignored = data->get("ignore");
    const auto* mappings = data->get("mappings");
    const auto file = [&](std::string_view name) -> std::filesystem::path {
        // Inside the pack only: no root, no way up.
        const std::filesystem::path relative(text_encoding::wideLenient(name));
        if (relative.empty() || relative.has_root_path() || name.find('\\') != name.npos) return {};
        for (const auto& part : relative) if (part == L"..") return {};
        std::error_code error;
        const auto whole = folder / relative;
        return detail::formatOf(whole) < extensions.size() && std::filesystem::is_regular_file(whole, error) ? whole : std::filesystem::path{};
    };
    for (size_t cue = 0; cue < steam_sounds.size(); ++cue)
        for (const auto name : steam_sounds[cue]) {
            if (name.empty() || !pack.files[cue].empty()) break;
            if (ignored && ignored->type == Type::array && std::any_of(ignored->elements.begin(), ignored->elements.end(), [&](const auto& item) {
                    return item.type == Type::string && item.text == name; })) continue;
            const auto* mapped = mappings && mappings->type == Type::object ? mappings->get(name) : nullptr;
            if (mapped && mapped->type == Type::array) {
                for (const auto& item : mapped->elements)
                    if (item.type == Type::string && pack.files[cue].empty()) pack.files[cue] = file(item.text);
            } else pack.files[cue] = file(name);
        }
    if (pack.file(Cue::focus).empty()) return std::nullopt;
    return pack;
}

inline std::filesystem::path root(const std::filesystem::path& config) { return config / L"sounds"; }

// The set in `folder` (its cue files by name, any case); nothing without a focus file.
inline std::optional<Pack> read(const std::filesystem::path& folder) {
    Pack pack;
    pack.name = folder.filename().wstring();
    pack.folder = folder;
    std::error_code error;
    if (pack.name.empty() || !std::filesystem::is_directory(folder, error)) return std::nullopt;
    if (auto theme = readTheme(folder)) return theme;
    for (std::filesystem::directory_iterator item(folder, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && item != end; item.increment(error)) {
        if (!item->is_regular_file(error)) continue;
        const auto stem = detail::lower(item->path().stem().wstring());
        const auto extension = detail::lower(item->path().extension().wstring());
        const auto kind = std::find(stems.begin(), stems.end(), stem);
        const auto format = std::find(extensions.begin(), extensions.end(), extension);
        if (kind == stems.end() || format == extensions.end()) continue;
        auto& slot = pack.files[static_cast<size_t>(kind - stems.begin())];
        // Two files for one cue: .wav before .mp3 before .flac, whatever order the folder lists them in.
        if (!slot.empty()) {
            const auto held = std::find(extensions.begin(), extensions.end(), detail::lower(slot.extension().wstring()));
            if (held <= format) continue;
        }
        slot = item->path();
    }
    if (pack.file(Cue::focus).empty()) return std::nullopt;
    return pack;
}

// Every set under `sounds`, by name (case-insensitive).
inline std::vector<Pack> list(const std::filesystem::path& sounds) {
    std::vector<Pack> packs;
    std::error_code error;
    if (!std::filesystem::is_directory(sounds, error)) return packs;
    for (std::filesystem::directory_iterator item(sounds, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && item != end && packs.size() < max_packs; item.increment(error))
        if (item->is_directory(error) && !item->path().filename().wstring().starts_with(L".")) // A download being unpacked.
            if (auto pack = read(item->path())) packs.push_back(std::move(*pack));
    std::sort(packs.begin(), packs.end(), [](const Pack& a, const Pack& b) { return detail::lower(a.name) < detail::lower(b.name); });
    return packs;
}

inline std::optional<Pack> find(const std::filesystem::path& sounds, const std::wstring& name) {
    if (name.empty() || name.find_first_of(L"\\/:") != std::wstring::npos || name == L"." || name == L"..") return std::nullopt;
    return read(sounds / name);
}

// The folder tree the guide window and README.txt show (file names stay English: they are what is read).
inline std::wstring tree() {
    return std::wstring(L"sounds\\\n") +
           L"    " + tr(L"Mój zestaw") + L"\\\n" +
           L"        focus.wav  —  " + tr(L"przejście między elementami (wymagany)") + L"\n" +
           L"        open.wav  —  " + tr(L"otwarcie menu i szuflady") + L"\n" +
           L"        back.wav  —  " + tr(L"Wstecz (Esc, B)") + L"\n" +
           L"        start.wav  —  " + tr(L"uruchomienie gry") + L"\n" +
           L"        notification.wav  —  " + tr(L"powiadomienia") + L"\n" +
           L"        achievement.wav  —  " + tr(L"zdobyte osiągnięcie");
}

inline std::wstring guide(const std::filesystem::path& sounds) {
    return std::wstring(tr(L"Każdy zestaw to osobny folder w:")) + L"\n" + sounds.wstring() + L"\n\n" + tree() + L"\n\n" +
           tr(L"Pliki .wav lub .mp3 (także .flac), nazwy jak wyżej, wielkość liter bez znaczenia. Wymagany jest tylko focus, reszta jest opcjonalna: bez open menu zagra focus, bez notification — wbudowany dźwięk powiadomień. Najlepiej brzmią krótkie pliki (do 1–2 s).") + L"\n\n" +
           tr(L"Nazwa folderu to nazwa zestawu na liście „Zestaw dźwięków”. Lista odświeża się przy każdym wejściu na stronę Dźwięki interfejsu.");
}

// Creates the folder and, once, its README.txt (the same text as the guide window).
inline bool prepare(const std::filesystem::path& sounds) {
    std::error_code error;
    std::filesystem::create_directories(sounds, error);
    if (!std::filesystem::is_directory(sounds, error)) return false;
    const auto readme = sounds / std::wstring(guide_name);
    if (std::filesystem::exists(readme, error)) return true;
    auto text = text_encoding::utf8Lenient(guide(sounds));
    std::string crlf; // Notepad-friendly on Windows; harmless elsewhere.
    for (const char ch : text) { if (ch == '\n') crlf += '\r'; crlf += ch; }
    return atomic_file::write(readme, "\xEF\xBB\xBF" + crlf);
}

} // namespace sound_packs
