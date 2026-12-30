// Właściwości gry → Uruchamianie → "Proton i zmienne" (macOS: "Wine i zmienne"): the Proton version, the launch
// options as text and a row per variable players use (src/model/launch_variables.hpp), all over that one text.
// Launchme's own Windows games save each change at once (compat_settings.cpp). A Steam game's options are Steam's:
// read by a worker when the page opens and handed to it once, when the panel closes (steam_game.cpp).
#include "launcher.hpp"

#ifndef _WIN32
#include "compat_internal.hpp"
#include "../model/launch_options_catalog.hpp"
#include "../model/launch_variables.hpp"
#include "../platform/wine_runner.hpp"
#endif

#include <algorithm>
#include <cctype>

using custom_game_ui::Item;

#ifdef _WIN32
void Launcher::varsOpen(custom_game_ui::State&, const Game&) {}
void Launcher::varsShow() {}
void Launcher::varsFill() {}
void Launcher::varsAccept() {}
void Launcher::varsDropdown(custom_game_ui::Dropdown&) const {}
void Launcher::varsChoose(Item, int, int) {}
void Launcher::varsTyped() {}
void Launcher::varsDiscard() {}
void Launcher::varsClose() {}
#else
using namespace compat_detail;
namespace variables = launch_variables;

namespace {
std::span<const variables::Card> cardsOf(bool proton) { return proton ? variables::protonCards() : variables::macCards(); }
const variables::Card* cardOf(bool proton, const std::string& id) {
    for (const auto& card : cardsOf(proton)) if (id == card.id) return &card;
    return nullptr;
}
}

// Whether the game has the page, and its words; the rows wait for the page to open.
void Launcher::varsOpen(custom_game_ui::State& ui, const Game& game) {
    vars_ = {};
    const bool steam = vars_proton_ && steamGameConfigurable(game);
    if (!ui.flags || (!ui.compat && !steam)) return;
    ui.vars_offered = true;
    ui.vars_steam = steam;
    ui.vars_ready = !steam;
    ui.vars_title = vars_proton_ ? tr(L"Proton i zmienne") : tr(L"Wine i zmienne");
    ui.vars_about = vars_proton_ ? tr(L"Wersja Protona, HDR, FSR 4, DLSS i poprawki, gdy gra nie działa") : tr(L"Silnik grafiki, MetalFX, ray tracing i poprawki, gdy gra nie działa");
    ui.vars_label = steam ? tr(L"Opcje uruchamiania (te ze Steama)") : vars_proton_ ? tr(L"Opcje Protona i Wine (jak w Steamie)") : tr(L"Zmienne i opcje (jak w Steamie)");
    ui.vars_hint = vars_proton_ ? tr(L"Np. PROTON_USE_WINED3D=1 gamemoderun %command% -dx11") : tr(L"Np. MTL_HUD_ENABLED=1 %command% -dx11");
    ui.vars_tool_title = vars_proton_ ? tr(L"Wersja Protona") : tr(L"Silnik Wine");
}

void Launcher::varsShow() {
    auto& ui = custom_editor_;
    if (!ui.vars_offered) return;
    if (!compat_.tools_loaded) compatLoadTools();
    if (vars_proton_ && !vars_.programs_known) {
        const auto context = wine_runner::context({});
        vars_.programs_known = true;
        vars_.programs.clear();
        if (!context.gamemoderun.empty()) vars_.programs.insert("gamemoderun");
        if (!context.mangohud.empty()) vars_.programs.insert("mangohud");
        if (!context.game_performance.empty()) vars_.programs.insert("game-performance");
    }
    if (ui.detected_dlls.empty()) {
        const auto folder = gameFolder(launch_choices_.game);
        if (!folder.empty()) {
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(folder, std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                if (!entry.is_regular_file(ec)) continue;
                auto ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (ext != ".dll") continue;
                auto stem = entry.path().stem().string();
                std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (!stem.empty()) ui.detected_dlls.push_back(std::move(stem));
            }
        }
    }
    if (ui.vars_steam && !vars_.loaded) {
        const auto& game = launch_choices_.game;
        steam_game_.game = game;
        steam_game_.app = game.app_id;
        steam_game_.settings = {};
        steam_game_.pending.reset();
        steam_game_.mode = launcher_state::SteamGameSettings::Mode::unknown;
        steamGameLoad();
    }
    varsFill();
}

