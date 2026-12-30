// Opcje uruchamiania → Uruchamianie, the options under the fields (custom_game_ui::Option): an emulated
// game's emulator (game_emulator.cpp), a Steam game's remembered account and Aurelia instead of the
// Steam client (with "…": Zarządzaj · Aurelia), and the switches (logs, HDR; launch_flags.cpp). Like the
// fields they wait for Zapisz (launchChoicesSave); the line under the panel's title says what starts the
// game. A choice, and a mod's method, opens a list (custom_game_ui::Dropdown).
#include "launcher.hpp"
#include "../library/game_log.hpp"
#include "../library/openbnet.hpp"
#include "../platform/display_mode.hpp"
#include "../platform/file_io.hpp"
#include "../platform/program_files.hpp"
#include "../platform/unicode_text.hpp"
#include <shellapi.h>
#include "../library/custom_games.hpp"
#include "../library/emulation_platforms.hpp"
#include "../library/emulators.hpp"
#include "../store/aurelia.hpp"

#include <algorithm>

using custom_game_ui::Item;
using custom_game_ui::Option;
using Kind = custom_game_ui::Option::Kind;

namespace {
std::wstring fileName(const std::filesystem::path& program) { return program.filename().wstring(); }
// A remembered account by its name on Steam (0: the one signed in).
std::wstring accountName(const std::vector<steam_accounts::Account>& remembered, uint64_t id) {
    for (const auto& account : remembered)
        if (id && account.steam_id == id) return account.persona.empty() ? text_encoding::wideLenient(account.account_name) : account.persona;
    return tr(L"domyślne");
}
}

