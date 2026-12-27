// "Pasek u góry" as tabs (AppSettings::HomeTop::tabs, src/ui/main_tabs.hpp): Start, Biblioteka, Ustawienia and Więcej on
// those screens only. LB/RB and Page Up/Down go between them; the categories move into the layout's rows, to the field
// left of the tabs, and into the library as its filter (LT/RT). Więcej is the bottom bar as a page: quick_open_ is it.
#include "launcher.hpp"
#include "../ui/main_tabs.hpp"
#include "../ui/library_controls.hpp"
#include "../ui/psfive_layout.hpp"

#include <algorithm>

using main_tabs::Tab;

// XMB, Snitch, Blades and Glassy are built around a menu of their own; the desktop window has its sidebar.
bool Launcher::homeTopFits() const {
    using Layout = AppSettings::HomeLayout;
    const auto layout = settings_.home_layout;
    return !desktop_mode_ && layout != Layout::xmb && layout != Layout::snitch && layout != Layout::glassy && layout != Layout::blades;
}
bool Launcher::mainTabs() const { return settings_.home_top == AppSettings::HomeTop::tabs && homeTopFits(); }
bool Launcher::homeCategoriesOff() const { return settings_.home_top != AppSettings::HomeTop::categories && homeTopFits(); }

bool Launcher::mainTabsShown() const {
    if (!mainTabs() || desktopActive()) return false;
    if (screen_ == ScreenMode::shelves) return !launchAnimationActive() && !psfiveDetailsShown();
    if (screen_ == ScreenMode::library) return !library_controls_.search;
    return screen_ == ScreenMode::settings && !settings_state_.subpage();
}

std::vector<Tab> Launcher::mainTabList() const {
    std::vector<Tab> tabs{Tab::start, Tab::library};
    if (profileAllows(profiles::Action::settings)) tabs.push_back(Tab::settings);
    tabs.push_back(Tab::more);
    return tabs;
}
int Launcher::mainTabIndex() const {
    const auto now = screen_ == ScreenMode::library ? Tab::library : screen_ == ScreenMode::settings ? Tab::settings : quick_open_ ? Tab::more : Tab::start;
    const auto tabs = mainTabList();
    return static_cast<int>(std::find(tabs.begin(), tabs.end(), now) - tabs.begin());
}
// Not under a menu, a drawer, a dialog or a value being typed.
bool Launcher::mainTabsReady() const {
    return mainTabsShown() && topModal() == Modal::none && !friends_open_ && !menu_open_ && !category_menu_open_ && !pending_launch_ && !keyboard_.open &&
        !library_controls_.open() && !settings_state_.editing && !color_editor_.open && !device_popup_ && !music_.popup_open;
}
float Launcher::mainTabsTaken() const {
    const float width = renderer_.viewport().width;
    if (screen_ == ScreenMode::library) return width - library_ui::Layout{width}.filters().left;
    if (screen_ != ScreenMode::shelves || quick_open_) return 0;
    return flixActive() || psfiveActive() ? homeTabsTaken() : 0;
}

main_tabs::Layout Launcher::mainTabsLayout() const {
    return main_tabs::Layout{renderer_.viewport().width, static_cast<int>(mainTabList().size()), mainTabsTaken(),
                             library_tabs::top, screen_ != ScreenMode::library, settings_.input_hints};
}

void Launcher::mainTabFocus(int index) {
    if (index == main_tabs::no_focus || !mainTabsShown()) main_tab_focus_ = main_tabs::no_focus;
    else if (index == main_tabs::search_focus && screen_ != ScreenMode::library) main_tab_focus_ = main_tabs::search_focus;
    else main_tab_focus_ = std::clamp(index, mainCategoryShown() ? main_tabs::picker_focus : 0, static_cast<int>(mainTabList().size()) - 1);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}
bool Launcher::mainTabsFocused() const { return main_tab_focus_ != main_tabs::no_focus && mainTabsReady(); }

