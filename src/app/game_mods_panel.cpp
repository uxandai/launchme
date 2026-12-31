// Opcje uruchamiania → Mody: the panel's rows (custom_game_ui::ModRow) from the game's last scan, the
// method chosen per row, and the one install or removal at a time on a worker (src/library/game_mods_install.hpp),
// whose progress is the panel's note and whose outcome is a toast too (the panel may be closed by then).
#include "launcher.hpp"
#include "pcsx2_patches.hpp"
#include "../library/game_mods_sources.hpp"
#include "../library/openbnet.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"

#include <algorithm>

using custom_game_ui::Item;
using game_mods::Mod;
using custom_game_ui::ModGroup;

namespace {
size_t modIndex(Mod mod) { return static_cast<size_t>(mod); }
// Only warn about competing variants of the same kind. A translation and an FPS patch can coexist.
std::wstring profileWarning(const emulator_mods::Profile& profile, size_t index) {
    const auto& option = profile.options[index];
    if (option.shared) return tr(L"Pakiet Cemu jest wspólny dla kilku wydań gry. Zmienić go dla wszystkich?");
    if (option.enabled) return {};
    const auto family = [](const std::wstring& name) {
        const auto text = unicode_text::lower(name);
        if (text.find(L"fps") != text.npos) return 1;
        if (text.find(L"widescreen") != text.npos || text.find(L"ultrawide") != text.npos ||
            text.find(L"16:9") != text.npos || text.find(L"21:9") != text.npos || text.find(L"32:9") != text.npos) return 2;
        return 0;
    };
    const int kind = family(option.name);
    if (kind) for (const auto& other : profile.options)
        if (other.enabled && family(other.name) == kind)
            return std::wstring(tr(L"Możliwy konflikt z modem „")) + other.name.substr(0, 40) + tr(L"”. Włączyć oba?");
    return {};
}
// What each mod does, in a line, and its icon.
struct About { wchar_t icon; const wchar_t* text; };
About about(Mod mod) {
    switch (mod) {
    case Mod::reshade: return {0xE771, tr(L"Filtry obrazu i dodatki do gry.")};
    case Mod::renodx: return {0xE8B9, tr(L"Prawdziwy HDR. Działa przez ReShade.")};
    case Mod::optiscaler: return {0xE740, tr(L"Zamienia DLSS, FSR i XeSS między sobą.")};
    case Mod::dlss: return {0xE896, tr(L"Nowsze pliki DLSS zamiast plików gry.")};
    case Mod::dlss5: return {0xE945, tr(L"Obraz poprawiany przez sieć neuronową.")};
    case Mod::anr: return {0xEC4A, tr(L"Generowanie klatek w grach 64-bitowych.")};
    default: return {0xE950, tr(L"Szybsza fizyka PhysX na procesorze.")};
    }
}
ModGroup groupOf(Mod mod) {
    return mod == Mod::unhobblex ? ModGroup::recommended : mod == Mod::reshade || mod == Mod::renodx ? ModGroup::graphics : ModGroup::scaling;
}
const wchar_t* groupName(ModGroup group) {
    return group == ModGroup::recommended ? tr(L"Polecane do tej gry") : group == ModGroup::graphics ? tr(L"Grafika i HDR") : tr(L"Skalowanie i generowanie klatek");
}
std::string groupId(ModGroup group) { return "group:" + std::to_string(static_cast<int>(group)); }
std::wstring categoryLabel(game_mods::Category group) {
    using game_mods::Category;
    switch (group) {
    case Category::physx: return L"CPU PhysX";
    case Category::triggers: return tr(L"Adaptacyjne spusty");
    case Category::dolphin: return tr(L"Poprawki Dolphin");
    case Category::switch_pack: return L"Nintendo Switch";
    case Category::widescreen: return tr(L"Obraz panoramiczny");
    case Category::patches: return tr(L"Poprawki gry");
    }
    return {};
}
} // namespace

void Launcher::modsPanelOpen(const Game& game) {
    auto& ui = custom_editor_;
    mods_.key.clear();
    ui.mod_rows.clear();
    mods_.rows_scanned = false;
    ui.mod_target.clear();
    ui.mod_folder.clear();
    ui.mod_warning.clear();
    modsPanelAskNothing();
    mods_.adopted = false;
    ui.mods_offered = false;
    if (!ui.open || !ui.tabs()) return;
    const auto target = modTarget(game);
    if (!target) return;
    mods_game_ = game;
    mods_.key = gameKey(game);
    mods_.emulator = target->emulator;
    ui.mod_open = 0; // A game: what is in it on top, the rest closed.
    ui.openMods(ModGroup::emulator, true);
    for (const auto mod : game_mods::all_mods) mods_.methods[modIndex(mod)] = preferredModMethod(mod);
    ui.mods_offered = true;
    ui.mod_row = 0;
    modsPanelRefresh(false);
}

