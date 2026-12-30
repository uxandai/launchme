// Właściwości gry → Uruchamianie → "Co ta gra ma inaczej": what is set for this game alone, a row each with "Cofnij"
// (as in the general settings again) and, once undone, "Przywróć". Every setting is read and written here as a text, empty
// for "as in the general settings": the list, the undoing, and copying a game's set onto another one all go through it.
// The panel's own state is what is read, so an option typed or switched a moment ago counts. Options are saved at once,
// typed fields with the panel, as everywhere in it.
#include "launcher.hpp"
#include "save_center_internal.hpp"
#include "../store/game_music.hpp"

#ifndef _WIN32
#include "compat_internal.hpp"
#endif

#include <algorithm>

using custom_game_ui::Item;
using custom_game_ui::Option;
using Change = launcher_state::GameChange;

namespace {
struct Described { Change change; const wchar_t* section; const wchar_t* title; wchar_t icon; bool copied; };
const wchar_t* const game_section = trKey(L"Gra");
const wchar_t* const launch_section = trKey(L"Uruchamianie");
const wchar_t* const picture_section = trKey(L"Obraz i wydajność");
const wchar_t* const advanced_section = trKey(L"Dla zaawansowanych");
const Described described[] = { // In the list's order. `copied`: it means the same for another game.
    {Change::metadata, game_section, trKey(L"Dane gry"), 0xE70F, false},
    {Change::display, game_section, trKey(L"Pokazuj jako"), 0xE7F4, false},
    {Change::music, game_section, trKey(L"Muzyka"), 0xE8D6, false},
    {Change::program, launch_section, trKey(L"Plik wykonywalny"), 0xE8B7, false},
    {Change::arguments, launch_section, trKey(L"Opcje uruchamiania"), 0xE756, true},
    {Change::variables, launch_section, nullptr, 0xE90F, true},
    {Change::tool, launch_section, nullptr, 0xE770, true},
    {Change::compat, launch_section, trKey(L"Ustawienia Proton i Wine"), 0xE713, true},
    {Change::emulator, launch_section, trKey(L"Emulator"), 0xE7F4, true},
    {Change::account, launch_section, trKey(L"Konto Steam"), 0xE77B, false},
    {Change::aurelia, launch_section, trKey(L"Aurelia zamiast Steama"), 0xE753, false},
    {Change::provider, launch_section, trKey(L"Uruchamianie przez plugin"), 0xEA86, false},
    {Change::limit, picture_section, trKey(L"Limit FPS"), 0xEC4A, true},
    {Change::gpu, picture_section, trKey(L"Profil karty graficznej"), 0xE950, true},
    {Change::hdr, picture_section, trKey(L"HDR na czas gry"), 0xE706, true},
    {Change::lossless, picture_section, L"Lossless Scaling", 0xE740, true},
    {Change::dualsense, picture_section, trKey(L"Pełna obsługa DualSense po BT"), 0xE7FC, true},
    {Change::dll, advanced_section, trKey(L"Własne DLL"), 0xEA86, true},
    {Change::before, advanced_section, trKey(L"Skrypt przed grą"), 0xE823, true},
    {Change::started, advanced_section, trKey(L"Skrypt po starcie gry"), 0xE768, true},
    {Change::exited, advanced_section, trKey(L"Skrypt po wyjściu z gry"), 0xE71A, true},
    {Change::log, advanced_section, trKey(L"Zapisuj logi"), 0xE8FD, true},
    {Change::aurelia_log, advanced_section, trKey(L"Zapisuj log Aurelii"), 0xE8FD, true},
};
const Described& describe(Change change) {
    return *std::find_if(std::begin(described), std::end(described), [&](const auto& item) { return item.change == change; });
}
Option::Kind switchOf(Change change) {
    switch (change) {
    case Change::hdr: return Option::Kind::hdr;
    case Change::lossless: return Option::Kind::lossless;
    case Change::dualsense: return Option::Kind::dualsense;
    case Change::log: return Option::Kind::log;
    case Change::aurelia: return Option::Kind::aurelia;
    case Change::provider: return Option::Kind::launch;
    default: return Option::Kind::aurelia_log;
    }
}
int fieldOf(Change change) {
    switch (change) {
    case Change::arguments: return custom_game_ui::arguments_field;
    case Change::dll: return custom_game_ui::dll_field;
    case Change::before: return custom_game_ui::before_field;
    case Change::started: return custom_game_ui::started_field;
    default: return custom_game_ui::exited_field;
    }
}
auto* optionOf(auto& ui, Option::Kind kind) {
    const auto at = std::find_if(ui.options.begin(), ui.options.end(), [&](const auto& option) { return option.kind == kind; });
    return at == ui.options.end() ? decltype(&*at){} : &*at;
}
std::wstring onOff(bool on) { return on ? tr(L"Włączone") : tr(L"Wyłączone"); }
std::wstring limitText(int limit) { return limit > 0 ? std::to_wstring(limit) + L" FPS" : std::wstring(tr(L"Bez limitu")); }
std::wstring trimmed(const std::wstring& text) { return custom_games::trim(text); }
constexpr wchar_t between = L'\x1f'; // Two values in one text.
}