// The options of the game the panel opens for, from what is saved now.
void Launcher::customEditorFlags(custom_game_ui::State& ui, const Game& game) {
    const auto key = gameKey(game);
    ui.flags_key = key;
    ui.flags = !key.empty();
    ui.options.clear();
    ui.option = 0;
    if (const auto* scripts = launchScripts(key)) { // Its scripts' tab.
        ui.fields[custom_game_ui::before_field] = scripts->before;
        ui.fields[custom_game_ui::started_field] = scripts->started;
        ui.fields[custom_game_ui::exited_field] = scripts->exited;
    }
    if (!ui.flags) return;
    auto& choices = launch_choices_;
    choices = {};
    choices.game = game;
    ui.sets_offered = launchSetsOffered(game);
    ui.sets_text = launchSetsText(key);
    if (displayPlatformEligible(game)) {
        // First option on the Launch tab: "Pokazuj jako" — original source first, then the most
        // common PC/console targets (recomps, decomps, ports), a divider, and every other system.
        std::wstring origin = originalPlatformName(game);
        if (game.source == GameSource::steam && game.kind == GameKind::nonsteam &&
            !game.platform.empty() && game.platform != L"PC")
            origin += L" · " + game.platform;
        choices.display_platforms.push_back({L"", std::move(origin), false});
        constexpr std::array<std::wstring_view, 24> popular{
            L"PC", L"Switch", L"Switch 2", L"Wii U", L"Wii", L"GameCube", L"N64", L"SNES", L"NES",
            L"3DS", L"DS", L"Game Boy Advance", L"PS5", L"PS4", L"PS3", L"PS2", L"PS1", L"PSP",
            L"PS Vita", L"Xbox Series", L"Xbox One", L"Xbox 360", L"Xbox", L"Dreamcast"
        };
        for (const auto name : popular)
            choices.display_platforms.push_back({std::wstring(name), std::wstring(name), false});
        choices.display_platforms.push_back({L"", L"", true}); // Spacer before the rest.
        for (const auto& platform : emulation_platforms) {
            if (platform.name == L"Wii / GameCube") continue;
            if (std::find(popular.begin(), popular.end(), platform.name) != popular.end()) continue;
            choices.display_platforms.push_back({std::wstring(platform.name), std::wstring(platform.name), false});
        }
        choices.display_platform = 0;
        if (const auto saved = library_state_.display_platform.find(key); saved != library_state_.display_platform.end()) {
            for (size_t i = 1; i < choices.display_platforms.size(); ++i) {
                if (!choices.display_platforms[i].divider && choices.display_platforms[i].value == saved->second) {
                    choices.display_platform = static_cast<int>(i);
                    break;
                }
            }
            if (choices.display_platform == 0 && !saved->second.empty()) {
                choices.display_platforms.push_back({saved->second, saved->second, false});
                choices.display_platform = static_cast<int>(choices.display_platforms.size()) - 1;
            }
        }
        ui.options.push_back({Kind::display_platform, tr(L"Pokazuj jako")});
    }
    if (gameEmulatorEditable(game)) { // A typed emulator command (a game added by hand) wins over the choice.
        choices.emulators = gameEmulatorChoices(game);
        choices.emulator = gameEmulatorIndex(game, choices.emulators);
        ui.options.push_back({Kind::emulator, tr(L"Emulator")});
    }
    // A ROM shortcut can name the emulator as its executable. Only use the game content here.
    if (game.installed || (game.openbnet_managed && game.installation.active())) {
        const bool emulated = !game.rom.empty();
        auto folder = game.install_directory;
        auto file = emulated ? game.rom : game.executable;
        if (emulated && file.is_absolute() && file_io::isFolder(file)) {
            folder = file;
            file.clear();
        }
        if (game.source == GameSource::battlenet && !file.is_absolute()) file = openbnet::installedProgram(game);
        const bool switcher = game.source == GameSource::battlenet && !openbnet::runtimeForSwitcher(file).empty();
        // A manually added PC game's working directory can be unrelated to its files.
        if (file.is_absolute() && (!folder.is_absolute() || (ui.target == custom_game_ui::Target::custom && !emulated)))
            folder = file.parent_path();
        if (folder.is_absolute()) ui.options.push_back({Kind::folder, tr(L"Folder gry"), folder.wstring()});
        // User-added and DRM-free games already have an editable file field.
        if (!emulated && ui.target != custom_game_ui::Target::custom && ui.target != custom_game_ui::Target::drm_free) {
            const auto custom_exe = launchProgram(game);
            const bool overridden = !custom_exe.empty();
            const std::wstring shown = overridden ? custom_exe : file.is_absolute() ? file.wstring() : std::wstring{};
            Option exe{Kind::game_file, switcher && !overridden ? tr(L"Plik startowy") : tr(L"Plik wykonywalny"), shown};
            exe.editable = true;
            exe.overridden = overridden;
            exe.more = !shown.empty();
            ui.options.push_back(std::move(exe));
        } else if (file.is_absolute() && (!ui.shows(custom_game_ui::file_field) || file.wstring() != ui.fields[custom_game_ui::file_field])) {
            ui.options.push_back({emulated ? Kind::rom_file : Kind::game_file,
                                  emulated ? tr(L"Plik ROM lub obraz płyty") : switcher ? tr(L"Plik startowy") : tr(L"Plik wykonywalny"), file.wstring()});
        }
    }
    if (game.source == GameSource::epic && (game.epic_managed || !game.installed)) {
        const auto owners = epic_state_.owners.find(game.source_id);
        if (owners != epic_state_.owners.end()) {
            auto& ids = choices.epic_accounts;
            ids.emplace_back(); // Automatic.
            ids.insert(ids.end(), owners->second.begin(), owners->second.end());
            const auto saved = settings_.epic_launch_accounts.find(game.source_id);
            const auto at = saved == settings_.epic_launch_accounts.end() ? ids.end() : std::find(ids.begin(), ids.end(), saved->second);
            choices.epic_account = at == ids.end() ? 0 : static_cast<int>(at - ids.begin());
            ui.options.push_back({Kind::epic_account, tr(L"Konto Epic")});
        }
    }
    choices.accounts = steamAccountChoices(game);
    if (!choices.accounts.empty()) {
        const auto found = settings_.steam_launch_accounts.find(std::to_string(game.app_id));
        const auto at = found == settings_.steam_launch_accounts.end() ? choices.accounts.end() :
                        std::find(choices.accounts.begin(), choices.accounts.end(), found->second);
        choices.account = at == choices.accounts.end() ? 0 : static_cast<int>(at - choices.accounts.begin());
        ui.options.push_back({Kind::steam_account, tr(L"Konto Steam")});
    }
    // Aurelia or the Steam client: only when signed into Aurelia and where both can (a borrowed
    // game or local-only Steam manifest keeps the client; without a Steam client every game goes through Aurelia).
    choices.aurelia_shown = aurelia_active_ && aurelia_authenticated_ && aurelia::validGame(game) && !game.steam_client_only &&
                            !(game.family_shared && !aurelia_library_source_) &&
                            !(aurelia_library_source_ && !aurelia_steam_client_);
    choices.aurelia = aureliaManaged(game);
    if (choices.aurelia_shown) ui.options.push_back({Kind::aurelia, tr(L"Zarządzaj przez Aurelię"), {}, choices.aurelia, true});
    // A plugin launch provider offered for the game: a switch choosing it as the launch route.
    choices.launch_provider.clear(); choices.launch_on = false;
    if (game.app_id && game.installed) {
        const auto providers = plugins_.contributions("launch", &game);
        if (!providers.empty()) {
            const auto chosen = selectedLaunchProvider(game);
            const auto& provider = chosen ? *chosen : providers.front();
            choices.launch_provider = provider.plugin;
            choices.launch_on = chosen.has_value();
            auto label = provider.item.title.localized();
            if (label.empty()) label = tr(L"Uruchom przez plugin");
            ui.options.push_back({Kind::launch, label, {}, choices.launch_on});
        }
    }
    // SDK 6 game companion plugins (e.g. Screen Translator): per-game switch in Game Properties → Uruchamianie.
    for (const auto& companion : plugins_.contributions("game_companion", &game)) {
        Option opt{Kind::plugin_companion, companion.item.title.localized(), {}, pluginCompanionEnabled(key, companion.plugin)};
        if (opt.label.empty()) opt.label = tr(L"Dodatek w grze");
        opt.plugin_id = companion.plugin;
        ui.options.push_back(std::move(opt));
    }
    const unsigned bits = launchFlags(game);
    // Per-game FPS limit right in Launch properties (instead of digging into Limit klatek).
    {
        Option limit{Kind::fps_limit, tr(L"Limit FPS")};
        if (const auto own = settings_.fps_game_limits.find(key); own != settings_.fps_game_limits.end()) limit.limit = own->second;
        ui.ring = custom_game_ui::ringOf(limit.limit);
        if (ui.ring == custom_game_ui::own_ring) limit.own = limit.limit;
        limit.blocked = launchLimitBlocked(ui);
        limit.value = tr(L"Własny limit tej gry zamiast globalnego.");
        if (settings_.fps_limiter && settings_.fps_limit) limit.value = std::wstring(tr(L"Limit globalny")) + L": " + std::to_wstring(settings_.fps_limit) + L" FPS";
        ui.options.push_back(std::move(limit));
    }
    ui.options.push_back({Kind::log, tr(L"Zapisuj logi"), {}, (bits & launch_flag::log) != 0});
    // Aurelia's own output (-vv) of its launches and saves' syncs, where Aurelia can run the game.
    if (aurelia_active_ && aurelia_authenticated_ && aurelia::validGame(game) && !game.steam_client_only && (choices.aurelia_shown || choices.aurelia))
        ui.options.push_back({Kind::aurelia_log, tr(L"Zapisuj log Aurelii"), {}, (bits & launch_flag::aurelia_log) != 0});
#ifdef _WIN32
    ui.options.push_back({Kind::hdr, tr(L"HDR na czas gry"), {}, (bits & launch_flag::hdr) != 0});
#endif
    // With DualSense over Bluetooth on: per game, on unless this game turned it off (dualsense_bt.cpp).
    if (dualSenseBridgeOffered())
        ui.options.push_back({Kind::dualsense, tr(L"Pełna obsługa DualSense po BT"), {}, (bits & launch_flag::dualsense_off) == 0});
    losslessOption(ui);
    launchChoicesGpu(ui);
    launchChoicesShow(ui);
    varsOpen(ui, game);
}

