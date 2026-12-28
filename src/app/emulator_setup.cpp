// Ustawienia → Biblioteka → Emulacja → Konfiguracja emulacji: a card in five steps. The player either has a set
// of folders (ES-DE, EmuDeck, RetroDECK), which Launchme then uses as it is, or lets Launchme make one:
// emulators from their own projects, a folder per console and the player's own BIOS files recognised by their
// checksums. Nothing is changed on the disk before "Zainstaluj". BIOS files are never downloaded.
#include "launcher.hpp"
#include "first_steps.hpp"
#include "../library/emulators.hpp"
#include "../library/system_logos.hpp"
#include "../platform/file_dialog.hpp"
#include "../platform/file_listing.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"
#include "../ui/file_browser_view.hpp"

#include <algorithm>

using namespace recomps_ui;
using launcher_state::EmulatorSetup;
using WizardStep = EmulatorSetup::Step;
using Origin = EmulatorSetup::Origin;

namespace {
constexpr int cores_row = 1000;
std::filesystem::path setupConfig() { return userConfigDirectory() / L"emulators"; }
std::wstring nameOf(std::wstring_view id) { const auto* info = emulators::find(id); return info ? std::wstring(info->name) : std::wstring(id); }
bool isArm() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return true;
#else
    return false;
#endif
}
std::wstring problem(recomp::Error error) {
    switch (error) {
    case recomp::Error::none: case recomp::Error::cancelled: return {};
    case recomp::Error::network: return tr(L"Nie udało się pobrać. Sprawdź połączenie.");
    case recomp::Error::unavailable: return tr(L"Projekt nie udostępnia teraz tego pliku.");
    case recomp::Error::checksum: return tr(L"Pobrany plik jest inny niż wydany. Nic nie zostało zainstalowane.");
    case recomp::Error::blocked: return tr(L"Skan uznał ten plik za szkodliwy. Launcher go nie zainstaluje.");
    case recomp::Error::space: return tr(L"Za mało miejsca na dysku.");
    case recomp::Error::storage: return tr(L"Nie udało się zapisać plików. Sprawdź folder i uprawnienia.");
    default: return tr(L"Nie udało się rozpakować pobranego pliku.");
    }
}
// "~/Emulation" for a folder in the player's own (macOS, Linux); a whole path elsewhere.
std::wstring shownPath(const std::filesystem::path& folder, const EmulatorSetup& setup) {
    const auto& home = setup.found ? setup.found->environment.home : std::filesystem::path{};
    if (setup.found && !setup.found->environment.windows && !home.empty())
        if (const auto inside = folder.lexically_relative(home); !inside.empty() && *inside.begin() != "..") return L"~/" + inside.generic_wstring();
    return folder.wstring();
}
// The consoles an emulator of the list is for; RetroArch's many by a few of the best known.
std::vector<std::wstring> consoleLogos(std::wstring_view emulator) {
    static constexpr std::pair<std::wstring_view, std::wstring_view> known[] = {
        {L"retroarch", L"nes"}, {L"retroarch", L"snes"}, {L"retroarch", L"megadrive"}, {L"duckstation", L"psx"}, {L"pcsx2", L"ps2"}, {L"rpcs3", L"ps3"},
        {L"ppsspp", L"psp"}, {L"vita3k", L"psvita"}, {L"shadps4", L"ps4"}, {L"dolphin", L"gc"}, {L"dolphin", L"wii"}, {L"cemu", L"wiiu"}, {L"melonds", L"nds"},
        {L"azahar", L"n3ds"}, {L"xemu", L"xbox"}, {L"xenia", L"xbox360"}, {L"xenia_canary", L"xbox360"}};
    std::vector<std::wstring> logos;
    for (const auto& [id, folder] : known) if (id == emulator) logos.push_back(system_logos::file(folder, emulation_scan::platformForSystem(folder)));
    return logos;
}
const wchar_t* firmwarePage(bool vita) {
    return vita ? L"https://www.playstation.com/en-us/support/hardware/psvita/system-software/" : L"https://www.playstation.com/en-us/support/hardware/ps3/system-software/";
}
}

recomps_ui::Layout Launcher::emuSetupLayout() const { const auto view = renderer_.viewport(); return {view.width, view.height, 0.26f}; }

// An emulator that is here: found by itself, or installed by Launchme.
const emulators::Found* Launcher::emuSetupFound(std::wstring_view id) const {
    const auto* found = emu_setup_.found ? emu_setup_.found->found(id) : nullptr;
    return found && found->found() ? found : nullptr;
}
bool Launcher::emuSetupUses(std::wstring_view id) const { return emu_setup_.chosen.contains(std::wstring(id)) || emuSetupFound(id); }