// Its settings of the panel that opened; an earlier panel's undone ones are settled.
void Launcher::changesOpen() {
    changes_.undone.clear();
    changes_.rows.clear();
    changes_.track.reset();
    custom_editor_.changes_offered = custom_editor_.flags;
    custom_editor_.changes_from = changes_.copied_key == custom_editor_.flags_key ? std::wstring{} : changes_.copied_from;
    if (custom_editor_.music_offered)
        changes_.track = game_music::readTrack(game_music::musicFolder(userConfigDirectory()), gameCacheKey(launch_choices_.game));
    changesRefresh();
}

// What the game has of its own, as text; empty: as in the general settings, or not something this game has.
std::wstring Launcher::changeValue(Change change) const {
    const auto& ui = custom_editor_;
    const auto& choices = launch_choices_;
    switch (change) {
    case Change::metadata: return ui.meta_overridden ? L"1" : L"";
    case Change::music: return !changes_.track || !changes_.track->picked ? std::wstring{} : changes_.track->id.empty() ? std::wstring(L"none") : text_encoding::wideLenient(changes_.track->id);
    case Change::display:
        return choices.display_platform > 0 && choices.display_platform < static_cast<int>(choices.display_platforms.size()) ?
            choices.display_platforms[static_cast<size_t>(choices.display_platform)].value : std::wstring{};
    case Change::program:
        return launchProgram(choices.game);
    case Change::emulator: {
        if (choices.emulator <= 0 || choices.emulator >= static_cast<int>(choices.emulators.size())) return {};
        const auto& choice = choices.emulators[static_cast<size_t>(choices.emulator)];
        if (choice.pick) return choices.picked.empty() ? std::wstring{} : between + choices.picked.wstring();
        return text_encoding::wideLenient(choice.id) + between + choice.program.wstring();
    }
    case Change::account:
        return choices.account > 0 && choices.account < static_cast<int>(choices.accounts.size()) ? std::to_wstring(choices.accounts[static_cast<size_t>(choices.account)]) : std::wstring{};
    case Change::limit: {
        const auto* limit = optionOf(ui, Option::Kind::fps_limit);
        return limit && limit->limit >= 0 ? std::to_wstring(limit->limit) : std::wstring{};
    }
    case Change::gpu: {
        if (choices.gpu[0] <= 0 || choices.gpu[0] > static_cast<int>(gpu_choices_.size())) return {};
        const auto name = [&](int at) { return at > 0 && at <= static_cast<int>(gpu_choices_.size()) ? text_encoding::wide(gpu_choices_[static_cast<size_t>(at) - 1]) : std::wstring{}; };
        return name(choices.gpu[0]) + between + name(choices.gpu[1]);
    }
    case Change::aurelia:
        return choices.aurelia_shown && ui.switchOn(Option::Kind::aurelia) != settings_.aurelia_default ? ui.switchOn(Option::Kind::aurelia) ? L"1" : L"0" : L"";
    case Change::dualsense: { const auto* own = optionOf(ui, Option::Kind::dualsense); return own && !own->on ? L"0" : L""; }
    case Change::hdr: case Change::lossless: case Change::log: case Change::aurelia_log: case Change::provider: return ui.switchOn(switchOf(change)) ? L"1" : L"";
    case Change::arguments: // A DRM-free game's found options are not the player's.
        if (ui.target == custom_game_ui::Target::other) return {};
        if (ui.target == custom_game_ui::Target::drm_free) {
            const auto entry = std::find_if(drm_catalog_.games.begin(), drm_catalog_.games.end(), [&](const auto& item) { return item.id == ui.key; });
            if (entry != drm_catalog_.games.end() && !entry->manual_executable && trimmed(ui.fields[custom_game_ui::arguments_field]) == trimmed(entry->arguments)) return {};
        }
        return trimmed(ui.fields[custom_game_ui::arguments_field]);
    case Change::before: case Change::started: case Change::exited: return trimmed(ui.fields[static_cast<size_t>(fieldOf(change))]);
#ifndef _WIN32
    case Change::dll: {
        if (!ui.compat) return {};
        const auto own = trimmed(ui.fields[custom_game_ui::dll_field]);
        return own == compatEditorDefaults()[0] ? std::wstring{} : own.empty() ? std::wstring(1, between) : own;
    }
    case Change::variables: {
        if (!ui.vars_offered || !ui.vars_ready) return {};
        const auto own = trimmed(ui.fields[custom_game_ui::wine_field]), usual = ui.vars_steam ? std::wstring(L"%command%") : trimmed(compatEditorDefaults()[1]);
        const auto full = own.empty() ? std::wstring(L"%command%") : own;
        return full == usual ? std::wstring{} : full;
    }
    case Change::tool: return changesTool();
    case Change::compat: {
        std::wstring ids;
        for (const auto& id : changesCompat()) ids += (ids.empty() ? L"" : L",") + text_encoding::wide(id);
        return ids;
    }
#endif
    default: return {};
    }
}