std::vector<Mod> Launcher::modsPanelMods() const {
    std::vector<Mod> result;
    const auto scan = mods_.scanned.find(mods_.key);
    const bool found = scan != mods_.scanned.end();
    if (found && scan->second.direct && game_mods::offered(Mod::unhobblex)) result.push_back(Mod::unhobblex);
    // A native emulator loads no Windows DLL: only its own mods.
    if (mods_.emulator && found && !unicode_text::equalIgnoreCase(scan->second.target.exe.extension().wstring(), L".exe")) return result;
    for (const auto mod : game_mods::all_mods)
        if (mod != Mod::unhobblex && game_mods::offered(mod) && (!mods_.emulator || game_mods::forEmulators(mod))) result.push_back(mod);
    return result;
}

void Launcher::modsScanArrived(const std::string& key) {
    // A recommendation can move the action row on the first scan. Snap the TV focus with it.
    if (screen_ == ScreenMode::details && !cards_.empty() && gameKey(cards_.front().game) == key)
        details_glide_.valid = false;
    if (key == mods_.key && custom_editor_.open && custom_editor_.mods_offered) modsPanelRefresh(false);
    InvalidateRect(hwnd_, nullptr, FALSE); // The badges on the game's page.
}

void Launcher::modsPanelAskNothing() { mods_.confirm_row.clear(); mods_.remove_row.clear(); }

