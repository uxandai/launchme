// Screenshot gallery screen (TV & Desktop), async scanning/thumbnails, capture workflow,
// deletion, and customizable keyboard + gamepad capture shortcuts.
#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/image_codec.hpp"
#include "../library/screenshots.hpp"
#include "../library/steam.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hud_look.hpp"
#include "../platform/screen_capture.hpp"
#include "../platform/unix_time.hpp"

#include <shellapi.h>
#ifdef _WIN32
#include <Xinput.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

constexpr static size_t max_screenshot_read_bytes = 48 * 1024 * 1024;

// A screenshot's file when it is a picture the decoder takes, else `spare` (Steam's own thumbnail); null for neither.
// Of a clip one of its pictures, and its length.
ImageBytes readScreenshotFile(const std::filesystem::path& file, const std::filesystem::path& spare, uint32_t* seconds) {
    if (screenshots::isVideo(file)) {
        auto still = videoStill(file);
        if (!still) return {};
        if (seconds) *seconds = still->seconds;
        image_codec::Image picture;
        picture.width = still->width; picture.height = still->height; picture.pixels = std::move(still->pixels);
        auto encoded = image_codec::encodeJpeg(picture, 0.88f);
        return encoded.empty() ? ImageBytes{} : shareImage(std::move(encoded));
    }
    for (const auto* path : {&file, &spare}) {
        if (path->empty()) continue;
        auto bytes = file_io::readBytes(*path, max_screenshot_read_bytes);
        const auto info = bytes.empty() ? std::nullopt : image_codec::probe(bytes);
        if (info && info->width && info->height && static_cast<uint64_t>(info->width) * info->height <= max_source_photo_pixels) return shareImage(std::move(bytes));
    }
    return {};
}

namespace {
constexpr uint64_t capture_cooldown_ms = 900;

// A button the menus live on is no shortcut by itself: every press would take a picture and do nothing else.
bool usablePadChord(uint32_t buttons, bool lt) {
    constexpr uint32_t menus = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_START |
        XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
    if (lt) return true;
    return buttons && ((buttons & (buttons - 1)) || !(buttons & menus));
}
// The same for the keyboard, where the shortcut works in every program: a key that writes or moves needs Ctrl, Alt or Win.
bool usableKeyChord(uint32_t mods, uint32_t vk) {
    if (mods & (MOD_CONTROL | MOD_ALT | MOD_WIN)) return true;
    return (vk >= VK_F1 && vk <= static_cast<uint32_t>(VK_F1) + 23) || vk == VK_SNAPSHOT || vk == VK_INSERT || vk == VK_PAUSE || vk == VK_SCROLL;
}

bool isModifierVk(uint32_t vk) {
    return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

std::wstring vkName(uint32_t vk) {
    if (vk >= '0' && vk <= '9') return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= 'A' && vk <= 'Z') return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= VK_F1 && vk <= static_cast<uint32_t>(VK_F1) + 23) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    switch (vk) {
    case VK_SNAPSHOT: return L"Print Screen";
    case VK_INSERT: return L"Insert";
    case VK_DELETE: return L"Delete";
    case VK_HOME: return L"Home";
    case VK_END: return L"End";
    case VK_PRIOR: return L"Page Up";
    case VK_NEXT: return L"Page Down";
    case VK_SPACE: return L"Space";
    case VK_TAB: return L"Tab";
    case VK_PAUSE: return L"Pause";
    case VK_SCROLL: return L"Scroll Lock";
    case VK_OEM_3: return L"`";
    case VK_OEM_MINUS: return L"-";
    case VK_OEM_PLUS: return L"=";
    default: return L"Key " + std::to_wstring(vk);
    }
}

std::wstring formatKeyChord(uint32_t mods, uint32_t vk) {
    if (!vk) return std::wstring(tr(L"Wyłączony"));
    std::wstring out;
    if (mods & MOD_CONTROL) out += L"Ctrl+";
    if (mods & MOD_ALT) out += L"Alt+";
    if (mods & MOD_SHIFT) out += L"Shift+";
    if (mods & MOD_WIN) out += L"Win+";
    out += vkName(vk);
    return out;
}

std::wstring formatPadChord(uint32_t buttons, bool lt) {
    if (!buttons && !lt) return std::wstring(tr(L"Wyłączony"));
    std::wstring out;
    const auto add = [&](const wchar_t* name) {
        if (!out.empty()) out += L" + ";
        out += name;
    };
    if (buttons & pad_guide) add(L"Guide");
    if (buttons & XINPUT_GAMEPAD_BACK) add(L"View");
    if (buttons & XINPUT_GAMEPAD_START) add(L"Menu");
    if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) add(L"LB");
    if (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) add(L"RB");
    if (lt) add(L"LT");
    if (buttons & pad_right_trigger) add(L"RT");
    if (buttons & XINPUT_GAMEPAD_LEFT_THUMB) add(L"L3");
    if (buttons & XINPUT_GAMEPAD_RIGHT_THUMB) add(L"R3");
    if (buttons & XINPUT_GAMEPAD_A) add(L"A");
    if (buttons & XINPUT_GAMEPAD_B) add(L"B");
    if (buttons & XINPUT_GAMEPAD_X) add(L"X");
    if (buttons & XINPUT_GAMEPAD_Y) add(L"Y");
    if (buttons & XINPUT_GAMEPAD_DPAD_UP) add(L"D-Pad ↑");
    if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) add(L"D-Pad ↓");
    if (buttons & XINPUT_GAMEPAD_DPAD_LEFT) add(L"D-Pad ←");
    if (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) add(L"D-Pad →");
    return out.empty() ? std::wstring(tr(L"Wyłączony")) : out;
}

} // namespace

// ---- Shortcut resolution & labels ----------------------------------------------------------------

bool Launcher::screenshotKeyBinding(uint32_t& mods, uint32_t& vk) const {
    if (settings_.screenshot_custom_vk) {
        mods = settings_.screenshot_custom_mods;
        vk = settings_.screenshot_custom_vk;
        return true;
    }
    switch (settings_.screenshot_key) {
    case AppSettings::ScreenshotKey::alt_f12: mods = MOD_ALT; vk = VK_F12; return true;
    case AppSettings::ScreenshotKey::f12: mods = 0; vk = VK_F12; return true;
    case AppSettings::ScreenshotKey::ctrl_shift_s: mods = MOD_CONTROL | MOD_SHIFT; vk = 'S'; return true;
    case AppSettings::ScreenshotKey::alt_s: mods = MOD_ALT; vk = 'S'; return true;
    case AppSettings::ScreenshotKey::print_screen: mods = 0; vk = VK_SNAPSHOT; return true;
    case AppSettings::ScreenshotKey::none: break;
    }
    mods = 0; vk = 0;
    return false;
}

bool Launcher::screenshotPadBinding(uint32_t& buttons, bool& lt) const {
    if (usablePadChord(settings_.screenshot_custom_pad, settings_.screenshot_custom_pad_lt)) { // Older versions recorded the A that began it.
        buttons = settings_.screenshot_custom_pad;
        lt = settings_.screenshot_custom_pad_lt;
        return true;
    }
    lt = false;
    switch (settings_.screenshot_pad) {
    case AppSettings::ScreenshotPad::guide_rb: buttons = pad_guide | XINPUT_GAMEPAD_RIGHT_SHOULDER; return true;
    case AppSettings::ScreenshotPad::guide_rt: buttons = pad_guide | pad_right_trigger; return true;
    case AppSettings::ScreenshotPad::view_rb: buttons = XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_RIGHT_SHOULDER; return true;
    case AppSettings::ScreenshotPad::lb_rb_view: buttons = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_BACK; return true;
    case AppSettings::ScreenshotPad::none: break;
    }
    buttons = 0;
    return false;
}