#ifndef _WIN32
// The Proton or Wine version chosen for this game alone ("": the usual one).
std::wstring Launcher::changesTool() const {
    const auto& ui = custom_editor_;
    if (!ui.vars_offered) return {};
    if (ui.vars_steam) return vars_.loaded ? text_encoding::wide(vars_.tool) : std::wstring{};
    const auto options = compat_detail::store::gameOptions(ui.game_key);
    return options && compat_detail::chosen(options->compat_tool) ? text_encoding::wide(options->compat_tool) : std::wstring{};
}

// What the game overrides on its Proton / Wine page beyond the text, the DLLs, the version and its prefix.
std::vector<std::string> Launcher::changesCompat() const {
    using namespace compat_detail;
    const auto& ui = custom_editor_;
    std::vector<std::string> result;
    if (!ui.compat) return result;
    const auto options = store::gameOptions(ui.game_key);
    if (!options) return result;
    const auto usual = gameDefaults();
    const auto text = compatEditorTexts(*options);
    for (const auto& id : store::gameOverrides(ui.game_key)) {
        const auto* option = catalog::find(id);
        if (!option || id == "compat_tool" || id == "prefix" || option->variable || !catalog::offered(*option)) continue;
        auto without = *options; // In the text already: it is there, not here.
        if (!catalog::setValue(without, id, catalog::value(usual, id)) || compatEditorTexts(without) != text) continue;
        result.push_back(id);
    }
    return result;
}
#endif