void Launcher::modsPanelRefresh(bool scan) {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.mods_offered || mods_.key.empty()) return;
    if (scan && !mods_.busy) {
        modsPanelAskNothing();
        forgetModScans(mods_.key);
        requestModScan(mods_game_);
    }
    const auto found = mods_.scanned.find(mods_.key);
    const GameModsState::Scanned* scanned = found == mods_.scanned.end() ? nullptr : &found->second;
    // Reuse the background scan for stores without an explicit program. A selected mod
    // folder and an emulator are unrelated to the game's launch file.
    if (scanned && !scanned->emulator && scanned->target.exe.is_absolute() &&
        !library_state_.mod_folders.contains(mods_.key) && mods_game_.rom.empty() &&
        scanned->target.root == mods_game_.install_directory && ui.flags_key == mods_.key &&
        (ui.target == custom_game_ui::Target::steam || ui.target == custom_game_ui::Target::other)) {
        using Kind = custom_game_ui::Option::Kind;
        const auto folder = std::find_if(ui.options.begin(), ui.options.end(), [](const auto& o) { return o.kind == Kind::folder; });
        auto pos = folder;
        if (pos != ui.options.end()) ++pos;
        // Reuse the editable game_file row if it has no detected path yet (and is not user-overridden).
        if (pos != ui.options.end() && pos->kind == Kind::game_file && pos->editable && !pos->overridden && pos->value.empty()) {
            pos->value = scanned->target.exe.wstring();
            pos->more = true;
        } else {
            // A Blizzard switcher starts the versioned game binary. Keep both paths visible.
            if (pos != ui.options.end() && pos->kind == Kind::game_file && mods_game_.source == GameSource::battlenet) {
                const auto name = openbnet::runtimeForSwitcher(pos->value);
                if (!name.empty() && unicode_text::equalIgnoreCase(name, scanned->target.exe.filename().wstring())) ++pos;
            }
            if (folder != ui.options.end() && (pos == ui.options.end() || !pos->location())) {
                const int index = static_cast<int>(pos - ui.options.begin());
                ui.options.insert(pos, custom_game_ui::Option{Kind::detected_file, tr(L"Wykryty plik wykonywalny"), scanned->target.exe.wstring()});
                if (ui.option >= index) ++ui.option;
                if (ui.dropdown.open && ui.dropdown.owner == Item::option && ui.dropdown.index >= index) ++ui.dropdown.index;
            }
        }
    }
    if (!scanned && !mods_.scanning.contains(mods_.key)) requestModScan(mods_game_);
    // No Windows program in the folder: the game's native build (Steam on Linux), which takes none of them.
    if (scanned && !scanned->emulator && scanned->target.exe.empty() && game_mods::this_system != game_mods::System::windows &&
        !library_state_.mod_folders.contains(mods_.key)) {
        ui.mods_offered = false;
        if (ui.tab == custom_game_ui::Tab::mods) customEditorTab(custom_game_ui::Tab::general);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (scanned && !mods_.adopted) {
        // An installed mod keeps its own method in the panel (another one would move it).
        for (const auto mod : game_mods::all_mods) {
            const auto& installed = scanned->state[mod];
            if (installed.present && game_mods::findMethod(mod, installed.method)) mods_.methods[modIndex(mod)] = installed.method;
        }
        mods_.adopted = true;
    }
    const auto previous = ui.mod_row >= 0 && ui.mod_row < ui.modCount() ? ui.mod_rows[ui.mod_row] : custom_game_ui::ModRow{};
    if (!scanned && mods_.rows_scanned) { // Read again after an install: the rows stay where they are, with nothing to press.
        for (auto& line : ui.mod_rows) {
            line.confirm_remove = false;
            if (line.install_index < 0) continue;
            line.available = line.current = false;
            line.status = tr(L"Sprawdzanie folderu…");
            line.state = tr(L"Sprawdzanie…");
        }
    } else {
        modsPanelRows(scanned);
        mods_.rows_scanned = scanned != nullptr;
    }
    // The focus stays on its row; one gone into a closed group leaves it on that group.
    const auto rowOf = [&](const std::string& id) {
        for (int i = 0; i < ui.modCount(); ++i) if (!id.empty() && ui.mod_rows[static_cast<size_t>(i)].id == id) return i;
        return -1;
    };
    if (const int same = rowOf(previous.id); same >= 0) ui.mod_row = same;
    else if (const int header = previous.section == ModGroup::none ? -1 : rowOf(groupId(previous.section)); header >= 0) ui.mod_row = header;
    ui.mod_row = std::clamp(ui.mod_row, 0, std::max(0, ui.modCount() - 1));
    ui.mod_busy = mods_.busy;
    if (scanned) {
        ui.mod_folder = (scanned->profile.folder.empty() ? scanned->target.folder : scanned->profile.folder).wstring();
        if (ui.mods() && !mods_.busy && ui.note.empty() && !scanned->profile.writable) {
            ui.note = tr(L"Nie można odczytać profilu modów. Sprawdź ustawienia emulatora.");
            ui.note_failed = true;
        }
        ui.mod_target = scanned->emulator ? std::wstring(tr(L"Emulator: ")) + scanned->emulator_name + tr(L" · ReShade dotyczy wszystkich gier") : std::wstring{};
        const auto& profile = scanned->profile;
        if (profile.format == emulator_mods::Format::pcsx2 && !profile.list_missing && profile.options.empty()) {
            ui.mod_target = profile.serial.empty() ? tr(L"PCSX2 · Nie rozpoznano numeru seryjnego gry") :
                profile.file.empty() ? tr(L"PCSX2 · Nie ustalono CRC wydania gry") :
                std::wstring(tr(L"PCSX2 · Brak łatek dla wydania ")) + profile.file.stem().wstring();
        }
        std::wstring names;
        for (const auto& name : scanned->state.anticheat) names += (names.empty() ? L"" : L", ") + name;
        ui.mod_warning = names.empty() ? std::wstring{} : names + tr(L" w tej grze: mody tylko w trybie offline, online grozi blokada konta.");
    } else ui.mod_folder = tr(L"Sprawdzanie…");
    if (ui.mods()) {
        modsPanelNewest();
        // The button it stood on is gone (installed, up to date): on what the row has now.
        if (custom_game_ui::modItem(ui.focus) && ui.mod_row < ui.modCount()) {
            const auto& line = ui.mod_rows[static_cast<size_t>(ui.mod_row)];
            const auto has = [&](Item item) { return item == Item::mod_action ? !line.action.empty() : item == Item::mod_remove ? line.removable : line.methods; };
            if (!has(ui.focus)) ui.focus = has(Item::mod_action) ? Item::mod_action : has(Item::mod_method) ? Item::mod_method : has(Item::mod_remove) ? Item::mod_remove : Item::mods_folder;
        }
        customEditorReveal();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The rows, from what the folder holds (nullptr: not read yet). A game: the mods in it under "Aktywne", then the others by
// what they are for, each group behind its header. An emulator: the game's own mods in it, then ReShade.
void Launcher::modsPanelRows(const GameModsState::Scanned* scanned) {
    auto& ui = custom_editor_;
    ui.mod_rows.clear();
    const bool game = !mods_.emulator;
    const auto confirms = [&](const custom_game_ui::ModRow& line) { return !line.id.empty() && mods_.confirm_row == line.id; };
    const bool ps2 = scanned && scanned->profile.format == emulator_mods::Format::pcsx2;
    const auto edition = ps2 ? scanned->profile.file.stem().wstring() : std::wstring{};
    std::vector<custom_game_ui::ModRow> recommended;
    if (scanned) for (const auto* item : scanned->recommendations) {
        const auto& rec = *item;
        if (ps2 && rec.url.ends_with(L".pnach") && (edition.empty() || !rec.url.ends_with(L"/" + edition + L".pnach"))) continue;
        if (scanned->direct && rec.category == game_mods::Category::physx) continue;
        custom_game_ui::ModRow line;
        line.id = "link:" + text_encoding::utf8Lenient(rec.url);
        line.section = ModGroup::recommended;
        line.name = rec.label;
        line.status = categoryLabel(rec.category);
        if (!rec.serial.empty()) line.status += L" · " + scanned->profile.serial;
        else line.status += rec.url.find(L"nexusmods.com") != rec.url.npos ? L" · Nexus Mods" :
                            rec.url.find(L"github.com") != rec.url.npos ? L" · GitHub" : L"";
        line.method = tr(L"Polecane");
        line.action = tr(L"Otwórz link");
        line.recommended = true;
        line.url = rec.url;
        line.icon = 0xE734;
        line.detail = line.status;
        ((game || ps2) ? recommended : ui.mod_rows).push_back(std::move(line));
    }
    const auto group = [&](ModGroup id, std::wstring name, std::wstring summary, bool installed) {
        custom_game_ui::ModRow header;
        header.id = groupId(id);
        header.group = id;
        header.name = std::move(name);
        header.installed = installed;
        header.status = std::move(summary);
        header.action = ui.modOpen(id) ? tr(L"Zwiń") : tr(L"Rozwiń");
        ui.mod_rows.push_back(std::move(header));
    };
    if (scanned && !scanned->profile.options.empty()) {
        const auto& options = scanned->profile.options;
        const auto count = std::count_if(options.begin(), options.end(), [](const auto& o) { return o.enabled; });
        group(ModGroup::emulator, ps2 ? tr(L"Łatki PCSX2") : scanned->profile.format == emulator_mods::Format::cemu ?
              tr(L"Pakiety graficzne Cemu") : emulator_mods::patches(scanned->profile) ? tr(L"Łatki emulatora") : tr(L"Mody tej gry"), std::wstring(tr(L"Włączone")) + L"   " + std::to_wstring(count) +
              L" / " + std::to_wstring(options.size()) + L"   ·   " + (ps2 ? edition : scanned->profile.serial), count != 0);
    }
    if (scanned && scanned->profile.list_missing) {
        custom_game_ui::ModRow line;
        line.id = "patches";
        line.fetch_patches = true;
        line.name = ps2 ? tr(L"Łatki PCSX2") : tr(L"Łatki emulatora");
        line.status = tr(L"60 FPS, obraz panoramiczny i poprawki od twórców emulatora.");
        line.action = tr(L"Pobierz listę");
        ui.mod_rows.push_back(std::move(line));
    }
    if (scanned && !scanned->profile.options.empty() && ui.modOpen(ModGroup::emulator)) {
        const auto& options = scanned->profile.options;
        std::vector<size_t> order;
        for (size_t i = 0; i < options.size(); ++i) order.push_back(i);
        if (ps2) std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return pcsx2_ui::kind(options[a]) < pcsx2_ui::kind(options[b]);
        });
        for (const auto i : order) {
            const auto& option = options[i];
            custom_game_ui::ModRow line;
            line.id = "profile:" + std::to_string(i);
            line.section = ModGroup::emulator;
            line.profile_index = static_cast<int>(i);
            line.name = option.name;
            line.status = text_encoding::wideLenient(option.group);
            if (ps2) {
                const auto kind = pcsx2_ui::kind(option);
                if (kind != pcsx2_ui::Kind::other) {
                    const std::wstring effect = kind == pcsx2_ui::Kind::wide ? tr(L"Obraz panoramiczny 16:9") :
                        tr(L"Płynniejszy obraz, może zmienić tempo gry");
                    line.status = line.status.empty() ? effect : effect + L" · " + line.status;
                }
            }
            if (option.shared) line.status += std::wstring(L" · ") + tr(L"Kilka wydań");
            line.installed = option.enabled;
            line.method = option.enabled ? tr(L"Włączony") : tr(L"Wyłączony");
            line.action = confirms(line) ? tr(L"Potwierdź") : option.enabled ? tr(L"Wyłącz") : tr(L"Włącz");
            ui.mod_rows.push_back(std::move(line));
        }
    }
    if (ps2) for (auto& link : recommended) ui.mod_rows.push_back(std::move(link));
    // One mod's row, wherever it goes.
    std::vector<custom_game_ui::ModRow> active, graphics, scaling;
    const auto mods = modsPanelMods();
    for (size_t row = 0; row < mods.size(); ++row) {
        const auto mod = mods[row];
        custom_game_ui::ModRow line;
        line.name = game_mods::name(mod);
        line.id = "mod:" + std::string(game_mods::slug(mod));
        if (game) {
            const auto what = about(mod);
            line.icon = what.icon;
            line.detail = what.text;
            line.section = groupOf(mod);
        }
        const auto keep = [&](bool in_use) {
            auto& where = !game ? ui.mod_rows : in_use ? active : line.section == ModGroup::recommended ? recommended : line.section == ModGroup::graphics ? graphics : scaling;
            where.push_back(std::move(line));
        };
        line.install_index = static_cast<int>(row);
        line.recommended = mod == Mod::unhobblex;
        const auto list = game_mods::methods(mod);
        line.methods = list.size() > 1;
        if (const auto* method = game_mods::findMethod(mod, mods_.methods[modIndex(mod)])) line.method = tr(std::wstring(method->label).c_str());
        if (!scanned) {
            line.status = tr(L"Sprawdzanie folderu…");
            line.state = tr(L"Sprawdzanie…");
            line.action = tr(L"Zainstaluj");
            line.available = false;
            keep(false);
            continue;
        }
        const auto& state = scanned->state;
        const auto& installed = state[mod];
        line.installed = installed.present;
        line.removable = installed.present && installed.ours;
        std::wstring status;
        const bool own_dlss = mod == Mod::dlss && installed.present && !installed.ours; // The game's own DLSS.
        if (own_dlss) {
            status = tr(L"Pliki gry");
            if (!installed.version.empty()) status += L" · " + installed.version;
        } else if (installed.present) {
            status = installed.ours ? tr(L"Zainstalowany przez Launchme") : tr(L"Zainstalowany innym narzędziem");
            if (!installed.version.empty()) status += L" · " + installed.version;
            if (!installed.method.empty() && mod != Mod::dlss) status += L" · " + text_encoding::wideLenient(installed.method);
            if (!installed.detail.empty()) status += L" · " + installed.detail;
        } else status = tr(L"Nie zainstalowano");
        // What keeps a mod out of this game.
        if (mod == Mod::dlss && !state.has_dlss) { line.available = false; status = tr(L"Gra nie ma plików DLSS"); }
        if ((mod == Mod::dlss5 || mod == Mod::anr) && state.x86 && !installed.present) { line.available = false; status = tr(L"Tylko gry 64-bitowe"); }
        line.status = std::move(status);
        // The same, short: beside the name.
        line.state = !line.available ? line.status : !installed.present ? std::wstring{} : own_dlss ? line.status :
                     installed.ours ? std::wstring(tr(L"Zainstalowany")) : std::wstring(tr(L"Inne narzędzie"));
        if (installed.present && line.available && !own_dlss && !installed.version.empty() && mod != Mod::renodx) line.state += L" · " + installed.version;
        const auto& newest = mods_.newest[modIndex(mod)];
        const bool same_method = installed.method == mods_.methods[modIndex(mod)];
        line.current = installed.present && !newest.empty() && installed.version == newest && same_method;
        if (line.current && !mods_.emulator) line.state = std::wstring(tr(L"Najnowsza wersja")) + L" · " + newest;
        line.action = !installed.present ? tr(L"Zainstaluj") : installed.ours || own_dlss ? tr(L"Aktualizuj") : tr(L"Zastąp");
        if (line.recommended) {
            line.method = tr(L"Polecane");
            if (!installed.present) line.status = L"CPU PhysX · 0.0.1";
            else { line.recommended = false; line.method.clear(); line.action.clear(); }
        }
        if (!mods_.emulator && !line.recommended) {
            if (line.current) line.action.clear();
            else if (installed.present && installed.ours && !same_method && installed.version == newest) line.action = tr(L"Zmień");
        }
        if (confirms(line)) line.action = tr(L"Potwierdź");
        line.confirm_remove = mods_.remove_row == line.id;
        keep(installed.present && !own_dlss);
    }
    if (!game) return;
    if (!active.empty()) active.front().heading = tr(L"Aktywne");
    for (auto& line : active) ui.mod_rows.push_back(std::move(line));
    bool first = !active.empty();
    for (auto* rows : {&recommended, &graphics, &scaling}) {
        if (rows->empty()) continue;
        const auto id = rows->front().section;
        std::wstring names;
        for (const auto& line : *rows) names += (names.empty() ? L"" : L", ") + line.name;
        group(id, std::wstring(groupName(id)) + L"  ·  " + std::to_wstring(rows->size()), std::move(names), false);
        if (first) ui.mod_rows.back().heading = tr(L"Dostępne");
        first = false;
        if (ui.modOpen(id)) for (auto& line : *rows) ui.mod_rows.push_back(std::move(line));
    }
}