void Launcher::mainTabMove(int amount) {
    const int first = mainCategoryShown() ? main_tabs::picker_focus : 0;
    const int last = static_cast<int>(mainTabList().size()) - 1;
    if (main_tab_focus_ == main_tabs::search_focus) {
        if (amount < 0) { mainTabFocus(last); audio_.navigate(); }
        else navigationBoundary();
        return;
    }
    if (screen_ == ScreenMode::library) {
        if (amount > 0 && main_tab_focus_ == last) {
            mainTabFocus(main_tabs::no_focus);
            library_controls_.focus = library_ui::filters_button;
            audio_.navigate();
            return;
        }
        if (amount < 0 && main_tab_focus_ == first) {
            mainTabFocus(main_tabs::no_focus);
            library_controls_.focus = library_ui::back_button;
            audio_.navigate();
            return;
        }
    } else if (amount > 0 && main_tab_focus_ == last) {
        mainTabFocus(main_tabs::search_focus);
        audio_.navigate();
        return;
    }
    const int next = std::clamp(main_tab_focus_ + (amount < 0 ? -1 : 1), first, last);
    if (next == main_tab_focus_) { navigationBoundary(); return; }
    mainTabFocus(next);
    audio_.navigate();
}
void Launcher::mainTabAccept() {
    const int at = main_tab_focus_;
    if (at == main_tabs::picker_focus) {
        if (screen_ == ScreenMode::library) { mainCategoryStep(1); return; }
        mainTabFocus(main_tabs::no_focus);
        openCategoryMenu();
        return;
    }
    if (at == main_tabs::search_focus) {
        mainTabFocus(main_tabs::no_focus);
        if (quick_open_) closeQuick();
        if (screen_ == ScreenMode::settings) { pointerUp(); settings_state_.closeAll(); saveSettings(); }
        openSearch();
        return;
    }
    mainTabFocus(main_tabs::no_focus);
    const auto tabs = mainTabList();
    if (at >= 0 && at < static_cast<int>(tabs.size())) mainTabGo(tabs[static_cast<size_t>(at)]);
}

void Launcher::mainTabStep(int amount) {
    if (!amount || !mainTabsReady()) { navigationBoundary(); return; }
    const auto tabs = mainTabList();
    const int next = mainTabIndex() + (amount < 0 ? -1 : 1);
    if (next < 0 || next >= static_cast<int>(tabs.size())) { navigationBoundary(); return; }
    mainTabGo(tabs[static_cast<size_t>(next)]);
}

