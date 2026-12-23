// Settings' two modes, basic and advanced (src/ui/settings_basic.hpp says which rows are which): the switch beside the
// heading, a row in System, and the way back to the hidden rows at the end of a list.
#include "launcher.hpp"
#include "../ui/settings_basic.hpp"

using settings_ui::Control;
using settings_ui::Id;
using settings_ui::Page;

bool Launcher::settingsModeShown() const {
    return settingsOpen() && !settings_state_.subpage() && settings_search_query_.empty() && profileAllows(profiles::Action::settings);
}

void Launcher::settingsMode(bool basic) {
    settings_reveal_ = false;
    if (settings_.settings_basic == basic) { navigationBoundary(); buildSettingsRows(); return; }
    settings_.settings_basic = basic;
    settingsChanged();
    settings_state_.scroll = {};
    buildSettingsRows();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The last step of building a list. A page that is advanced itself shows all it has: it was opened on purpose.
void Launcher::settingsKeepBasic() {
    const auto& state = settings_state_;
    if (!settings_.settings_basic || settings_reveal_ || settings_indexing_ || state.at(Page::settings_search) || !settings_search_query_.empty()) return;
    for (const auto& frame : state.pages) if (settings_ui::advanced(frame.page)) return;
    const int hidden = settings_ui::keepBasic(settings_rows_);
    if (!hidden) return;
    settings_ui::Row more{Id::settings_hidden, Control::action, tr(L"Ustawienia zaawansowane"), std::wstring(tr(L"Ukryte w trybie podstawowym: ")) + std::to_wstring(hidden), tr(L"Pokaż")};
    settings_rows_.push_back(std::move(more));
}