void Launcher::modsPanelNewest() {
    if (mods_.newest_asked || mods_.emulator) return;
    mods_.newest_asked = true;
    const auto alive = alive_;
    auto services = mod_services_ ? mod_services_(std::make_shared<std::atomic_bool>(false)) : game_mods::defaultServices([alive] { return !alive->load(); }, {});
    runOnWorker([fetch = std::move(services.fetch)] {
        namespace sources = game_mods::sources;
        std::array<std::wstring, game_mods::mod_count> newest;
        const auto text = [&](std::wstring_view url) {
            const auto response = fetch(std::wstring(url));
            return response.status == 200 ? std::string(response.body.begin(), response.body.end()) : std::string{};
        };
        const auto keep = [&](Mod mod, std::string version, std::string_view prefix = {}) {
            if (version.starts_with(prefix)) version.erase(0, prefix.size());
            if (game_mods::offered(mod)) newest[modIndex(mod)] = text_encoding::wideLenient(version);
        };
        keep(Mod::reshade, sources::reshadeSetup(text(sources::reshade_page)).version);
        if (const auto opti = sources::release(text(sources::optiscaler_latest))) keep(Mod::optiscaler, opti->tag, "v");
        keep(Mod::dlss, sources::dlss(text(sources::dlss_manifest), "dlss").version);
        if (game_mods::offered(Mod::anr)) if (const auto anr = sources::release(text(sources::anr_latest))) keep(Mod::anr, anr->tag, "FG-");
        return newest;
    }, [](Launcher& app, std::optional<std::array<std::wstring, game_mods::mod_count>> newest) {
        if (!newest) return;
        app.mods_.newest = std::move(*newest);
        app.modsPanelRefresh(false);
    });
}