// The graphics card's profile for the time of the game, under the FPS limit. Afterburner does not say which one was
// on, so there the person also picks the one that follows the game; LACT does, and it comes back by itself.
void Launcher::launchChoicesGpu(custom_game_ui::State& ui) {
    gpuProfilesFind();
    auto& choices = launch_choices_;
    if (!gpu_tool_ || !ui.flags || choices.game.kind == GameKind::catalog ||
        std::any_of(ui.options.begin(), ui.options.end(), [](const auto& option) { return option.kind == Kind::gpu_profile; })) return;
    const auto found = library_state_.gpu_profiles.find(ui.flags_key);
    const auto saved = found == library_state_.gpu_profiles.end() ? LibraryState::GpuProfile{} : found->second;
    const auto index = [&](const std::string& name) {
        const auto at = std::find(gpu_choices_.begin(), gpu_choices_.end(), name);
        return at == gpu_choices_.end() ? 0 : static_cast<int>(at - gpu_choices_.begin()) + 1;
    };
    choices.gpu = {index(saved.during), index(saved.after)};
    std::vector<custom_game_ui::Option> rows{{Kind::gpu_profile, std::wstring(tr(L"Profil karty graficznej")) + L" · " + gpu_profiles::toolName(gpu_tool_.kind)}};
    if (gpu_tool_.kind == gpu_profiles::Kind::afterburner) rows.push_back({Kind::gpu_profile_after, tr(L"Profil po wyjściu z gry")});
    const auto limit = std::find_if(ui.options.begin(), ui.options.end(), [](const auto& option) { return option.kind == Kind::fps_limit || option.kind == Kind::log; });
    const auto place = limit != ui.options.end() && limit->kind == Kind::fps_limit ? limit + 1 : limit;
    if (ui.option >= static_cast<int>(place - ui.options.begin()) && ui.option > 0) ui.option += static_cast<int>(rows.size()); // The focus stays on its row.
    ui.options.insert(place, std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    launchChoicesShow(ui);
}

// The choices' values and the line under the title, as chosen so far.
void Launcher::launchChoicesShow(custom_game_ui::State& ui) const {
    const auto& choices = launch_choices_;
    const auto& game = choices.game;
    std::wstring emulator; // The one that starts it.
    if (!choices.emulators.empty() && choices.emulator >= 0 && choices.emulator < static_cast<int>(choices.emulators.size())) {
        const auto& choice = choices.emulators[static_cast<size_t>(choices.emulator)];
        emulator = choice.pick ? (choices.picked.empty() ? std::wstring{} : fileName(choices.picked)) : choice.label;
        if (choices.emulator == 0) { // "Automatycznie · Cemu": the system's.
            const auto dot = emulator.find(L" · ");
            emulator = dot == std::wstring::npos ? std::wstring{} : emulator.substr(dot + 3);
        }
    }
    for (auto& option : ui.options) {
        // Zapisuj logi, Zapisuj log Aurelii: while on, "…" opens their folder.
        if (option.kind == Kind::log || option.kind == Kind::aurelia_log) option.more = option.on && !gameKey(game).empty();
        if (option.kind == Kind::display_platform && choices.display_platform >= 0 &&
            choices.display_platform < static_cast<int>(choices.display_platforms.size())) {
            option.value = choices.display_platforms[static_cast<size_t>(choices.display_platform)].label;
        } else if (option.kind == Kind::emulator && choices.emulator >= 0 && choices.emulator < static_cast<int>(choices.emulators.size())) {
            const auto& choice = choices.emulators[static_cast<size_t>(choices.emulator)];
            option.value = choice.pick && !choices.picked.empty() ? fileName(choices.picked) : choice.label;
        } else if (option.kind == Kind::epic_account && choices.epic_account >= 0 && choices.epic_account < static_cast<int>(choices.epic_accounts.size())) {
            const auto& id = choices.epic_accounts[choices.epic_account];
            option.value = id.empty() ? std::wstring(tr(L"Automatycznie")) : epic_state_.accountLabel(id);
        } else if (option.kind == Kind::steam_account && choices.account >= 0 && choices.account < static_cast<int>(choices.accounts.size())) {
            option.value = accountName(rememberedSteamAccounts(), choices.accounts[static_cast<size_t>(choices.account)]);
        } else if (option.kind == Kind::gpu_profile || option.kind == Kind::gpu_profile_after)
            option.value = gpuProfileLabel(choices.gpu[option.kind == Kind::gpu_profile_after]);
    }
    losslessShow(ui);
    const bool aurelia = choices.aurelia_shown ? ui.switchOn(Kind::aurelia) : choices.aurelia;
    std::wstring line;
    if (!launchProgram(game).empty()) line = tr(L"Uruchamia wskazany plik wykonywalny.");
    else if (game.source == GameSource::steam && game.kind == GameKind::steam)
#ifdef _WIN32
        line = aurelia ? tr(L"Uruchamia Aurelia. Czas gry i osiągnięcia liczą się tylko przy włączonym Steamie; opcje niżej działają tylko przez Steam.") :
#else
        line = aurelia ? tr(L"Uruchamia Aurelia, bez Steam: bez czasu gry i osiągnięć; opcje niżej działają tylko przez Steam.") :
#endif
                         tr(L"Uruchamia Steam. Opcje niżej dostaje gra.");
    else if (!game.rom.empty()) {
        if (ui.target == custom_game_ui::Target::custom && !custom_games::trim(ui.fields[custom_game_ui::arguments_field]).empty())
            line = tr(L"Uruchamia polecenie emulatora wpisane niżej.");
        else if (!emulator.empty()) line = std::wstring(tr(L"Uruchamia emulator: ")) + emulator + L".";
        else if (!choices.emulators.empty() && choices.emulators[static_cast<size_t>(std::max(0, choices.emulator))].pick)
            line = tr(L"Uruchomi go program wskazany w „Emulator”.");
        else line = tr(L"Uruchamia emulator systemu (Ustawienia → Emulacja).");
    } else if (game.source == GameSource::custom) line = tr(L"Uruchamia plik gry wskazany niżej.");
    else if (game.source == GameSource::drmfree) line = tr(L"Uruchamia plik gry wskazany niżej (DRM-free).");
    else if (game.source == GameSource::steam && game.kind == GameKind::nonsteam) line = tr(L"Uruchamia skrót Steam (bez opcji uruchamiania).");
    else if (game.source == GameSource::battlenet && (game.openbnet_managed ||
             unicode_text::equalIgnoreCase(fileName(game.play_action->target), L"launchme-openbnet.exe") ||
             fileName(game.play_action->target) == L"launchme-openbnet" || fileName(game.play_action->target) == L"openbattlenet")) line = tr(L"Uruchamia OpenBNet.");
    else if (game.installed && game.executable.is_absolute() && game.play_action->target == game.executable.wstring())
        line = tr(L"Uruchamia plik gry wskazany niżej.");
    else if (game.installed && game.source == GameSource::xbox && game.xbox_own_install)
        line = tr(L"Uruchamia Launchme.");
    else line = std::wstring(tr(L"Uruchamia klient ")) + sourceName(game.source) + tr(L" (bez opcji uruchamiania).");
    ui.managed = std::move(line);
}

void Launcher::customEditorOption(int index) {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.optionOn(index)) return;
    if (ui.focus == custom_game_ui::Item::option && ui.option == index) return;
    ui.option = index;
    if (index == ui.limitRow()) ui.ring = custom_game_ui::ringOf(ui.options[static_cast<size_t>(index)].limit);
    ui.focus = custom_game_ui::Item::option;
    ui.selected = ui.confirm_remove = false;
    customEditorReveal();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Left/Right on an option: a choice steps back or on (never into the picker), a switch flips.
void Launcher::customEditorOptionStep(int step) {
    auto& ui = custom_editor_;
    if (!ui.optionOn(ui.option)) return;
    auto& option = ui.options[static_cast<size_t>(ui.option)];
    if (option.location()) return;
    if (option.kind == Kind::lossless_get) { navigationBoundary(); return; }
    const auto kind = option.kind;
    auto& choices = launch_choices_;
    const auto walk = [&](int& index, int count) {
        if (count < 2) { navigationBoundary(); return false; }
        index = ((index + step) % count + count) % count;
        return true;
    };
    if (option.kind == Kind::display_platform) {
        const int count = static_cast<int>(choices.display_platforms.size());
        if (count < 2) { navigationBoundary(); return; }
        int next = choices.display_platform;
        for (int tries = 0; tries < count; ++tries) {
            next = ((next + step) % count + count) % count;
            if (!choices.display_platforms[static_cast<size_t>(next)].divider) break;
        }
        if (next == choices.display_platform) { navigationBoundary(); return; }
        choices.display_platform = next;
    } else if (option.kind == Kind::emulator) { if (!walk(choices.emulator, static_cast<int>(choices.emulators.size()))) return; }
    else if (option.kind == Kind::epic_account) { if (!walk(choices.epic_account, static_cast<int>(choices.epic_accounts.size()))) return; }
    else if (option.kind == Kind::steam_account) { if (!walk(choices.account, static_cast<int>(choices.accounts.size()))) return; }
    else if (option.kind == Kind::fps_limit) { customEditorLimitChoose(std::clamp(ui.ring + step, 0, custom_game_ui::own_ring)); return; }
    else if (option.kind == Kind::gpu_profile || option.kind == Kind::gpu_profile_after) {
        if (!walk(choices.gpu[option.kind == Kind::gpu_profile_after], static_cast<int>(gpu_choices_.size()) + 1)) return;
    }
    else if (option.kind == Kind::lossless_frames || option.kind == Kind::lossless_scaling) {
        int chosen = 0;
        const int count = static_cast<int>(losslessChoices(option.kind, chosen).size());
        if (!walk(chosen, count)) return;
        losslessChoose(option.kind, chosen);
    }
    else { option.on = !option.on; losslessTouched(kind); }
    launchChoicesShow(ui);
    if (ui.flags && !ui.flags_key.empty()) {
        launchChoicesSave(ui.flags_key);
        ui.note = tr(L"Zapisano");
        ui.note_failed = false;
    }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A or a click: a switch flips, a choice opens its list.
void Launcher::customEditorOptionAccept() {
    auto& ui = custom_editor_;
    if (!ui.optionOn(ui.option)) return;
    const auto& option = ui.options[static_cast<size_t>(ui.option)];
    if (option.location() && option.editable) {
        pickLaunchProgram();
        return;
    }
    if (option.location()) {
        std::filesystem::path folder(option.value);
        if (option.kind != Kind::folder) folder = folder.parent_path();
        // Never hand a file (including a directory replaced with an executable) to ShellExecute.
        if (!folder.is_absolute() || !file_io::isFolder(folder) ||
            execute_(hwnd_, GameAction{folder.wstring(), {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), folder.wstring(), 0, {NoticeTarget::Action::temporary});
    } else if (option.kind == Kind::lossless_get) {
        const auto app = std::to_wstring(lossless_scaling::steam_app);
        if (execute_(hwnd_, GameAction{L"steam://store/" + app, {}, {}, ActionKind::open_client}) <= 32)
            execute_(hwnd_, GameAction{L"https://store.steampowered.com/app/" + app + L"/", {}, {}, ActionKind::open_client});
    } else if (option.kind == Kind::fps_limit) customEditorLimitChoose(ui.ring);
    else if (option.choice()) customEditorDropdown(Item::option, ui.option);
    else customEditorOptionStep(1);
}

// A circle of the frame limit: saved at once; the last one asks for the value first.
void Launcher::customEditorLimitChoose(int ring) {
    auto& ui = custom_editor_;
    const int row = ui.limitRow();
    if (!ui.open || row < 0) return;
    ui.option = row;
    ui.focus = Item::option;
    ui.ring = std::clamp(ring, 0, custom_game_ui::own_ring);
    auto& option = ui.options[static_cast<size_t>(row)];
    if (!option.blocked.empty()) {
        ui.note = option.blocked;
        ui.note_failed = true;
        navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (ui.ring == custom_game_ui::own_ring) {
        const auto display = display_mode::query(hwnd_);
        ui.limit_hz = display && display->hz ? display->hz : refresh_hz_;
        // Just under the display's rate, where variable refresh works: 59 on 60 Hz, 143 on 144 Hz.
        ui.limit_value = option.own ? option.own : ui.limit_hz > custom_game_ui::min_limit ? ui.limit_hz - 1 : 59;
        ui.limit_typing = false;
        ui.limit_open = true;
        audio_.context();
    } else {
        option.limit = ui.ring ? custom_game_ui::limit_presets[static_cast<size_t>(ui.ring - 1)] : -1;
        customEditorLimitSaved();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorLimitSaved() {
    auto& ui = custom_editor_;
    if (!ui.flags_key.empty()) {
        launchChoicesSave(ui.flags_key);
        ui.note = tr(L"Zapisano");
        ui.note_failed = false;
    }
    audio_.navigate();
}

void Launcher::customEditorLimitStep(int by) {
    auto& ui = custom_editor_;
    if (!ui.limit_open) return;
    const int next = std::clamp(ui.limit_value + by, custom_game_ui::min_limit, custom_game_ui::max_limit);
    ui.limit_typing = false;
    if (next == ui.limit_value) { navigationBoundary(); return; }
    ui.limit_value = next;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The value goes into its circle (set), or everything stays as it was.
void Launcher::customEditorLimitClose(bool set) {
    auto& ui = custom_editor_;
    if (!ui.limit_open) return;
    ui.limit_open = ui.limit_typing = false;
    if (const int row = ui.limitRow(); set && row >= 0) {
        auto& option = ui.options[static_cast<size_t>(row)];
        const int value = std::clamp(ui.limit_value, custom_game_ui::min_limit, custom_game_ui::max_limit);
        option.limit = value;
        ui.ring = custom_game_ui::ringOf(value); // 60 typed is the circle "60".
        if (ui.ring == custom_game_ui::own_ring) option.own = value;
        customEditorLimitSaved();
    } else audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Its keys: left and right by one, up and down by ten, or the digits.
void Launcher::customEditorLimitKey(WPARAM key, bool repeated) {
    auto& ui = custom_editor_;
    const int digit = key >= '0' && key <= '9' ? static_cast<int>(key - '0') : key >= VK_NUMPAD0 && key <= VK_NUMPAD9 ? static_cast<int>(key - VK_NUMPAD0) : -1;
    if (digit >= 0) {
        const int next = ui.limit_typing ? ui.limit_value * 10 + digit : digit;
        if (next > custom_game_ui::max_limit || (!next && !ui.limit_typing)) { navigationBoundary(); return; }
        ui.limit_value = next;
        ui.limit_typing = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    switch (key) {
    case VK_LEFT: customEditorLimitStep(-1); break;
    case VK_RIGHT: customEditorLimitStep(1); break;
    case VK_UP: customEditorLimitStep(10); break;
    case VK_DOWN: customEditorLimitStep(-10); break;
    case VK_BACK:
        ui.limit_value /= 10;
        ui.limit_typing = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case VK_RETURN: if (!repeated) customEditorLimitClose(true); break;
    case VK_ESCAPE: customEditorLimitClose(false); break;
    default: break;
    }
}

void Launcher::customEditorDropdown(Item owner, int index) {
    auto& ui = custom_editor_;
    if (!ui.open) return;
    custom_game_ui::Dropdown list;
    list.owner = owner;
    list.index = index;
    if (owner == Item::mod_method) {
        if (!ui.mods() || mods_.busy || ui.mod_row < 0 || ui.mod_row >= ui.modCount()) return;
        list.index = ui.mod_row;
        list.items = modsPanelMethodLabels(&list.chosen);
    } else if (owner == Item::var_tool || owner == Item::var_card) varsDropdown(list);
    else {
        if (!ui.optionOn(index)) return;
        const auto& choices = launch_choices_;
        const auto kind = ui.options[static_cast<size_t>(index)].kind;
        if (kind == Kind::display_platform) {
            for (const auto& choice : choices.display_platforms) {
                list.items.push_back(choice.label);
                list.dividers.push_back(choice.divider ? 1 : 0);
            }
            list.chosen = choices.display_platform;
        } else if (kind == Kind::emulator) {
            for (const auto& choice : choices.emulators)
                list.items.push_back(choice.pick && !choices.picked.empty() ? choice.label + L"  ·  " + fileName(choices.picked) : choice.label);
            list.chosen = choices.emulator;
        } else if (kind == Kind::epic_account) {
            for (const auto& id : choices.epic_accounts)
                list.items.push_back(id.empty() ? std::wstring(tr(L"Automatycznie")) : epic_state_.accountLabel(id));
            list.chosen = choices.epic_account;
        } else if (kind == Kind::steam_account) {
            for (const auto id : choices.accounts) list.items.push_back(accountName(rememberedSteamAccounts(), id));
            list.chosen = choices.account;
        } else if (kind == Kind::gpu_profile || kind == Kind::gpu_profile_after) {
            for (int i = 0; i <= static_cast<int>(gpu_choices_.size()); ++i) list.items.push_back(gpuProfileLabel(i));
            list.chosen = choices.gpu[kind == Kind::gpu_profile_after];
        } else if (kind == Kind::lossless_frames || kind == Kind::lossless_scaling) list.items = losslessChoices(kind, list.chosen);
        else return;
    }
    if (list.items.empty()) return;
    list.chosen = std::clamp(list.chosen, 0, static_cast<int>(list.items.size()) - 1);
    list.focus = list.chosen;
    constexpr int desktop_visible = 10;
    const int max_scroll = std::max(0, static_cast<int>(list.items.size()) - desktop_visible);
    list.scroll = std::clamp(list.chosen - desktop_visible / 2, 0, max_scroll);
    list.open = true;
    ui.dropdown = std::move(list);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorDropdownMove(int step) {
    auto& list = custom_editor_.dropdown;
    if (!list.open) return;
    const int count = static_cast<int>(list.items.size());
    int next = list.focus + step;
    while (next >= 0 && next < count && list.isDivider(next)) next += step > 0 ? 1 : -1;
    if (next < 0 || next >= count) { navigationBoundary(); return; }
    list.focus = next;
    constexpr int desktop_visible = 10;
    const int max_scroll = std::max(0, count - desktop_visible);
    if (list.focus < list.scroll) list.scroll = list.focus;
    else if (list.focus >= list.scroll + desktop_visible) list.scroll = std::min(max_scroll, list.focus - desktop_visible + 1);
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorDropdownWheel(int step) {
    auto& list = custom_editor_.dropdown;
    if (!list.open || !step) return;
    if (!desktop_mode_) {
        customEditorDropdownMove(step);
        return;
    }
    constexpr int desktop_visible = 10;
    const int count = static_cast<int>(list.items.size());
    const int max_scroll = std::max(0, count - desktop_visible);
    if (max_scroll <= 0) { customEditorDropdownMove(step); return; }
    const int next_scroll = std::clamp(list.scroll + step * 2, 0, max_scroll);
    if (next_scroll == list.scroll) return;
    list.scroll = next_scroll;
    if (list.focus < list.scroll || list.focus >= list.scroll + desktop_visible) {
        int f = std::clamp(list.focus, list.scroll, list.scroll + desktop_visible - 1);
        while (f < count && list.isDivider(f)) ++f;
        if (f < count) list.focus = f;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorDropdownClose() {
    if (!custom_editor_.dropdown.open) return;
    custom_editor_.dropdown = {};
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A value picked: an emulator ("Inny program…" opens the picker), an account, a mod's method (then on to
// its install).
void Launcher::customEditorDropdownChoose(int item) {
    auto& ui = custom_editor_;
    if (!ui.dropdown.open) return;
    const auto list = ui.dropdown;
    ui.dropdown = {};
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (item < 0 || item >= static_cast<int>(list.items.size()) || list.isDivider(item)) return;
    audio_.navigate();
    if (list.owner == Item::mod_method) {
        modsPanelChooseMethod(item);
        customEditorFocus(Item::mod_action);
        return;
    }
    if (list.owner == Item::var_tool || list.owner == Item::var_card) { varsChoose(list.owner, list.index, item); return; }
    if (!ui.optionOn(list.index)) return;
    auto& choices = launch_choices_;
    const auto kind = ui.options[static_cast<size_t>(list.index)].kind;
    if (kind == Kind::display_platform && item < static_cast<int>(choices.display_platforms.size()) &&
        !choices.display_platforms[static_cast<size_t>(item)].divider) {
        choices.display_platform = item;
    } else if (kind == Kind::epic_account) choices.epic_account = item;
    else if (kind == Kind::steam_account) choices.account = item;
    else if (kind == Kind::gpu_profile || kind == Kind::gpu_profile_after) choices.gpu[kind == Kind::gpu_profile_after] = item;
    else if (kind == Kind::lossless_frames || kind == Kind::lossless_scaling) losslessChoose(kind, item);
    else if (kind == Kind::emulator && item < static_cast<int>(choices.emulators.size())) {
        choices.emulator = item;
        if (choices.emulators[static_cast<size_t>(item)].pick) {
            pickGameEmulator(choices.game, choices.picked, [this](const std::filesystem::path& picked) {
                if (!custom_editor_.open || picked.empty() || !picked.is_absolute()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
                launch_choices_.picked = picked;
                launchChoicesShow(custom_editor_);
                if (custom_editor_.flags && !custom_editor_.flags_key.empty()) {
                    launchChoicesSave(custom_editor_.flags_key);
                    custom_editor_.note = tr(L"Zapisano");
                    custom_editor_.note_failed = false;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
            });
        }
    }
    launchChoicesShow(ui);
    if (ui.flags && !ui.flags_key.empty()) {
        launchChoicesSave(ui.flags_key);
        ui.note = tr(L"Zapisano");
        ui.note_failed = false;
    }
}

void Launcher::customEditorOptionMore() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.optionOn(ui.option)) return;
    const auto& opt = ui.options[static_cast<size_t>(ui.option)];
    const auto kind = opt.kind;
    if (opt.location() && opt.editable && !opt.value.empty()) {
        std::filesystem::path folder = std::filesystem::path(opt.value).parent_path();
        if (!folder.is_absolute() || !file_io::isFolder(folder) ||
            execute_(hwnd_, GameAction{folder.wstring(), {}, {}, ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), folder.wstring(), 0, {NoticeTarget::Action::temporary});
        return;
    }
    const auto game = launch_choices_.game;
    if (kind == Kind::log || kind == Kind::aurelia_log) { // The logs' folder (made when there are none yet).
        const auto key = gameKey(game);
        if (key.empty()) return;
        const auto folder = game_log::folder(userConfigDirectory(), game.name, key, kind == Kind::aurelia_log ? L"aurelia" : L"");
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        const bool shown = !error && (reveal_download_ ? reveal_download_(folder) :
                           reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32);
        if (!shown) showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), folder.wstring(), 0, {NoticeTarget::Action::temporary});
        return;
    }
    if (kind != Kind::aurelia || !launch_choices_.aurelia_shown) return;
    ui.dropdown = {};
    openAurelia(&game);
}

// Zarządzaj · Aurelia closed over the panel: a change made there shows on the switch (Zapisz keeps it).
void Launcher::launchChoicesAureliaClosed() {
    auto& ui = custom_editor_;
    auto& choices = launch_choices_;
    if (!ui.open || !ui.flags || !choices.aurelia_shown) return;
    const bool now = aureliaManaged(choices.game);
    if (now == choices.aurelia) return;
    choices.aurelia = now;
    for (auto& option : ui.options) if (option.kind == Kind::aurelia) option.on = now;
    launchChoicesShow(ui);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

unsigned Launcher::customEditorFlagBits() const {
    const auto& ui = custom_editor_;
    // Not offered now (Aurelia off): the Aurelia log switch stays as it was.
    const bool offered = std::any_of(ui.options.begin(), ui.options.end(), [](const auto& o) { return o.kind == Kind::aurelia_log; });
    const unsigned aurelia_log = offered ? (ui.switchOn(Kind::aurelia_log) ? launch_flag::aurelia_log : 0u) :
                                           launchFlags(launch_choices_.game) & launch_flag::aurelia_log;
    const unsigned nfc_suspend = ui.nfc_offered ? (ui.nfc_suspend ? launch_flag::nfc_suspend : 0u) :
                                                  launchFlags(launch_choices_.game) & launch_flag::nfc_suspend;
    // Not offered now (the bridge off): this game's choice is kept for when it is on again.
    const bool dualsense_offered = std::any_of(ui.options.begin(), ui.options.end(), [](const auto& o) { return o.kind == Kind::dualsense; });
    const unsigned dualsense_off = dualsense_offered ? (ui.switchOn(Kind::dualsense) ? 0u : launch_flag::dualsense_off) :
                                                       launchFlags(launch_choices_.game) & launch_flag::dualsense_off;
    return (ui.switchOn(Kind::log) ? launch_flag::log : 0u) | (ui.switchOn(Kind::hdr) ? launch_flag::hdr : 0u) | aurelia_log | nfc_suspend |
           dualsense_off | (std::any_of(ui.options.begin(), ui.options.end(), [](const auto& o) { return o.kind == Kind::lossless; }) ?
                            (ui.switchOn(Kind::lossless) ? launch_flag::lossless : 0u) : launchFlags(launch_choices_.game) & launch_flag::lossless);
}

// Zapisz: the switches, the scripts and the choices that changed.
void Launcher::launchChoicesSave(const std::string& key) {
    const auto& ui = custom_editor_;
    if (!ui.flags || key.empty()) return;
    setLaunchFlags(key, customEditorFlagBits());
    setLaunchScripts(key, customEditorScripts());
    const auto choices = launch_choices_;
    const auto& game = choices.game;
    if (gameKey(game) != key) return; // A new game added by hand: no choices yet.
    bool settings_changed = false;
    if (choices.display_platform >= 0 && choices.display_platform < static_cast<int>(choices.display_platforms.size()) &&
        !choices.display_platforms[static_cast<size_t>(choices.display_platform)].divider) {
        const auto& wanted = choices.display_platforms[static_cast<size_t>(choices.display_platform)].value;
        const auto found = library_state_.display_platform.find(key);
        const std::wstring current = found == library_state_.display_platform.end() ? std::wstring{} : found->second;
        if (wanted != current) {
            if (wanted.empty()) library_state_.display_platform.erase(key);
            else library_state_.display_platform[key] = wanted;
            library_state_dirty_ = true;
            saveLibraryPreferences();
            launch_choices_.game.display_platform = wanted;
            applyDisplayPlatformChange(key);
        }
    }
    if (choices.emulator >= 0 && choices.emulator < static_cast<int>(choices.emulators.size())) {
        const auto& choice = choices.emulators[static_cast<size_t>(choices.emulator)];
        if (choice.pick) {
            if (!choices.picked.empty()) setGameEmulator(game, LibraryState::GameEmulator{{}, choices.picked.wstring()});
        } else if (choices.emulator != gameEmulatorIndex(game, gameEmulatorChoices(game))) {
            if (choices.emulator == 0) setGameEmulator(game, std::nullopt);
            else setGameEmulator(game, LibraryState::GameEmulator{choice.id, choice.program.wstring()});
        }
    }
    if (gpu_tool_) {
        const auto name = [&](int choice) { return choice > 0 && choice <= static_cast<int>(gpu_choices_.size()) ? gpu_choices_[static_cast<size_t>(choice) - 1] : std::string{}; };
        const LibraryState::GpuProfile wanted{name(choices.gpu[0]), choices.gpu[0] ? name(choices.gpu[1]) : std::string{}};
        const auto found = library_state_.gpu_profiles.find(key);
        const auto current = found == library_state_.gpu_profiles.end() ? LibraryState::GpuProfile{} : found->second;
        if (wanted.during != current.during || wanted.after != current.after) {
            if (wanted.during.empty()) library_state_.gpu_profiles.erase(key);
            else library_state_.gpu_profiles[key] = wanted;
            if (cooling_.initialized && cooling_.key == key) {
                cooling_.remember = !wanted.during.empty() || library_state_.game_power.contains(key);
                if (cooling_.draft.gpu == cooling_.applied.gpu) cooling_.draft.gpu = wanted;
                cooling_.applied.gpu = wanted;
            }
            library_state_dirty_ = true;
            saveLibraryPreferences();
        }
    }
    if (choices.epic_account >= 0 && choices.epic_account < static_cast<int>(choices.epic_accounts.size())) {
        const auto& wanted = choices.epic_accounts[choices.epic_account];
        auto& prefs = settings_.epic_launch_accounts;
        const auto found = prefs.find(game.source_id);
        if (wanted != (found == prefs.end() ? std::string{} : found->second)) {
            if (wanted.empty()) prefs.erase(game.source_id); else prefs[game.source_id] = wanted;
            settings_changed = true;
        }
    }
    if (choices.account >= 0 && choices.account < static_cast<int>(choices.accounts.size())) {
        const auto id = std::to_string(game.app_id);
        const uint64_t wanted = choices.accounts[static_cast<size_t>(choices.account)];
        const auto found = settings_.steam_launch_accounts.find(id);
        const uint64_t current = found == settings_.steam_launch_accounts.end() ? 0 : found->second;
        if (wanted != current) {
            if (wanted) settings_.steam_launch_accounts[id] = wanted; else settings_.steam_launch_accounts.erase(id);
            settings_changed = true;
        }
    }
    if (choices.aurelia_shown) {
        const bool wanted = ui.switchOn(Kind::aurelia);
        if (wanted != aureliaManaged(game)) {
            const auto id = std::to_string(game.app_id);
            // As Zarządzaj · Aurelia's own switch: the exceptions to the default.
            if (settings_.aurelia_default) { if (wanted) settings_.aurelia_steam.erase(id); else settings_.aurelia_steam.insert(id); }
            else { if (wanted) settings_.aurelia_standalone.insert(id); else settings_.aurelia_standalone.erase(id); }
            settings_changed = true;
            if (wanted) aureliaManagedNow(game); // Its cloud saves synced at once (aurelia.cpp).
        }
    }
    if (!choices.launch_provider.empty()) {
        const bool wanted = ui.switchOn(Kind::launch);
        const auto id = std::to_string(game.app_id);
        const auto found = settings_.plugin_launch.find(id);
        const bool current = found != settings_.plugin_launch.end();
        if (wanted != current) {
            if (wanted) settings_.plugin_launch[id] = choices.launch_provider; else settings_.plugin_launch.erase(id);
            settings_changed = true;
        } else if (wanted && found->second != choices.launch_provider) {
            found->second = choices.launch_provider; settings_changed = true;
        }
    }
    if (const auto option = std::find_if(custom_editor_.options.begin(), custom_editor_.options.end(), [](const auto& o) { return o.kind == Kind::fps_limit; });
        option != custom_editor_.options.end()) {
        const int wanted = option->limit;
        const auto found = settings_.fps_game_limits.find(key);
        const bool had = found != settings_.fps_game_limits.end();
        if (wanted < 0) {
            if (had) { settings_.fps_game_limits.erase(found); settings_changed = true; }
        } else if (!had || found->second != wanted) {
            settings_.fps_game_limits[key] = wanted;
            if (wanted > 0) limiterForOneGame();
            settings_changed = true;
        }
    }
    for (const auto& opt : custom_editor_.options) {
        if (opt.kind == Kind::plugin_companion && !opt.plugin_id.empty()) {
            const bool cur = pluginCompanionEnabled(key, opt.plugin_id);
            if (opt.on != cur) {
                setPluginCompanionEnabled(key, opt.plugin_id, opt.on);
                settings_changed = true;
            }
        }
    }
    if (settings_changed) { settings_dirty_ = true; saveSettings(); }
    if (custom_editor_.open) changesRefresh();
}

std::wstring Launcher::launchProgram(const Game& game) const {
    const auto key = gameKey(game);
    if (key.empty()) return {};
    const auto found = library_state_.launch_programs.find(key);
    return found == library_state_.launch_programs.end() ? std::wstring{} : found->second;
}

void Launcher::pickLaunchProgram() {
    auto& ui = custom_editor_;
    if (!ui.open || ui.flags_key.empty()) return;
    const auto key = ui.flags_key;
    std::filesystem::path initial;
    for (const auto& opt : ui.options) {
        if (opt.kind == Kind::game_file && !opt.value.empty()) { initial = opt.value; break; }
    }
    if (initial.empty()) {
        for (const auto& opt : ui.options) {
            if (opt.kind == Kind::folder && !opt.value.empty()) { initial = opt.value; break; }
        }
    }
    const auto apply = [this, key](const std::filesystem::path& picked) {
        auto& ui = custom_editor_;
        if (!ui.open || ui.flags_key != key || picked.empty()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
        library_state_.launch_programs[key] = picked.wstring();
        library_state_dirty_ = true;
        saveLibraryPreferences();
        for (auto& opt : ui.options) {
            if (opt.kind == Kind::game_file && opt.editable) {
                opt.label = tr(L"Plik wykonywalny");
                opt.value = picked.wstring();
                opt.overridden = true;
                opt.more = true;
                break;
            }
        }
        launchChoicesShow(ui);
        changesRefresh();
        ui.error.clear();
        ui.note = tr(L"Zapisano");
        ui.note_failed = false;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    if (pick_path_) {
        const auto picked = pick_path_(hwnd_, false, initial.is_absolute() ? (file_io::isFolder(initial) ? initial : initial.parent_path()) : std::filesystem::path{});
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        apply(picked);
        return;
    }
    file_browser::Request request;
    request.mode = file_browser::Mode::file;
    request.title = tr(L"Wybierz plik wykonywalny gry");
    request.extensions = program_files::extensions();
    request.programs = true;
    request.all_files_option = true;
    request.filter_label = tr(L"Programy i skróty");
    request.initial = initial;
    const auto native_dir = initial.is_absolute() ? (file_io::isFolder(initial) ? initial : initial.parent_path()) : std::filesystem::path{};
    request.native = [this, native_dir, extensions = request.extensions, label = request.filter_label] {
        return pickPath(hwnd_, false, tr(L"Wybierz plik wykonywalny gry"), extensions, label, true, native_dir);
    };
    openFileBrowser(std::move(request), apply);
}

void Launcher::clearLaunchProgram() {
    auto& ui = custom_editor_;
    if (!ui.open || ui.flags_key.empty()) return;
    const auto key = ui.flags_key;
    library_state_.launch_programs.erase(key);
    library_state_dirty_ = true;
    saveLibraryPreferences();
    const auto& game = launch_choices_.game;
    auto file = game.executable;
    if (game.source == GameSource::battlenet && !file.is_absolute()) file = openbnet::installedProgram(game);
    const bool switcher = game.source == GameSource::battlenet && !openbnet::runtimeForSwitcher(file).empty();
    if (!file.is_absolute()) {
        if (const auto scanned = mods_.scanned.find(key); scanned != mods_.scanned.end() && !scanned->second.emulator && scanned->second.target.exe.is_absolute())
            file = scanned->second.target.exe;
    }
    for (auto& opt : ui.options) {
        if (opt.kind == Kind::game_file && opt.editable) {
            opt.label = switcher ? tr(L"Plik startowy") : tr(L"Plik wykonywalny");
            opt.value = file.is_absolute() ? file.wstring() : std::wstring{};
            opt.overridden = false;
            opt.more = !opt.value.empty();
            break;
        }
    }
    if (ui.focus == Item::option_reset || (ui.focus == Item::option_more && ui.optionOn(ui.option) && !ui.options[static_cast<size_t>(ui.option)].more))
        ui.focus = Item::option;
    launchChoicesShow(ui);
    changesRefresh();
    ui.error.clear();
    ui.note = tr(L"Przywrócono domyślny plik wykonywalny");
    ui.note_failed = false;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::applyDisplayPlatformChange(const std::string& key) {
    if (case_extras_key_ == key) { case_extras_key_.clear(); ++case_extras_generation_; }
    forgetCaseArt();
    renderer_.setCaseFront(key, {}); renderer_.setCaseBack(key, {}); renderer_.setCaseSide(key, {}); renderer_.setCaseMedium(key, {}, {});
    if (big_box_.key == key) big_box_.asked = false;
    const auto found = library_state_.display_platform.find(key);
    const std::wstring next = found == library_state_.display_platform.end() ? std::wstring{} : found->second;
    if (pending_launch_ && gameKey(pending_game_) == key) pending_game_.display_platform = next;
    desktop_details_key_.clear();
    if (screen_ == ScreenMode::details && !detail_games_.empty() && gameKey(detail_games_[0]) == key) {
        detail_games_[0].display_platform = next;
        if (!cards_.empty()) cards_[0].game.display_platform = next;
    }
    if (gameKey(launch_choices_.game) == key) {
        launch_choices_.game.display_platform = next;
        invalidateArtwork(launch_choices_.game, CoverMessage::Kind::badge);
        requestArt(launch_choices_.game, CoverMessage::Kind::badge);
        if (custom_editor_.open) propsLoadArtwork(launch_choices_.game);
    }
    const auto selected_key = cards_.empty() ? std::string{} : library_view::selectionKey(cards_[selected_].game);
    const auto category_id = categories_.empty() ? std::string{} : categories_[category_].id;
    buildShelves();
    const auto category = std::find_if(categories_.begin(), categories_.end(), [&](const Category& entry) { return entry.id == category_id; });
    if (category != categories_.end()) category_ = static_cast<size_t>(category - categories_.begin());
    if (screen_ == ScreenMode::search) updateSearch();
    else if (screen_ == ScreenMode::shelves || screen_ == ScreenMode::library || screen_ == ScreenMode::platform_games) rebuildCards();
    if (!cards_.empty() && !selected_key.empty()) {
        if (const auto at = findCard(selected_key, true)) focusCard(*at, library_controls_.focus < 0);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