void Launcher::openEmulatorSetup() {
    auto& w = emu_setup_;
    w.ui.open = true; w.ui.tone = 0x3A5BA0;
    if (!w.plan) { // Not in the middle of its work: from the beginning, with this computer read again.
        w.found = nullptr; w.result.reset(); w.finished.clear();
        w.chosen.clear(); w.cores = false;
        w.step = WizardStep::start;
        w.looking = true; w.wanted = -1;
        runOnWorker([environment = emulation_environment_, own = emulator_setup::installed(setupConfig())] {
            auto computer = environment ? environment() : emulation_scan::systemEnvironment();
            computer.own = own;
            return std::make_shared<const emulation_scan::Setup>(emulation_scan::load(computer, {}, {}));
        }, [](Launcher& app, auto setup) {
            auto& w = app.emu_setup_;
            w.looking = false;
            if (setup) w.found = std::move(*setup);
            const int wanted = std::exchange(w.wanted, -1);
            if (!w.ui.open || w.step != WizardStep::start) return;
            if (wanted < 0) w.ui.focus = -2;
            app.composeEmulatorSetup();
            if (wanted >= 0 && w.found) app.emuSetupAct(Act::option, wanted);
        });
    }
    audio_.context();
    emuSetupStep(w.step);
}

void Launcher::closeEmulatorSetup() {
    auto& w = emu_setup_;
    if (w.search_cancel) w.search_cancel->store(true);
    w.ui.open = false;
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::emuSetupStep(WizardStep step) {
    auto& w = emu_setup_;
    w.step = step;
    w.ui.focus = -2; w.ui.hover = -2; w.ui.first = 0; ++w.ui.shown;
    composeEmulatorSetup();
}

// The layout is chosen: what is offered from here follows from it.
void Launcher::emuSetupChoose(Origin origin, std::filesystem::path roms) {
    auto& w = emu_setup_;
    w.origin = origin;
    if (origin == Origin::launchme) {
        // The same folder again when Launchme made it before.
        if (w.base.empty()) {
            const auto home = w.found ? w.found->environment.home : std::filesystem::path{};
            w.base = settings_.emulation_roms.filename() == L"roms" ? settings_.emulation_roms.parent_path() : home / L"Emulation";
        }
        w.roms = w.base / L"roms";
    } else { w.roms = std::move(roms); w.base = w.roms.parent_path(); }
    w.chosen.clear();
    for (const auto& offer : emulator_setup::offers(recomp::hostSystem()))
        if (offer.on && !emuSetupFound(offer.emulator) && origin == Origin::launchme) w.chosen.insert(std::wstring(offer.emulator));
    w.cores = false;
    if (w.found && emuSetupFound(L"retroarch"))
        w.cores = std::any_of(w.found->rules.begin(), w.found->rules.end(), [&](const auto& rule) { return emulation_scan::coreMissing(rule, *w.found); });
    if (!bios_scanned_) refreshBiosIndex();
    emuSetupStep(origin == Origin::retrodeck ? WizardStep::bios : WizardStep::systems); // RetroDECK brings its emulators.
}

void Launcher::composeEmulatorSetup() {
    auto& w = emu_setup_;
    auto& ui = w.ui;
    if (!ui.open) return;
    ui.rows.clear(); ui.buttons.clear(); ui.status.clear();
    ui.failed = false; ui.notice = true; ui.progress = -1;
    ui.stage = Stage::files;
    ui.rail = {tr(L"Układ"), tr(L"Emulatory"), tr(L"Pliki BIOS"), tr(L"Instalacja"), tr(L"Gotowe")};
    ui.rail_at = static_cast<int>(w.step);
    ui.eyebrow = tr(L"Konfiguracja emulacji");
    const auto system = recomp::hostSystem();
    int first = -1; // What the focus starts on: a button, unless the step is a choice.
    switch (w.step) {
    case WizardStep::start: {
        ui.title = tr(L"Od czego zaczynamy?");
        ui.subtitle = tr(L"Launchme użyje Twoich folderów albo przygotuje wszystko od zera.");
        const auto* paths = w.found ? &w.found->paths : nullptr;
        const bool deck = paths && paths->origin == L"RetroDECK", have = paths && !paths->roms.empty() && !deck;
        ui.rows.push_back({Act::option, 0, tr(L"Launchme przygotuje wszystko"), tr(L"Emulatory z oficjalnych stron, foldery na gry i Twoje BIOS-y na miejscu"), {}, Mark::none, false});
        Row existing{Act::option, 1, tr(L"Mam już ES-DE albo EmuDeck"), have ? paths->origin + L"  ·  " + shownPath(paths->roms, w) : std::wstring(tr(L"Wskaż folder z grami, a Launchme użyje tego samego układu")), {}, Mark::none, false};
        if (have) existing.chips.push_back(tr(L"Znaleziono"));
        ui.rows.push_back(std::move(existing));
        if (system == recomp::System::gnu_linux) {
            Row row{Act::option, 2, tr(L"Mam RetroDECK"), deck ? shownPath(paths->roms, w) : std::wstring(tr(L"Wskaż folder z grami RetroDECK")), {}, Mark::none, false};
            if (deck) row.chips.push_back(tr(L"Znaleziono"));
            ui.rows.push_back(std::move(row));
        }
        if (w.looking && w.wanted >= 0)
            for (auto& row : ui.rows) if (row.index == w.wanted) row.chips = {tr(L"Sprawdzam…")};
        if (w.looking) { ui.status = tr(L"Sprawdzam, co już masz na komputerze…"); ui.progress = -2; }
        first = focus_rows + (have ? 1 : deck ? 2 : 0);
        break;
    }
    case WizardStep::systems: {
        ui.title = tr(L"Które konsole?");
        ui.subtitle = tr(L"Każdy emulator pobierze się ze strony swojego projektu.");
        ui.rows.push_back({Act::root, 0, w.origin == Origin::launchme ? tr(L"Folder emulacji") : tr(L"Folder z grami"), shownPath(w.origin == Origin::launchme ? w.base : w.roms, w), {tr(L"Zmień")}, Mark::none, false});
        const auto offers = emulator_setup::offers(system);
        for (size_t i = 0; i < offers.size(); ++i) {
            const auto id = std::wstring(offers[i].emulator);
            const auto* found = emuSetupFound(id);
            const bool ours = found && found->via == emulators::Via::launchme;
            Row row{Act::option, static_cast<int>(i), tr(offers[i].systems), nameOf(id), {}, w.chosen.contains(id) ? Mark::on : Mark::off, false};
            if (found && !ours) { row.act = Act::none; row.mark = Mark::good; row.chips.push_back(tr(L"Masz go")); }
            row.logos = consoleLogos(id);
            if (ours) row.note += L"  ·  " + std::wstring(tr(L"zainstalowany, włącz, aby sprawdzić aktualizację"));
            ui.rows.push_back(std::move(row));
            if (id == L"retroarch" && found && w.found && std::any_of(w.found->rules.begin(), w.found->rules.end(), [&](const auto& rule) { return emulation_scan::coreMissing(rule, *w.found); }))
                ui.rows.push_back({Act::option, cores_row, tr(L"Brakujące rdzenie RetroArch"), tr(L"Bez nich część starszych konsol się nie uruchomi"), {}, w.cores ? Mark::on : Mark::off, false});
        }
        ui.buttons.push_back({Act::start, tr(L"Dalej"), true});
        ui.buttons.push_back({Act::back, tr(L"Wstecz")});
        first = 0;
        break;
    }
    case WizardStep::bios: {
        ui.title = tr(L"Twoje pliki BIOS");
        ui.subtitle = tr(L"Niektóre konsole wymagają BIOS-u zgranego z własnego sprzętu.");
        // What is known on the disk, with what the search has just found.
        auto index = bios_index_;
        for (const auto& file : w.bios) { emulation_bios::IndexedFile entry; entry.path = std::filesystem::path(text_encoding::wideLenient(file.known->name)); entry.size = file.known->size; entry.md5 = file.known->md5; index.files.push_back(std::move(entry)); }
        std::vector<std::string> systems;
        for (const auto& need : emulation_bios::requirements()) if (need.system_folder != "switch" && std::find(systems.begin(), systems.end(), need.system_folder) == systems.end()) systems.push_back(need.system_folder);
        size_t ready = 0;
        for (const auto& name : systems) {
            const auto folder = text_encoding::wideLenient(name);
            const auto* rule = w.found ? w.found->forSystem(folder) : nullptr;
            if (!rule || std::none_of(rule->emulators.begin(), rule->emulators.end(), [&](const auto& id) { return (id == L"retrodeck" && w.origin == Origin::retrodeck) || emuSetupUses(id); })) continue;
            const auto status = emulation_bios::checkSystem(name, index);
            const bool optional = status.missing_required.empty() && !status.missing_optional.empty();
            std::wstring missing;
            for (const auto& label : status.missing_required.empty() ? status.missing_optional : status.missing_required) missing += (missing.empty() ? L"" : L", ") + label;
            Row row{Act::none, 0, name == "segacd" ? std::wstring(L"Sega CD") : emulationSystemTitle(folder), missing.empty() ? std::wstring(tr(L"Komplet")) : missing, {}, missing.empty() ? Mark::good : Mark::waiting, false};
            row.logos.push_back(system_logos::file(folder, emulation_scan::platformForSystem(folder)));
            if (optional) row.chips.push_back(tr(L"Opcjonalne"));
            ready += missing.empty() ? 1 : 0;
            ui.rows.push_back(std::move(row));
        }
        std::stable_partition(ui.rows.begin(), ui.rows.end(), [](const Row& row) { return row.chips.empty(); }); // What is needed before what only helps.
        for (const bool vita : {false, true}) {
            if (!emuSetupUses(vita ? L"vita3k" : L"rpcs3")) continue;
            const auto pup = std::find_if(w.firmware.begin(), w.firmware.end(), [&](const auto& file) { return emulation_bios::firmwareSystem(file) == (vita ? "psvita" : "ps3"); });
            const bool have = pup != w.firmware.end();
            Row row{have ? Act::none : Act::page, vita ? 1 : 0, vita ? tr(L"PS Vita: oprogramowanie konsoli") : tr(L"PlayStation 3: oprogramowanie konsoli"),
                    have ? pup->filename().wstring() : std::wstring(tr(L"Pobierz je ze strony Sony, potem naciśnij Znajdź")), {}, have ? Mark::good : Mark::empty, false};
            if (!have) row.chips.push_back(tr(L"Strona Sony"));
            ready += have ? 1 : 0;
            ui.rows.push_back(std::move(row));
        }
        const auto seen = tr(L"Sprawdzone pliki: ") + std::to_wstring(w.search_seen);
        if (w.searching) {
            ui.status = (w.searched_in.empty() ? std::wstring(tr(L"Szukam w Pobranych, Dokumentach, na pulpicie i w folderze emulacji…")) : tr(L"Szukam w: ") + shownPath(w.searched_in, w)) +
                        (w.search_seen ? L"  ·  " + seen : std::wstring{});
            ui.progress = -2;
        }
        else if (w.searched && w.bios.empty() && w.firmware.empty())
            ui.status = w.searched_in.empty() ? tr(L"Nie znaleziono znanych plików. Wskaż folder, w którym je trzymasz, albo zrób to później.")
                                              : tr(L"Brak znanych plików w: ") + shownPath(w.searched_in, w) + L"  ·  " + seen + L". " + tr(L"Szukam też w podfolderach i plikach ZIP, bez 7z i RAR.");
        else if (w.searched) ui.status = tr(L"Rozpoznane pliki: ") + std::to_wstring(w.bios.size() + w.firmware.size()) + L". " + tr(L"Trafią do właściwych folderów, oryginały zostaną u Ciebie.");
        else ui.status = tr(L"Launchme nie pobiera BIOS-ów. Rozpozna Twoje pliki po sumie kontrolnej, także pod inną nazwą, w podfolderach i w archiwach ZIP (7z i RAR rozpakuj).");
        const bool all = ready == ui.rows.size();
        ui.buttons.push_back({Act::input, tr(L"Znajdź moje pliki"), !all && !w.searched, false, !w.searching});
        ui.buttons.push_back({Act::folder, tr(L"Wskaż folder"), false, false, !w.searching});
        ui.buttons.push_back({Act::start, w.origin == Origin::retrodeck || w.chosen.empty() ? tr(L"Zakończ") : tr(L"Zainstaluj"), all || w.searched, false, !w.searching});
        ui.buttons.push_back({Act::back, tr(L"Wstecz")});
        first = all || w.searched ? 2 : 0;
        break;
    }
    case WizardStep::running: {
        ui.title = tr(L"Instaluję emulatory");
        ui.subtitle = shownPath(w.base, w);
        const auto& plan = *w.plan;
        const bool cores = !plan.cores.empty(), files = w.event.part == emulator_setup::Part::files;
        const size_t total = plan.emulators.size() + (cores ? 1 : 0) + 1;
        const size_t now = w.event.part == emulator_setup::Part::emulator ? w.event.index : files ? total - 1 : plan.emulators.size();
        const auto& progress = w.event.progress;
        const float share = progress.total ? static_cast<float>(std::min(1.0, static_cast<double>(progress.done) / static_cast<double>(progress.total))) : 0.0f;
        for (size_t i = 0; i < plan.emulators.size(); ++i) {
            Row row{Act::none, 0, nameOf(plan.emulators[i]), {}, {}, i < now ? Mark::good : i == now ? Mark::checking : Mark::waiting, false};
            if (i == now) row.note = progress.phase == recomp::Phase::download ? tr(L"Pobieranie") : tr(L"Rozpakowywanie");
            if (const auto ended = w.finished.find(plan.emulators[i]); ended != w.finished.end() && ended->second != recomp::Error::none) { row.mark = Mark::bad; row.note = problem(ended->second); }
            ui.rows.push_back(std::move(row));
        }
        if (cores) ui.rows.push_back({Act::none, 0, tr(L"Rdzenie RetroArch"), now == plan.emulators.size() && !files ? std::to_wstring(w.event.index + 1) + L" / " + std::to_wstring(plan.cores.size()) : std::wstring{}, {},
                                      files ? Mark::good : now == plan.emulators.size() ? Mark::checking : Mark::waiting, false});
        ui.rows.push_back({Act::none, 0, tr(L"Foldery i pliki BIOS"), {}, {}, files ? Mark::checking : Mark::waiting, false});
        ui.progress = std::clamp((static_cast<float>(now) + share) / static_cast<float>(total), 0.0f, 1.0f);
        ui.status = ui.rows[std::min(now, ui.rows.size() - 1)].title + L"  ·  " + std::to_wstring(static_cast<int>(ui.progress * 100)) + L"%";
        ui.buttons.push_back({Act::hide, tr(L"Działaj w tle"), true});
        ui.buttons.push_back({Act::cancel, tr(L"Anuluj"), false, false, !w.cancel || !w.cancel->load()});
        const auto layout = emuSetupLayout(); // The list follows the work.
        ui.first = std::clamp(static_cast<int>(now) - 1, 0, layout.lastFirst(ui));
        first = 0;
        break;
    }
    case WizardStep::done: {
        const bool stopped = w.result && w.result->cancelled;
        ui.title = stopped ? tr(L"Zatrzymano") : tr(L"Emulacja gotowa");
        ui.subtitle = stopped ? tr(L"To, co zdążyło się zainstalować, zostaje.") : tr(L"Zostało już tylko wrzucić gry.");
        if (w.result) for (const auto& [id, error] : w.result->emulators)
            if (error != recomp::Error::none && error != recomp::Error::cancelled) ui.rows.push_back({Act::none, 0, nameOf(id), problem(error), {}, Mark::bad, false});
        const bool failed = !ui.rows.empty();
        if (failed && !stopped) { ui.title = tr(L"Nie wszystko się udało"); ui.subtitle = tr(L"Resztę możesz spróbować pobrać jeszcze raz."); }
        ui.rows.push_back({Act::folder, 0, tr(L"Wrzuć gry do folderów"), tr(L"Każda konsola ma swój, np. snes, psx, ps2"), {tr(L"Otwórz folder")}, Mark::none, false});
        for (const bool vita : {false, true}) {
            const auto* program = emuSetupFound(vita ? L"vita3k" : L"rpcs3");
            const auto pup = std::find_if(w.firmware.begin(), w.firmware.end(), [&](const auto& file) { return emulation_bios::firmwareSystem(file) == (vita ? "psvita" : "ps3"); });
            if (program && pup != w.firmware.end())
                ui.rows.push_back({Act::installer, vita ? 1 : 0, vita ? tr(L"Zainstaluj oprogramowanie PS Vita") : tr(L"Zainstaluj oprogramowanie PlayStation 3"), nameOf(program->id) + L"  ·  " + pup->filename().wstring(), {tr(L"Zainstaluj")}, Mark::none, false});
        }
        ui.rows.push_back({Act::none, 0, tr(L"Pierwsze uruchomienie"), tr(L"Niektóre emulatory raz zapytają o język i pada"), {}, Mark::none, false});
        ui.rows.push_back({Act::none, 0, tr(L"Gry pojawią się same"), tr(L"Launchme sprawdza foldery przy każdym starcie"), {}, Mark::none, false});
        if (w.result && w.result->cores_missing) ui.status = tr(L"Rdzenie RetroArch, których nie udało się pobrać: ") + std::to_wstring(w.result->cores_missing);
        ui.buttons.push_back({Act::later, tr(L"Gotowe"), !failed && !stopped});
        if (failed || stopped) ui.buttons.insert(ui.buttons.begin(), {Act::retry, tr(L"Spróbuj ponownie"), true});
        ui.buttons.push_back({Act::page, tr(L"Szukaj gier teraz")});
        first = 0;
        break;
    }
    }
    if (ui.focus == -2 || (ui.focus >= focus_rows ? ui.focus - focus_rows >= static_cast<int>(ui.rows.size()) : ui.focus >= static_cast<int>(ui.buttons.size()))) ui.focus = first;
    emuSetupLayout().reveal(ui);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The player's folders are read for BIOS files; `folder`: only that one.
void Launcher::emuSetupSearch(std::filesystem::path folder) {
    auto& w = emu_setup_;
    if (w.searching) return;
    std::vector<std::filesystem::path> roots;
    w.searched_in = folder; w.search_seen = 0;
    if (!folder.empty()) roots.push_back(std::move(folder));
    else if (emulation_environment_) roots = {w.base}; // Tests: never this computer's own folders.
    else roots = {w.base / L"bios", w.roms / L"bios", file_listing::knownFolder(file_listing::Known::downloads), file_listing::knownFolder(file_listing::Known::documents), file_listing::knownFolder(file_listing::Known::desktop)};
    w.searching = true;
    w.search_cancel = std::make_shared<std::atomic_bool>(false);
    if (!runOnWorker([roots = std::move(roots), cancel = w.search_cancel, alive = alive_, post = uiPost()] {
                         return emulation_bios::search(roots, [&] { return cancel->load() || !alive->load(); }, [&, told = uint64_t{0}](size_t seen) mutable {
                             if (const auto now = GetTickCount64(); now - told >= 200) told = now; else return;
                             post([seen, cancel](Launcher& app) {
                                 auto& w = app.emu_setup_;
                                 if (!w.searching || w.search_cancel != cancel) return;
                                 w.search_seen = seen;
                                 if (w.ui.open && w.step == WizardStep::bios) app.composeEmulatorSetup();
                             });
                         });
                     },
                     [](Launcher& app, std::optional<emulation_bios::Search> found) {
            auto& w = app.emu_setup_;
            w.searching = false; w.searched = true;
            if (found) {
                w.search_seen = found->seen;
                for (auto& file : found->files) if (std::none_of(w.bios.begin(), w.bios.end(), [&](const auto& one) { return one.known == file.known; })) w.bios.push_back(std::move(file));
                for (auto& file : found->firmware) if (std::find(w.firmware.begin(), w.firmware.end(), file) == w.firmware.end()) w.firmware.push_back(std::move(file));
            }
            if (w.ui.open && w.step == WizardStep::bios) { w.ui.focus = -2; app.composeEmulatorSetup(); }
        })) w.searching = false;
    composeEmulatorSetup();
}

void Launcher::emuSetupRun() {
    auto& w = emu_setup_;
    if (w.plan) return;
    emulator_setup::Plan plan;
    plan.system = recomp::hostSystem(); plan.arm = isArm();
    plan.base = w.base; plan.roms = w.roms; plan.config = setupConfig();
    plan.environment = emulator_saves::systemEnvironment();
    if (emulation_environment_ && w.found) { // Tests: the fixture's home.
        const auto& fixture = w.found->environment;
        plan.environment = {}; plan.environment.windows = fixture.windows; plan.environment.home = fixture.home; plan.environment.documents = fixture.home / L"Documents";
        plan.environment.app_data = fixture.app_data; plan.environment.local_app_data = fixture.local_app_data;
    }
    for (const auto& offer : emulator_setup::offers(plan.system)) if (w.chosen.contains(std::wstring(offer.emulator))) plan.emulators.emplace_back(offer.emulator);
    std::vector<std::wstring> used = plan.emulators;
    if (w.found) {
        for (const auto& found : w.found->detected) {
            if (!found.found()) continue;
            used.push_back(found.id);
            // A flatpak keeps its files in its own folder: found without a program's place.
            plan.present.emplace_back(found.id, found.via == emulators::Via::flatpak ? std::filesystem::path{} : found.target.empty() ? found.program : found.target);
        }
        if (w.chosen.contains(L"retroarch")) plan.cores = emulator_setup::cores(w.found->rules);
        else if (w.cores) for (const auto& rule : w.found->rules)
            if (emulation_scan::coreMissing(rule, *w.found)) {
                plan.core_folder = emulation_scan::core(rule, *w.found).parent_path();
                if (std::find(plan.cores.begin(), plan.cores.end(), rule.core) == plan.cores.end()) plan.cores.push_back(rule.core);
            }
        if (w.origin == Origin::launchme) plan.folders = emulator_setup::folders(used, w.found->rules); // An existing layout has its own.
    }
    plan.bios = w.bios;
    w.event = {}; w.finished.clear(); w.result.reset();
    w.cancel = std::make_shared<std::atomic_bool>(false);
    w.plan = plan;
    const auto post = uiPost();
    const bool started = runOnWorker([plan, cancel = w.cancel, alive = alive_, post, make = recomp_services_] {
        auto phase = std::make_shared<std::pair<int, size_t>>(-1, 0);
        auto told = std::make_shared<uint64_t>(0);
        const auto tell = [=](const emulator_setup::Event& event) { // A few times a second; each new part at once.
            const auto now = GetTickCount64();
            const std::pair<int, size_t> at{static_cast<int>(event.part) * 16 + static_cast<int>(event.progress.phase), event.index};
            if (*phase == at && now - *told < 120) return;
            *phase = at; *told = now;
            post([event](Launcher& app) {
                auto& w = app.emu_setup_;
                if (!w.plan) return;
                w.event = event;
                if (w.ui.open && w.step == WizardStep::running) app.composeEmulatorSetup();
            });
        };
        const emulator_setup::MakeServices services = [make](std::function<bool()> cancelled, std::function<void(const recomp::Progress&)> progress) {
            return make ? make(std::move(cancelled), std::move(progress)) : recomp::systemServices(std::move(cancelled), std::move(progress));
        };
        return emulator_setup::run(plan, services, [cancel, alive] { return cancel->load() || !alive->load(); }, tell);
    }, [](Launcher& app, std::optional<emulator_setup::Result> result) { app.emuSetupFinished(std::move(result)); });
    if (!started) { w.plan.reset(); navigationBoundary(); return; }
    emuSetupStep(WizardStep::running);
}

void Launcher::emuSetupFinished(std::optional<emulator_setup::Result> result) {
    auto& w = emu_setup_;
    if (!w.plan) return;
    w.plan.reset();
    w.result = result ? std::move(*result) : emulator_setup::Result{};
    if (!result) w.result->cancelled = true;
    if (!w.result->cancelled) {
        // Found by itself: left automatic, so the layout is followed when it moves.
        const bool automatic = w.origin != Origin::launchme && w.found && w.roms == w.found->paths.roms;
        settings_.emulation_roms = automatic ? std::filesystem::path{} : w.roms;
        settings_.emulation_source = AppSettings::EmulationSource::roms;
        settings_.start_done |= 1u << static_cast<int>(first_steps::Id::roms);
        settingsChanged();
    }
    for (const auto& [id, error] : w.result->emulators) if (error == recomp::Error::none) w.chosen.erase(id); // Only the rest is tried again.
    startRomScan();
    refreshBiosIndex();
    // The programs just installed, for the last step's rows.
    runOnWorker([environment = emulation_environment_, own = emulator_setup::installed(setupConfig())] {
        auto computer = environment ? environment() : emulation_scan::systemEnvironment();
        computer.own = own;
        return std::make_shared<const emulation_scan::Setup>(emulation_scan::load(computer, {}, {}));
    }, [](Launcher& app, auto setup) {
        if (setup) app.emu_setup_.found = std::move(*setup);
        if (app.emu_setup_.step == WizardStep::done) app.composeEmulatorSetup();
    });
    w.step = WizardStep::done;
    if (w.ui.open) emuSetupStep(WizardStep::done);
    else showNotification(NotificationKind::launch, tr(L"Konfiguracja emulacji"), w.result->cancelled ? tr(L"Zatrzymano") : tr(L"Emulacja gotowa"));
}

void Launcher::emuSetupFolder(bool search) {
    auto& w = emu_setup_;
    file_browser::Request request;
    request.mode = file_browser::Mode::folder;
    request.title = search ? tr(L"Folder z plikami BIOS") : w.origin == Origin::launchme && w.step == WizardStep::systems ? tr(L"Folder emulacji") : tr(L"Folder z grami");
    request.initial = search ? file_listing::knownFolder(file_listing::Known::downloads) : w.base;
    request.native = [this, initial = request.initial, title = request.title] { return pickPath(hwnd_, true, title.c_str(), {}, {}, false, initial); };
    const auto apply = [this, search](const std::filesystem::path& picked) {
        auto& w = emu_setup_;
        if (!w.ui.open || picked.empty() || !picked.is_absolute()) return;
        if (search) { emuSetupSearch(picked); return; }
        if (w.step == WizardStep::start) { emuSetupChoose(w.origin, picked); return; }
        if (w.origin == Origin::launchme) { w.base = picked.filename() == L"roms" ? picked.parent_path() : picked; w.roms = w.base / L"roms"; }
        else { w.roms = picked; w.base = picked.parent_path(); }
        composeEmulatorSetup();
    };
    if (pick_path_) { apply(pick_path_(hwnd_, true, request.initial)); return; }
    openFileBrowser(std::move(request), apply);
}

void Launcher::emuSetupAct(Act act, int index) {
    auto& w = emu_setup_;
    switch (act) {
    case Act::option:
        if (w.step == WizardStep::start) {
            if (!w.found) { // Still looking: the choice waits for it.
                if (!w.looking) { navigationBoundary(); return; }
                w.wanted = index;
                composeEmulatorSetup();
                return;
            }
            if (index == 0) { emuSetupChoose(Origin::launchme, {}); return; }
            w.origin = index == 2 ? Origin::retrodeck : Origin::existing;
            const auto& paths = w.found->paths;
            if (!paths.roms.empty() && (paths.origin == L"RetroDECK") == (index == 2)) emuSetupChoose(w.origin, paths.roms);
            else emuSetupFolder(false);
            return;
        }
        if (index == cores_row) w.cores = !w.cores;
        else if (const auto offers = emulator_setup::offers(recomp::hostSystem()); index >= 0 && index < static_cast<int>(offers.size())) {
            const auto id = std::wstring(offers[static_cast<size_t>(index)].emulator);
            if (!w.chosen.erase(id)) w.chosen.insert(id);
        }
        composeEmulatorSetup();
        return;
    case Act::root: emuSetupFolder(false); return;
    case Act::start: if (w.step == WizardStep::systems) emuSetupStep(WizardStep::bios); else emuSetupRun(); return;
    case Act::back: emuSetupBack(); return;
    case Act::input: emuSetupSearch({}); return;
    case Act::folder:
        if (w.step == WizardStep::bios) emuSetupFolder(true);
        else if (execute_(hwnd_, GameAction{w.roms.wstring(), {}, {}, ActionKind::open_client}) <= 32) showNotification(NotificationKind::error, tr(L"Nie można otworzyć folderu"), w.roms.wstring());
        return;
    case Act::page:
        if (w.step == WizardStep::bios) openGlanceBrowser(firmwarePage(index == 1));
        else { startRomScan(); showNotification(NotificationKind::launch, tr(L"Emulacja"), tr(L"Szukanie gier…")); closeEmulatorSetup(); }
        return;
    case Act::installer: { // The emulator takes Sony's file itself.
        const auto* found = emuSetupFound(index == 1 ? L"vita3k" : L"rpcs3");
        const auto pup = std::find_if(w.firmware.begin(), w.firmware.end(), [&](const auto& file) { return emulation_bios::firmwareSystem(file) == (index == 1 ? "psvita" : "ps3"); });
        if (!found || pup == w.firmware.end()) { navigationBoundary(); return; }
        const auto arguments = (found->prefix.empty() ? L"" : found->prefix + L" ") + (index == 1 ? L"--firmware \"" : L"--installfw \"") + pup->wstring() + L"\"";
        const auto program = found->target.empty() ? found->program : found->target;
        if (execute_(hwnd_, GameAction{program.wstring(), arguments, program.parent_path(), ActionKind::open_client}) <= 32)
            showNotification(NotificationKind::error, nameOf(found->id), tr(L"Nie udało się uruchomić programu."));
        return;
    }
    case Act::cancel: if (w.cancel) w.cancel->store(true); composeEmulatorSetup(); return;
    case Act::retry: emuSetupRun(); return;
    case Act::hide: case Act::later: closeEmulatorSetup(); return;
    default: return;
    }
}

void Launcher::emuSetupAccept() {
    auto& ui = emu_setup_.ui;
    if (ui.focus == focus_back) { audio_.navigate(); closeEmulatorSetup(); return; }
    if (ui.focus >= focus_rows) {
        const auto at = static_cast<size_t>(ui.focus - focus_rows);
        if (at < ui.rows.size() && ui.rows[at].actionable()) { const auto act = ui.rows[at].act; const int index = ui.rows[at].index; audio_.navigate(); emuSetupAct(act, index); }
        return;
    }
    if (ui.focus < 0 || ui.focus >= static_cast<int>(ui.buttons.size())) return;
    const auto button = ui.buttons[static_cast<size_t>(ui.focus)];
    if (!button.enabled) { navigationBoundary(); return; }
    audio_.navigate();
    emuSetupAct(button.act, button.index);
}

void Launcher::emuSetupBack() {
    auto& w = emu_setup_;
    audio_.navigate();
    if (w.step == WizardStep::bios) {
        if (w.searching && w.search_cancel) { w.search_cancel->store(true); return; }
        emuSetupStep(w.origin == Origin::retrodeck ? WizardStep::start : WizardStep::systems);
    } else if (w.step == WizardStep::systems) emuSetupStep(WizardStep::start);
    else closeEmulatorSetup(); // Work under way goes on without its card.
}

void Launcher::emuSetupKey(WPARAM key, bool repeated) {
    auto& ui = emu_setup_.ui;
    if (!ui.open) return;
    if (key == VK_F8 && !repeated) { togglePerformance(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    const int dx = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : 0, dy = key == VK_UP ? -1 : key == VK_DOWN || key == VK_TAB ? 1 : 0;
    if (dx || dy) {
        const auto layout = emuSetupLayout();
        const int next = layout.step(ui, dx, dy);
        if (next == ui.focus) { if (!repeated) navigationBoundary(); else audio_.edge(); return; }
        ui.focus = next;
        layout.reveal(ui);
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if ((key == VK_ESCAPE || key == VK_BACK) && !repeated) emuSetupBack();
    else if ((key == VK_RETURN || key == VK_SPACE) && !repeated) emuSetupAccept();
}

void Launcher::emuSetupClick(float x, float y) {
    auto& ui = emu_setup_.ui;
    const int hit = emuSetupLayout().hit(ui, x, y);
    if (hit == -2) return;
    ui.focus = hit;
    emuSetupAccept();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::emuSetupPointer(float x, float y) {
    auto& ui = emu_setup_.ui;
    const int hit = emuSetupLayout().hit(ui, x, y);
    if (ui.hover != hit) { ui.hover = hit; InvalidateRect(hwnd_, nullptr, FALSE); }
}
void Launcher::emuSetupWheel(int rows) {
    auto& ui = emu_setup_.ui;
    const int first = std::clamp(ui.first + rows, 0, emuSetupLayout().lastFirst(ui));
    if (first != ui.first) { ui.first = first; InvalidateRect(hwnd_, nullptr, FALSE); }
}