// The value as the list says it, `value` as changeValue gives it; empty: what the general settings have.
std::wstring Launcher::changeText(Change change, const std::wstring& value) const {
    const auto& choices = launch_choices_;
    const auto cut = value.find(between);
    switch (change) {
    case Change::metadata: {
        if (value.empty()) return tr(L"Automatyczne");
        const auto* own = metadataOverride(choices.game);
        const auto& set = own ? *own : changes_.metadata;
        std::wstring text;
        const auto add = [&](bool there, const wchar_t* name) { if (there) text += (text.empty() ? L"" : L", ") + std::wstring(tr(name)); };
        add(!set.title.empty(), trKey(L"Tytuł")); add(!set.description.empty(), trKey(L"Opis")); add(!set.developer.empty(), trKey(L"Developer"));
        add(!set.publisher.empty(), trKey(L"Wydawca")); add(!set.release_date.empty(), trKey(L"Premiera")); add(!set.genres.empty(), trKey(L"Gatunek"));
        add(!set.hours.empty(), trKey(L"Czas przejścia")); add(set.playtime.has_value(), trKey(L"Czas gry"));
        return text;
    }
    case Change::display: return !value.empty() ? value : choices.display_platforms.empty() ? std::wstring{} : choices.display_platforms.front().label;
    case Change::music:
        if (value.empty()) return tr(L"Dobrana automatycznie");
        if (value == L"none") return tr(L"Bez muzyki");
        return changes_.track && !changes_.track->title.empty() ? changes_.track->title : std::wstring(tr(L"Wybrana ręcznie"));
    case Change::emulator:
        if (value.empty()) return choices.emulators.empty() ? std::wstring{} : choices.emulators.front().label;
        for (const auto& choice : choices.emulators)
            if (!choice.pick && text_encoding::wideLenient(choice.id) == value.substr(0, cut) && choice.program.wstring() == value.substr(cut + 1)) return choice.label;
        return std::filesystem::path(value.substr(cut + 1)).filename().wstring();
    case Change::account:
        for (const auto& account : rememberedSteamAccounts())
            if (std::to_wstring(account.steam_id) == value) return account.persona.empty() ? text_encoding::wideLenient(account.account_name) : account.persona;
        return value.empty() ? std::wstring(tr(L"Ostatnio użyte")) : value;
    case Change::limit: return limitText(value.empty() ? settings_.fps_limiter ? settings_.fps_limit : 0 : static_cast<int>(std::wcstol(value.c_str(), nullptr, 10)));
    case Change::gpu: {
        if (value.empty()) return tr(L"Bez zmian");
        const auto name = [&](const std::wstring& profile) { return gpu_tool_.kind == gpu_profiles::Kind::afterburner ? std::wstring(tr(L"Profil")) + L" " + profile : profile; };
        const auto after = value.substr(cut + 1);
        return name(value.substr(0, cut)) + (after.empty() ? std::wstring{} : tr(L", po grze: ") + name(after));
    }
    case Change::aurelia: return onOff(value.empty() ? settings_.aurelia_default : value == L"1");
    case Change::dualsense: return onOff(value.empty());
    case Change::hdr: case Change::lossless: case Change::log: case Change::aurelia_log: case Change::provider: return onOff(!value.empty());
#ifndef _WIN32
    case Change::dll: { const auto text = value.empty() ? compatEditorDefaults()[0] : value; return text.empty() || text[0] == between ? std::wstring(tr(L"Brak")) : text; }
    case Change::variables: {
        const auto text = !value.empty() ? value : custom_editor_.vars_steam ? std::wstring{} : compatEditorDefaults()[1];
        return text.empty() || text == L"%command%" ? std::wstring(tr(L"Brak")) : text;
    }
    case Change::tool:
        if (custom_editor_.vars_steam) {
            for (const auto& [id, name] : vars_.tools) if (text_encoding::wide(id) == value) return name;
            return value.empty() ? std::wstring(tr(L"Domyślna Steama")) : value;
        }
        return compatToolName(value.empty() ? compat_detail::store::defaultTool() : text_encoding::utf8(value));
    case Change::compat: {
        if (value.empty()) return tr(L"Brak");
        std::wstring text;
        for (size_t at = 0; at < value.size();) {
            const auto end = std::min(value.find(L',', at), value.size());
            if (const auto* option = compat_detail::catalog::find(text_encoding::utf8(value.substr(at, end - at)))) text += (text.empty() ? L"" : L", ") + std::wstring(compat_detail::catalog::text(option->label));
            at = end + 1;
        }
        return text;
    }
#endif
    default: return value.empty() ? std::wstring(tr(L"Brak")) : value;
    }
}