// Every tab is reached from the home as it was left, so Back from any of them ends there.
void Launcher::mainTabGo(Tab to) {
    main_tab_focus_ = main_tabs::no_focus;
    const auto tabs = mainTabList();
    const int from_index = mainTabIndex();
    const int to_index = static_cast<int>(std::find(tabs.begin(), tabs.end(), to) - tabs.begin());
    if (!mainTabsShown() || tabs[static_cast<size_t>(from_index)] == to) { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (to == Tab::library && public_library_.empty()) { openLibrary(); return; } // Says why nothing opens.
    if (to == Tab::settings && !profileMay(profiles::Action::settings)) return;
    screen_slide_dir_ = to_index > from_index ? 1 : -1;
    if (quick_open_) closeQuick();
    if (screen_ == ScreenMode::settings) {
        pointerUp();
        settings_state_.closeAll();
        saveSettings();
    }
    if (screen_ != ScreenMode::shelves && !categories_.empty()) showCategory(std::min(category_, categories_.size() - 1));
    if (to == Tab::start) audio_.navigate();
    else if (to == Tab::library) openLibrary();
    else if (to == Tab::settings) openSettings();
    else openMainMore();
}

// ---- Więcej -----------------------------------------------------------------------------------

void Launcher::openMainMore() {
    if (!mainTabs() || screen_ != ScreenMode::shelves || pending_launch_ || friends_open_ || category_menu_open_) return;
    dismissMenu();
    main_tab_focus_ = main_tabs::no_focus;
    main_more_ = 0;
    main_more_column_.valid = main_more_row_.valid = false;
    quick_open_ = true;
    audio_.quick();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::mainMoreMove(int dx, int dy) {
    constexpr int columns = main_tabs::More::columns, count = main_tabs::More::count;
    const int column = main_more_ % columns + dx, row = main_more_ / columns + dy, next = row * columns + column;
    if (dy < 0 && row < 0) { mainTabFocus(mainTabIndex()); audio_.navigate(); return; }
    if (column < 0 || column >= columns || next < 0 || next >= count) { navigationBoundary(); return; }
    main_more_ = next;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::mainMoreAccept() {
    const auto action = main_tabs::more_items[static_cast<size_t>(std::clamp(main_more_, 0, main_tabs::More::count - 1))];
    closeQuick();
    quickRun(action);
}

// ---- The category beside the tabs ---------------------------------------------------------------

// Flix's rows and the default shelves show their categories themselves; the others get the field.
bool Launcher::mainCategoryShown() const {
    if (!mainTabsShown() || quick_open_) return false;
    if (screen_ == ScreenMode::library) return catalogShown() || (libraryTabsShown() && libraryTabs().size() > 1);
    return screen_ == ScreenMode::shelves && categories_.size() > 1 && (metroActive() || psfiveActive() || stripsActive() || showcaseActive() || mistTop());
}
void Launcher::mainCategoryStep(int amount) {
    if (screen_ == ScreenMode::library && (libraryTabsShown() || catalogShown())) switchLibraryTab(amount); else if (showcaseActive()) showcaseCategory(amount); else navigationBoundary();
}

int Launcher::mainTabsAt(float x, float y) const {
    if (!mainTabsReady()) return main_tabs::no_focus;
    const auto layout = mainTabsLayout();
    if (const int tab = layout.hit(x, y); tab >= 0) return tab;
    if (screen_ != ScreenMode::library && layout.searchButton(settings_.input_hints).contains(x, y)) return main_tabs::search_focus;
    return mainCategoryShown() && layout.picker().contains(x, y) ? main_tabs::picker_focus : main_tabs::no_focus;
}
bool Launcher::mainTabsClick(float x, float y) {
    const int at = mainTabsAt(x, y);
    if (at == main_tabs::no_focus) return false;
    if (at == main_tabs::search_focus) {
        mainTabFocus(main_tabs::no_focus);
        if (quick_open_) closeQuick();
        if (screen_ == ScreenMode::settings) { pointerUp(); settings_state_.closeAll(); saveSettings(); }
        openSearch();
        return true;
    }
    if (at >= 0) mainTabGo(mainTabList()[static_cast<size_t>(at)]);
    else if (screen_ == ScreenMode::library) {
        const auto field = mainTabsLayout().picker();
        mainCategoryStep(x < (field.left + field.right) * 0.5f ? -1 : 1);
    } else { mainTabFocus(main_tabs::no_focus); openCategoryMenu(); }
    return true;
}
int Launcher::mainMoreAt(float x, float y) const {
    const auto view = renderer_.viewport();
    return main_tabs::More{view.width, view.height}.hit(x, y);
}
void Launcher::mainMoreClick(float x, float y) {
    const int tile = mainMoreAt(x, y);
    if (tile < 0) return;
    mainTabFocus(main_tabs::no_focus);
    main_more_ = tile;
    mainMoreAccept();
}

void Launcher::mainTabsContext(ViewContext& context) {
    context.main_top = mainTabs();
    context.home_categories_off = homeCategoriesOff();
    if (!mainTabsShown()) return;
    for (const auto tab : mainTabList()) context.main_tabs.push_back(main_tabs::title(tab));
    const int index = mainTabsFocused() && main_tab_focus_ >= 0 && main_tab_focus_ != main_tabs::search_focus ? main_tab_focus_ : mainTabIndex();
    context.main_tab = main_tab_glide_.valid ? main_tab_glide_.value.value : static_cast<float>(index);
    context.main_tabs_focus = mainTabsFocused() ? main_tab_focus_ : main_tabs::no_focus;
    context.main_tabs_taken = mainTabsTaken();
    context.main_tabs_top = mainTabsLayout().top;
    context.main_more = main_more_;
    if (main_more_column_.valid) context.main_more_column = main_more_column_.value.value;
    if (main_more_row_.valid) context.main_more_row = main_more_row_.value.value;
    context.strip_hints = settings_.input_hints;
    context.hint_device = hintDevice();
    const float away = std::max({friends_progress_, category_menu_progress_, menu_progress_});
    context.main_tabs_alpha = std::clamp(1.0f - away, 0.0f, 1.0f);
    if (psfiveActive() && !quick_open_) context.main_tabs_alpha *= psfive_layout::hubBar(psfive_corner_) * (psfiveIntro() ? psfive_layout::intro::chrome(arrived_) : 1.0f);
    if (!mainCategoryShown()) return;
    if (screen_ == ScreenMode::library) {
        const auto tabs = libraryTabs();
        const int at = std::clamp(libraryTabIndex(tabs), 0, static_cast<int>(tabs.size()) - 1);
        context.main_category = tabs[static_cast<size_t>(at)].title;
        context.main_category_back = at > 0;
        context.main_category_next = at + 1 < static_cast<int>(tabs.size());
    } else if (category_ < categories_.size())
        context.main_category = metroActive() && metro_page_ == 0 ? std::wstring(tr(L"Kategorie")) : categories_[category_].title;
}