std::vector<std::wstring> Launcher::modsPanelMethodLabels(int* chosen) const {
    std::vector<std::wstring> labels;
    const auto mods = modsPanelMods();
    const auto& ui = custom_editor_;
    if (chosen) *chosen = 0;
    if (ui.mod_row < 0 || ui.mod_row >= ui.modCount() || ui.mod_rows[ui.mod_row].install_index < 0) return labels;
    const auto mod = mods[static_cast<size_t>(ui.mod_rows[ui.mod_row].install_index)];
    const auto list = game_mods::methods(mod);
    for (size_t i = 0; i < list.size(); ++i) {
        labels.push_back(tr(std::wstring(list[i].label).c_str()));
        if (chosen && list[i].id == mods_.methods[modIndex(mod)]) *chosen = static_cast<int>(i);
    }
    return labels;
}

// A method picked from the row's list: kept for its install.
void Launcher::modsPanelChooseMethod(int index) {
    auto& ui = custom_editor_;
    const auto mods = modsPanelMods();
    if (!ui.mods() || ui.mod_row < 0 || ui.mod_row >= ui.modCount() || mods_.busy) return;
    if (ui.mod_rows[ui.mod_row].install_index < 0) return;
    const auto mod = mods[static_cast<size_t>(ui.mod_rows[ui.mod_row].install_index)];
    const auto list = game_mods::methods(mod);
    if (index < 0 || index >= static_cast<int>(list.size())) return;
    mods_.methods[modIndex(mod)] = std::string(list[static_cast<size_t>(index)].id);
    if (!mods_.confirm_row.empty() || !mods_.remove_row.empty()) ui.note.clear();
    modsPanelAskNothing();
    modsPanelRefresh(false);
}

