// Dostosuj wygląd → Wyglądy and Interfejs → Gotowy wygląd: the ready-made looks (Steam-ish, Xbox-ish, PS5-ish, PS3-ish, Switch-ish,
// src/platform/theme_preset.hpp) first, then the looks saved by name in <config>\themes. A ready-made look
// is applied over the current one and can be changed and saved under a name of one's own; it cannot be
// deleted, and its name is not free for a saved look.
#include "launcher.hpp"
#include "../platform/theme_preset.hpp"
#include "../platform/file_io.hpp"

#include <cwctype>
#include <tuple>

using namespace settings_ui;

namespace {
bool sameName(const std::wstring& a, std::wstring_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
}
} // namespace

// The ready-made looks, then the saved ones; a file named like a ready-made look is left out.
std::vector<std::wstring> Launcher::themeLookNames(int* builtins) const {
    std::vector<std::wstring> names;
    for (const auto& look : theme_preset::builtins()) names.emplace_back(look.name);
    if (builtins) *builtins = static_cast<int>(names.size());
    for (auto& name : theme_preset::list())
        if (!theme_preset::builtin(name)) names.push_back(std::move(name));
    return names;
}

// The named look over the current settings: a ready-made one or a saved file. False when it cannot be read.
bool Launcher::themeLookFor(const std::wstring& name, AppSettings& look) const {
    look = settings_;
    if (const auto* ready = theme_preset::builtin(name)) { ready->apply(look); return true; }
    if (!theme_preset::load(name, look)) return false;
    if (look.wallpaper != AppSettings::WallpaperKind::none && !file_io::isFile(look.wallpaper_file)) { // Its file is gone: the wallpaper in use stays.
        look.wallpaper = settings_.wallpaper; look.wallpaper_file = settings_.wallpaper_file; look.wallpaper_id = settings_.wallpaper_id;
    }
    return true;
}

// Which look (ready-made or saved) the current one equals, or -1.
int Launcher::themeMatchingLook(const std::vector<std::wstring>& names) const {
    // A personal look may differ from its built-in base only in sound.
    const auto first = std::min(names.size(), theme_preset::builtins().size());
    for (size_t n = 0; n < names.size(); ++n) {
        const auto i = (first + n) % names.size();
        AppSettings look;
        if (themeLookFor(names[i], look) && theme_preset::sameLook(look, settings_)) return static_cast<int>(i);
    }
    return -1;
}

void Launcher::themeListLooks() {
    theme_.saved = themeLookNames(&theme_.builtins);
    theme_.samples.clear();
    for (const auto& name : theme_.saved) {
        AppSettings look;
        const bool read = themeLookFor(name, look);
        theme_.samples.push_back({static_cast<int>((read ? look : settings_).home_layout), read ? look.ui_accent_rgb : 0});
    }
}

// Which look equals the current one (its row is marked).
void Launcher::themeRefreshActive() {
    theme_.active = themeMatchingLook(theme_.saved);
}

namespace {
// What the studio sets besides a look (theme_preset): saved looks leave it alone, "Cofnij zmiany" does not.
constexpr auto studio_extras = std::make_tuple(
    &AppSettings::tv_text, &AppSettings::show_battery, &AppSettings::show_wifi, &AppSettings::handheld_panel,
    &AppSettings::quick_bar_fold, &AppSettings::quick_bar_mask, &AppSettings::screenshots_bar, &AppSettings::music_bar,
    &AppSettings::friends_bar, &AppSettings::device_menu, &AppSettings::launch_centre, &AppSettings::launch_status,
    &AppSettings::emulation_launch_intro);
bool sameExtras(const AppSettings& a, const AppSettings& b) {
    return a.guide_overlay == b.guide_overlay && std::apply([&](auto... field) { return ((a.*field == b.*field) && ...); }, studio_extras);
}
} // namespace

