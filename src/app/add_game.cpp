// Dodaj grę picks what it is adding by itself (the "+" tile, Moje gry, a file or folder dropped on the
// window): a program or shortcut is a PC game; a disc image or ROM an emulated game with its console
// guessed (its folder under roms\, its extension, what the image holds) and changeable on the
// Platforma row; a folder is a PS3 or Wii U game kept as a folder, a folder holding one game's ROM, or
// a PC game's folder whose program is found the way the DRM-free scan finds it. "Wskaż folder" (and a
// dropped folder) also takes a ROM folder or a folder of games (addFolder).
#include "launcher.hpp"
#include "../library/drm_free.hpp"
#include "../library/emulation_platforms.hpp"
#include "../library/emulation_scan.hpp"
#include "../library/game_log.hpp"
#include "../library/setup_installer.hpp"
#include "../platform/command_line.hpp"
#include "../platform/file_dialog.hpp"
#ifndef _WIN32
#include "../platform/process_spawn.hpp"
#include <unistd.h>
#endif
#include "../platform/text_encoding.hpp"
#include "../ui/file_browser_view.hpp"

#include <algorithm>
#include <cwctype>

namespace {
bool programFile(const std::filesystem::path& file) {
    auto extension = file.extension().wstring();
    for (auto& ch : extension) ch = static_cast<wchar_t>(std::towlower(ch));
    return extension == L".exe" || extension == L".lnk" || extension == L".bat" || extension == L".cmd" || extension == L".url";
}
// A PC game's folder as the DRM-free scan found its program.
void fillProgram(custom_game_ui::State& ui, const std::filesystem::path& folder, const drm_free::Detection& found, bool unnamed) {
    using namespace custom_game_ui;
    ui.fields[platform_field].clear();
    ui.fields[file_field] = found.executable.wstring();
    ui.fields[arguments_field] = found.arguments;
    ui.fields[directory_field] = (found.working_directory.empty() ? folder : found.working_directory).wstring();
    if (unnamed) ui.fields[name_field] = (found.title.empty() ? drm_free::cleanTitle(folder.filename().wstring()).text : found.title).substr(0, custom_games::max_name);
}
// A Switch dump's exefs\main (no extension): its game folder is what is added.
bool exefsMain(const std::filesystem::path& path) {
    const auto lowered = [](std::wstring text) { for (auto& ch : text) ch = static_cast<wchar_t>(std::towlower(ch)); return text; };
    return lowered(path.filename().wstring()) == L"main" && lowered(path.parent_path().filename().wstring()) == L"exefs";
}
// The consoles the Platforma row walks: every emulation platform but the shortcut-only ones.
std::vector<std::wstring> platformChoices() {
    std::vector<std::wstring> result;
    for (const auto& platform : emulation_platforms)
        if (platform.name != L"PC" && platform.name != L"Wii / GameCube") result.emplace_back(platform.name);
    return result;
}
}

bool Launcher::addableFile(const std::filesystem::path& path) const {
    std::error_code error;
    return programFile(path) || emulation_scan::romFile(path) || exefsMain(path) || std::filesystem::is_directory(path, error);
}

