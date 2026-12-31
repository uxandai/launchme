// Opcje uruchamiania → Mody, the launcher's side (src/library/game_mods*.hpp): where a game's mods go,
// what its folder holds (scanned on a worker once per session and after every install), the badges the
// game's page shows for them, and the preferred methods in Ustawienia → Biblioteka → Uruchamianie.
// Outside Windows a Windows game under Wine or Proton takes the mods that work there (game_mods::offered) and their DLLs
// are put in its WINEDLLOVERRIDES at its start; on macOS none do, only the emulators' own mods are offered.
//
// A PC game's mods go into its program's folder: the file it starts (DRM-free, added by hand, Epic…), else
// the installation's main program (an Unreal game's *-Win64-Shipping.exe) found by the scan, or the folder
// the user chose ("Zmień…", LibraryState::mod_folders). Emulator profiles belong to the selected game.
// ReShade still targets the shared emulator executable.
#include "launcher.hpp"
#include "pcsx2_patches.hpp"
#include "../library/emulators.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>

std::filesystem::path Launcher::modsData() const { return userConfigDirectory() / L"mods"; }

std::optional<GameModsState::Scanned> Launcher::modTarget(const Game& game) const {
    if (!game.installed || !isGame(game) || launcherTile(game) || game.kind == GameKind::catalog || gameKey(game).empty()) return std::nullopt;
    GameModsState::Scanned result;
    const auto key = gameKey(game);
    // An emulated game: its emulator's program.
    if (!game.rom.empty()) {
        if (!emulation_setup_) return std::nullopt;
        const auto* rule = emulation_setup_->forFile(game.platform, game.rom);
        if (!rule) return std::nullopt;
        const emulators::Found* found = nullptr;
        std::filesystem::path program;
        if (const auto own = library_state_.game_emulators.find(key); own != library_state_.game_emulators.end()) {
            if (!own->second.id.empty()) found = emulation_setup_->found(text_encoding::wide(own->second.id));
            else if (!own->second.program.empty()) program = own->second.program;
        }
        if (!found && program.empty()) found = emulation_setup_->emulatorFor(*rule);
        if (found && found->found()) program = found->target.empty() ? found->program : found->target;
#ifdef _WIN32
        if (program.empty() || program.extension() != L".exe") return std::nullopt; // A script without its program.
#else
        if (program.empty()) return std::nullopt; // A native program, or a Flatpak's: its own mods only (modsPanelMods).
#endif
        std::wstring id(found ? std::wstring_view(found->id) : emulators::forProgram(program));
        if (id.empty() && rule->system == L"switch") id = L"switch"; // Unknown build. Check its portable folder on the worker.
        if (id == L"switch2") { // A profile set up by hand: the emulator its program is; an unknown one, by its portable folder.
            id = emulators::forProgram(program);
            if (id.empty() || id == L"switch2") id = L"switch";
        }
        const auto* info = emulators::find(id);
        result.emulator = true;
        result.query = {id, program, game.rom, game.name};
        result.emulator_name = info && found ? std::wstring(info->name) : program.stem().wstring();
        if (unicode_text::lower(program.stem().wstring()).starts_with(L"lichii")) result.emulator_name = L"Lichii";
        result.target.kind = game_mods::TargetKind::emulator;
        result.target.exe = program;
        result.target.folder = result.target.root = program.parent_path();
        result.target.title = result.emulator_name;
        return result;
    }
    // Its Windows build only: a native one has no DLL to load. Steam's shows in the scan (no .exe in its folder).
    if (std::none_of(game_mods::all_mods.begin(), game_mods::all_mods.end(), [](auto mod) { return game_mods::offered(mod); })) return std::nullopt;
#ifndef _WIN32
    if (!compatGame(game) && game.source != GameSource::steam) return std::nullopt;
#endif
    const auto root = gameFolder(game);
    if (root.empty()) return std::nullopt; // Not installed.
    result.target.root = root;
    result.target.title = game.name;
    result.target.steam_appid = game.source == GameSource::steam ? game.app_id : 0;
    // Epic's native manifest often names a bootstrapper. Keep looking for the
    // shipping binary in the install tree when deciding where mods belong.
    const bool native_epic = game.source == GameSource::epic && !game.epic_managed;
    if (!native_epic && game.executable.is_absolute() && game.executable.extension() == L".exe") {
        result.target.exe = game.executable;
        result.target.folder = game.executable.parent_path();
    }
    if (const auto chosen = library_state_.mod_folders.find(key); chosen != library_state_.mod_folders.end()) {
        result.target.folder = chosen->second;
        result.target.exe.clear(); // The scan finds the program in the chosen folder.
    }
    return result;
}