void Launcher::themeRevert() {
    auto& state = theme_;
    if (theme_preset::sameLook(theme_backup_, settings_) && sameExtras(theme_backup_, settings_)) { state.status = tr(L"Nic do cofnięcia."); navigationBoundary(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    std::apply([&](auto... field) { ((settings_.*field = theme_backup_.*field), ...); }, studio_extras);
    renderer_.setTextSize(settings_.tv_text);
    device_status_at_ = 0;
    if (settings_.guide_overlay != theme_backup_.guide_overlay) settingsToggle(Row{Id::guide_overlay, Control::toggle, {}, {}}); // Its hook with it.
    themeApplyLook(theme_backup_);
    if (settings_.handheld_panel != theme_backup_.handheld_panel) { settings_.handheld_panel = theme_backup_.handheld_panel; settingsChanged(); }
    themeBuildOptions();
    themeRefreshActive();
    state.status = tr(L"Przywrócono wygląd sprzed otwarcia.");
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeBeginSave() {
    auto& state = theme_;
    state.naming = true;
    state.name = theme_ui::freshName(state.saved, tr(L"Wygląd"));
    state.status.clear();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeSaveLook() {
    auto& state = theme_;
    const auto name = theme_preset::cleanName(state.name);
    if (!name.empty() && theme_preset::builtin(name)) { // Steam-ish stays Steam's: a changed copy needs its own name.
        state.status = tr(L"Ta nazwa należy do gotowego wyglądu. Wybierz inną.");
        navigationBoundary();
    } else if (name.empty() || !theme_preset::save(name, settings_)) {
        state.status = tr(L"Nie udało się zapisać wyglądu.");
        navigationBoundary();
    } else {
        state.naming = false;
        themeListLooks();
        themeRefreshActive();
        int index = state.active;
        for (size_t i = 0; i < state.saved.size(); ++i) if (state.saved[i] == name) index = static_cast<int>(i);
        state.item = theme_ui::State::first_saved + std::max(0, index);
        state.bar = true;
        themeEnsureVisible();
        state.status = tr(L"Zapisano: ") + name;
        audio_.context();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeLoadLook(int index) {
    auto& state = theme_;
    if (index < 0 || index >= static_cast<int>(state.saved.size())) return;
    AppSettings look;
    if (!themeLookFor(state.saved[static_cast<size_t>(index)], look)) { state.status = tr(L"Nie udało się wczytać wyglądu."); navigationBoundary(); return; }
    themeApplyLook(look);
    themeBuildOptions();
    themeEnsureVisible();
    state.active = index;
    state.status = tr(L"Wczytano: ") + state.saved[static_cast<size_t>(index)];
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeDeleteLook(int index) {
    auto& state = theme_;
    if (index < 0 || index >= static_cast<int>(state.saved.size())) return;
    const auto name = state.saved[static_cast<size_t>(index)];
    if (index < state.builtins) { // Ready-made: always there.
        state.delete_armed = false;
        state.status = tr(L"Gotowego wyglądu nie można usunąć.");
        navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!state.delete_armed) { // Twice: the first press only asks.
        state.delete_armed = true;
        state.item = theme_ui::State::first_saved + index; state.bar = true;
        state.status = tr(L"Usunąć „") + name + tr(L"”? Naciśnij jeszcze raz.");
        navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    state.delete_armed = false;
    theme_preset::remove(name);
    themeListLooks();
    state.item = std::min(state.item, state.items() - 1);
    themeRefreshActive();
    state.status = tr(L"Usunięto: ") + name;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::themeActivateBar() {
    auto& state = theme_;
    if (state.item == theme_ui::State::undo_item) themeRevert();
    else if (state.item == theme_ui::State::save_item) themeBeginSave();
    else themeLoadLook(state.item - theme_ui::State::first_saved);
}

// Interfejs → Gotowy wygląd: Własny (the current look, when it is none of them), the ready-made looks and the saved ones.
Row Launcher::readyLookRow() {
    ready_looks_ = themeLookNames(nullptr);
    Row row{Id::ready_look, Control::choice, tr(L"Gotowy wygląd"),
            tr(L"Gotowy lub zapisany wygląd: układ, akcent, kafle i czcionka naraz.")};
    row.choices.push_back({tr(L"Własny")});
    for (const auto& name : ready_looks_) row.choices.push_back({name});
    const int match = themeMatchingLook(ready_looks_);
    row.choice = match + 1;
    row.value = match < 0 ? std::wstring(tr(L"Własny")) : ready_looks_[static_cast<size_t>(match)];
    return row;
}

bool Launcher::readyLookChoose(const Row& row) {
    if (row.id != Id::ready_look) return false;
    settings_state_.editing = false;
    const int index = settings_state_.choice - 1; // 0: Własny, the look as it is.
    AppSettings look;
    if (index >= 0 && index < static_cast<int>(ready_looks_.size()) && themeLookFor(ready_looks_[static_cast<size_t>(index)], look)) {
        themeApplyLook(look);
        saveSettings();
    }
    buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}