// Sets it (`value` as changeValue gives it; empty: as in the general settings). `from`: whose Proton / Wine settings
// Change::compat takes. False: this game has no such thing.
bool Launcher::changeSet(Change change, const std::wstring& value, [[maybe_unused]] const LaunchOptions* from) {
    auto& ui = custom_editor_;
    auto& choices = launch_choices_;
    const auto cut = value.find(between);
    const auto saveOptions = [&] { launchChoicesShow(ui); launchChoicesSave(ui.flags_key); return true; };
    switch (change) {
    case Change::metadata:
        if (value.empty()) {
            const auto* own = metadataOverride(choices.game);
            if (!own) return false;
            changes_.metadata = *own;
            ui.meta_confirm_restore = true; // "Cofnij" was the question.
            propsRestoreMetadata();
        } else {
            metadata_overrides_.set(ui.flags_key, changes_.metadata);
            if (!metadata_overrides_.save(userConfigDirectory() / L"metadata_overrides.json")) return false;
            propsMetadataAgain(!changes_.metadata.title.empty());
        }
        return true;
    case Change::music: {
        const auto folder = game_music::musicFolder(userConfigDirectory());
        const auto cache_key = gameCacheKey(choices.game);
        if (value.empty()) {
            changes_.undone_track = changes_.track;
            game_music::forgetTrack(folder, cache_key);
            std::error_code ec;
            std::filesystem::remove(folder / (game_music::sanitizeCacheKey(cache_key) + L".none"), ec);
        } else if (!changes_.undone_track || !game_music::writeTrack(folder, cache_key, *changes_.undone_track)) return false;
        changes_.track = game_music::readTrack(folder, cache_key);
        stopGameMusic(false);
        return true;
    }
    case Change::display: {
        const auto at = std::find_if(choices.display_platforms.begin(), choices.display_platforms.end(), [&](const auto& item) { return !item.divider && item.value == value; });
        if (at == choices.display_platforms.end()) return false;
        choices.display_platform = static_cast<int>(at - choices.display_platforms.begin());
        return saveOptions();
    }
    case Change::program: {
        if (value.empty()) { clearLaunchProgram(); return true; }
        library_state_.launch_programs[ui.flags_key] = value;
        library_state_dirty_ = true;
        saveLibraryPreferences();
        for (auto& opt : ui.options) {
            if (opt.kind == Option::Kind::game_file && opt.editable) {
                opt.label = tr(L"Plik wykonywalny");
                opt.value = value;
                opt.overridden = true;
                opt.more = true;
                break;
            }
        }
        launchChoicesShow(ui);
        return true;
    }
    case Change::emulator: {
        if (choices.emulators.empty()) return false;
        if (value.empty()) { choices.emulator = 0; return saveOptions(); }
        const auto id = value.substr(0, cut);
        const std::filesystem::path program(value.substr(cut + 1));
        for (size_t i = 0; i < choices.emulators.size(); ++i) {
            const auto& choice = choices.emulators[i];
            if (id.empty() ? !choice.pick : choice.pick || text_encoding::wideLenient(choice.id) != id || choice.program != program) continue;
            if (id.empty()) choices.picked = program;
            choices.emulator = static_cast<int>(i);
            return saveOptions();
        }
        return false;
    }
    case Change::account: {
        const auto at = std::find_if(choices.accounts.begin(), choices.accounts.end(), [&](uint64_t id) { return value.empty() ? !id : std::to_wstring(id) == value; });
        if (at == choices.accounts.end()) return false;
        choices.account = static_cast<int>(at - choices.accounts.begin());
        return saveOptions();
    }
    case Change::limit: {
        auto* limit = optionOf(ui, Option::Kind::fps_limit);
        if (!limit) return false;
        limit->limit = value.empty() ? -1 : std::clamp(static_cast<int>(std::wcstol(value.c_str(), nullptr, 10)), 0, custom_game_ui::max_limit);
        ui.ring = custom_game_ui::ringOf(limit->limit);
        if (ui.ring == custom_game_ui::own_ring) limit->own = limit->limit;
        return saveOptions();
    }
    case Change::gpu: {
        if (!gpu_tool_ || !optionOf(ui, Option::Kind::gpu_profile)) return false;
        const auto index = [&](const std::wstring& name) {
            const auto at = std::find_if(gpu_choices_.begin(), gpu_choices_.end(), [&](const auto& choice) { return text_encoding::wide(choice) == name; });
            return name.empty() || at == gpu_choices_.end() ? 0 : static_cast<int>(at - gpu_choices_.begin()) + 1;
        };
        if (value.empty()) choices.gpu = {};
        else if (const int during = index(value.substr(0, cut))) choices.gpu = {during, index(value.substr(cut + 1))};
        else return false;
        return saveOptions();
    }
    case Change::aurelia: case Change::hdr: case Change::lossless: case Change::log: case Change::aurelia_log: case Change::provider: case Change::dualsense: {
        auto* option = optionOf(ui, switchOf(change));
        if (!option) return false;
        option->on = change == Change::aurelia ? value.empty() ? settings_.aurelia_default : value == L"1" : change == Change::dualsense ? value.empty() : !value.empty();
        return saveOptions();
    }
    case Change::arguments:
        if (ui.target == custom_game_ui::Target::other || (!value.empty() && ui.emulated() && changes_.copying)) return false; // An emulator's command is its own.
        [[fallthrough]];
    case Change::before: case Change::started: case Change::exited:
        ui.fields[static_cast<size_t>(fieldOf(change))] = value;
        ui.dirty = true;
        return true;
#ifndef _WIN32
    case Change::dll:
        if (!ui.compat) return false;
        ui.fields[custom_game_ui::dll_field] = value.empty() ? compatEditorDefaults()[0] : value[0] == between ? std::wstring{} : value;
        ui.dirty = true;
        return true;
    case Change::variables: {
        if (!ui.vars_offered || !ui.vars_ready) return false;
        const auto text = !value.empty() ? value : ui.vars_steam ? std::wstring{} : compatEditorDefaults()[1];
        varsWrite(text_encoding::utf8(text));
        return ui.error.empty();
    }
    case Change::tool: {
        if (!ui.vars_offered) return false;
        const auto id = text_encoding::utf8(value);
        if (ui.vars_steam && !vars_.loaded) return false;
        if (changes_.copying && std::none_of(vars_.tools.begin(), vars_.tools.end(), [&](const auto& tool) { return tool.first == id; })) return false;
        if (ui.vars_steam) vars_.tool = id;
        else if (!compatSaveOptions(ui.game_key, [&](LaunchOptions& options) { options.compat_tool = id.empty() ? std::string("default") : id; return true; })) return false;
        varsFill();
        return true;
    }
    case Change::compat: {
        using namespace compat_detail;
        if (!ui.compat) return false;
        if (value.empty()) {
            changes_.compat = store::gameOptions(ui.game_key).value_or(gameDefaults());
            bool gone = true;
            for (const auto& id : changesCompat()) gone = store::resetGameOption(ui.game_key, id) && gone;
            return gone;
        }
        const auto& source = from ? *from : changes_.compat;
        return compatSaveOptions(ui.game_key, [&](LaunchOptions& options) {
            for (size_t at = 0; at < value.size();) {
                const auto end = std::min(value.find(L',', at), value.size());
                const auto id = text_encoding::utf8(value.substr(at, end - at));
                catalog::setValue(options, id, catalog::value(source, id));
                at = end + 1;
            }
            return true;
        });
    }
#endif
    default: return false;
    }
}