void Launcher::modsPanelAction(bool remove) {
    auto& ui = custom_editor_;
    const auto mods = modsPanelMods();
    if (!ui.mods() || mods_.busy || ui.mod_row < 0 || ui.mod_row >= ui.modCount()) return;
    const auto line = ui.mod_rows[static_cast<size_t>(ui.mod_row)]; // Its own: the rows may be made again below.
    const auto found = mods_.scanned.find(mods_.key);
    if (found == mods_.scanned.end() && (line.group == ModGroup::none || mods_.rows_scanned)) { navigationBoundary(); return; } // Still scanning.
    if (remove && !line.removable) return;
    if (!remove && line.action.empty()) { navigationBoundary(); return; }
    if (line.group != ModGroup::none) {
        ui.openMods(line.group, !ui.modOpen(line.group));
        modsPanelAskNothing();
        ui.note.clear();
        modsPanelRefresh(false);
        audio_.navigate();
        return;
    }
    if (!line.url.empty()) { const auto url = line.url; openGlanceBrowser(url); return; }
    if (line.fetch_patches) {
        ui.note.clear();
        ui.mod_busy = mods_.busy = true;
        const auto key = mods_.key;
        const auto generation = mods_.scan_generation;
        runOnWorker([profile = found->second.profile, query = found->second.query, lists = modsData() / "emulator-patches"] {
            const auto services = game_mods::defaultServices({}, {});
            const bool got = emulator_mods::fetchPatches(profile, {services.download, services.extract7z}, lists);
            return std::pair{got, emulator_mods::read(query, emulator_saves::systemEnvironment(), true, lists)};
        }, [key, generation](Launcher& app, std::optional<std::pair<bool, emulator_mods::Profile>> result) {
            app.mods_.busy = false;
            const bool got = result && result->first;
            const bool any = got && !result->second.options.empty();
            auto current = app.mods_.scanned.find(key);
            if (generation == app.mods_.scan_generation && current != app.mods_.scanned.end() && result) current->second.profile = std::move(result->second);
            else app.forgetModScans(key);
            if (key == app.mods_.key && app.custom_editor_.open) {
                app.custom_editor_.note_failed = !got;
                app.custom_editor_.note = !got ? tr(L"Nie udało się pobrać listy łatek. Spróbuj ponownie później.") :
                    any ? tr(L"Lista pobrana. Wybierz łatki tej gry.") : tr(L"Lista pobrana. Dla tej gry nie ma w niej łatek.");
                if (any) app.custom_editor_.openMods(ModGroup::emulator, true);
            }
            app.modsPanelRefresh(false);
        });
        modsPanelRefresh(false);
        return;
    }
    if (line.profile_index >= 0) {
        if (const auto* session = tileSession(mods_game_); session && (session->running() || session->frozen())) {
            ui.note_failed = true;
            ui.note = tr(L"Zamknij emulator przed zmianą modów.");
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        const auto& profile = found->second.profile;
        if (static_cast<size_t>(line.profile_index) >= profile.options.size()) return;
        const auto warning = profileWarning(profile, static_cast<size_t>(line.profile_index));
        if (!warning.empty() && (mods_.confirm_row != line.id || mods_.confirmed_warning != warning)) {
            mods_.confirmed_warning = ui.note = warning;
            mods_.confirm_row = line.id;
            ui.note_failed = true;
            audio_.context();
            modsPanelRefresh(false);
            return;
        }
        modsPanelAskNothing();
        mods_.confirmed_warning.clear();
        ui.note.clear();
        ui.mod_busy = mods_.busy = true;
        const auto key = mods_.key;
        const auto generation = mods_.scan_generation;
        runOnWorker([profile, query = found->second.query, index = line.profile_index, lists = modsData() / "emulator-patches"] {
            const bool saved = emulator_mods::toggle(profile, static_cast<size_t>(index));
            return std::pair{saved, emulator_mods::read(query, emulator_saves::systemEnvironment(), true, lists)};
        }, [key, generation](Launcher& app, std::optional<std::pair<bool, emulator_mods::Profile>> result) {
            app.mods_.busy = false;
            auto current = app.mods_.scanned.find(key);
            if (generation == app.mods_.scan_generation && current != app.mods_.scanned.end() && result)
                current->second.profile = std::move(result->second);
            else app.forgetModScans(key);
            if (key == app.mods_.key && app.custom_editor_.open) {
                app.custom_editor_.note_failed = !result || !result->first;
                app.custom_editor_.note = app.custom_editor_.note_failed ? tr(L"Profil zmienił się lub jest niedostępny. Sprawdź ponownie.") :
                    tr(L"Zapisano w profilu gry. Uruchom grę ponownie.");
            }
            app.modsPanelRefresh(false);
        });
        return;
    }
    if (line.install_index < 0 || line.install_index >= static_cast<int>(mods.size())) return;
    const auto mod = mods[static_cast<size_t>(line.install_index)];
    if (!remove && !line.available) { ui.note = line.status; ui.note_failed = true; navigationBoundary(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (remove && mods_.remove_row != line.id) { // Asked twice: the files go back to what they were.
        mods_.remove_row = line.id;
        ui.note = std::wstring(tr(L"Naciśnij „Usuń” jeszcze raz, by usunąć ")) + game_mods::name(mod) + tr(L" z gry.");
        game_mods::Request removal;
        removal.mod = mod;
        removal.remove = true;
        const auto warning = game_mods::overlap(removal, found->second.state);
        if (!warning.empty()) ui.note = warning;
        ui.note_failed = false;
        audio_.context();
        modsPanelRefresh(false);
        return;
    }
    game_mods::Request request;
    request.mod = mod;
    request.remove = remove;
    request.method = mods_.methods[modIndex(mod)];
    request.target = found->second.target;
    request.reshade_method = mods_.methods[modIndex(Mod::reshade)];
    request.reshade_key = settings_.reshade_key;
    const auto& opti = mods_.methods[modIndex(Mod::optiscaler)];
    request.optiscaler_method = opti == "winmm.dll" || opti == "version.dll" ? opti : std::string("dxgi.dll");
    if (mods_.confirm_row == line.id && !remove) {
        request.allow_anticheat = mods_.anticheat_confirmed || mods_.confirmed_warning.empty();
        request.confirmed_warning = mods_.confirmed_warning;
    }
    mods_.anticheat_confirmed = request.allow_anticheat;
    mods_.remove_row.clear();
    mods_.busy = true;
    ui.mod_busy = true;
    const auto generation = ++mods_.job_generation;
    mods_.job_key = mods_.key;
    mods_.job_game = mods_game_;
    mods_.job_overrides = game_mods::overridesUnder(modsData(), request.target.root, true);
    mods_.job_root = request.target.root;
    mods_.cancel = std::make_shared<std::atomic_bool>(false);
    ui.note = std::wstring(remove ? tr(L"Usuwanie: ") : tr(L"Instalowanie: ")) + game_mods::name(mod) + L"…";
    ui.note_failed = false;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
    const auto alive = alive_;
    const auto window = hwnd_;
    const auto cancel = mods_.cancel;
    const auto post = [alive, window](std::function<void(Launcher&)> run) {
        if (!alive->load()) return;
        auto message = std::make_unique<RemoteMessage>();
        message->run = std::move(run);
        if (PostMessageW(window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    };
    auto services = mod_services_ ? mod_services_(cancel) :
        game_mods::defaultServices([alive, cancel] { return !alive->load() || cancel->load(); },
                                   [post, generation](std::wstring_view text) {
                                       post([generation, text = std::wstring(text)](Launcher& app) {
                                           if (generation != app.mods_.job_generation || !app.custom_editor_.open || app.mods_.key != app.mods_.job_key) return;
                                           app.custom_editor_.note = text;
                                           app.custom_editor_.note_failed = false;
                                           InvalidateRect(app.hwnd_, nullptr, FALSE);
                                       });
                                   });
    const auto data = modsData();
    if (mods_wait_) { modsJobDone(generation, mod, remove, game_mods::apply(request, data, services)); return; }
    const bool started = work_.start([post, generation, mod, remove, request = std::move(request), data, services = std::move(services)] {
        auto outcome = game_mods::apply(request, data, services);
        post([generation, mod, remove, outcome = std::move(outcome)](Launcher& app) mutable { app.modsJobDone(generation, mod, remove, std::move(outcome)); });
    });
    if (!started) modsJobDone(generation, mod, remove, game_mods::Outcome{game_mods::Problem::failed, tr(L"Nie udało się.")});
}

void Launcher::modsJobDone(uint64_t generation, Mod mod, bool remove, game_mods::Outcome outcome) {
    if (generation != mods_.job_generation) return;
    mods_.busy = false;
    mods_.cancel.reset();
    auto& ui = custom_editor_;
    const bool shown = ui.open && ui.mods_offered && !mods_.key.empty() && mods_.key == mods_.job_key; // Not another game's panel.
    const bool confirm = outcome.problem == game_mods::Problem::anticheat || outcome.problem == game_mods::Problem::conflict;
    mods_.confirm_row.clear();
    mods_.confirmed_warning.clear();
    if (shown && confirm) {
        mods_.confirm_row = "mod:" + std::string(game_mods::slug(mod));
        if (outcome.problem == game_mods::Problem::conflict) mods_.confirmed_warning = outcome.message;
    }
    const auto key = mods_.key;
    if (!confirm) forgetModScans({});
#ifndef _WIN32
    // Steam starts its games itself: what Proton does not load on its own goes into Steam's launch options.
    if (outcome.ok() && mods_.job_game.source == GameSource::steam)
        steamGameOverrides(mods_.job_game, game_mods::overridesUnder(modsData(), mods_.job_root, true), mods_.job_overrides);
#endif
    if (!confirm)
        showNotification(outcome.ok() ? NotificationKind::download : NotificationKind::error,
                         std::wstring(game_mods::name(mod)) + (remove ? tr(L" · usuwanie") : tr(L" · instalacja")), outcome.message);
    audio_.context();
    if (!shown) { modsPanelRefresh(false); InvalidateRect(hwnd_, nullptr, FALSE); return; } // Another game's panel: no longer busy.
    ui.mod_busy = false;
    ui.note = std::move(outcome.message);
    ui.note_failed = !outcome.ok();
    if (!confirm) mods_.adopted = false; // Adopt an installed method only after the operation.
    if (!key.empty() && !mods_.scanned.contains(key)) requestModScan(mods_game_);
    modsPanelRefresh(false);
}

void Launcher::modsPanelOpenFolder() {
    auto& ui = custom_editor_;
    const auto found = mods_.scanned.find(mods_.key);
    if (!ui.mods() || found == mods_.scanned.end()) return;
    const auto& profile = found->second.profile;
    const auto& folder = profile.folder.empty() ? found->second.target.folder : profile.folder;
    std::error_code ec;
    bool shown = false;
    if (folder.is_absolute() && !profile.folder.empty()) std::filesystem::create_directories(folder, ec);
    if (!ec && folder.is_absolute() && std::filesystem::is_directory(folder, ec)) {
        if (reveal_download_) shown = reveal_download_(folder);
        else shown = execute_(hwnd_, GameAction{folder.wstring(), {}, {}, ActionKind::open_client}) > 32;
    }
    if (!shown) { ui.note = tr(L"Nie można otworzyć folderu"); ui.note_failed = true; }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::modsPanelFolder() {
    auto& ui = custom_editor_;
    if (!ui.mods() || mods_.busy || mods_.key.empty()) return;
    if (mods_.emulator) { modsPanelOpenFolder(); return; }
    const auto found = mods_.scanned.find(mods_.key);
    const auto initial = found == mods_.scanned.end() ? std::filesystem::path{} : found->second.target.folder;
    const auto apply = [this, key = mods_.key](const std::filesystem::path& picked) {
        if (picked.empty() || key != mods_.key) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
        // The program's own folder again: no choice to keep.
        const auto& game = mods_game_;
        if (game.executable.is_absolute() && game.executable.parent_path() == picked) library_state_.mod_folders.erase(key);
        else library_state_.mod_folders[key] = picked.wstring();
        library_state_dirty_ = true;
        saveLibraryPreferences();
        mods_.adopted = false;
        custom_editor_.note.clear();
        modsPanelRefresh(true);
    };
    if (pick_path_) {
        const auto picked = pick_path_(hwnd_, true, initial);
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        apply(picked);
        return;
    }
    file_browser::Request request;
    request.mode = file_browser::Mode::folder;
    request.title = tr(L"Folder programu gry");
    request.initial = initial;
    request.native = [this, initial] { return pickGamePath(hwnd_, true, initial); };
    openFileBrowser(std::move(request), apply);
}

void Launcher::customEditorTabStep(int step) {
    auto& ui = custom_editor_;
    if (!ui.open || !ui.tabs()) return;
    std::array<custom_game_ui::Tab, custom_game_ui::max_tabs> order{};
    const int count = ui.tabOrder(order);
    const auto at = static_cast<int>(std::find(order.begin(), order.begin() + count, ui.tab) - order.begin());
    const int next = at + step;
    if (next < 0 || next >= count) { navigationBoundary(); return; }
    customEditorTab(order[static_cast<size_t>(next)]);
}