// Steam's options arrived (steamGameLoad): what waits for Steam to close counts as its own already.
void Launcher::varsSteamLoaded() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.vars_steam || vars_.loaded || steam_game_.app != launch_choices_.game.app_id) return;
    if (!steam_game_.failed) {
        const auto& state = steam_game_;
        vars_.text = state.pending && state.pending->launch_options ? *state.pending->launch_options : state.settings.launch_options;
        vars_.tool = state.pending && state.pending->compat_tool ? *state.pending->compat_tool : state.settings.compat_tool;
        vars_.opened_text = vars_.text;
        vars_.opened_tool = vars_.tool;
        vars_.loaded = ui.vars_ready = true;
        ui.fields[custom_game_ui::wine_field] = wide(vars_.text);
        ui.caret = std::min(ui.caret, ui.fields[custom_game_ui::wine_field].size());
    }
    varsFill();
}

// The rows, the version and its list from the text as it stands.
void Launcher::varsFill() {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.vars_offered) return;
    const auto text = narrow(ui.fields[custom_game_ui::wine_field]);
    std::string runner_name;
    vars_.tools.clear();
    ui.vars_tool_note.clear();
    if (ui.vars_steam) {
        const auto& state = steam_game_;
        vars_.tools.emplace_back(std::string{}, tr(L"Domyślna Steama"));
        for (const auto& tool : steamGameTools(vars_.tool)) vars_.tools.emplace_back(tool.name, tool.label);
        using Mode = launcher_state::SteamGameSettings::Mode;
        ui.vars_tool_note = !vars_.loaded ? (state.failed ? tr(L"Nie udało się odczytać ustawień Steama dla tej gry.") : tr(L"Czytanie ustawień ze Steama.")) :
                            state.mode == Mode::waiting ? tr(L"Steam działa: zmiany zapiszą się po jego zamknięciu.") : tr(L"Warstwa zgodności, której Steam używa dla tej gry.");
        runner_name = vars_.tool;
    } else {
        const auto options = store::gameOptions(ui.game_key).value_or(gameDefaults());
        vars_.tool = chosen(options.compat_tool) ? options.compat_tool : std::string("default");
        const auto prefix = options.prefix.empty() ? store::gamePrefix(launch_choices_.game) : options.prefix;
        const auto prefix_tool = store::prefixInfo(prefix).compat_tool;
        vars_.tools.emplace_back("default", chosen(prefix_tool) ? tr(L"Jak prefiks: ") + compatToolName(prefix_tool) : tr(L"Domyślna: ") + compatToolName(store::defaultTool()));
        for (const auto& tool : compat_tools::runners(compat_.tools)) vars_.tools.emplace_back(tool.id, tool.name);
        const auto effective = store::effectiveTool(ui.game_key, prefix);
        if (std::none_of(vars_.tools.begin(), vars_.tools.end(), [&](const auto& tool) { return tool.first == vars_.tool; })) vars_.tools.emplace_back(vars_.tool, compatToolName(vars_.tool));
        ui.vars_tool_note = runnerWarning(compat_.tools, effective, prefix);
        if (ui.vars_tool_note.empty()) ui.vars_tool_note = tr(L"Uruchamia tę grę dla Windows.");
        runner_name = narrow(compatToolName(effective));
    }
    for (const auto& [id, name] : vars_.tools) if (id == vars_.tool) ui.vars_tool = name;
    if (ui.vars_steam && !vars_.loaded) ui.vars_tool = L"…";
    const auto kind = variables::runner(runner_name);
    vars_.cards.clear();
    ui.var_rows.clear();
    std::optional<variables::Section> section;
    for (const auto& card : cardsOf(vars_proton_)) {
        if (card.steam_only && !ui.vars_steam) continue;
        const auto now = variables::shown(card, text);
        const bool missing = vars_proton_ && !card.value && vars_.programs_known && !vars_.programs.contains(card.name);
        if (missing && !now.on && std::string_view(card.id) == "performance") continue; // CachyOS' own.
        custom_game_ui::VarRow row;
        if (section != card.section) { section = card.section; row.heading = tr(variables::title(card.section)); }
        row.icon = card.icon;
        row.title = tr(card.title);
        row.variable = wide(card.name);
        row.on = now.on;
        row.list = !card.picks.empty();
        row.known = (card.known & kind) != 0 && !missing;
        row.detail = missing ? tr(L"Tego programu nie ma w systemie.") : row.known ? tr(card.detail) : tr(L"Wybrany Proton jej nie zna.");
        row.value = !now.custom.empty() ? wide(now.custom) : row.list ? tr(card.picks[static_cast<size_t>(std::max(0, now.pick))].label) : std::wstring{};
        vars_.cards.emplace_back(card.id);
        ui.var_rows.push_back(std::move(row));
    }
    // Quick WINEDLLOVERRIDES toggles (BepInEx, ReShade, ASI Loader, UE4SS, etc.) right over the same options text.
    if (vars_proton_) {
        const auto presets = launch_options_catalog::dllPresets();
        const auto presetDetected = [&](std::string_view dlls) {
            while (!dlls.empty()) {
                const auto comma = std::min(dlls.find(','), dlls.size());
                const auto name = dlls.substr(0, comma);
                if (std::find(ui.detected_dlls.begin(), ui.detected_dlls.end(), name) != ui.detected_dlls.end()) return true;
                dlls.remove_prefix(std::min(comma + 1, dlls.size()));
            }
            return false;
        };
        std::vector<size_t> order;
        order.reserve(presets.size());
        for (size_t i = 0; i < presets.size(); ++i) if (presetDetected(presets[i].dlls)) order.push_back(i);
        for (size_t i = 0; i < presets.size(); ++i) if (!presetDetected(presets[i].dlls)) order.push_back(i);
        bool first_dll = true;
        for (const size_t idx : order) {
            const auto& preset = presets[idx];
            const bool detected = presetDetected(preset.dlls);
            custom_game_ui::VarRow row;
            if (first_dll) { row.heading = tr(variables::title(variables::Section::dll)); first_dll = false; }
            row.icon = 0xEA86;
            const std::wstring full = launch_options_catalog::text(preset.label);
            const auto colon = full.find(L": ");
            row.title = colon == std::wstring::npos ? full : full.substr(colon + 2);
            row.variable = wide(std::string(preset.dlls) + "=" + preset.mode);
            row.on = variables::dllOn(text, preset.dlls, preset.mode);
            row.known = true;
            row.detail = detected ? (std::wstring(tr(L"Wykryto w folderze gry")) + L" · WINEDLLOVERRIDES")
                                  : std::wstring(tr(L"Nadpisanie DLL w WINEDLLOVERRIDES"));
            vars_.cards.emplace_back(std::string("dll:") + preset.dlls);
            ui.var_rows.push_back(std::move(row));
        }
    }
    ui.var_row = std::clamp(ui.var_row, 0, std::max(0, static_cast<int>(ui.var_rows.size()) - 1));
    for (auto& option : ui.options) if (option.kind == custom_game_ui::Option::Kind::fps_limit) option.blocked = launchLimitBlocked(ui); // By the engine chosen.
    changesRefresh();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A text a switch or a list wrote: kept at once, or for Steam until the panel closes.
