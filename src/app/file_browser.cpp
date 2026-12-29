// The launcher's own file and folder picker: drives, quick places and folders as Settings-style
// rows, driven by the D-pad, keyboard and mouse. Geometry: src/ui/file_browser_view.hpp,
// drawing: src/ui/file_browser_renderer.cpp. The Windows dialog stays one button away.
#include "launcher.hpp"
#include "../i18n/size_text.hpp"
#include "../artwork/image_codec.hpp"
#include "../artwork/wallpaper_sources.hpp"
#include "../library/steam.hpp"
#include "../library/storage.hpp"
#include "../library/xdg_paths.hpp"
#include "../platform/file_listing.hpp"
#include "../platform/file_dialog.hpp"
#ifndef _WIN32
#include "../linux/window/window_system.hpp"
#endif

#include <algorithm>
#include <cwctype>
#include <fstream>

using namespace file_browser;

namespace {

bool samePath(const std::filesystem::path& left, const std::filesystem::path& right) {
    const auto& a = left.wstring(); const auto& b = right.wstring();
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

// The folder above `folder`; a drive or share root goes to "Ten komputer" (empty).
std::filesystem::path parentOf(const std::filesystem::path& folder) {
    if (folder.empty() || !folder.has_relative_path()) return {};
    auto parent = folder.parent_path();
    return parent == folder ? std::filesystem::path{} : parent;
}

bool imageFile(const std::filesystem::path& path) {
    auto extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), ::towlower);
    return extension == L".png" || extension == L".jpg" || extension == L".jpeg" || extension == L".webp";
}

std::wstring dateText(uint64_t ticks) {
    const FILETIME utc{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
    FILETIME local{}; SYSTEMTIME day{}; wchar_t text[64]{};
    if (!ticks || !FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &day) ||
        !GetDateFormatEx(i18n::localeName(), DATE_SHORTDATE, &day, nullptr, text, static_cast<int>(std::size(text)), nullptr)) return {};
    return text;
}

struct Preview { std::vector<uint8_t> bytes; uint32_t width = 0, height = 0; };
Preview readPreview(const std::filesystem::path& file) {
    Preview result;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto size = input ? static_cast<std::streamoff>(input.tellg()) : -1;
    // Same cap as "Z dysku…" applies; larger files show no preview (they still can be picked).
    if (size <= 0 || size > 20 * 1024 * 1024) return result;
    result.bytes.resize(static_cast<size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(result.bytes.data()), size)) { result.bytes.clear(); return result; }
    if (const auto info = image_codec::probe(result.bytes)) { result.width = info->width; result.height = info->height; }
    return result;
}
} // namespace