std::wstring Launcher::screenshotKeyLabel() const {
    if (screenshots_.record_mode == ScreenshotsState::RecordMode::keyboard) return tr(L"Naciśnij kombinację…");
    uint32_t mods = 0, vk = 0;
    if (!screenshotKeyBinding(mods, vk)) return std::wstring(tr(L"Wyłączony"));
    return formatKeyChord(mods, vk);
}

std::wstring Launcher::screenshotPadLabel() const {
    if (screenshots_.record_mode == ScreenshotsState::RecordMode::pad) return tr(L"Przytrzymaj przyciski na padzie…");
    uint32_t buttons = 0;
    bool lt = false;
    if (!screenshotPadBinding(buttons, lt)) return std::wstring(tr(L"Wyłączony"));
    return formatPadChord(buttons, lt);
}

void Launcher::configureScreenshotHotkey() {
    if (screenshots_.hotkey_active && hwnd_) {
        UnregisterHotKey(hwnd_, screenshot_hotkey);
        screenshots_.hotkey_active = false;
    }
    screenshots_.next_hotkey_retry = 0;
    updateScreenshotHotkey();
    // Ensure the background overlay monitor runs when screenshot shortcuts are active so
    // captured screenshots are matched to the currently running game even with guide_overlay off.
    uint32_t mods = 0, vk = 0, pad_buttons = 0;
    bool pad_lt = false;
    const bool any_shortcut = screenshotKeyBinding(mods, vk) || screenshotPadBinding(pad_buttons, pad_lt) || settings_.clips;
    if (runtime_started_ && any_shortcut) {
        if (!guide_timer_active_) guide_timer_active_ = SetTimer(hwnd_, guide_timer, guide_period_, nullptr) != 0;
        overlay_monitor_.start(work_);
        overlay_monitor_.configure(true, hud::measured(settings_), overlay_target_ ? overlay_target_->window : nullptr);
    }
}

void Launcher::updateScreenshotHotkey() {
    if (closing_ || !runtime_started_ || !hwnd_) return;
    uint32_t mods = 0, vk = 0;
    const bool wanted = screenshotKeyBinding(mods, vk) && screenshots_.record_mode == ScreenshotsState::RecordMode::none;
    if (!wanted) {
        if (screenshots_.hotkey_active) UnregisterHotKey(hwnd_, screenshot_hotkey);
        screenshots_.hotkey_active = false;
        screenshots_.next_hotkey_retry = 0;
        return;
    }
    if (!screenshots_.hotkey_active && GetTickCount64() >= screenshots_.next_hotkey_retry) {
        screenshots_.hotkey_active = RegisterHotKey(hwnd_, screenshot_hotkey, mods | MOD_NOREPEAT, vk) != FALSE;
        screenshots_.next_hotkey_retry = GetTickCount64() + 2000;
    }
}

void Launcher::screenshotKeyboardHotkey() {
    if (closing_ || screenshots_.record_mode != ScreenshotsState::RecordMode::none) return;
    uint32_t mods = 0, vk = 0;
    if (screenshotKeyBinding(mods, vk) && shotOrClip(vk)) return;
    captureScreenshot(false);
}