void Launcher::varsWrite(const std::string& text) {
    auto& ui = custom_editor_;
    const auto before = ui.fields[custom_game_ui::wine_field];
    ui.fields[custom_game_ui::wine_field] = wide(text);
    ui.error.clear();
    ui.note_failed = false;
    if (ui.vars_steam) {
        vars_.text = text;
        ui.note = tr(L"Steam dostanie zmiany, gdy zamkniesz to okno.");
    } else {
        auto only = ui; // What was typed on the other pages waits for "Gotowe".
        only.fields[custom_game_ui::dll_field] = ui.dll_opened;
        Item field = Item::wine;
        if (!compatEditorApply(only, true, ui.error, field)) {
            ui.fields[custom_game_ui::wine_field] = before;
            navigationBoundary();
        } else {
            ui.wine_opened = ui.fields[custom_game_ui::wine_field];
            ui.note = tr(L"Zapisano");
            audio_.navigate();
        }
    }
    varsFill();
}

void Launcher::varsAccept() {
    auto& ui = custom_editor_;
    if (!ui.variables() || ui.var_row < 0 || ui.var_row >= static_cast<int>(vars_.cards.size())) return;
    if (!ui.vars_ready) { navigationBoundary(); return; }
    const auto& row = ui.var_rows[static_cast<size_t>(ui.var_row)];
    const auto& card_id = vars_.cards[static_cast<size_t>(ui.var_row)];
    if (card_id.starts_with("dll:")) {
        const std::string_view dlls = std::string_view(card_id).substr(4);
        for (const auto& preset : launch_options_catalog::dllPresets()) {
            if (dlls == preset.dlls) {
                varsWrite(variables::toggleDll(narrow(ui.fields[custom_game_ui::wine_field]), preset.dlls, preset.mode, !row.on));
                return;
            }
        }
        return;
    }
    const auto* card = cardOf(vars_proton_, card_id);
    if (!card) return;
    if (!row.known && !row.on) { // Nothing to gain; one already set can go.
        ui.note = row.detail;
        ui.note_failed = true;
        navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (row.list) { customEditorDropdown(Item::var_card, ui.var_row); return; }
    const auto text = narrow(ui.fields[custom_game_ui::wine_field]);
    if (const auto now = variables::shown(*card, text); now.on) vars_.kept[card->id] = now.custom;
    varsWrite(variables::toggled(*card, text, !row.on, row.on ? std::string{} : vars_.kept[card->id]));
}

void Launcher::varsDropdown(custom_game_ui::Dropdown& list) const {
    const auto& ui = custom_editor_;
    if (!ui.variables() || !ui.vars_ready) return;
    if (list.owner == Item::var_tool) {
        for (size_t i = 0; i < vars_.tools.size(); ++i) {
            list.items.push_back(vars_.tools[i].second);
            if (vars_.tools[i].first == vars_.tool) list.chosen = static_cast<int>(i);
        }
        return;
    }
    if (list.index < 0 || list.index >= static_cast<int>(vars_.cards.size())) return;
    const auto* card = cardOf(vars_proton_, vars_.cards[static_cast<size_t>(list.index)]);
    if (!card) return;
    for (const auto& pick : card->picks) list.items.push_back(tr(pick.label));
    list.chosen = std::max(0, variables::shown(*card, narrow(ui.fields[custom_game_ui::wine_field])).pick);
}

void Launcher::varsChoose(Item owner, int index, int item) {
    auto& ui = custom_editor_;
    if (!ui.variables()) return;
    if (owner == Item::var_card) {
        if (index < 0 || index >= static_cast<int>(vars_.cards.size())) return;
        if (const auto* card = cardOf(vars_proton_, vars_.cards[static_cast<size_t>(index)]))
            varsWrite(variables::picked(*card, narrow(ui.fields[custom_game_ui::wine_field]), item));
        return;
    }
    if (item < 0 || item >= static_cast<int>(vars_.tools.size())) return;
    const auto id = vars_.tools[static_cast<size_t>(item)].first;
    ui.note_failed = false;
    if (ui.vars_steam) {
        vars_.tool = id;
        ui.note = tr(L"Steam dostanie zmiany, gdy zamkniesz to okno.");
    } else if (compatSaveOptions(ui.game_key, [&](LaunchOptions& options) { options.compat_tool = id; return true; })) ui.note = tr(L"Zapisano");
    varsFill();
}

// "Gotowe": the text as typed goes with the panel. Launchme's own games save it with their other fields.
void Launcher::varsTyped() {
    if (custom_editor_.vars_steam && vars_.loaded) vars_.text = narrow(custom_editor_.fields[custom_game_ui::wine_field]);
}
void Launcher::varsDiscard() {
    vars_.text = vars_.opened_text;
    vars_.tool = vars_.opened_tool;
}
void Launcher::varsClose() {
    const auto& ui = custom_editor_;
    if (!ui.open || !ui.vars_steam || !vars_.loaded || steam_game_.app != launch_choices_.game.app_id) return;
    steam_game_config::Pending change;
    if (vars_.text != vars_.opened_text) change.launch_options = vars_.text;
    if (vars_.tool != vars_.opened_tool) change.compat_tool = vars_.tool;
    vars_ = {};
    if (change.launch_options || change.compat_tool) steamGameApply(std::move(change));
}
#endif
