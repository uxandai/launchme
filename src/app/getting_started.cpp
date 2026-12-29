// The first steps both faces share (first_steps.hpp), and "Jak zacząć" in the desktop window: a card in the
// sidebar above the companion with a progress bar; a click opens the list, and a step takes the player to the
// place that does it. Tryb TV shows the same steps at the end of its walkthrough (tour.cpp). A step counts as
// done when the player has taken it or the library already shows it (a ROM folder is set, a game was added).
// Ustawienia → System → Wprowadzenie resets the first run of both.
#include "launcher.hpp"
#include "first_steps.hpp"

using namespace desktop_ui;
using first_steps::Id;

namespace first_steps {
namespace {
constexpr Step table[] = {
    {Id::accounts, trKey(L"Platformy i konta"), trKey(L"Sklepy i konsole, których gry chcesz tu mieć"),
     trKey(L"Włącz sklepy i konsole, z których grasz, i zaloguj się do nich."), glyph::library},
#ifdef __APPLE__
    {Id::windows_games, trKey(L"Gry Windows na Macu"), trKey(L"Soju uruchamia je bez Windows"),
     trKey(L"Zainstaluj Soju. Gry ze Steama ustawisz potem w Ustawieniach → Biblioteka → Steam."), glyph::monitor},
#elif !defined(_WIN32)
    {Id::windows_games, trKey(L"Gry Windows"), trKey(L"Proton i Wine, wspólne ustawienia"),
     trKey(L"Proton pobierze się sam przy pierwszej grze. Tu wybierzesz inną wersję i ustawienia wszystkich gier."), glyph::monitor},
#endif
    {Id::roms, trKey(L"Folder z ROM-ami"), trKey(L"Gry na konsole, emulatory dobiorą się same"),
     trKey(L"Wskaż folder z grami na konsole (ES-DE i EmuDeck są wykrywane same). Emulatory dobierze Launchme."), glyph::folder_open},
    {Id::own_game, trKey(L"Dodaj grę z dysku"), trKey(L"Dowolny program albo gra spoza sklepów"), nullptr, glyph::game},
    {Id::keys, trKey(L"Klucze usług"), trKey(L"Opcjonalne: więcej okładek i opisów"),
     trKey(L"Opcjonalne klucze RAWG, SteamGridDB i ScreenScraper: więcej okładek i opisów."),
     glyph::settings},
    {Id::tv_mode, trKey(L"Poznaj Tryb TV"), trKey(L"Pełny ekran na kanapę i pada"), nullptr, glyph::tv}, // The last one: steps(false) ends before it.
};
}
std::span<const Step> steps(bool desktop) { return std::span(table).first(std::size(table) - (desktop ? 0 : 1)); }
}

int Launcher::desktopStartCount() { return static_cast<int>(first_steps::steps(true).size()); }

bool Launcher::firstStepDone(int step) const {
    const auto steps = first_steps::steps(true);
    if (step < 0 || step >= static_cast<int>(steps.size())) return false;
    const auto id = steps[static_cast<size_t>(step)].id;
    if (settings_.start_done & (1u << static_cast<int>(id))) return true;
    if (id == Id::roms) return !settings_.emulation_roms.empty();
    if (id == Id::own_game) return !custom_games_.empty();
    return false;
}

int Launcher::desktopStartDone() const {
    int done = 0;
    for (int i = 0; i < desktopStartCount(); ++i) done += firstStepDone(i) ? 1 : 0;
    return done;
}

// Shown in the desktop window until every step is done or the player hides it.
bool Launcher::desktopStartShown() const {
    return desktop_mode_ && !settings_.start_hidden && !settings_.desktop_narrow && desktopStartDone() < desktopStartCount();
}

std::wstring Launcher::desktopStartTitle(int step) const {
    return step >= 0 && step < desktopStartCount() ? std::wstring(tr(first_steps::steps(true)[static_cast<size_t>(step)].title)) : std::wstring{};
}

void Launcher::desktopOpenStartMenu() {
    if (!desktopStartShown()) return;
    const auto r = desktopLayout().startCard();
    Menu menu;
    menu.kind = Menu::Kind::start;
    const auto steps = first_steps::steps(true);
    for (int i = 0; i < static_cast<int>(steps.size()); ++i) {
        const auto& step = steps[static_cast<size_t>(i)];
        MenuItem item{Action::start_step, tr(step.title), {}, step.icon};
        item.line = tr(step.line);
        item.value = i;
        item.checked = firstStepDone(i);
        menu.items.push_back(std::move(item));
    }
    MenuItem line;
    line.separator = true;
    menu.items.push_back(std::move(line));
    menu.items.push_back({Action::start_hide, tr(L"Ukryj ten panel"), {}, glyph::hide});
    menu.x = r.left;
    menu.y = std::max(desktopLayout().sidebarTop(), r.top - menuHeight(menu.items) - 6);
    desktop_menu_ = std::move(menu);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// From either face: Settings, the store and the game editor open in both.
void Launcher::firstStepOpen(int index) {
    const auto steps = first_steps::steps(true);
    if (index < 0 || index >= static_cast<int>(steps.size())) return;
    const auto& step = steps[static_cast<size_t>(index)];
    settings_.start_done |= 1u << static_cast<int>(step.id);
    settings_dirty_ = true; settings_edited_ = std::chrono::steady_clock::now();
    InvalidateRect(hwnd_, nullptr, FALSE);
    const auto settings = [&](settings_ui::Category category) {
        openSettings();
        if (!settingsOpen()) return false;
        settings_state_.selectCategory(static_cast<int>(category));
        buildSettingsRows();
        return true;
    };
    switch (step.id) {
    case Id::accounts: if (!settings(settings_ui::Category::library)) return; break;
    case Id::keys: if (!settings(settings_ui::Category::media)) return; break;
    case Id::roms: if (!settings(settings_ui::Category::library)) return; openSettingsPage(settings_ui::Page::emulation); openEmulatorSetup(); return;
    case Id::windows_games:
#ifdef __APPLE__
        openStoreHub(store_hub::launchers_tab); break; // Sklep → Launchery: Soju is there.
#elif !defined(_WIN32)
        if (!settings(settings_ui::Category::compat)) return;
#endif
        break;
    case Id::own_game: openCustomEditor({}); break;
    case Id::tv_mode: setDesktopMode(false); break;
    }
    if (step.hint) showNotification(NotificationKind::launch, tr(step.title), tr(step.hint));
}

// Ustawienia → System → Wprowadzenie: both first runs from their beginning. The one of this face starts now,
// the other when its face opens.
void Launcher::startReset() {
    settings_.start_done = 0;
    settings_.start_hidden = false;
    settings_.tour_done = false;
    settings_dirty_ = true; settings_edited_ = std::chrono::steady_clock::now();
    if (desktop_mode_) showNotification(NotificationKind::launch, tr(L"Jak zacząć"), tr(L"Panel wraca do paska bocznego okna desktopowego."));
    else startTour();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