void Launcher::customEditorApplyFile(const std::filesystem::path& picked) {
    using namespace custom_game_ui;
    auto& ui = custom_editor_;
    if (!ui.open || picked.empty()) return;
    ui.error.clear();
    const std::filesystem::path previous = custom_games::cleanPath(ui.fields[file_field]);
    const std::filesystem::path directory = custom_games::cleanPath(ui.fields[directory_field]);
    const bool unnamed = custom_games::trim(ui.fields[name_field]).empty();
    const auto roms = emulation_setup_ ? emulation_setup_->paths.roms : std::filesystem::path{};
    const auto emulated = [&](const std::filesystem::path& rom, const std::wstring& platform, const std::wstring& title) {
        if (!ui.emulated()) ui.fields[arguments_field].clear(); // A PC game's options mean nothing to an emulator.
        ui.fields[file_field] = rom.wstring();
        ui.fields[platform_field] = platform.empty() || platform == L"PC" ? std::wstring(L"Retro") : platform;
        ui.fields[directory_field].clear();
        if (unnamed) ui.fields[name_field] = title.substr(0, custom_games::max_name);
    };
    std::error_code error;
    if (exefsMain(picked) || std::filesystem::is_directory(picked, error)) {
        if (const auto game = emulation_scan::folderGame(exefsMain(picked) ? picked.parent_path() : picked)) { emulated(game->rom, game->platform, game->title); }
        else {
            const auto found = drm_free::detect(picked);
            if (found.executable.empty()) {
                ui.error = found.store_owned ? tr(L"Ta gra należy do sklepu (Epic, Xbox) i jest w jego bibliotece.") :
                           found.container ? tr(L"W tym folderze jest wiele gier: dodaj go w DRM-free (Biblioteka).")
                                           : tr(L"W tym folderze nie ma programu gry ani pliku ROM.");
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            fillProgram(ui, picked, found, unnamed);
        }
    } else if (!programFile(picked) && emulation_scan::romFile(picked)) {
        // A PS3 game's EBOOT.BIN or a Wii U .rpx picked inside the game's folder: the folder is the game.
        if (const auto up = picked.parent_path().parent_path(); !up.empty())
            if (const auto game = emulation_scan::folderGame(up.parent_path()); game && game->rom == picked) { emulated(game->rom, game->platform, game->title); }
        if (!ui.emulated() || custom_games::cleanPath(ui.fields[file_field]) != picked)
            emulated(picked, emulation_scan::guessPlatform(picked, roms), emulation_scan::displayTitle(picked.stem().wstring()));
    } else {
        ui.fields[platform_field].clear();
        ui.fields[file_field] = picked.wstring();
        if (unnamed) {
            // A program: named as the DRM-free scan names one (GOG's name, its game folder's, its own cleaned);
            // a shortcut or a script: its own name.
            auto extension = picked.extension().wstring();
            for (auto& ch : extension) ch = static_cast<wchar_t>(std::towlower(ch));
            const auto name = extension == L".exe" ? drm_free::describeExecutable(picked).title.text : picked.stem().wstring();
            ui.fields[name_field] = (name.empty() ? picked.stem().wstring() : name).substr(0, custom_games::max_name);
        }
        // A working directory the user chose stays; the default follows the file.
        if (directory.empty() || directory == previous.parent_path()) ui.fields[directory_field] = picked.parent_path().wstring();
    }
    // The focus may have stood on a row this change hides (the working directory of an emulated game).
    if (const int row = custom_game_ui::row(ui.focus); row < field_count && !ui.shows(row)) ui.focus = Item::file;
    if (!custom_games::trim(ui.fields[name_field]).empty()) customEditorFocus(Item::save);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::customEditorCyclePlatform(int step) {
    using namespace custom_game_ui;
    auto& ui = custom_editor_;
    if (!ui.open || !ui.emulated()) return;
    const auto choices = platformChoices();
    auto at = std::find(choices.begin(), choices.end(), ui.fields[platform_field]);
    const int count = static_cast<int>(choices.size());
    int index = at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
    index = ((index + step) % count + count) % count;
    ui.fields[platform_field] = choices[static_cast<size_t>(index)];
    ui.error.clear();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Wskaż folder": the folder decides what is added (addFolder).
void Launcher::customEditorPickFolder() {
    using namespace custom_game_ui;
    auto& ui = custom_editor_;
    if (!ui.open) return;
    auto initial = std::filesystem::path(custom_games::cleanPath(ui.fields[file_field])).parent_path();
    if (!initial.is_absolute()) initial.clear();
    const auto apply = [this](const std::filesystem::path& picked) {
        if (!custom_editor_.open || picked.empty()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
        addFolder(picked);
    };
    if (pick_path_) { // Tests: an injected picker answers at once.
        const auto picked = pick_path_(hwnd_, true, initial);
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        apply(picked);
        return;
    }
    file_browser::Request request;
    request.mode = file_browser::Mode::folder;
    request.title = tr(L"Wskaż folder gry, ROM-ów lub gier");
    request.initial = initial;
    request.native = [this, initial] { return pickGamePath(hwnd_, true, initial); };
    openFileBrowser(std::move(request), apply);
}

// A folder for Dodaj grę (picked, or dropped on the window): one emulated game (PS3, Wii U, a folder
// with one game's ROM), a ROM folder (its systems become the library's emulated games), one PC game,
// or a folder of games (watched by the DRM-free catalogue from now on).
void Launcher::addFolder(const std::filesystem::path& folder) {
    using namespace custom_game_ui;
    auto& ui = custom_editor_;
    if (!ui.open || folder.empty()) return;
    ui.error.clear();
    if (emulation_scan::folderGame(folder)) { customEditorApplyFile(folder); return; }
    if (emulation_scan::romFolder(folder)) {
        closeCustomEditor();
        settings_.emulation_roms = folder;
        settings_.emulation_source = AppSettings::EmulationSource::roms;
        settingsChanged(true);
        rom_folder_notice_ = true; // Its games are counted when the scan ends (onRomScan).
        startRomScan();
        showNotification(NotificationKind::launch, tr(L"Folder ROM-ów"), tr(L"Skanowanie: ") + folder.wstring());
        return;
    }
    const auto found = drm_free::detect(folder);
    if (!found.executable.empty()) {
        fillProgram(ui, folder, found, custom_games::trim(ui.fields[name_field]).empty());
        if (const int row = custom_game_ui::row(ui.focus); row < field_count && !ui.shows(row)) ui.focus = Item::file;
        if (!custom_games::trim(ui.fields[name_field]).empty()) customEditorFocus(Item::save);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (found.container) {
        // Several games below it: the DRM-free catalogue scans it now and keeps watching it.
        closeCustomEditor();
        const auto before = drm_catalog_.roots.size();
        drmAddRoot(folder); // Refusals (already added, nested, the limit) say why.
        if (drm_catalog_.roots.size() > before)
            showNotification(NotificationKind::launch, tr(L"Dodano do katalogu DRM-free"), tr(L"Skanowanie: ") + folder.wstring());
        return;
    }
    ui.error = found.store_owned ? tr(L"Ta gra należy do sklepu (Epic, Xbox) i jest w jego bibliotece.") : tr(L"W tym folderze nie ma gry ani ROM-ów.");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Uruchom instalator": picks an .exe / .msi setup program, lets the user pick a target folder,
// runs the installer (natively on Windows, or inside a dedicated prefix on Linux), diffs .exe files
// before & after, and fills Dodaj grę with the newly installed game executable.
void Launcher::customEditorPickInstaller() {
    using namespace custom_game_ui;
    auto& ui = custom_editor_;
    if (!ui.open) return;
    auto initial = std::filesystem::path(custom_games::cleanPath(ui.fields[file_field])).parent_path();
    if (!initial.is_absolute()) initial.clear();
    const auto pickTarget = [this](const std::filesystem::path& installer) {
        if (!custom_editor_.open || installer.empty()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
        const auto kind = setup_installer::detect(installer);
        if (kind == setup_installer::Kind::none) {
            custom_editor_.error = tr(L"Wybrany plik nie jest obsługiwanym instalatorem (.exe / .msi).");
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        const auto title = setup_installer::inferTitleFromInstaller(installer);
        const auto default_dir = installer.parent_path();
        if (pick_path_) {
            const auto target = pick_path_(hwnd_, true, default_dir);
            if (!target.empty()) runSetupInstaller(installer, target);
            return;
        }
        file_browser::Request req;
        req.mode = file_browser::Mode::folder;
        req.title = title.empty() ? std::wstring(tr(L"Wskaż folder instalacji")) : (std::wstring(tr(L"Folder instalacji: ")) + title);
        req.initial = default_dir;
        req.native = [this, default_dir] { return pickGamePath(hwnd_, true, default_dir); };
        openFileBrowser(std::move(req), [this, installer](const std::filesystem::path& target) {
            if (!target.empty()) runSetupInstaller(installer, target);
        });
    };
    if (pick_path_) {
        const auto picked = pick_path_(hwnd_, false, initial);
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        pickTarget(picked);
        return;
    }
    file_browser::Request req;
    req.mode = file_browser::Mode::file;
    req.title = tr(L"Wskaż instalator gry (.exe / .msi)");
    req.initial = initial;
    req.native = [this, initial] { return pickGamePath(hwnd_, false, initial); };
    openFileBrowser(std::move(req), pickTarget);
}

void Launcher::runSetupInstaller(const std::filesystem::path& installer, const std::filesystem::path& target_dir) {
    using namespace custom_game_ui;
    if (installer.empty() || target_dir.empty()) return;
    const auto kind = setup_installer::detect(installer);
    const auto inferred = setup_installer::inferTitleFromInstaller(installer);
    const auto data_dir = userConfigDirectory();
    showNotification(NotificationKind::launch, tr(L"Uruchamianie instalatora"),
                     inferred.empty() ? installer.filename().wstring() : inferred);

    auto post = uiPost();
    work_.start([post, alive = alive_, installer, target_dir, kind, inferred, data_dir] {
        std::vector<std::filesystem::path> scan_roots{target_dir};
#ifndef _WIN32
        const std::string slug = game_log::slug(inferred.empty() ? installer.stem().wstring() : inferred, "setup");
        const auto prefix = data_dir / "prefixes" / slug;
        std::error_code ec;
        std::filesystem::create_directories(prefix / "drive_c", ec);
        scan_roots.push_back(prefix / "drive_c");
#endif
        const auto before = setup_installer::captureSnapshot(scan_roots);
#ifdef _WIN32
        const auto cmd = setup_installer::buildCommand(kind, installer, target_dir, false, false);
        std::wstring full = command_line::quoteArgument(cmd.program);
        if (!cmd.arguments.empty()) full += L" " + cmd.arguments;
        STARTUPINFOW si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> mutable_cmd(full.begin(), full.end());
        mutable_cmd.push_back(L'\0');
        const bool launched = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                             installer.parent_path().c_str(), &si, &pi) != FALSE;
        if (launched) {
            while (alive->load() && WaitForSingleObject(pi.hProcess, 250) == WAIT_TIMEOUT) {}
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
#else
        const auto cmd = setup_installer::buildCommand(kind, installer, target_dir, false, true);
        std::vector<std::string> argv{"wine", text_encoding::utf8Lenient(cmd.program)};
        if (!cmd.arguments.empty()) {
            for (auto& a : process_spawn::splitArguments(text_encoding::utf8Lenient(cmd.arguments)))
                argv.push_back(std::move(a));
        }
        std::vector<std::string> env;
        if (environ) {
            for (char** e = environ; *e; ++e) {
                if (std::string_view(*e).starts_with("WINEPREFIX=")) continue;
                env.emplace_back(*e);
            }
        }
        env.push_back("WINEPREFIX=" + text_encoding::utf8Lenient(prefix.wstring()));
        process_spawn::Options opts;
        opts.directory = installer.parent_path();
        opts.search = true;
        opts.environment = &env;
        pid_t pid = 0;
        const bool launched = process_spawn::spawn(argv, opts, pid) == 0 && pid > 0;
        if (launched) {
            while (alive->load() && !process_spawn::waitExit(pid, std::chrono::milliseconds(250)).has_value()) {}
        }
#endif
        if (!alive->load()) return;
        const auto candidates = launched ? setup_installer::rankNewExecutables(before, scan_roots, installer)
                                         : std::vector<setup_installer::Candidate>{};
        post([launched, candidates, target_dir, inferred](Launcher& self) mutable {
            if (!launched) {
                self.showNotification(NotificationKind::error, tr(L"Nie udało się uruchomić instalatora"), target_dir.wstring());
                return;
            }
            if (candidates.empty()) {
                if (self.custom_editor_.open) {
                    self.custom_editor_.error = tr(L"Instalator zakończył działanie, ale nie znaleziono nowego pliku gry (.exe). Wskaż go ręcznie.");
                    InvalidateRect(self.hwnd_, nullptr, FALSE);
                }
                self.showNotification(NotificationKind::error, tr(L"Nie znaleziono pliku gry po instalacji"), target_dir.wstring());
                return;
            }
            const auto& best = candidates.front();
            if (self.custom_editor_.open) {
                self.custom_editor_.error.clear();
                self.custom_editor_.fields[platform_field].clear();
                self.custom_editor_.fields[file_field] = best.executable.wstring();
                self.custom_editor_.fields[directory_field] = best.executable.parent_path().wstring();
                if (custom_games::trim(self.custom_editor_.fields[name_field]).empty()) {
                    const auto title = !inferred.empty() ? inferred : best.inferred_title;
                    self.custom_editor_.fields[name_field] = title.substr(0, custom_games::max_name);
                }
                self.customEditorFocus(Item::save);
                InvalidateRect(self.hwnd_, nullptr, FALSE);
            }
            self.showNotification(NotificationKind::download, tr(L"Wykryto zainstalowaną grę"),
                                  best.executable.filename().wstring());
        });
    });
}