// The rows: what differs now, and what was put back since the panel opened.
void Launcher::changesRefresh() {
    auto& ui = custom_editor_;
    if (!ui.changes_offered || changes_.busy) return;
    changes_.rows.clear();
    ui.change_rows.clear();
    ui.changes_count = 0;
    const wchar_t* section = nullptr;
    for (const auto& item : described) {
        const auto value = changeValue(item.change);
        const auto undone = changes_.undone.find(item.change);
        if (!value.empty()) { ++ui.changes_count; if (undone != changes_.undone.end()) changes_.undone.erase(undone); }
        else if (undone == changes_.undone.end()) continue;
        custom_game_ui::ChangeRow row;
        if (section != item.section) { section = item.section; row.heading = tr(section); }
        row.title = item.change == Change::variables ? ui.vars_title : item.change == Change::tool ? ui.vars_tool_title : std::wstring(tr(item.title));
        row.icon = item.icon;
        row.undone = value.empty();
        if (!row.undone) row.value = changeText(item.change, value);
        row.general = changeText(item.change, {});
        changes_.rows.push_back(item.change);
        ui.change_rows.push_back(std::move(row));
    }
    ui.change_row = std::clamp(ui.change_row, 0, std::max(0, static_cast<int>(ui.change_rows.size()) - 1));
    if (ui.focus == Item::change_undo && ui.change_rows.empty()) ui.focus = ui.tabItemOf(ui.tab);
}