void Launcher::openFileBrowser(Request request, std::function<void(const std::filesystem::path&)> done) {
    if (!profileMay(profiles::Action::browse_files)) return;
    if (desktop_mode_) {
        // The desktop window always uses Windows' own file dialog (the request's own, else the
        // generic one); Tryb TV's picker stays for the pad.
        cancelEnterHold();
        const auto initial = request.initial.empty() ? settings_.file_browser_folder : request.initial;
        const auto picked = request.native ? request.native() :
            pickPath(hwnd_, request.mode == file_browser::Mode::folder, request.title, request.extensions, request.filter_label,
                     request.all_files_option, initial);
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime(); // Its closing click stays in the dialog.
#ifndef _WIN32
        // No desktop dialog here (no portal, Zenity or KDialog: a minimal desktop, Steam's Game Mode):
        // Launchme's own browser below.
        if (picked.empty() && lm_window::fileDialogUnavailable()) request.native = nullptr;
        else
#endif
        {
            if (!picked.empty() && done) done(picked);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
    auto& ui = file_browser_;
    const bool show_hidden = ui.show_hidden; // Kept for the session, like Explorer's view setting.
    const auto sort = ui.sort;
    ui = {};
    ui.open = true;
    ui.show_hidden = show_hidden; ui.sort = sort;
    ui.request = std::move(request);
    file_browser_done_ = std::move(done);
    cancelEnterHold();
    fileBrowserPlaces();
    // The requested folder (a file: its folder, with the file highlighted), else the last one used.
    std::filesystem::path start = ui.request.initial, select;
    if (!start.empty() && !file_listing::isFolder(start)) { select = start; start = start.parent_path(); }
    if (!start.is_absolute() || !file_listing::isFolder(start)) { start = settings_.file_browser_folder; select.clear(); }
    if (!start.is_absolute() || !file_listing::isFolder(start)) start.clear();
    fileBrowserOpenFolder(start, select);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeFileBrowser() {
    if (!file_browser_.open) return;
    file_browser_.open = false;
    file_browser_.entries.clear();
    file_browser_done_ = nullptr;
    file_browser_preview_at_ = 0; file_browser_preview_path_.clear();
    renderer_.setFileBrowserPreview({});
    renderer_.resetFileThumbnails(0);
    ++file_browser_generation_;
    // The release of the click that closed it must not reach the screen beneath.
    mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::fileBrowserPlaces() {
    auto& ui = file_browser_;
    ui.places.clear();
    ui.places.push_back({tr(L"Ten komputer"), {}, Icon::computer});
    if (file_listing::isFolder(settings_.file_browser_folder))
        ui.places.push_back({tr(L"Ostatnio używany"), settings_.file_browser_folder, Icon::recent});
    using file_listing::Known;
    const std::pair<Known, std::pair<const wchar_t*, Icon>> known[] = {
        {Known::desktop, {tr(L"Pulpit Windows"), Icon::desktop}}, {Known::downloads, {tr(L"Pobrane"), Icon::downloads}},
        {Known::documents, {tr(L"Dokumenty"), Icon::documents}}, {Known::pictures, {tr(L"Obrazy"), Icon::pictures}},
        {Known::music, {tr(L"Muzyka"), Icon::music}}, {Known::videos, {tr(L"Wideo"), Icon::videos}}};
    for (const auto& [folder, place] : known) {
        // Images first for artwork, music first for the sound folder: the rail keeps what fits.
        if (folder == Known::videos && ui.request.images) continue;
        if (auto path = file_listing::knownFolder(folder); !path.empty()) ui.places.push_back({place.first, std::move(path), place.second});
    }
    if (const auto steam = findSteamRoot(); !steam.empty()) {
        const auto common = steam / L"steamapps" / L"common";
        if (file_listing::isFolder(common)) ui.places.push_back({L"Steam", common, Icon::steam});
    }
    const auto view = renderer_.viewport();
    const int capacity = Layout{view.width, view.height}.placeCapacity();
    if (static_cast<int>(ui.places.size()) > capacity) {
        // Steam (games) outranks Videos and Music when the screen is short.
        if (!ui.places.empty() && ui.places.back().icon == Icon::steam && capacity >= 2) {
            auto steam_place = ui.places.back();
            ui.places.resize(capacity - 1);
            ui.places.push_back(std::move(steam_place));
        } else ui.places.resize(capacity);
    }
}

void Launcher::fileBrowserOpenFolder(const std::filesystem::path& folder_in, const std::filesystem::path& select_in) {
    auto& ui = file_browser_;
    // Copies: callers pass paths of the entries (or the folder) replaced below.
    const auto folder = folder_in, select = select_in;
    ui.entries.clear(); ui.error.clear(); ui.typed.clear();
    ui.scroll = 0; ui.selected = 0; ui.hover = ui.hover_button = ui.hover_place = -1; ui.hover_back = false;
    ui.folder = folder;
    if (folder.empty()) {
        for (const auto& drive : file_listing::drives()) {
            Entry entry;
            entry.kind = Kind::drive;
            entry.path = drive.root;
#ifdef _WIN32
            const auto letter = drive.root.wstring().substr(0, 2);
#else
            // By name: the system disk's, the home folder, a volume's label or its mount point.
            const bool system = !drive.root.has_filename(), home = drive.root == xdg_paths::home();
            const auto letter = home ? std::wstring(tr(L"Folder domowy")) : system ? storage::driveLabel(drive.root.wstring()) : drive.root.wstring();
#endif
#ifdef _WIN32
            entry.name = drive.label.empty() ? letter : drive.label + L" (" + letter + L")";
#else
            entry.name = drive.label.empty() ? letter : drive.label;
            if (home) { entry.kind = Kind::folder; entry.detail = drive.root.wstring(); }
            else
#endif
            if (drive.type == file_listing::drive_removable) entry.detail = tr(L"Dysk wymienny");
            else if (drive.type == file_listing::drive_optical) entry.detail = tr(L"Napęd optyczny");
            else if (drive.type == file_listing::drive_remote) entry.detail = tr(L"Dysk sieciowy");
            else if (drive.total) entry.detail = size_text::of(drive.free) + tr(L" wolne z ") + size_text::of(drive.total);
            ui.entries.push_back(std::move(entry));
        }
        if (ui.entries.empty()) ui.error = tr(L"Nie znaleziono dysków.");
    } else {
        const auto parent = parentOf(folder);
        Entry up;
        up.kind = Kind::up;
        up.name = tr(L"Folder nadrzędny");
        up.path = parent;
        up.detail = parent.empty() ? std::wstring(tr(L"Ten komputer")) : parent.filename().empty() ? parent.wstring() : parent.filename().wstring();
        ui.entries.push_back(std::move(up));
        const auto listing = file_listing::list(folder);
        if (!listing.ok)
            ui.error = listing.error == ERROR_ACCESS_DENIED ? tr(L"Brak dostępu do tego folderu.") : tr(L"Nie można otworzyć tego folderu.");
        for (const auto& item : listing.items) {
            if (item.hidden && !ui.show_hidden) continue;
            Entry entry;
            entry.path = folder / item.name;
            if (item.folder && !ui.folderMode() && mac_build::application(entry.path)) { // Finder's application: picked, never opened.
                if (!ui.accepts(entry.path)) continue;
                entry.kind = Kind::file;
                entry.detail = tr(L"Aplikacja");
            } else if (item.folder) entry.kind = Kind::folder;
            else {
                if (!ui.accepts(entry.path)) continue;
                entry.kind = Kind::file;
                entry.detail = size_text::of(item.size);
                if (const auto day = dateText(item.modified); !day.empty()) entry.detail += L" · " + day;
            }
            entry.name = item.name;
            entry.size = item.size; entry.modified = item.modified; entry.hidden = item.hidden;
            ui.entries.push_back(std::move(entry));
        }
        if (ui.sort != Sort::name) std::stable_sort(ui.entries.begin(), ui.entries.end(), [&](const Entry& a, const Entry& b) {
            if (a.kind != Kind::file || b.kind != Kind::file) return a.kind != Kind::file && b.kind == Kind::file;
            return ui.sort == Sort::newest ? a.modified > b.modified : a.size > b.size;
        });
        if (listing.ok && ui.entries.size() == 1)
            ui.error = ui.folderMode() ? tr(L"Brak podfolderów.") : tr(L"Brak pasujących plików.");
    }
    renderer_.resetFileThumbnails(ui.request.images ? ui.entries.size() : 0);
    file_browser_thumbs_.assign(ui.request.images ? ui.entries.size() : 0, false);
    ++file_browser_generation_;
    int index = !folder.empty() && ui.entries.size() > 1 ? 1 : 0; // Past "Folder nadrzędny".
    if (!select.empty())
        for (int i = 0; i < static_cast<int>(ui.entries.size()); ++i)
            if (ui.entries[i].kind != Kind::up && samePath(ui.entries[i].path, select)) { index = i; break; }
    fileBrowserSelect(index);
}

void Launcher::fileBrowserSelect(int index) {
    auto& ui = file_browser_;
    if (ui.entries.empty()) { ui.selected = 0; return; }
    ui.selected = std::clamp(index, 0, static_cast<int>(ui.entries.size()) - 1);
    const auto view = renderer_.viewport();
    const Layout layout{view.width, view.height, ui.request.images};
    ui.scroll = layout.ensureVisible(ui.selected, static_cast<int>(ui.entries.size()), ui.scroll);
    fileBrowserPreview();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::fileBrowserMove(int amount) {
    auto& ui = file_browser_;
    if (!ui.open || !amount) return;
    const auto boundary = [&] { navigationBoundary(); InvalidateRect(hwnd_, nullptr, FALSE); };
    switch (ui.focus) {
    case Focus::list: {
        const int count = static_cast<int>(ui.entries.size());
        const int next = std::clamp(ui.selected + amount, 0, std::max(0, count - 1));
        if (next == ui.selected) {
            // Down past the last row reaches the buttons along the bottom.
            if (amount > 0) { ui.focus = Focus::buttons; ui.button = 0; break; }
            boundary(); return;
        }
        fileBrowserSelect(next);
        break;
    }
    case Focus::places: {
        const int next = ui.place + amount;
        if (next >= static_cast<int>(ui.places.size())) { ui.focus = Focus::back; break; }
        if (next < 0) { boundary(); return; }
        ui.place = next;
        break;
    }
    case Focus::back:
        if (amount < 0) { ui.focus = Focus::places; ui.place = static_cast<int>(ui.places.size()) - 1; break; }
        boundary(); return;
    case Focus::buttons:
        if (amount < 0) { ui.focus = Focus::list; fileBrowserSelect(ui.selected); break; }
        boundary(); return;
    }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::fileBrowserHorizontal(int amount) {
    auto& ui = file_browser_;
    if (!ui.open || !amount) return;
    const auto boundary = [&] { navigationBoundary(); InvalidateRect(hwnd_, nullptr, FALSE); };
    switch (ui.focus) {
    case Focus::list:
        if (amount > 0) { boundary(); return; }
        ui.focus = Focus::places;
        ui.place = std::max(0, ui.activePlace());
        break;
    case Focus::places:
        if (amount < 0) { boundary(); return; }
        ui.focus = Focus::list;
        break;
    case Focus::back:
        if (amount < 0) { boundary(); return; }
        ui.focus = Focus::buttons; ui.button = 0;
        break;
    case Focus::buttons: {
        const int next = ui.button + amount;
        if (next < 0) { ui.focus = Focus::back; break; }
        if (next >= static_cast<int>(ui.buttons().size())) { boundary(); return; }
        ui.button = next;
        break;
    }
    }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::fileBrowserUp() {
    auto& ui = file_browser_;
    if (ui.root()) { navigationBoundary(); return; }
    const auto from = ui.folder;
    fileBrowserOpenFolder(parentOf(from), from);
    ui.focus = Focus::list;
    audio_.navigate();
}

void Launcher::fileBrowserAccept() {
    auto& ui = file_browser_;
    if (!ui.open) return;
    switch (ui.focus) {
    case Focus::back: closeFileBrowser(); return;
    case Focus::places:
        if (ui.place >= 0 && ui.place < static_cast<int>(ui.places.size())) {
            const auto path = ui.places[ui.place].path;
            fileBrowserOpenFolder(path);
            ui.focus = Focus::list;
            audio_.context();
        }
        return;
    case Focus::buttons: {
        const auto buttons = ui.buttons();
        if (ui.button >= 0 && ui.button < static_cast<int>(buttons.size())) fileBrowserButton(buttons[ui.button]);
        return;
    }
    case Focus::list: break;
    }
    const auto* entry = ui.current();
    if (!entry) { navigationBoundary(); return; }
    if (entry->kind == Kind::up) { fileBrowserUp(); return; }
    if (entry->kind == Kind::file) { fileBrowserPick(entry->path); return; }
    const auto path = entry->path;
    fileBrowserOpenFolder(path);
    audio_.context();
}

void Launcher::fileBrowserButton(Button button) {
    auto& ui = file_browser_;
    switch (button) {
    case Button::choose_folder:
        if (ui.root()) { navigationBoundary(); return; } // "Ten komputer" is not a folder.
        fileBrowserPick(ui.folder);
        return;
    case Button::file_type:
    case Button::sort:
    case Button::hidden: {
        if (button == Button::file_type) ui.all_files = !ui.all_files;
        else if (button == Button::sort) ui.sort = ui.sort == Sort::largest ? Sort::name : static_cast<Sort>(static_cast<int>(ui.sort) + 1);
        else ui.show_hidden = !ui.show_hidden;
        const auto* entry = ui.current();
        const auto keep = entry && entry->kind != Kind::up ? entry->path : std::filesystem::path{};
        const float scroll = ui.scroll;
        fileBrowserOpenFolder(ui.folder, keep);
        if (keep.empty()) ui.scroll = scroll;
        audio_.context();
        return;
    }
    case Button::system_dialog: {
        if (!ui.request.native) return;
        const auto native = ui.request.native;
        const auto picked = native();
        // The modal dialog swallowed the release of the press that opened it.
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        if (!picked.empty() && file_browser_.open) fileBrowserPick(picked);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    }
}

void Launcher::fileBrowserPick(const std::filesystem::path& chosen) {
    auto& ui = file_browser_;
    if (!ui.open || chosen.empty()) return;
    const auto path = chosen; // `chosen` may live in the entries that closing clears.
    // Next time a request names no folder, it starts where this one ended.
    const auto folder = ui.folderMode() ? path : path.parent_path();
    if (folder.is_absolute() && !samePath(folder, settings_.file_browser_folder)) {
        settings_.file_browser_folder = folder;
        settings_dirty_ = true; settings_save_failed_ = false; settings_edited_ = std::chrono::steady_clock::now();
    }
    auto done = std::move(file_browser_done_);
    closeFileBrowser();
    audio_.context();
    if (done) done(path);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::fileBrowserCharacter(wchar_t character) {
    auto& ui = file_browser_;
    if (!ui.open || character < L' ' || character == 127) return;
    const auto now = GetTickCount64();
    if (now - ui.typed_at > 900) ui.typed.clear();
    ui.typed_at = now;
    // The same letter again steps through the names that start with it.
    const bool cycle = ui.typed.size() == 1 && std::towlower(ui.typed[0]) == std::towlower(character);
    if (!cycle) ui.typed += character;
    const int count = static_cast<int>(ui.entries.size());
    const int start = cycle || ui.typed.size() == 1 ? ui.selected + 1 : ui.selected;
    for (int step = 0; step < count; ++step) {
        const int index = (start + step) % count;
        const auto& entry = ui.entries[index];
        if (entry.kind == Kind::up || entry.name.size() < ui.typed.size()) continue;
        if (_wcsnicmp(entry.name.c_str(), ui.typed.c_str(), ui.typed.size()) != 0) continue;
        ui.focus = Focus::list;
        if (index != ui.selected) audio_.navigate();
        fileBrowserSelect(index);
        return;
    }
    navigationBoundary();
}

void Launcher::fileBrowserKey(WPARAM key, bool repeated) {
    auto& ui = file_browser_;
    if (!ui.open) return;
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (key == VK_F8 && !repeated) { togglePerformance(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    switch (key) {
    case VK_UP: fileBrowserMove(-1); return;
    case VK_DOWN: fileBrowserMove(1); return;
    case VK_LEFT: fileBrowserHorizontal(-1); return;
    case VK_RIGHT: fileBrowserHorizontal(1); return;
    case VK_PRIOR: case VK_NEXT: {
        if (ui.focus != Focus::list) { ui.focus = Focus::list; }
        const auto view = renderer_.viewport();
        const int page = std::max(1, Layout{view.width, view.height, ui.request.images}.visibleRows() - 1);
        const int before = ui.selected;
        fileBrowserSelect(ui.selected + (key == VK_PRIOR ? -page : page));
        if (before == ui.selected) navigationBoundary(); else audio_.navigate();
        return;
    }
    case VK_HOME: case VK_END:
        ui.focus = Focus::list;
        fileBrowserSelect(key == VK_HOME ? 0 : static_cast<int>(ui.entries.size()) - 1);
        audio_.navigate();
        return;
    case VK_TAB:
        if (repeated) return;
        ui.focus = ui.focus == Focus::list ? Focus::places : Focus::list;
        if (ui.focus == Focus::places) ui.place = std::max(0, ui.activePlace());
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    case VK_RETURN: case VK_SPACE:
        if (!repeated) fileBrowserAccept();
        return;
    case VK_BACK:
        // Backspace: one folder up; at "Ten komputer" it cancels like Esc.
        if (ui.root()) closeFileBrowser(); else fileBrowserUp();
        return;
    case VK_ESCAPE: closeFileBrowser(); return;
    case VK_F5: {
        const auto* entry = ui.current();
        fileBrowserOpenFolder(ui.folder, entry && entry->kind != Kind::up ? entry->path : std::filesystem::path{});
        return;
    }
    default: break;
    }
    if (control && key == 'H' && !repeated) fileBrowserButton(Button::hidden);
}

void Launcher::fileBrowserWheel(int amount) {
    auto& ui = file_browser_;
    if (!ui.open || !amount) return;
    const auto view = renderer_.viewport();
    const Layout layout{view.width, view.height, ui.request.images};
    ui.scroll = std::clamp(ui.scroll + amount * Layout::row_step * 3, 0.0f, layout.maxScroll(static_cast<int>(ui.entries.size())));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::fileBrowserClick(float x, float y, bool double_click) {
    auto& ui = file_browser_;
    if (!ui.open) return;
    const auto view = renderer_.viewport();
    const Layout layout{view.width, view.height, ui.request.images};
    if (layout.back().contains(x, y)) { if (!double_click) closeFileBrowser(); return; }
    const auto buttons = ui.buttons();
    if (const int button = layout.hitButton(x, y, static_cast<int>(buttons.size())); button >= 0) {
        if (double_click) return;
        ui.focus = Focus::buttons; ui.button = button;
        fileBrowserButton(buttons[button]);
        return;
    }
    if (const int place = layout.hitPlace(x, y, static_cast<int>(ui.places.size())); place >= 0) {
        if (double_click) return;
        ui.focus = Focus::places; ui.place = place;
        fileBrowserAccept();
        return;
    }
    const int row = layout.hitRow(x, y, static_cast<int>(ui.entries.size()), ui.scroll);
    if (row < 0) return;
    // The first click highlights, the double click opens or picks it.
    if (double_click && GetTickCount64() < mouse_transition_until_) return;
    ui.focus = Focus::list;
    if (double_click && row == ui.selected) { fileBrowserAccept(); return; }
    if (row != ui.selected) audio_.navigate();
    fileBrowserSelect(row);
}

void Launcher::fileBrowserHover(float x, float y) {
    auto& ui = file_browser_;
    const auto view = renderer_.viewport();
    const Layout layout{view.width, view.height, ui.request.images};
    const int row = layout.hitRow(x, y, static_cast<int>(ui.entries.size()), ui.scroll);
    const int button = layout.hitButton(x, y, static_cast<int>(ui.buttons().size()));
    const int place = layout.hitPlace(x, y, static_cast<int>(ui.places.size()));
    const bool back = layout.back().contains(x, y);
    if (row == ui.hover && button == ui.hover_button && place == ui.hover_place && back == ui.hover_back) return;
    ui.hover = row; ui.hover_button = button; ui.hover_place = place; ui.hover_back = back;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Images: the highlighted image is read a moment after the highlight settles.
void Launcher::fileBrowserPreview() {
    auto& ui = file_browser_;
    if (!ui.request.images) return;
    const auto* entry = ui.current();
    const auto path = entry && entry->kind == Kind::file && imageFile(entry->path) ? entry->path : std::filesystem::path{};
    if (path.empty()) {
        file_browser_preview_at_ = 0;
        if (!file_browser_preview_path_.empty()) { file_browser_preview_path_.clear(); renderer_.setFileBrowserPreview({}); }
        return;
    }
    if (samePath(path, file_browser_preview_path_)) return;
    file_browser_preview_path_ = path; ui.preview_line.clear();
    file_browser_preview_at_ = GetTickCount64() + 140;
}

void Launcher::pollFileBrowserPreview() {
    if (file_browser_.open && file_browser_.request.images) fileBrowserThumbnails();
    if (!file_browser_preview_at_ || GetTickCount64() < file_browser_preview_at_) return;
    file_browser_preview_at_ = 0;
    if (!file_browser_.open) return;
    const auto show = [path = file_browser_preview_path_](Launcher& app, Preview preview) {
        auto& ui = app.file_browser_;
        if (!ui.open || !samePath(path, app.file_browser_preview_path_)) return; // The highlight went on.
        const auto* entry = ui.current();
        ui.preview_line = preview.width ? std::to_wstring(preview.width) + L" × " + std::to_wstring(preview.height) : std::wstring{};
        if (entry && !entry->detail.empty()) ui.preview_line += (ui.preview_line.empty() ? L"" : L" · ") + entry->detail;
        app.renderer_.setFileBrowserPreview(std::move(preview.bytes));
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    if (!runtime_started_) { show(*this, readPreview(file_browser_preview_path_)); return; } // UI tests.
    work_.start([show, post = uiPost(), path = file_browser_preview_path_] { // A slow disk or a share must not hold the list.
        post([show, preview = readPreview(path)](Launcher& app) mutable { show(app, std::move(preview)); });
    });
}

void Launcher::fileBrowserThumbnails() {
    constexpr size_t at_once = 6;
    auto& ui = file_browser_;
    if (file_browser_thumbs_busy_ || file_browser_thumbs_.size() != ui.entries.size()) return;
    const auto view = renderer_.viewport();
    const Layout layout{view.width, view.height, true};
    const int first = std::max(0, static_cast<int>(ui.scroll / Layout::row_step)), last = std::min(static_cast<int>(ui.entries.size()), first + layout.visibleRows() + 2);
    renderer_.keepFileThumbnails(static_cast<size_t>(std::max(0, first - 40)), static_cast<size_t>(last + 40), file_browser_thumbs_); // A long folder's far ones are let go.
    std::vector<std::pair<size_t, std::filesystem::path>> wanted;
    for (int i = first; i < last && wanted.size() < at_once; ++i) {
        const auto& entry = ui.entries[static_cast<size_t>(i)];
        if (entry.kind != Kind::file || file_browser_thumbs_[static_cast<size_t>(i)] || !imageFile(entry.path)) continue;
        file_browser_thumbs_[static_cast<size_t>(i)] = true;
        wanted.emplace_back(static_cast<size_t>(i), entry.path);
    }
    if (wanted.empty()) return;
    const auto show = [generation = file_browser_generation_](Launcher& app, size_t index, std::vector<uint8_t> bytes) {
        if (generation != app.file_browser_generation_ || !app.file_browser_.open) return;
        app.renderer_.setFileThumbnail(index, std::move(bytes));
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    };
    if (!runtime_started_) { for (const auto& [index, path] : wanted) show(*this, index, wallpaper_sources::fileThumbnail(path)); return; } // UI tests.
    file_browser_thumbs_busy_ = work_.start([show, wanted = std::move(wanted), post = uiPost()] {
        for (const auto& [index, path] : wanted)
            post([show, index, bytes = wallpaper_sources::fileThumbnail(path)](Launcher& app) mutable { show(app, index, std::move(bytes)); });
        post([](Launcher& app) { app.file_browser_thumbs_busy_ = false; });
    });
}