void Launcher::requestModScan(const Game& game) {
    auto target = modTarget(game);
    if (!target) return;
    const auto key = gameKey(game);
    if (!mods_.scanning.insert(key).second) return;
    const auto generation = mods_.scan_generation;
    const auto data = modsData();
    const auto alive = alive_;
    const auto window = hwnd_;
    // The PS2 detail shortcut needs the edition and the actual patch list.
    const bool load_options = target->query.emulator == L"pcsx2" ||
        (custom_editor_.open && custom_editor_.mods() && key == mods_.key);
    const bool started = work_.start([alive, window, key, generation, data, load_options, scanned = std::move(*target)]() mutable {
        auto& target = scanned.target;
        // The largest executable can be a launcher. Prefer the actual supported PhysX game.
        if (game_mods::localPhysX(target) && target.folder.empty()) {
            const auto directory = target.steam_appid == 43160 ? target.root : target.root / "Binaries" / "Win32";
            const auto exe = directory / (target.steam_appid == 43160 ? L"MetroLL.exe" :
                target.steam_appid == 49520 ? L"Borderlands2.exe" : L"BatmanAC.exe");
            std::error_code ec;
            if (std::filesystem::is_regular_file(exe, ec)) { target.exe = exe; target.folder = directory; }
        }
        // The program's folder: the main program of the installation when the game names none.
        if (target.folder.empty()) {
            target.exe = game_mods::mainExecutable(target.root);
            target.folder = target.exe.empty() ? target.root : target.exe.parent_path();
        } else if (target.exe.empty()) {
            target.exe = game_mods::mainExecutable(target.folder, 1);
        }
        const auto record = game_mods::loadRecord(data, target.folder);
        scanned.state = game_mods::scan(target, record ? &*record : nullptr);
        target.x86 = scanned.state.x86;
        if (scanned.emulator) scanned.profile = emulator_mods::read(scanned.query, emulator_saves::systemEnvironment(), load_options, data / "emulator-patches");
        scanned.recommendations = game_mods::recommend(target, scanned.profile.serial);
        scanned.direct = scanned.state[game_mods::Mod::unhobblex].ours || game_mods::compatiblePhysX(target);
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = [key, generation, scanned = std::move(scanned)](Launcher& app) mutable {
            if (generation != app.mods_.scan_generation) return;
            app.mods_.scanning.erase(key); // Stale: an install or a new folder meanwhile.
            app.mods_.scanned[key] = std::move(scanned);
            app.modsScanArrived(key);
        };
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
    if (!started) mods_.scanning.erase(key);
}

void Launcher::forgetModScans(const std::string& key) {
    ++mods_.scan_generation;
    mods_.scanning.clear();
    if (key.empty()) mods_.scanned.clear(); else mods_.scanned.erase(key);
}

// The line of badges on a game's page: its mods (Windows, once its folder was scanned), what its
// launches switch on (Opcje uruchamiania: HDR, Logi), and NFC when a cartridge is bound.
std::vector<GameBadge> Launcher::modBadges(const Game& game) {
    const auto key = gameKey(game);
    if (key.empty()) return {};
    std::vector<GameBadge> badges;
    bool has_hdr = false;
    if (settings_.mod_badges) {
        if (const auto found = mods_.scanned.find(key); found != mods_.scanned.end()) {
            for (auto& mod : game_mods::badges(found->second.state)) badges.emplace_back(std::move(mod));
        }
        else requestModScan(game);
        const unsigned flags = launchFlags(game);
        if (flags & launch_flag::hdr) has_hdr = true;
        if (flags & (launch_flag::log | launch_flag::aurelia_log)) badges.push_back(tr(L"Logi"));
    }
    if (settings_.pcgw_enabled && settings_.pcgw_badges) {
        if (const auto* pcgw = pcgwFacts(game); pcgw && (pcgw->hdr == pcgamingwiki::Support::full || pcgw->hdr == pcgamingwiki::Support::limited))
            has_hdr = true;
    }
    if (has_hdr) badges.emplace_back(L"HDR", GameBadge::Mark::hdr);
    if (!nfcTagForGame(key).empty()) badges.push_back(L"NFC");
    if (aureliaManaged(game)) badges.emplace_back(L"Aurelia", GameBadge::Mark::aurelia);
    std::vector<GameBadge> own; // The plugins' first: the player's own list (Backlog) is what they look for.
    for (const auto& one : pluginBadges(game)) {
        own.emplace_back(one.badge->label, GameBadge::Mark::plugin);
        own.back().icon = plugins::icons::find(one.badge->icon);
    }
    badges.insert(badges.begin(), std::make_move_iterator(own.begin()), std::make_move_iterator(own.end()));
    return badges;
}

std::vector<GameBadge> Launcher::techBadges(const Game& game) {
    if (!isGame(game)) return {};
    std::vector<GameBadge> badges;
    if (auto build = macBuildLabel(macBuildFor(game)); !build.empty()) badges.push_back(std::move(build)); // macOS.
    // Linux: ProtonDB's tier and Steam Deck's rating first, a badge each (Media i dane → ProtonDB).
    for (auto& rating : protonDbBadges(game)) badges.push_back(std::move(rating));
    if (!settings_.pcgw_badges) return badges;
    if (settings_.pcgw_enabled) {
        if (const auto* pcgw = pcgwFacts(game)) {
            for (auto& chip : pcgamingwiki::factChips(*pcgw)) {
                if (chip.starts_with(L"HDR")) continue; // Shown as the single solid HDR badge.
                if (std::none_of(badges.begin(), badges.end(), [&](const auto& badge) { return badge.text == chip; })) badges.emplace_back(std::move(chip));
            }
        }
    }
    if (auto ac = antiCheatBadge(game); !ac.text.empty()) // One that keeps the game from running is said first: a narrow card has room for two.
        badges.insert(ac.mark == GameBadge::Mark::blocked ? badges.begin() : badges.end(), std::move(ac));
    return badges;
}

bool Launcher::modBadgesShown(const Game& game) const {
    const auto key = gameKey(game);
    if (key.empty()) return false;
    if (aureliaManaged(game)) return true;
    if (!nfcTagForGame(key).empty()) return true;
    const auto badges = pluginBadges(game);
    if (!badges.empty()) {
        const auto pills = pluginPills(game);
        for (const auto& badge : badges) {
            if (std::none_of(pills.begin(), pills.end(), [&](const PluginBadge& pill) { return pill.badge == badge.badge; })) return true;
        }
    }
    if (settings_.pcgw_enabled && settings_.pcgw_badges) {
        if (const auto pcgw = pcgw_facts_.find(key); pcgw != pcgw_facts_.end() &&
            (pcgw->second.hdr == pcgamingwiki::Support::full || pcgw->second.hdr == pcgamingwiki::Support::limited))
            return true;
    }
    if (!settings_.mod_badges) return false;
    if (launchFlags(game) & (launch_flag::log | launch_flag::hdr | launch_flag::aurelia_log)) return true;
    const auto found = mods_.scanned.find(key);
    return found != mods_.scanned.end() && !game_mods::badges(found->second.state).empty();
}

std::vector<settings_ui::Row> Launcher::gameModsSettingsRows() const {
    using settings_ui::Control;
    using settings_ui::Id;
    using settings_ui::Row;
    std::vector<Row> rows;
#ifndef __APPLE__ // Nothing of it works there (game_mods::offered).
#ifdef _WIN32
    rows.push_back({Id::mod_badges, Control::toggle, tr(L"Plakietki modów"),
                    tr(L"Strona gry pokazuje włączone w niej mody, HDR i logi."), {}, settings_.mod_badges});
#else
    rows.push_back({Id::mod_badges, Control::toggle, tr(L"Plakietki modów"),
                    tr(L"Strona gry pokazuje włączone w niej mody i logi."), {}, settings_.mod_badges});
#endif
    for (const auto mod : {game_mods::Mod::reshade, game_mods::Mod::optiscaler, game_mods::Mod::dlss, game_mods::Mod::anr}) {
        if (!game_mods::offered(mod)) continue;
        Row row{Id::mod_method, Control::choice, std::wstring(game_mods::name(mod)) + L" · " + tr(L"metoda"), {}};
        row.description = mod == game_mods::Mod::reshade ? tr(L"Plik, którym gra wczyta ReShade (też RenoDX i DLSS 5). Obok OptiScalera zawsze ReShade64.dll.") :
                          mod == game_mods::Mod::optiscaler ? tr(L"Plik, którym gra wczyta OptiScalera; dxgi.dll działa w większości gier DirectX 11 i 12.") :
                          mod == game_mods::Mod::dlss ? tr(L"Które pliki DLSS gry zastąpić najnowszymi od NVIDII.") :
                          tr(L"Pełny pakiet ma własny OptiScaler; dodatek wchodzi do OptiScalera, który gra już ma.");
        row.key = game_mods::slug(mod);
        const auto found = settings_.mod_methods.find(row.key);
        const auto chosen = game_mods::methodOr(mod, found == settings_.mod_methods.end() ? std::string_view{} : std::string_view(found->second));
        int index = 0;
        for (const auto& method : game_mods::methods(mod)) {
            if (method.id == chosen) row.choice = index;
            row.choices.push_back({tr(std::wstring(method.label).c_str())});
            row.choices.back().key = text_encoding::wide(method.id);
            ++index;
        }
        row.value = row.choices[static_cast<size_t>(row.choice)].label;
        rows.push_back(std::move(row));
        if (mod == game_mods::Mod::reshade) {
            Row key{Id::reshade_key, Control::choice, tr(L"ReShade · klawisz menu"),
                    tr(L"Klawisz otwierający menu ReShade w grze."), {}};
            const auto current = game_mods::reshadeKey(settings_.reshade_key);
            int k = 0;
            for (const auto& item : game_mods::reshadeKeys()) {
                if (item.id == current.id) key.choice = k;
                key.choices.push_back({item.label});
                key.choices.back().key = text_encoding::wide(item.id);
                ++k;
            }
            key.value = key.choices[static_cast<size_t>(key.choice)].label;
            rows.push_back(std::move(key));
        }
    }
    Row cache{Id::mod_cache, Control::action, tr(L"Pobrane mody"),
#ifdef _WIN32
              tr(L"Wydania pobrane do instalacji (model DLSS 5 ma ponad 250 MB). Mody zainstalowane w grach zostają."), tr(L"Wyczyść")};
#else
              tr(L"Wydania pobrane do instalacji. Mody zainstalowane w grach zostają."), tr(L"Wyczyść")};
#endif
    cache.locked = mods_.busy;
    rows.push_back(std::move(cache));
#endif
    return rows;
}

bool Launcher::gameModsSettingsToggle(const settings_ui::Row& row) {
    if (row.id != settings_ui::Id::mod_badges) return false;
    settings_.mod_badges = !settings_.mod_badges;
    settingsChanged();
    audio_.context();
    return true;
}

bool Launcher::gameModsSettingsChoose(const settings_ui::Row& row) {
    if (row.id == settings_ui::Id::reshade_key) {
        const auto keys = game_mods::reshadeKeys();
        if (settings_state_.choice >= 0 && settings_state_.choice < static_cast<int>(keys.size()))
            settings_.reshade_key = std::string(keys[static_cast<size_t>(settings_state_.choice)].id);
        settings_state_.editing = false;
        settingsChanged();
        return true;
    }
    if (row.id != settings_ui::Id::mod_method) return false;
    const auto mod = game_mods::fromSlug(row.key);
    const auto list = mod ? game_mods::methods(*mod) : std::span<const game_mods::Method>{};
    if (mod && settings_state_.choice >= 0 && settings_state_.choice < static_cast<int>(list.size()))
        settings_.mod_methods[row.key] = std::string(list[static_cast<size_t>(settings_state_.choice)].id);
    settings_state_.editing = false;
    settingsChanged();
    return true;
}

bool Launcher::gameModsSettingsActivate(const settings_ui::Row& row) {
    if (row.id != settings_ui::Id::mod_cache) return false;
    if (mods_.busy) return true;
    const auto cache = modsData() / L"cache";
    work_.start([cache] { std::error_code ec; std::filesystem::remove_all(cache, ec); });
    showNotification(NotificationKind::launch, tr(L"Pobrane mody"), tr(L"Wyczyszczono. Następna instalacja pobierze wydania od nowa."));
    audio_.context();
    return true;
}

std::string Launcher::preferredModMethod(game_mods::Mod mod) const {
    const auto found = settings_.mod_methods.find(game_mods::slug(mod));
    return std::string(game_mods::methodOr(mod, found == settings_.mod_methods.end() ? std::string_view{} : std::string_view(found->second)));
}

std::wstring Launcher::modTip(const Game& game) const {
    const auto key = gameKey(game);
    if (!game.installed || library_state_.dismissed_mod_tips.contains(key) || !launchEditable(game)) return {};
    const auto found = mods_.scanned.find(key);
    if (found == mods_.scanned.end()) return {};
    const auto& profile = found->second.profile;
    if (profile.format == emulator_mods::Format::pcsx2) {
        if (profile.list_missing) return tr(L"Pobierz listę łatek");
        if (profile.options.empty()) return {};
        bool wide = false, fps = false;
        int enabled = 0;
        for (const auto& option : profile.options) {
            const auto kind = pcsx2_ui::kind(option);
            wide |= kind == pcsx2_ui::Kind::wide;
            fps |= kind == pcsx2_ui::Kind::fps;
            if (option.enabled) ++enabled;
        }
        std::wstring summary;
        if (wide) summary += L"16:9 · ";
        if (fps) summary += L"60 FPS · ";
        return summary + tr(L"Włączone") + L" " + std::to_wstring(enabled) + L"/" + std::to_wstring(profile.options.size());
    }
    if (found->second.recommendations.empty() ||
        found->second.state[game_mods::Mod::unhobblex].ours) return {};
    return std::wstring(found->second.recommendations.front()->label);
}