// "Cofnij" and, on a row put back, "Przywróć".
void Launcher::changesUndo() {
    auto& ui = custom_editor_;
    if (!ui.changes() || ui.change_row < 0 || ui.change_row >= static_cast<int>(changes_.rows.size())) return;
    const auto change = changes_.rows[static_cast<size_t>(ui.change_row)];
    const auto undone = changes_.undone.find(change);
    const auto value = changeValue(change);
    ui.error.clear();
    changes_.busy = true; // The rows stay as they are until it is all written.
    const bool done = changeSet(change, undone == changes_.undone.end() ? std::wstring{} : undone->second);
    changes_.busy = false;
    if (done) {
        if (undone == changes_.undone.end()) changes_.undone[change] = value; else changes_.undone.erase(undone);
        ui.note = value.empty() ? tr(L"Przywrócono dla tej gry.") : tr(L"Cofnięto. Ta gra ma to teraz jak w ustawieniach ogólnych.");
        audio_.navigate();
    } else {
        if (ui.error.empty()) ui.note = tr(L"Nie udało się tego zmienić.");
        navigationBoundary();
    }
    ui.note_failed = !done;
    changesRefresh();
    customEditorReveal();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The game's set kept for another game's page (until Launchme closes); only what means the same there.
void Launcher::changesCopy() {
    auto& ui = custom_editor_;
    if (!ui.changes() || !ui.changes_count) return;
    changes_.copied.clear();
    for (const auto& item : described)
        if (const auto value = changeValue(item.change); item.copied && !value.empty()) changes_.copied[item.change] = value;
    ui.note_failed = changes_.copied.empty();
    if (changes_.copied.empty()) {
        ui.note = tr(L"Te ustawienia pasują tylko do tej gry.");
        navigationBoundary();
    } else {
#ifndef _WIN32
        if (ui.compat) changes_.copied_compat = compat_detail::store::gameOptions(ui.game_key).value_or(compat_detail::gameDefaults());
#endif
        changes_.copied_key = ui.flags_key;
        changes_.copied_from = ui.title.empty() ? ui.fields[custom_game_ui::name_field] : ui.title;
        ui.changes_from.clear();
        ui.note = tr(L"Skopiowano. Otwórz tę stronę w innej grze i wklej.");
        audio_.context();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::changesPaste() {
    auto& ui = custom_editor_;
    if (!ui.changes() || changes_.copied.empty()) return;
    ui.error.clear();
    changes_.busy = changes_.copying = true;
    size_t put = 0;
    std::wstring failed;
    for (const auto& [change, value] : changes_.copied) {
        if (changeSet(change, value, &changes_.copied_compat)) ++put;
        else failed += (failed.empty() ? L"" : L", ") + (change == Change::variables ? ui.vars_title.empty() ? std::wstring(tr(L"Zmienne")) : ui.vars_title :
                                                         change == Change::tool ? std::wstring(tr(L"Wersja Protona")) : std::wstring(tr(describe(change).title)));
    }
    changes_.busy = changes_.copying = false;
    ui.error.clear();
    ui.note = tr(L"Wklejone ustawienia: ") + std::to_wstring(put) + (failed.empty() ? std::wstring{} : tr(L". Nie pasują do tej gry: ") + failed);
    ui.note_failed = !put;
    if (put) audio_.context(); else navigationBoundary();
    changesRefresh();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// macOS: only DXMT can hold a frame limit. Why this game's cannot work now; empty: it does (and everywhere else).
std::wstring Launcher::launchLimitBlocked([[maybe_unused]] const custom_game_ui::State& ui) const {
#ifdef __APPLE__
    if (!ui.compat) return tr(L"Na Macu działa tylko w grach Windows z silnikiem DXMT.");
    if (ui.fields[custom_game_ui::wine_field].find(L"CX_GRAPHICS_BACKEND=dxmt") == std::wstring::npos)
        return tr(L"Na Macu działa tylko z silnikiem DXMT. Włączysz go w „Wine i zmienne”.");
#endif
    return {};
}