bool Launcher::pollScreenshotPad(const PadReading& reading) {
    if (!reading.connected) {
        screenshots_.pad_chord_latched = false;
        screenshots_.pad_record_started = 0;
        screenshots_.pad_record_buttons = 0;
        screenshots_.pad_record_lt = false;
        return false;
    }
    // Interactive pad shortcut recording in Settings.
    if (screenshots_.record_mode == ScreenshotsState::RecordMode::pad) {
        const uint16_t btns = reading.buttons;
        const bool lt = reading.left_trigger;
        if (!screenshots_.pad_record_ready) { screenshots_.pad_record_ready = !btns && !lt; return true; }
        const bool held = btns || lt, usable = usablePadChord(screenshots_.pad_record_buttons | btns, screenshots_.pad_record_lt || lt);
        if (!held && !usable && screenshots_.pad_record_buttons) { // B calls it off, another one alone is asked for again.
            const bool off = screenshots_.pad_record_buttons == XINPUT_GAMEPAD_B;
            screenshots_.pad_record_started = 0;
            screenshots_.pad_record_buttons = 0;
            if (off) { screenshots_.record_mode = ScreenshotsState::RecordMode::none; buildSettingsRows(); audio_.navigate(); }
            else showNotification(NotificationKind::error, tr(L"Skrót zrzutu ekranu"), tr(L"Przytrzymaj dwa przyciski naraz."));
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (held) {
            const uint64_t now = GetTickCount64();
            if (!screenshots_.pad_record_started) screenshots_.pad_record_started = now;
            screenshots_.pad_record_buttons |= btns;
            screenshots_.pad_record_lt |= lt;
            if (usable && now - screenshots_.pad_record_started >= 400) {
                settings_.screenshot_custom_pad = screenshots_.pad_record_buttons;
                settings_.screenshot_custom_pad_lt = screenshots_.pad_record_lt;
                screenshots_.record_mode = ScreenshotsState::RecordMode::none;
                screenshots_.pad_record_started = 0;
                screenshots_.pad_chord_latched = true;
                settingsChanged();
                buildSettingsRows();
                audio_.context();
                showNotification(NotificationKind::launch, tr(L"Skrót zrzutu ekranu"), screenshotPadLabel());
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        } else if (screenshots_.pad_record_buttons || screenshots_.pad_record_lt) {
            settings_.screenshot_custom_pad = screenshots_.pad_record_buttons;
            settings_.screenshot_custom_pad_lt = screenshots_.pad_record_lt;
            screenshots_.record_mode = ScreenshotsState::RecordMode::none;
            screenshots_.pad_record_started = 0;
            settingsChanged();
            buildSettingsRows();
            audio_.context();
            showNotification(NotificationKind::launch, tr(L"Skrót zrzutu ekranu"), screenshotPadLabel());
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true; // Swallow pad input while recording.
    }

    uint32_t target_buttons = 0;
    bool target_lt = false;
    if (!screenshotPadBinding(target_buttons, target_lt)) {
        screenshots_.pad_chord_latched = false;
        return false;
    }
    const bool matched = ((reading.buttons & target_buttons) == target_buttons) && (!target_lt || reading.left_trigger);
    if (!matched) {
        if (screenshots_.pad_chord_latched) shotLetGo();
        screenshots_.pad_chord_latched = false;
        return false;
    }
    if (!screenshots_.pad_chord_latched) {
        screenshots_.pad_chord_latched = true;
        if (!shotOrClip(0)) captureScreenshot(false);
    }
    return true;
}

bool Launcher::screenshotsRecordKey(WPARAM key, bool repeated) {
    if (screenshots_.record_mode == ScreenshotsState::RecordMode::none) return false;
    if (key == VK_ESCAPE) {
        screenshots_.record_mode = ScreenshotsState::RecordMode::none;
        screenshots_.pad_record_started = 0;
        buildSettingsRows();
        updateScreenshotHotkey();
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (screenshots_.record_mode != ScreenshotsState::RecordMode::keyboard) return false;
    const uint32_t vk = static_cast<uint32_t>(key);
    if (repeated || isModifierVk(vk)) return true; // The Enter that began it, still held; or wait for the non-modifier key.
    uint32_t mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
    if (!usableKeyChord(mods, vk)) {
        showNotification(NotificationKind::error, tr(L"Skrót zrzutu ekranu"), tr(L"Ten klawisz potrzebuje Ctrl albo Alt."));
        return true;
    }
    settings_.screenshot_custom_vk = vk;
    settings_.screenshot_custom_mods = mods;
    screenshots_.record_mode = ScreenshotsState::RecordMode::none;
    configureScreenshotHotkey();
    settingsChanged();
    buildSettingsRows();
    audio_.context();
    showNotification(NotificationKind::launch, tr(L"Skrót zrzutu ekranu"), screenshotKeyLabel());
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// ---- Scanning, thumbnails, capture & deletion ----------------------------------------------------

std::vector<screenshots::GameInfo> Launcher::screenshotGameCatalog() const {
    std::vector<screenshots::GameInfo> catalog;
    const auto addFrom = [&](const std::vector<Game>& list) {
        for (const auto& g : list) {
            if (!isGame(g)) continue;
            catalog.push_back({gameKey(g), g.app_id, g.shortcut_id, g.name, g.source, g.install_directory});
        }
    };
    addFrom(installed_library_);
    addFrom(uninstalled_library_);
    return catalog;
}

screenshots::ScanOptions Launcher::screenshotScanOptions() const {
    screenshots::ScanOptions options;
    options.own_folder = settings_.screenshots_folder;
    options.steam_root = findSteamRoot();
    options.steam_account = account_;
    options.include_steam = settings_.screenshots_steam;
    options.extra = settings_.screenshots_extra;
    options.games = screenshotGameCatalog();
    return options;
}

void Launcher::addScreenshotFolder(const std::filesystem::path& chosen) {
    if (!settingsOpen() || chosen.empty() || !chosen.is_absolute()) return;
    const auto picked = screenshots::pictureFolder(chosen);
    auto& extra = settings_.screenshots_extra;
    const auto refuse = [&](std::wstring reason) { showNotification(NotificationKind::error, std::move(reason), picked.wstring()); };
    if (picked == picked.root_path()) { refuse(tr(L"Nie można dodać tego katalogu")); return; } // A whole disk.
    if (extra.size() >= screenshots::max_extra_folders) { refuse(tr(L"Osiągnięto limit katalogów: ") + std::to_wstring(screenshots::max_extra_folders)); return; }
    if (picked == screenshots::effectiveFolder(settings_.screenshots_folder) || std::find(extra.begin(), extra.end(), picked) != extra.end()) {
        refuse(tr(L"Ten katalog jest już dodany")); return;
    }
    extra.push_back(picked);
    settingsChanged(); audio_.context();
    buildSettingsRows();
}

void Launcher::openScreenshots(std::string game_filter) {
    if (!profileMay(profiles::Action::screenshots)) return;
    desktopLeaveLibrary();
    rememberPlace();
    cancelEnterHold();
    closeQuick();
    screen_ = ScreenMode::screenshots;
    auto& ui = screenshots_.ui;
    ui.game_filter = std::move(game_filter);
    ui.game_filter_name.clear();
    ui.dropdown_open = false;
    ui.dropdown_progress = 0;
    ui.dropdown_focus = 0;
    ui.dropdown_scroll = ui.dropdown_scroll_target = 0;
    ui.viewer_open = false;
    ui.viewer_progress = 0;
    ui.viewer_focus = -1;
    ui.confirm_delete = false;
    ui.confirm_progress = 0;
    ui.confirm_choice = 1;
    ui.confirm_glide = 1.0f;
    ui.header_focus = -1;
    ui.focus = 0;
    ui.scroll = ui.scroll_target = 0;
    ui.hover_tile = -1;
    ui.hover_action = -100;
    ui.hover_dropdown = -1;
    ui.hover_viewer = -1;
    ui.hover_confirm = -1;
    screenshots_.full_loaded_id.clear();
    renderer_.clearScreenshotFull();
    refreshScreenshots();
    audio_.quick();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeScreenshots() {
    auto& ui = screenshots_.ui;
    ui.dropdown_open = false;
    ui.dropdown_progress = 0;
    ui.viewer_open = false;
    ui.viewer_progress = 0;
    ui.viewer_focus = -1;
    ui.confirm_delete = false;
    ui.confirm_progress = 0;
    stopScreenshotClip();
    screenshots_.full_loaded_id.clear();
    renderer_.clearScreenshotFull();
    renderer_.resetScreenshotThumbnails(0);
    renderer_.resetScreenshotGroupCovers(0);
    screenshots_.thumbs_requested.clear();
    showCategory(category_);
}

void Launcher::refreshScreenshots() {
    screenshots_.ui.loading = true;
    screenshots_.scan_busy = true;
    const uint64_t generation = ++screenshots_.scan_generation;
    runOnWorker([opts = screenshotScanOptions()] { return screenshots::scanAll(opts); },
                [generation, revision = screenshots_.revision](Launcher& app, std::optional<std::vector<screenshots::Entry>> entries) {
        if (generation != app.screenshots_.scan_generation) return;
        if (entries && revision != app.screenshots_.revision) { app.refreshScreenshots(); return; } // One taken or deleted meanwhile: looked for too early.
        app.screenshots_.scan_busy = false;
        app.screenshots_.scanned_once = true;
        app.screenshots_.ui.loading = false;
        if (entries) app.screenshots_.ui.change([&](auto& all) { all = std::move(*entries); });
        ++app.screenshots_.revision;
        if (app.screenshots_.ui.visible.empty() && app.screenshots_.ui.header_focus < 0)
            app.screenshots_.ui.header_focus = 0;
        app.syncScreenshotGroupCovers();
        app.syncScreenshotThumbnails(true);
        if (app.screenshots_.ui.viewer_open) app.requestScreenshotFull();
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::syncScreenshotGroupCovers() {
    if (!screenshotsOpen()) return;
    const auto& groups = screenshots_.ui.groups;
    const uint64_t generation = ++screenshots_.group_cover_generation;
    renderer_.resetScreenshotGroupCovers(groups.size());
    if (groups.empty()) return;

    struct FallbackJob { size_t slot; std::filesystem::path file; std::filesystem::path fallback; };
    std::vector<FallbackJob> fallbacks;

    for (size_t i = 0; i < groups.size(); ++i) {
        const auto& g = groups[i];
        if (!g.key.empty()) {
            if (const auto* art = art_.find(g.key); art && art->cover) {
                renderer_.setScreenshotGroupCover(i, art->cover);
                continue;
            }
            for (const auto* list : {&installed_library_, &uninstalled_library_}) {
                const auto it = std::find_if(list->begin(), list->end(), [&](const Game& game) { return gameKey(game) == g.key; });
                if (it != list->end()) {
                    requestArt(*it, CoverMessage::Kind::cover);
                    break;
                }
            }
        }
        // Instant fallback: first screenshot of this game until (or if no) square cover exists.
        // Prefer the full screenshot over Steam's tiny 200x112 thumbnail so crops stay crisp.
        if (!g.indices.empty()) {
            const size_t entry_idx = g.indices.front();
            if (entry_idx < screenshots_.ui.all.size()) {
                const auto& e = screenshots_.ui.all[entry_idx];
                const auto primary = !e.path.empty() ? e.path : e.thumbnail;
                const auto alt = (!e.path.empty() && !e.thumbnail.empty() && e.thumbnail != e.path) ? e.thumbnail : std::filesystem::path{};
                fallbacks.push_back({i, primary, alt});
            }
        }
    }
    if (fallbacks.empty()) return;

    auto post = uiPost();
    work_.start([post, generation, fallbacks = std::move(fallbacks)] {
        for (const auto& job : fallbacks) {
            auto shared = readScreenshotFile(job.file, job.fallback);
            if (!shared) continue;
            post([generation, slot = job.slot, shared = std::move(shared)](Launcher& app) mutable {
                if (generation != app.screenshots_.group_cover_generation || !app.screenshotsOpen()) return;
                // Do not overwrite if a real library cover arrived in the meantime.
                if (slot < app.screenshots_.ui.groups.size()) {
                    const auto& key = app.screenshots_.ui.groups[slot].key;
                    if (!key.empty()) {
                        if (const auto* art = app.art_.find(key); art && art->cover) return;
                    }
                }
                app.renderer_.setScreenshotGroupCover(slot, std::move(shared));
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            });
        }
    });
}

void Launcher::screenshotsArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image) {
    if (!screenshotsOpen() || !image || kind != CoverMessage::Kind::cover || key.empty()) return;
    bool updated = false;
    for (size_t i = 0; i < screenshots_.ui.groups.size(); ++i) {
        if (screenshots_.ui.groups[i].key == key) {
            renderer_.setScreenshotGroupCover(i, image);
            updated = true;
        }
    }
    if (updated) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::syncScreenshotThumbnails(bool reset) {
    if (!screenshotsOpen()) return;
    if (reset) {
        ++screenshots_.thumb_generation;
        screenshots_.thumbs_requested.clear();
        renderer_.resetScreenshotThumbnails(screenshots_.ui.visible.size());
    }
    pumpScreenshotThumbnails();
}

// Reads the tiles' pictures, three files at a time: those the last frame drew first, then the rows around them, and
// lets go of the ones far away. Called after every frame of the gallery and after each file, so it follows any
// scrolling, layout and window size.
void Launcher::pumpScreenshotThumbnails() {
    constexpr int lanes = 3, attempts = 3;
    const int count = static_cast<int>(screenshots_.ui.visible.size());
    if (!screenshotsOpen() || !count) return;
    int first = renderer_.screenshotsShown().first, last = renderer_.screenshotsShown().second;
    if (last < first) { first = std::max(0, screenshots_.ui.focus - 8); last = first + 16; } // Not drawn yet.
    if (screenshots_.ui.viewer_open) { // Paging through the viewer, the grid stays behind.
        first = std::max(0, screenshots_.ui.viewer_index - 2); last = first + 4;
    }
    first = std::clamp(first, 0, count - 1); last = std::clamp(last, first, count - 1);
    const int around = settings_.low_memory ? 8 : 24;
    const int begin = std::max(0, first - around), end = std::min(count, last + around + 1);
    auto& asked = screenshots_.thumbs_requested;
    if (asked.size() > static_cast<size_t>(end - begin + around * 2)) // Far ones: as good as never asked for.
        for (int i = 0; i < count; ++i) {
            if (i >= begin - around && i < end + around) continue;
            const auto* entry = screenshots_.ui.entryAt(i);
            if (entry && asked.erase(entry->id)) renderer_.releaseScreenshotThumbnail(static_cast<size_t>(i));
        }
    const auto distance = [&](int i) { return i < first ? first - i : i > last ? i - last : 0; };
    while (screenshots_.thumbs_reading < lanes) {
        int next = -1;
        for (int i = begin; i < end; ++i) {
            const auto* entry = screenshots_.ui.entryAt(i);
            if (entry && !asked.contains(entry->id) && (next < 0 || distance(i) < distance(next))) next = i;
        }
        if (next < 0) return;
        const auto& entry = *screenshots_.ui.entryAt(next);
        // The full file rather than Steam's 200x112 thumbnail, so tiles stay crisp on HiDPI panels and 4K TVs.
        const auto file = entry.path.empty() ? entry.thumbnail : entry.path;
        const auto spare = entry.thumbnail == file ? std::filesystem::path{} : entry.thumbnail;
        asked.insert(entry.id);
        ++screenshots_.thumbs_reading;
        struct Read { ImageBytes picture; uint32_t seconds = 0; };
        const bool started = runOnWorker([file, spare] {
            for (int attempt = 1;; ++attempt) {
                Read read;
                read.picture = readScreenshotFile(file, spare, &read.seconds);
                if (read.picture || attempt == attempts) return read;
                std::this_thread::sleep_for(std::chrono::milliseconds(300)); // Steam may still be writing it.
            }
        }, [generation = screenshots_.thumb_generation, slot = static_cast<size_t>(next), id = entry.id](Launcher& app, std::optional<Read> read) {
            --app.screenshots_.thumbs_reading;
            if (read && read->seconds) for (auto& one : app.screenshots_.ui.all) if (one.id == id) one.seconds = read->seconds;
            // Scrolled far away meanwhile (its id was erased), or another list: dropped.
            if (generation == app.screenshots_.thumb_generation && app.screenshotsOpen() && app.screenshots_.thumbs_requested.contains(id) && read && read->picture) {
                app.renderer_.setScreenshotThumbnail(slot, std::move(read->picture));
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            }
            app.pumpScreenshotThumbnails();
        });
        if (!started) { --screenshots_.thumbs_reading; return; }
    }
}

void Launcher::stopScreenshotClip() {
    auto& shots = screenshots_;
    shots.playing_id.clear();
    shots.ui.clip_playing = shots.ui.clip_paused = false;
    if (!shots.player.active()) return;
    shots.player.stop();
    audio_.duckMusic(video_player_.active() && settings_.video_volume > 0);
}

// The clip the viewer stands on plays, over and over, with its sound; leaving it stops it.
bool Launcher::tickScreenshotClip() {
    auto& shots = screenshots_;
    const auto* entry = shots.ui.viewer_open ? shots.ui.entryAt(shots.ui.viewer_index) : nullptr;
    if (!entry || !entry->video || closing_) { if (!shots.playing_id.empty()) stopScreenshotClip(); return false; }
    if (shots.playing_id != entry->id) {
        stopScreenshotClip();
        shots.playing_id = entry->id;
        shots.ui.clip_playing = shots.player.open(entry->path, runtime_started_ ? 1.0 : 0.0);
        if (shots.ui.clip_playing) audio_.duckMusic(true);
    }
    if (!shots.ui.clip_playing) return false;
    if (shots.player.failed()) { shots.ui.clip_playing = false; shots.player.stop(); audio_.duckMusic(video_player_.active() && settings_.video_volume > 0); return true; }
    shots.player.setPaused(shots.ui.clip_paused || shots.ui.confirm_delete || IsIconic(hwnd_));
    uint32_t width = 0, height = 0;
    if (shots.player.frame(shots.clip_frame, width, height, 1920)) renderer_.setScreenshotFrame(shots.clip_frame.data(), width, height);
    return !shots.player.paused();
}

bool Launcher::screenshotClipToggle() {
    auto& ui = screenshots_.ui;
    if (!ui.viewer_open || ui.confirm_delete || !ui.clip_playing) return false;
    ui.clip_paused = !ui.clip_paused;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// The device was made again and the gallery's pictures went with it (their bytes are not kept): read again.
void Launcher::screenshotsArtLost() {
    if (!screenshotsOpen()) return;
    syncScreenshotThumbnails(true);
    syncScreenshotGroupCovers();
    screenshots_.full_loaded_id.clear();
    requestScreenshotFull();
}

void Launcher::requestScreenshotFull() {
    if (!screenshotsOpen() || !screenshots_.ui.viewer_open) return;
    const auto* entry = screenshots_.ui.entryAt(screenshots_.ui.viewer_index);
    if (!entry) return;
    screenshotSteamState();
    if (screenshots_.full_loaded_id == entry->id) return;
    screenshots_.full_loaded_id = entry->id;
    renderer_.clearScreenshotFull();
    if (entry->video) return; // Its moving picture comes from tickScreenshotClip.

    const uint64_t generation = ++screenshots_.full_generation;
    const auto path = entry->path, spare = entry->thumbnail;
    const auto id = entry->id;
    auto post = uiPost();
    work_.start([post, generation, path, spare, id] {
        auto shared = readScreenshotFile(path, spare);
        if (!shared) return;
        post([generation, id, shared = std::move(shared)](Launcher& app) mutable {
            if (generation != app.screenshots_.full_generation || !app.screenshotsOpen() || !app.screenshots_.ui.viewer_open) return;
            if (app.screenshots_.full_loaded_id != id) return;
            app.renderer_.setScreenshotFull(std::move(shared));
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    });
}

// Whose picture it is; the launcher's own without a key.
screenshots::GameInfo Launcher::shotGame(const std::string& key) const {
    screenshots::GameInfo info;
    info.name = L"Launchme";
    if (key.empty()) return info;
    info.key = key;
    for (const auto* list : {&installed_library_, &uninstalled_library_})
        for (const auto& g : *list)
            if (gameKey(g) == key) {
                info.app_id = g.app_id;
                info.shortcut_id = g.shortcut_id;
                info.name = g.name;
                info.source = g.source;
                return info;
            }
    return info;
}

// Right away, so that the newest one appears on top.
void Launcher::addToGallery(const screenshots::Entry& saved) {
    screenshots_.ui.change([&](auto& all) {
        std::erase_if(all, [&](const screenshots::Entry& e) { return e.id == saved.id; }); // A scan may have found it first.
        all.insert(all.begin(), saved);
    });
    ++screenshots_.revision;
    if (screenshotsOpen()) {
        syncScreenshotGroupCovers();
        syncScreenshotThumbnails(true);
        if (screenshots_.ui.viewer_open) requestScreenshotFull();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::captureScreenshot(bool manual_button) {
    if (!profileMay(profiles::Action::screenshots)) return;
    if (screenshots_.ui.capturing) return;
    const uint64_t now_tick = GetTickCount64();
    if (!manual_button && now_tick - screenshots_.last_capture_at < capture_cooldown_ms) return;

    const auto snapshot = overlay_backend_.read ? overlay_backend_.read() : overlay_monitor_.snapshot();
    const bool in_game = snapshot.target.has_value();
    if (!manual_button && !in_game && !settings_.screenshots_outside_games) return;

    const auto game_info = shotGame(in_game ? snapshot.target->key : std::string{});

    auto capture_fn = screenshots_.capture_fn;
    screen_capture::Request req;
#ifdef _WIN32
    req.target_window = in_game ? snapshot.target->window : (manual_button ? hwnd_ : nullptr);
#elif defined(__linux__)
    if (in_game) {
        req.processes.push_back(snapshot.target->process);
        // The newest process may be a helper. Resolve the whole game's processes on the worker.
        const auto& key = snapshot.target->key;
        if (!capture_fn) capture_fn = [game = libraryGame(key), job = trackedJob(key), find = quick_resume_.find](screen_capture::Request request) {
            const auto running = find(game);
            request.processes.insert(request.processes.end(), running.begin(), running.end());
            if (job) {
                const auto session = launchJobProcesses(job);
                request.processes.insert(request.processes.end(), session.begin(), session.end());
            }
            return screen_capture::capture(request);
        };
    }
#endif
    req.crop_to_window = in_game;

    screenshots_.last_capture_at = now_tick;
    screenshots_.ui.capturing = true;
    const auto folder = settings_.screenshots_folder;
    const bool use_jpeg = settings_.screenshots_jpeg;
    const uint64_t now_unix = unix_time::now();
    InvalidateRect(hwnd_, nullptr, FALSE);

    auto post = uiPost();
    work_.start([post, req, folder, use_jpeg, game_info, capture_fn, now_unix] {
        const auto captured = capture_fn ? capture_fn(req) : screen_capture::capture(req);
        if (!captured.ok || captured.image.pixels.empty()) {
            post([err = captured.error](Launcher& app) {
                app.screenshots_.ui.capturing = false;
                app.showNotification(NotificationKind::error, tr(L"Nie udało się zrobić zrzutu ekranu"), err);
                InvalidateRect(app.hwnd_, nullptr, FALSE);
            });
            return;
        }
        auto encoded = use_jpeg ? image_codec::encodeJpeg(captured.image, 0.92f)
                                : image_codec::encodePng(captured.image);
        const auto saved = screenshots::saveCapturedBytes(folder, game_info, encoded, use_jpeg ? L".jpg" : L".png",
                                                          captured.image.width, captured.image.height, now_unix);
        auto thumb = encoded.empty() ? ImageBytes{} : shareImage(std::move(encoded));
        post([saved, thumb = std::move(thumb)](Launcher& app) mutable {
            app.screenshots_.ui.capturing = false;
            if (!saved) {
                app.showNotification(NotificationKind::error, tr(L"Nie udało się zapisać zrzutu ekranu"), L"");
                InvalidateRect(app.hwnd_, nullptr, FALSE);
                return;
            }
            app.audio_.context();
            if (app.showNotification(NotificationKind::launch, tr(L"Zapisano zrzut ekranu"), saved->game_name, 0,
                                     {NoticeTarget::Action::screenshots, saved->game_key}) && thumb)
                app.notifications_.back().cover = thumb;
            app.addToGallery(*saved);
        });
    }, [post](std::exception_ptr) { // As when the picture is too big for the memory left: the next one may be taken.
        post([](Launcher& app) {
            app.screenshots_.ui.capturing = false;
            app.showNotification(NotificationKind::error, tr(L"Nie udało się zapisać zrzutu ekranu"), L"");
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    });
}

void Launcher::deleteSelectedScreenshot() {
    const auto* entry = screenshots_.ui.selected();
    if (!entry) { screenshots_.ui.confirm_delete = false; return; }
    const auto copy = *entry;
    const auto folder = settings_.screenshots_folder;
    const auto remove_fn = screenshots_.remove_fn;
    screenshots_.ui.confirm_delete = false;
    if (copy.video) { stopScreenshotClip(); screenshots_.playing_id = copy.id; } // Windows deletes no file that is being read.

    auto post = uiPost();
    work_.start([post, copy, folder, remove_fn] {
        const bool ok = remove_fn ? remove_fn(copy, folder) : screenshots::removeEntry(copy, folder, true);
        post([ok, id = copy.id, name = copy.game_name, clip = copy.video](Launcher& app) {
            if (!ok) {
                app.screenshots_.playing_id.clear();
                app.showNotification(NotificationKind::error, tr(L"Nie udało się usunąć zrzutu"), name);
                InvalidateRect(app.hwnd_, nullptr, FALSE);
                return;
            }
            ++app.screenshots_.revision;
            app.screenshots_.ui.change([&](auto& all) { std::erase_if(all, [&](const screenshots::Entry& e) { return e.id == id; }); });
            app.screenshots_.full_loaded_id.clear();
            app.renderer_.clearScreenshotFull();
            if (app.screenshotsOpen()) {
                app.syncScreenshotGroupCovers();
                app.syncScreenshotThumbnails(true);
                if (app.screenshots_.ui.viewer_open) app.requestScreenshotFull();
            }
            app.audio_.context();
            app.showNotification(NotificationKind::launch, clip ? tr(L"Usunięto klip") : tr(L"Usunięto zrzut ekranu"), name);
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Whether the picture in the viewer can go to Steam's own, and whether it went.
void Launcher::screenshotSteamState() {
    auto& ui = screenshots_.ui;
    using Steam = screenshots_ui::State::Steam;
    ui.steam_app = 0;
    ui.steam = Steam::offered;
    const auto* entry = ui.viewer_open ? ui.entryAt(ui.viewer_index) : nullptr;
    if (entry && !entry->video && entry->source != screenshots::Source::steam && !entry->game_key.empty() && steam_screenshot::accepts(entry->path) &&
        (screenshots_.steam_fn || steam_screenshot::supported())) {
        const auto game = shotGame(entry->game_key);
        if (game.source == GameSource::steam && game.app_id && game.app_id < 0x80000000u) ui.steam_app = game.app_id;
        if (screenshots_.steam_added.contains(entry->id)) ui.steam = Steam::added;
        else if (screenshots_.steam_adding == entry->id) ui.steam = Steam::adding;
    }
    if (!ui.steam_app && ui.viewer_focus == 3) ui.viewer_focus = 0;
}

void Launcher::screenshotToSteam() {
    using Result = steam_screenshot::Result;
    auto& shots = screenshots_;
    const auto* entry = shots.ui.viewer_open ? shots.ui.entryAt(shots.ui.viewer_index) : nullptr;
    if (!entry || !shots.ui.steam_app || !shots.steam_adding.empty()) return;
    if (shots.ui.steam == screenshots_ui::State::Steam::added) { // There it is shared, with its own choice of who sees it.
        execute_(hwnd_, {L"steam://open/screenshots/" + std::to_wstring(shots.ui.steam_app), {}, {}, ActionKind::open_client});
        return;
    }
    shots.steam_adding = entry->id;
    steam_screenshot::Request request{shots.ui.steam_app, entry->width, entry->height, entry->path};
    const bool started = runOnWorker([request, add = shots.steam_fn ? shots.steam_fn : steam_screenshot::add] { return add(request); },
        [id = entry->id, name = entry->game_name](Launcher& app, std::optional<Result> result) {
            app.screenshots_.steam_adding.clear();
            const auto got = result.value_or(Result::failed);
            if (got == Result::added) {
                app.screenshots_.steam_added.insert(id);
                app.audio_.context();
                app.showNotification(NotificationKind::launch, tr(L"Dodano do Steam"), tr(L"Wyślesz go ze Steama: Widok → Zrzuty ekranu."));
            } else {
                app.showNotification(NotificationKind::error, tr(L"Nie udało się dodać zrzutu do Steam"),
                    got == Result::no_steam ? std::wstring(tr(L"Uruchom Steam. Jeśli działa jako administrator, Launchme też musi.")) :
                    got == Result::not_owned ? std::wstring(tr(L"Zalogowane konto Steam nie ma tej gry.")) :
                    got == Result::refused ? std::wstring(tr(L"Steam nie przyjął tego pliku.")) : name);
            }
            app.screenshotSteamState();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    if (!started) shots.steam_adding.clear();
    screenshotSteamState();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The viewer's picture before or after, whichever button has the focus.
void Launcher::screenshotsStep(int step) {
    auto& ui = screenshots_.ui;
    const int focus = std::exchange(ui.viewer_focus, -1);
    screenshotsMove(step, 0);
    ui.viewer_focus = focus == 3 && !ui.steam_app ? 0 : focus;
}

void Launcher::openScreenshotFolder() {
    std::filesystem::path folder = screenshots::effectiveFolder(settings_.screenshots_folder);
    if (const auto* entry = screenshots_.ui.selected(); entry && !entry->path.empty()) {
        folder = entry->path.parent_path();
    }
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto wide = folder.wstring();
    ShellExecuteW(hwnd_, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---- Animation & TV / Desktop input --------------------------------------------------------------

bool Launcher::tickScreenshots(float dt) {
    if (!screenshotsOpen()) return false;
    auto& ui = screenshots_.ui;
    bool moving = tickScreenshotClip();

    const auto stepScalar = [&](float& value, float target, float speed) {
        const float diff = target - value;
        if (std::abs(diff) < 0.002f) {
            if (value != target) { value = target; moving = true; }
            return;
        }
        value += diff * std::min(1.0f, dt * speed);
        moving = true;
    };
    const auto stepLinear = [&](float& value, float target, float duration) {
        if (value == target) return;
        const float step = ui_motion::part(dt, std::max(0.01f, duration));
        if (value < target) value = std::min(target, value + step);
        else value = std::max(target, value - step);
        moving = true;
    };

    const float diff = ui.scroll_target - ui.scroll;
    if (std::abs(diff) >= 0.5f) {
        ui.scroll += diff * std::min(1.0f, ui_motion::part(dt, 1.0f / 14));
        moving = true;
    } else if (ui.scroll != ui.scroll_target) {
        ui.scroll = ui.scroll_target;
        moving = true;
    }

    const float ddiff = ui.dropdown_scroll_target - ui.dropdown_scroll;
    if (std::abs(ddiff) >= 0.5f) {
        ui.dropdown_scroll += ddiff * std::min(1.0f, ui_motion::part(dt, 1.0f / 16));
        moving = true;
    } else if (ui.dropdown_scroll != ui.dropdown_scroll_target) {
        ui.dropdown_scroll = ui.dropdown_scroll_target;
        moving = true;
    }

    stepLinear(ui.dropdown_progress, ui.dropdown_open ? 1.0f : 0.0f, 0.16f);
    stepLinear(ui.viewer_progress, ui.viewer_open ? 1.0f : 0.0f, 0.18f);
    stepLinear(ui.confirm_progress, ui.confirm_delete ? 1.0f : 0.0f, 0.17f);
    stepScalar(ui.confirm_glide, static_cast<float>(ui.confirm_choice), 18.0f);
    return moving;
}

void Launcher::screenshotsSetFilter(std::string game_filter) {
    auto& ui = screenshots_.ui;
    ui.game_filter = std::move(game_filter);
    ui.game_filter_name.clear();
    ui.dropdown_open = false;
    ui.focus = 0;
    ui.scroll = ui.scroll_target = 0;
    desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    ui.rebuildVisible();
    ui.header_focus = ui.visible.empty() ? 0 : -1;
    syncScreenshotThumbnails(true);
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::screenshotsSetShow(int index) {
    auto& ui = screenshots_.ui;
    const auto next = static_cast<screenshots_ui::Show>(std::clamp(index, 0, screenshots_ui::show_count - 1));
    if (!ui.clips || next == ui.show) { navigationBoundary(); return; }
    ui.show = next;
    ui.dropdown_open = false;
    ui.focus = 0;
    ui.scroll = ui.scroll_target = 0;
    desktop_sheet_scroll_ = desktop_sheet_scroll_target_ = 0;
    ui.rebuildVisible();
    syncScreenshotGroupCovers();
    syncScreenshotThumbnails(true);
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::screenshotsOpenDropdown(bool open) {
    auto& ui = screenshots_.ui;
    if (ui.confirm_delete || ui.viewer_open) return;
    if (open == ui.dropdown_open) return;
    ui.dropdown_open = open;
    if (open) {
        ui.header_focus = 0;
        ui.dropdown_focus = ui.activeFilterIndex();
        const auto view = renderer_.viewport();
        const screenshots_ui::Layout layout{view.width, view.height};
        ui.dropdown_scroll = ui.dropdown_scroll_target =
            layout.revealDropdown(ui.dropdown_focus, ui.dropdownCount(), 0.0f);
        audio_.context();
    } else {
        audio_.navigate();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::screenshotsOpenConfirm() {
    auto& ui = screenshots_.ui;
    const auto* entry = ui.selected();
    if (!entry) return;
    ui.dropdown_open = false;
    ui.confirm_delete = true;
    ui.confirm_choice = 1;
    ui.confirm_glide = 1.0f;
    ui.confirm_subtitle = entry->game_name + L" · " + screenshots::formatTimestamp(entry->captured_at);
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::screenshotsMove(int dx, int dy) {
    auto& ui = screenshots_.ui;
    if (ui.confirm_delete) {
        const int delta = dy != 0 ? dy : dx;
        if (delta != 0) {
            const int next = std::clamp(ui.confirm_choice + (delta < 0 ? -1 : 1), 0, 1);
            if (next == ui.confirm_choice) { navigationBoundary(); return; }
            ui.confirm_choice = next;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (ui.dropdown_open) {
        if (dy != 0) {
            const int total = ui.dropdownCount();
            const int next = std::clamp(ui.dropdown_focus + (dy < 0 ? -1 : 1), 0, std::max(0, total - 1));
            if (next == ui.dropdown_focus) { navigationBoundary(); return; }
            ui.dropdown_focus = next;
            const auto view = renderer_.viewport();
            const screenshots_ui::Layout layout{view.width, view.height};
            ui.dropdown_scroll_target = layout.revealDropdown(ui.dropdown_focus, total, ui.dropdown_scroll_target);
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (ui.viewer_open) {
        if (dy < 0 && ui.viewer_focus < 0) {
            ui.viewer_focus = 0; // Move focus onto top-right action bar (Otwórz folder / Usuń / Zamknij).
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (dy > 0 && ui.viewer_focus >= 0) {
            ui.viewer_focus = -1; // Return to browsing screenshots.
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (ui.viewer_focus >= 0 && dx != 0) {
            const int next = ui.viewerNeighbour(dx < 0 ? -1 : 1);
            if (next == ui.viewer_focus) { navigationBoundary(); return; }
            ui.viewer_focus = next;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (ui.viewer_focus < 0 && dx != 0 && !ui.visible.empty()) {
            const int next = std::clamp(ui.viewer_index + (dx < 0 ? -1 : 1), 0, static_cast<int>(ui.visible.size()) - 1);
            if (next == ui.viewer_index) { navigationBoundary(); return; }
            ui.viewer_index = next;
            ui.focus = next;
            requestScreenshotFull();
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (ui.header_focus != -1) {
        if (dy > 0 && !ui.visible.empty()) {
            ui.header_focus = -1;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (dx < 0 && ui.header_focus != -2) {
            ui.header_focus = ui.header_focus == 0 && ui.clips ? -3 : -2; // Pictures or clips, then the back button on the left.
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (dx > 0 && ui.header_focus != 0) {
            ui.header_focus = ui.header_focus == -2 && ui.clips ? -3 : 0; // Filter dropdown button on the right.
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        navigationBoundary();
        return;
    }
    if (ui.visible.empty()) {
        if (dy < 0) { ui.header_focus = 0; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    const auto view = renderer_.viewport();
    const screenshots_ui::Layout layout{view.width, view.height};
    const int cols = layout.columns();
    const int count = static_cast<int>(ui.visible.size());
    int next = ui.focus;
    if (dx != 0) next = std::clamp(ui.focus + (dx < 0 ? -1 : 1), 0, count - 1);
    if (dy < 0) {
        if (ui.focus < cols) {
            ui.header_focus = 0; // Straight from top row to the single game filter dropdown.
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        next = std::max(0, ui.focus - cols);
    } else if (dy > 0) {
        next = std::min(count - 1, ui.focus + cols);
    }
    if (next == ui.focus) { navigationBoundary(); return; }
    ui.focus = next;
    ui.scroll_target = layout.reveal(ui.focus, count, ui.scroll_target);
    syncScreenshotThumbnails(false);
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::screenshotsAccept() {
    auto& ui = screenshots_.ui;
    if (ui.confirm_delete) {
        if (ui.confirm_choice == 0) deleteSelectedScreenshot();
        else { ui.confirm_delete = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    if (ui.dropdown_open) {
        if (ui.dropdown_focus <= 0) screenshotsSetFilter({});
        else if (static_cast<size_t>(ui.dropdown_focus - 1) < ui.groups.size())
            screenshotsSetFilter(ui.groups[static_cast<size_t>(ui.dropdown_focus - 1)].key);
        else screenshotsOpenDropdown(false);
        return;
    }
    if (ui.viewer_open) {
        if (ui.viewer_focus == 0) { openScreenshotFolder(); return; }
        if (ui.viewer_focus == 1) { screenshotsOpenConfirm(); return; }
        if (ui.viewer_focus == 3) { screenshotToSteam(); return; }
        if (ui.viewer_focus == 2) {
            ui.viewer_open = false;
            ui.viewer_focus = -1;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (screenshotClipToggle()) return;
        // Pressing Enter/A while viewing the image brings focus to the action bar.
        ui.viewer_focus = 0;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (ui.header_focus == -2) { closeScreenshots(); audio_.navigate(); return; }
    if (ui.header_focus == 0) { screenshotsOpenDropdown(true); return; }
    if (ui.header_focus == -3) { screenshotsSetShow((static_cast<int>(ui.show) + 1) % screenshots_ui::show_count); return; }
    if (ui.visible.empty()) return;
    ui.viewer_open = true;
    ui.viewer_index = ui.focus;
    ui.viewer_focus = -1;
    requestScreenshotFull();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The page is open: one picture of it in the viewer.
void Launcher::screenshotsShow(const std::string& id) {
    auto& ui = screenshots_.ui;
    for (int i = 0; i < static_cast<int>(ui.visible.size()); ++i) {
        const auto* entry = ui.entryAt(i);
        if (!entry || entry->id != id) continue;
        ui.focus = i;
        screenshotsAccept();
        return;
    }
}

bool Launcher::screenshotsBack() {
    auto& ui = screenshots_.ui;
    if (ui.confirm_delete) {
        ui.confirm_delete = false;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (ui.dropdown_open) {
        screenshotsOpenDropdown(false);
        return true;
    }
    if (ui.viewer_open) {
        ui.viewer_open = false;
        ui.viewer_focus = -1;
        audio_.navigate();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    closeScreenshots();
    audio_.navigate();
    return true;
}

bool Launcher::screenshotsKey(WPARAM key) {
    auto& ui = screenshots_.ui;
    if (key == VK_LEFT) { screenshotsMove(-1, 0); return true; }
    if (key == VK_RIGHT) { screenshotsMove(1, 0); return true; }
    if (key == VK_UP) { screenshotsMove(0, -1); return true; }
    if (key == VK_DOWN) { screenshotsMove(0, 1); return true; }
    if (key == VK_RETURN || key == VK_SPACE) { screenshotsAccept(); return true; }
    if (key == VK_ESCAPE || key == VK_BACK) { screenshotsBack(); return true; }
    if (key == VK_DELETE && !ui.confirm_delete && !ui.dropdown_open && ui.selected()) {
        screenshotsOpenConfirm();
        return true;
    }
    if (key == 'F' && !ui.confirm_delete && !ui.viewer_open) {
        screenshotsOpenDropdown(!ui.dropdown_open);
        return true;
    }
    if (key == VK_F5) { refreshScreenshots(); return true; }
    const bool shoulder_prev = key == VK_PRIOR || (settings_.qe_categories && key == 'Q');
    const bool shoulder_next = key == VK_NEXT || (settings_.qe_categories && key == 'E');
    if (shoulder_prev || shoulder_next) {
        if (ui.viewer_open && !ui.confirm_delete && !ui.visible.empty()) {
            screenshotsStep(shoulder_prev ? -1 : 1);
        } else if (!ui.confirm_delete && ui.dropdownCount() > 1) {
            const int cur = ui.activeFilterIndex();
            const int total = ui.dropdownCount();
            const int next = (cur + (shoulder_prev ? total - 1 : 1)) % total;
            if (next == 0) screenshotsSetFilter({});
            else screenshotsSetFilter(ui.groups[static_cast<size_t>(next - 1)].key);
        }
        return true;
    }
    return false;
}

void Launcher::screenshotsClick(float x, float y) {
    auto& ui = screenshots_.ui;
    const auto view = renderer_.viewport();
    const screenshots_ui::Layout layout{view.width, view.height};
    if (ui.confirm_delete) {
        if (layout.confirmDeleteButton().contains(x, y)) deleteSelectedScreenshot();
        else if (layout.confirmCancelButton().contains(x, y) || !layout.confirmPanel().contains(x, y)) {
            ui.confirm_delete = false;
            audio_.navigate();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (ui.viewer_open) {
        if (layout.viewerClose().contains(x, y)) { screenshotsBack(); return; }
        if (layout.viewerPrev().contains(x, y)) {
            screenshotsStep(-1);
            return;
        }
        if (layout.viewerNext().contains(x, y)) {
            screenshotsStep(1);
            return;
        }
        if (layout.viewerDelete().contains(x, y)) { screenshotsOpenConfirm(); return; }
        if (layout.viewerFolder().contains(x, y)) { openScreenshotFolder(); return; }
        if (ui.steam_app && layout.viewerSteam().contains(x, y)) { screenshotToSteam(); return; }
        if (y > layout.viewerClose().bottom && y < layout.height - 92) screenshotClipToggle(); // The picture itself.
        return;
    }
    if (ui.dropdown_open) {
        const int row = layout.hitDropdown(x, y, ui.dropdownCount(), ui.dropdown_scroll);
        if (row == 0) { screenshotsSetFilter({}); return; }
        if (row > 0 && static_cast<size_t>(row - 1) < ui.groups.size()) {
            screenshotsSetFilter(ui.groups[static_cast<size_t>(row - 1)].key);
            return;
        }
        screenshotsOpenDropdown(false);
        return;
    }
    if (layout.backButton().contains(x, y)) { screenshotsBack(); return; }
    if (layout.filterButton().contains(x, y)) { screenshotsOpenDropdown(true); return; }
    if (ui.clips) for (int i = 0; i < screenshots_ui::show_count; ++i) if (layout.showPart(i).contains(x, y)) { ui.header_focus = -3; screenshotsSetShow(i); return; }
    const int tile = layout.hitTile(x, y, static_cast<int>(ui.visible.size()), ui.scroll);
    if (tile >= 0) {
        ui.header_focus = -1;
        ui.focus = tile;
        ui.viewer_open = true;
        ui.viewer_index = tile;
        ui.viewer_focus = -1;
        requestScreenshotFull();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::screenshotsHover(float x, float y) {
    auto& ui = screenshots_.ui;
    const auto view = renderer_.viewport();
    const screenshots_ui::Layout layout{view.width, view.height};
    const int old_tile = ui.hover_tile, old_act = ui.hover_action;
    const int old_drop = ui.hover_dropdown, old_view = ui.hover_viewer, old_conf = ui.hover_confirm;
    ui.hover_tile = -1;
    ui.hover_action = -100;
    ui.hover_dropdown = -1;
    ui.hover_viewer = -1;
    ui.hover_confirm = -1;
    if (ui.confirm_delete) {
        if (layout.confirmDeleteButton().contains(x, y)) { ui.hover_confirm = 0; ui.confirm_choice = 0; }
        else if (layout.confirmCancelButton().contains(x, y)) { ui.hover_confirm = 1; ui.confirm_choice = 1; }
    } else if (ui.viewer_open) {
        if (layout.viewerFolder().contains(x, y)) ui.hover_viewer = 0;
        else if (layout.viewerDelete().contains(x, y)) ui.hover_viewer = 1;
        else if (layout.viewerClose().contains(x, y)) ui.hover_viewer = 2;
        else if (layout.viewerPrev().contains(x, y)) ui.hover_viewer = 3;
        else if (layout.viewerNext().contains(x, y)) ui.hover_viewer = 4;
        else if (ui.steam_app && layout.viewerSteam().contains(x, y)) ui.hover_viewer = 5;
    } else if (ui.dropdown_open) {
        const int row = layout.hitDropdown(x, y, ui.dropdownCount(), ui.dropdown_scroll);
        if (row >= 0) { ui.hover_dropdown = row; ui.dropdown_focus = row; }
    } else {
        if (layout.backButton().contains(x, y)) ui.hover_action = -2;
        else if (layout.filterButton().contains(x, y)) ui.hover_action = 0;
        else if (ui.clips && layout.showBar().contains(x, y)) {
            for (int i = 0; i < screenshots_ui::show_count; ++i) if (layout.showPart(i).contains(x, y)) ui.hover_action = -10 - i;
        } else ui.hover_tile = layout.hitTile(x, y, static_cast<int>(ui.visible.size()), ui.scroll);
    }
    if (ui.hover_tile != old_tile || ui.hover_action != old_act || ui.hover_dropdown != old_drop ||
        ui.hover_viewer != old_view || ui.hover_confirm != old_conf) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::screenshotsWheel(int delta) {
    auto& ui = screenshots_.ui;
    if (ui.viewer_open || ui.confirm_delete) return;
    const auto view = renderer_.viewport();
    const screenshots_ui::Layout layout{view.width, view.height};
    if (ui.dropdown_open) {
        ui.dropdown_scroll_target = std::clamp(ui.dropdown_scroll_target + static_cast<float>(delta) * 56.0f, 0.0f,
                                               layout.dropdownMaxScroll(ui.dropdownCount()));
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    ui.scroll_target = std::clamp(ui.scroll_target + static_cast<float>(delta) * 96.0f, 0.0f,
                                  layout.maxScroll(static_cast<int>(ui.visible.size())));
    syncScreenshotThumbnails(false);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::desktopScreenshotsHit(const desktop_ui::SheetHit& hit) {
    using K = desktop_ui::SheetHit::Kind;
    auto& ui = screenshots_.ui;
    if (hit.kind == K::close) { back(); return; }
    if (hit.kind == K::action) {
        switch (hit.index) {
        case -2: openScreenshotFolder(); return;
        case -3: refreshScreenshots(); return;
        case -10: {
            screenshotsStep(-1);
            return;
        }
        case -11: {
            screenshotsStep(1);
            return;
        }
        case -12: screenshotsBack(); return;
        case -13: screenshotsOpenConfirm(); return;
        case -14: openScreenshotFolder(); return;
        case -16: screenshotToSteam(); return;
        case -20: deleteSelectedScreenshot(); return;
        case -21: ui.confirm_delete = false; audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
        case -30: screenshotsOpenDropdown(false); return;
        case -15: screenshotClipToggle(); return;
        case -40: case -41: case -42: screenshotsSetShow(-40 - hit.index); return;
        default: return;
        }
    }
    if (hit.kind == K::nav) {
        screenshotsOpenDropdown(!ui.dropdown_open);
        return;
    }
    if (hit.kind == K::badge) {
        if (hit.index == 0) screenshotsSetFilter({});
        else if (hit.index > 0 && static_cast<size_t>(hit.index - 1) < ui.groups.size())
            screenshotsSetFilter(ui.groups[static_cast<size_t>(hit.index - 1)].key);
        return;
    }
    if (hit.kind == K::tile_action && hit.index >= 0 && static_cast<size_t>(hit.index) < ui.visible.size()) {
        ui.focus = hit.index;
        screenshotsOpenConfirm();
        return;
    }
    if (hit.kind == K::row && hit.index >= 0 && static_cast<size_t>(hit.index) < ui.visible.size()) {
        ui.dropdown_open = false;
        ui.focus = hit.index;
        ui.viewer_open = true;
        ui.viewer_index = hit.index;
        ui.viewer_focus = -1;
        requestScreenshotFull();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
