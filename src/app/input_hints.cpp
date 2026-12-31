// Bottom-right button hints (Settings → Interfejs → Podpowiedzi przycisków): what the main buttons
// do on the current screen. After pad input they show that pad's buttons (by family, or the chosen
// symbols), after keys or the mouse the keys. Dialogs, the keyboard and text fields show none.
#include "launcher.hpp"
#include "../model/controller_models.hpp"

HintDevice Launcher::hintDevice() const {
    if (!pad_input_ || !pad_connected_) return HintDevice::keyboard;
    if (settings_.hint_glyphs == AppSettings::HintGlyphs::xbox) return HintDevice::xbox;
    if (settings_.hint_glyphs == AppSettings::HintGlyphs::playstation) return HintDevice::playstation;
    if (settings_.hint_glyphs == AppSettings::HintGlyphs::nintendo) return HintDevice::nintendo;
    // The active pad's family: its census entry, else its reported name.
    auto picture = devices::classifyController(0, 0, controller_name_);
    for (const auto& item : connected_pads_) if (item.id == controller_id_ && item.picture != devices::Picture::none) picture = item.picture;
    using devices::Picture;
    return picture == Picture::dualsense || picture == Picture::dualsense_edge || picture == Picture::dualshock4 ? HintDevice::playstation :
           picture == Picture::switch_pro || picture == Picture::joycon_left || picture == Picture::joycon_right ||
           picture == Picture::joycon_pair ? HintDevice::nintendo : HintDevice::xbox;
}

// Instrukcja (game_manual.cpp).
void Launcher::manualHints(ViewContext& context) const {
    context.hint_device = hintDevice();
    context.hints = {{HintButton::shoulders, tr(L"Strona"), L"← →"},
                     {HintButton::accept, manual_.zoomed ? tr(L"Pomniejsz") : tr(L"Powiększ")},
                     {HintButton::back, tr(L"Zamknij")}};
}

void Launcher::inputHints(ViewContext& context) const {
    buttonHints(context);
    if (closing_ || tour_.open || screensaverActive() || launchAnimationActive() || pending_launch_ || quick_open_ || quick_progress_ > 0.003f || topModal() != Modal::none) return;
    deviceStatusHints(context.hints); // Also without the hints.
}

// The open drawer: a friend's conversation, the side panel, a page, the widgets.
bool Launcher::drawerHints(ViewContext& context) const {
    const bool pad = pad_input_ && pad_connected_;
    auto& hints = context.hints;
    const auto add = [&](HintButton button, std::wstring label) { hints.push_back({button, std::move(label)}); };
    if (friendChatOpen()) { // A friend's conversation: Enter sends, Back returns to the list.
        const auto& chat = friend_chat_;
        if (chat.back_focus) add(HintButton::accept, tr(L"Wstecz"));
        else if (!chat.input.empty()) add(HintButton::accept, tr(L"Wyślij"));
        else if (pad) add(HintButton::accept, tr(L"Pisz"));
        if (pad) add(HintButton::shoulders, tr(L"Przewiń"));
        add(HintButton::back, tr(L"Wstecz"));
        return true;
    }
    if (friends_open_ && panelCombined() && !dashboardEditing() && !plugin_drawer_active_) { // The side panel: its sections from anywhere in it.
        const auto items = panelItems();
        const auto* row = drawerPageOpen() ? drawer_page_.focused() : nullptr;
        if (panel_.recent >= 0) {
            const bool own = overlay_target_ && panel_.recent < static_cast<int>(panel_.games.size()) && gameKey(panel_.games[static_cast<size_t>(panel_.recent)]) == overlay_target_->key;
            add(HintButton::accept, !panel_.asked.empty() ? tr(L"Zamknij grę") : own ? tr(L"Wróć do gry") : tr(L"Przejdź do gry"));
            if (panel_.asked.empty()) add(HintButton::accept, tr(L"Przytrzymaj: zamknij grę"));
        }
        else if (panel_.rail >= 0) add(HintButton::accept, side_panel::isAction(items[static_cast<size_t>(panelIndex(items))].section) ? tr(L"Otwórz") : tr(L"Wybierz"));
        else if (row && row->id == drawer_page::Id::apply_profiles) add(HintButton::accept, tr(L"Zastosuj"));
        else if (row && row->id >= drawer_page::Id::fan && row->id <= drawer_page::Id::gpu_back) add(HintButton::accept, tr(L"Zmień"));
        else if (row && row->kind == drawer_page::Kind::toggle) add(HintButton::accept, tr(L"Przełącz"));
        else if (row && row->kind == drawer_page::Kind::pad) { if (row->chosen >= 0) add(HintButton::accept, row->options[static_cast<size_t>(row->chosen)]); }
        else if (!row || (row->kind != drawer_page::Kind::slider && row->kind != drawer_page::Kind::achievement)) add(HintButton::accept, tr(L"Wybierz"));
        if (pad_input_) hints.push_back({HintButton::shoulders, tr(L"Sekcje"), {}});
        if (gameOverlayOpen() && panel_.asked.empty()) hints.push_back({HintButton::home, tr(L"Ekran główny"), L"H"});
        add(HintButton::back, panel_.recent >= 0 && !panel_.asked.empty() ? tr(L"Anuluj") : panel_.recent >= 0 || drawer_page_.page == drawer_page::Page::achievements ? tr(L"Wstecz") : gameOverlayOpen() ? tr(L"Wróć do gry") : tr(L"Zamknij"));
        return true;
    }
    if (drawerPageOpen()) {
        const auto* row = drawer_page_.focused();
        if (row && row->kind == drawer_page::Kind::pad) { if (row->chosen >= 0) add(HintButton::accept, row->options[static_cast<size_t>(row->chosen)]); }
        else if (row && row->id == drawer_page::Id::apply_profiles) add(HintButton::accept, tr(L"Zastosuj"));
        else if (row && row->id >= drawer_page::Id::fan && row->id <= drawer_page::Id::gpu_back) add(HintButton::accept, tr(L"Zmień"));
        else if (row && row->kind != drawer_page::Kind::slider && row->kind != drawer_page::Kind::achievement)
            add(HintButton::accept, row->kind == drawer_page::Kind::toggle ? tr(L"Przełącz") : row->kind == drawer_page::Kind::choice ? tr(L"Zmień") : row->kind == drawer_page::Kind::tools ? tr(L"Wybierz") : tr(L"Otwórz"));
        add(HintButton::back, tr(L"Wstecz"));
        return true;
    }
    if (dashboardShown()) {
        namespace board = friends_layout::dashboard;
        if (dashboardEditing()) { // Organizing: A resizes (held: moves), X / Delete hides or brings back.
            const auto layout = dashboardLayout();
            const auto* item = layout.find(dashboard_tile_);
            if (item) {
                add(HintButton::accept, item->hidden ? tr(L"Przywróć") : tr(L"Rozmiar"));
                hints.push_back({HintButton::search, item->hidden ? tr(L"Przywróć") : tr(L"Ukryj"), L"Del"});
            } else add(HintButton::accept, tr(L"Gotowe"));
            add(HintButton::back, tr(L"Gotowe"));
            return true;
        }
        if (const auto tools = dashboardGameTools(); dashboard_tile_ == static_cast<int>(board::Tile::game) && dashboard_tool_ >= 0 && dashboard_tool_ < static_cast<int>(tools.size())) {
            const auto tool = tools[static_cast<size_t>(dashboard_tool_)]; // What the button does is said here: it has only its picture.
            add(HintButton::accept, tool == drawer_page::Id::capture ? tr(L"Zrzut ekranu") : tool == drawer_page::Id::clip ? tr(L"Klip") : tool == drawer_page::Id::suspend ? tr(L"Wstrzymaj") :
                drawer_page_asked_ == tool ? tr(L"Na pewno? Naciśnij jeszcze raz") : tr(L"Zamknij grę"));
            add(HintButton::back, tr(L"Zamknij"));
            return true;
        }
        add(HintButton::accept, tr(L"Wybierz"));
        if (dashboard_tile_ == static_cast<int>(board::Tile::media) && media_.active && media_.can_next)
            hints.push_back({HintButton::search, tr(L"Następny"), L"Del"});
        add(HintButton::back, tr(L"Zamknij"));
        return true;
    }
    return false;
}

// Over a game: the drawer's, in the corner the launcher has them in. The Guide bar's icons carry their own names.
void Launcher::overlayHints(ViewContext& context) const {
    context.hints.clear();
    if (!settings_.input_hints || overlay_closing_ || !friends_open_ || power_menu_ || game_switcher_ || device_popup_) return;
    context.hint_device = hintDevice();
    if (!drawerHints(context)) context.hints = {{HintButton::accept, tr(L"Wybierz")}, {HintButton::back, tr(L"Wstecz")}};
    if (!panelCombined()) return;
    context.hints_inset = side_panel::width(true) - 26; // Beside the panel, not over its foot.
    context.hints_clean = false; // On the game's own picture: always on their pill.
}

void Launcher::buttonHints(ViewContext& context) const {
    context.hints.clear();
    if (!settings_.input_hints || closing_ || tour_.open || screensaverActive() || launchAnimationActive() || pending_launch_) return;
    // Keep the corner clear until the bottom bar has finished sliding away, too.
    if (quick_open_ || quick_progress_ > 0.003f) return;
    if (desktop_mode_) return;
    const bool pad = pad_input_ && pad_connected_;
    context.hint_device = hintDevice();
    auto& hints = context.hints;
    const auto add = [&](HintButton button, std::wstring label) { hints.push_back({button, std::move(label)}); };
    const auto selectAndClose = [&] { add(HintButton::accept, tr(L"Wybierz")); add(HintButton::back, tr(L"Zamknij")); };
    if (const auto& sign = profiles_.sign_in; sign.open) {
        if (sign.leaving) return;
        add(HintButton::accept, tr(L"Wybierz"));
        if (sign.pin) {
            const bool manual = !signInLength();
            if (!pad && !manual) hints.pop_back();
            add(HintButton::search, tr(L"Usuń"));
            if (pad && manual) add(HintButton::drawer, tr(L"Zaloguj")); // Start / Options.
            else if (!pad) { hints.back().key = L"⌫"; if (manual) hints.front().label = tr(L"Zaloguj"); }
        }
        if (pad && signInPower()) add(HintButton::menu, tr(L"Zasilanie"));
        if (sign.pin || !sign.start) add(HintButton::back, tr(L"Wstecz"));
        return;
    }
    if (trailer_fullscreen_) {
        add(HintButton::back, tr(L"Zamknij"));
        return;
    }
    if (keyboard_.open) {
        add(HintButton::accept, tr(L"Wpisz"));
        if (pad) {
            // Usuń, Spacja and Gotowe carry their buttons on the keys themselves (keyboard_renderer.cpp).
            add(HintButton::shoulders, tr(L"Kursor"));
        }
        add(HintButton::back, tr(L"Zamknij"));
        return;
    }
    if (color_editor_.open) {
        add(HintButton::accept, tr(L"Zapisz"));
        add(HintButton::back, tr(L"Anuluj"));
        return;
    }
    const auto modal = topModal();
    if (modal == Modal::game_manual) { manualHints(context); return; }
    if (modal == Modal::exit_prompt || modal == Modal::power_menu) {
        add(HintButton::accept, tr(L"Wybierz"));
        add(HintButton::back, tr(L"Anuluj"));
        return;
    }
    if (modal == Modal::file_browser) {
        add(HintButton::accept, tr(L"Wybierz"));
        if (pad) {
            if (file_browser_.request.mode == file_browser::Mode::folder) add(HintButton::search, tr(L"Ten folder"));
            add(HintButton::menu, tr(L"Ukryte"));
            add(HintButton::shoulders, tr(L"Strona"));
            add(HintButton::back, tr(L"Wyżej"));
        } else add(HintButton::back, tr(L"Zamknij"));
        return;
    }
    if (modal == Modal::custom_editor && custom_editor_.limit_open) {
        add(HintButton::accept, tr(L"Ustaw"));
        add(HintButton::back, tr(L"Wstecz"));
        return;
    }
    if (modal == Modal::custom_editor || modal == Modal::metadata) {
        add(HintButton::accept, tr(L"Wybierz"));
        if (modal == Modal::custom_editor && custom_editor_.tabs()) {
            if (pad) add(HintButton::shoulders, tr(L"Zakładki"));
            else hints.push_back({HintButton::shoulders, tr(L"Zakładki"), L"Q/E  PgUp/PgDn"});
        }
        if (pad) add(HintButton::search, tr(L"Klawiatura"));
        add(HintButton::back, modal == Modal::custom_editor && custom_editor_.flags ? tr(L"Wstecz") : tr(L"Anuluj"));
        return;
    }
    if (modal == Modal::dualsense_setup && dualsense_.setup.pad_mode == dualsense_setup_ui::PadMode::monitor) return;
    if (modal == Modal::library_dialog || modal == Modal::identify || modal == Modal::gog_install || modal == Modal::recomp || modal == Modal::emulator_setup || modal == Modal::bulk_covers || modal == Modal::dualsense_setup || modal == Modal::aurelia) {
        add(HintButton::accept, tr(L"Wybierz"));
        const auto step = emu_setup_.step; // The wizard goes back a step first.
        const bool step_back = modal == Modal::emulator_setup && (step == launcher_state::EmulatorSetup::Step::systems || step == launcher_state::EmulatorSetup::Step::bios);
        add(HintButton::back, step_back ? tr(L"Wstecz") : tr(L"Zamknij"));
        return;
    }
    if (modal == Modal::whats_new) {
        add(HintButton::accept, whats_new_.focus == 1 ? whats_new_.second : whats_new_.button.empty() ? std::wstring(L"OK") : whats_new_.button);
        add(HintButton::back, tr(L"Zamknij"));
        return;
    }
    if (modal != Modal::none || cropOpen() || artworkOpen() || achievementsOpen()) return;
    if (drawerHints(context)) return;
    if (friendToJoin()) { // A friend whose game can be joined, in the list or in the bar's small panel.
        add(HintButton::accept, tr(L"Wybierz"));
        hints.push_back({HintButton::search, tr(L"Dołącz"), L"J"});
        add(HintButton::back, friends_open_ ? tr(L"Wstecz") : tr(L"Zamknij"));
        return;
    }
    if (menu_open_) {
        const auto item = context_menu::item(menu_selected_, menuRows());
        add(HintButton::accept, context_menu::opens(item) >= 0 ? tr(L"Otwórz") : tr(L"Wybierz"));
        add(HintButton::back, menu_group_ >= 0 ? tr(L"Wstecz") : tr(L"Zamknij"));
        return;
    }
    if (friends_open_ || category_menu_open_) { selectAndClose(); return; }
    if (libraryControls() && library_controls_.open()) {
        const bool views = library_controls_.panel == library_ui::Panel::views;
        const bool close = views && library_controls_.view_row == library_ui::views::closeRow(libraryView());
        add(HintButton::accept, close ? tr(L"Zamknij") :
            views && !library_controls_.view_dropdown && library_controls_.view_row > 0 ? tr(L"Zmień") : tr(L"Wybierz"));
        if (!close) add(HintButton::back, library_controls_.view_dropdown ? tr(L"Wstecz") : tr(L"Zamknij")); // Not "Zamknij" twice.
        return;
    }
    const Game* game = selected_ < cards_.size() ? &cards_[selected_].game : nullptr;
    const auto play = [&] {
        if (searchBackFocused() || (libraryControls() && library_controls_.focus == library_ui::back_button)) { add(HintButton::accept, tr(L"Wstecz")); return; }
        if (recentSearchFocused()) {
            const bool clear = static_cast<size_t>(recent_search_focus_) == recent_searches_.size();
            add(HintButton::accept, clear ? (clear_history_confirm_ ? tr(L"Potwierdź") : tr(L"Wyczyść")) : tr(L"Szukaj"));
            if (pad && !clear) add(HintButton::search, tr(L"Usuń"));
            return;
        }
        if (finderItem()) { add(HintButton::accept, finderItem()->kind == desktop_ui::QuickItem::Kind::store ? tr(L"Szukaj") : tr(L"Otwórz")); return; }
        if (finderActions()) { add(HintButton::accept, tr(L"Wybierz")); return; }
        if (catalogFocused()) { add(HintButton::accept, tr(L"Gry")); return; } // Katalog's list.
        if (libraryBandFocused()) { add(HintButton::accept, tr(L"Otwórz")); add(HintButton::menu, tr(L"Opcje")); return; } // Siatka's collection tiles.
        if (!game) { if (libraryFilteredEmpty() && library_controls_.focus < 0) add(HintButton::accept, tr(L"Wyczyść filtry")); return; }
        if (!isGame(*game)) {
            add(HintButton::accept, tr(L"Otwórz"));
            if (!focusedTileKey().empty()) add(HintButton::menu, tr(L"Opcje"));
            return;
        }
        // A focused button beside the games says what it does (Przegląd: "Szczegóły", the primary action).
        const int button = libraryControls() && libraryButtons() && !library_controls_.open() && library_controls_.focus < 0 ? library_controls_.action : -1;
        if (button >= 0) add(HintButton::accept, libraryOverview() ? (button == 0 ? std::wstring(tr(L"Szczegóły")) : actionLabel(*game)) :
                                                      button == library_buttons::play ? actionLabel(*game) :
                                                      std::wstring(button == library_buttons::details ? tr(L"Szczegóły") : tr(L"Menu gry")));
        else add(HintButton::accept, !appEntry(*game) && settings_.accept_action == AppSettings::AcceptAction::details ? std::wstring(tr(L"Szczegóły")) : actionLabel(*game));
        if (pad && (button != library_buttons::menu || libraryOverview())) add(HintButton::menu, tr(L"Menu gry"));
    };
    const auto addTrailerHint = [&] {
        if (!trailerFullscreenReady()) return;
        if (!pad && (searching() || libraryTypeAhead())) return;
        hints.push_back({HintButton::stick_press, tr(L"Zwiastun"), L"T", false});
    };
    switch (screen_) {
    case ScreenMode::glance:
        add(HintButton::accept, tr(L"Otwórz")); add(HintButton::shoulders, tr(L"Kategorie")); add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::music:
        add(HintButton::accept, tr(L"Wybierz"));
        hints.push_back({HintButton::menu, tr(L"Graj / Pauza"), L"Space"});
        if (pad) add(HintButton::search, tr(L"Szukaj"));
        add(HintButton::shoulders, tr(L"Utwór"));
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::screenshots:
        if (screenshots_.ui.confirm_delete) { add(HintButton::accept, tr(L"Wybierz")); add(HintButton::back, tr(L"Anuluj")); return; }
        if (screenshots_.ui.dropdown_open) { add(HintButton::accept, tr(L"Wybierz")); add(HintButton::back, tr(L"Zamknij")); return; }
        if (screenshots_.ui.viewer_open) {
            if (screenshots_.ui.viewer_focus >= 0) add(HintButton::accept, tr(L"Wybierz"));
            else if (screenshots_.ui.clip_playing) add(HintButton::accept, screenshots_.ui.clip_paused ? tr(L"Odtwórz") : tr(L"Wstrzymaj"));
            hints.push_back({HintButton::search, tr(L"Usuń"), L"Del"});
            add(HintButton::back, tr(L"Zamknij"));
            return;
        }
        if (screenshots_.ui.header_focus == 0) add(HintButton::accept, tr(L"Filtruj"));
        else if (screenshots_.ui.header_focus == -3) add(HintButton::accept, tr(L"Zmień"));
        else if (screenshots_.ui.header_focus == -2) add(HintButton::accept, tr(L"Wstecz"));
        else if (!screenshots_.ui.visible.empty()) add(HintButton::accept, tr(L"Podgląd"));
        if (!screenshots_.ui.visible.empty() && screenshots_.ui.header_focus < 0)
            hints.push_back({HintButton::search, tr(L"Usuń"), L"Del"});
        if (pad) add(HintButton::menu, tr(L"Filtruj"));
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::companion: {
        const auto& chat = companion_.chat;
        if (chat.feed) {
            const auto& feed = companion_.feed.view;
            if (feed.ready()) {
                add(HintButton::accept, !feed.thread.empty() ? tr(L"Skomentuj") : feed.focus == 0 ? tr(L"Serduszko") : feed.focus == 1 ? tr(L"Komentarze") : tr(L"Wiadomość prywatna"));
                add(HintButton::shoulders, tr(L"Przewiń"));
                if (!feed.thread.empty() && pad) add(HintButton::search, tr(L"Klawiatura"));
            }
            add(HintButton::back, feed.thread.empty() ? tr(L"Zamknij") : tr(L"Wstecz")); return;
        }
        if (chat.viewer) { add(HintButton::back, tr(L"Zamknij")); return; } // Her enlarged photo.
        if (chat.confirm || (chat.mind && chat.mind_confirm)) { add(HintButton::accept, tr(L"Wybierz")); add(HintButton::back, tr(L"Anuluj")); return; }
        if (chat.mind) { // Umysł i pamięć: X / Delete removes the selected memory, LB/RB turn the sphere.
            hints.push_back({HintButton::menu, tr(L"Filtr grafu"), L"Q E"});
            const auto nodes = companionMindNodes();
            const int selected = std::clamp(chat.mind_selected, 0, std::max(0, static_cast<int>(nodes.size()) - 1));
            // A hidden thought: A / Enter shows it or masks it again.
            if (!nodes.empty() && nodes[static_cast<size_t>(selected)].revealable)
                add(HintButton::accept, nodes[static_cast<size_t>(selected)].masked ? tr(L"Pokaż myśl") : tr(L"Ukryj myśl"));
            if (!nodes.empty() && nodes[static_cast<size_t>(selected)].locked) hints.push_back({HintButton::search, tr(L"Odkryj"), L"Del"});
            else if (!nodes.empty() && nodes[static_cast<size_t>(selected)].deletable) hints.push_back({HintButton::search, tr(L"Usuń"), L"Del"});
            if (pad) add(HintButton::shoulders, tr(L"Obróć"));
            add(HintButton::back, tr(L"Zamknij"));
            return;
        }
        if (chat.menu) { add(HintButton::accept, tr(L"Wybierz")); add(HintButton::back, tr(L"Zamknij")); return; }
        if (chat.archive) { if (pad) add(HintButton::shoulders, tr(L"Przewiń")); add(HintButton::back, tr(L"Wstecz")); return; }
        if (chat.focus == companion_ui::focus_back) add(HintButton::accept, tr(L"Wstecz"));
        else if (chat.ended && chat.focus == companion_ui::focus_send) { if (!companionResting()) add(HintButton::accept, tr(L"Nowa rozmowa")); }
        else if (chat.ended && chat.focus == companion_ui::focus_input) {}
        else if (chat.focus == companion_ui::focus_more) add(HintButton::accept, tr(L"Opcje"));
        else if (chat.focus == companion_ui::focus_feed) add(HintButton::accept, L"Launchfeed");
        else if (chat.focus >= 0 && chat.focus < static_cast<int>(chat.chips.size()))
            add(HintButton::accept, chat.chips[static_cast<size_t>(chat.focus)].game.empty() ? tr(L"Zapytaj") : tr(L"Graj"));
        else if (!chat.input.empty()) add(HintButton::accept, tr(L"Wyślij"));
        else if (pad) add(HintButton::accept, tr(L"Pisz"));
        if (pad) { if (!chat.ended) add(HintButton::menu, tr(L"W co zagrać?")); add(HintButton::shoulders, tr(L"Przewiń")); }
        add(HintButton::back, tr(L"Zamknij"));
        return;
    }
    case ScreenMode::settings: {
        if (settings_state_.pageBackFocused() || settings_state_.backFocused()) { add(HintButton::accept, tr(L"Wstecz")); return; }
        if (settings_rows_.empty() && settings_state_.options) { add(HintButton::back, tr(L"Wstecz")); return; }
        const auto* row = settings_state_.options && !settings_rows_.empty() ? &settings_rows_[settings_state_.row()] : nullptr;
        if (!home_row_moving_.empty() && settings_state_.at(settings_ui::Page::home_rows)) { // A lifted collection.
            hints.push_back({HintButton::shoulders, tr(L"Przesuń"), L"↑↓"});
            add(HintButton::accept, tr(L"Odłóż"));
            return;
        }
        if (settings_state_.editing && row && row->picker()) { add(HintButton::accept, tr(L"Wybierz")); add(HintButton::back, tr(L"Anuluj")); return; }
        if (editingSecret()) {
            add(HintButton::accept, settings_secret_browse_ ? tr(L"Przeglądaj…") : settings_secret_cancel_ ? tr(L"Anuluj") : tr(L"Zapisz"));
            add(HintButton::back, tr(L"Anuluj"));
            if (pad) add(HintButton::search, tr(L"Klawiatura"));
            return;
        }
        if (row && row->locked) { add(HintButton::back, tr(L"Wstecz")); return; }
        if (!row && settings_state_.icons_top && !settings_state_.editing) hints.push_back({HintButton::shoulders, tr(L"Kategorie"), settings_.qe_categories ? L"Q E" : L"PgUp PgDn"});
        if (!row) add(HintButton::accept, tr(L"Otwórz"));
        else if (row->control == settings_ui::Control::action && !row->value.empty() && row->value.size() <= 16 &&
                 (row->id == settings_ui::Id::store_install_folder || row->id == settings_ui::Id::store_install_reset ||
                  row->id == settings_ui::Id::theme_studio || row->id == settings_ui::Id::logs))
            add(HintButton::accept, row->value.c_str());
        else if (row->control == settings_ui::Control::toggle) add(HintButton::accept, tr(L"Przełącz"));
        else if (row->control == settings_ui::Control::slider) add(HintButton::accept, settings_state_.editing ? tr(L"Gotowe") : tr(L"Zmień"));
        else if (row->control == settings_ui::Control::page || row->control == settings_ui::Control::count) add(HintButton::accept, tr(L"Otwórz"));
        else if (row->control == settings_ui::Control::fold) add(HintButton::accept, row->checked ? tr(L"Zwiń") : tr(L"Rozwiń"));
        else if (row->removes) add(HintButton::accept, settings_ui::Layout::removeAsked(*row) ? tr(L"Potwierdź") : tr(L"Usuń"));
        else add(HintButton::accept, tr(L"Wybierz"));
        if (settings_state_.at(settings_ui::Page::home_rows) && row && row->id == settings_ui::Id::home_row && homeRowMovable(row->key))
            add(HintButton::accept, tr(L"Przytrzymaj: przesuń")); // A or Enter held lifts the row (home_rows.cpp).
        if (row && !row->reset.empty()) hints.push_back({HintButton::menu, row->badge_danger ? row->to_trash ? tr(L"Usuń") : tr(L"Odinstaluj") : tr(L"Przywróć domyślne"), L"Del"}); // A game's own value; a plugin's bin.
        if (row && row->control == settings_ui::Control::sources && !row->tiles.empty() &&
            row->tiles[std::clamp(settings_state_.tile, 0, static_cast<int>(row->tiles.size()) - 1)].level >= 0)
            add(HintButton::shoulders, tr(L"Głośność")); // The focused source's volume, LB/RB or PgUp/PgDn.
        if (hints.size() < 3 && !settings_state_.at(settings_ui::Page::settings_search)) hints.push_back({HintButton::search, tr(L"Szukaj"), L"F3"});
        add(HintButton::back, tr(L"Wstecz"));
        return;
    }
    case ScreenMode::plugin_page:
        if (pluginPageTyping()) { add(HintButton::accept, tr(L"Szukaj")); if (pad) add(HintButton::search, tr(L"Klawiatura")); }
        else {
            add(HintButton::accept, tr(L"Wybierz"));
            if (pad && !plugin_page_.rows.empty() && plugin_page_.rows.front().input) add(HintButton::search, tr(L"Szukaj"));
        }
        if (storeTabsShown() && storeTabCount() > 1) add(HintButton::shoulders, tr(L"Sklepy"));
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::devices:
        add(HintButton::accept, tr(L"Wybierz"));
        if (device_state_.panel == devices::Panel::audio) add(HintButton::shoulders, tr(L"Kolumna"));
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::downloads:
        if (downloads_state_.storage_focus && downloads_state_.multipleDrives()) {
            add(HintButton::accept, tr(L"Następny dysk"));
            hints.push_back({HintButton::shoulders, tr(L"Zmień dysk"), L"←/→"});
        } else {
            if (!downloads_state_.back && (!downloads_games_.empty() || downloads_state_.store)) add(HintButton::accept, tr(L"Wybierz"));
            if (downloads_state_.multipleDrives()) add(HintButton::shoulders, tr(L"Dysk"));
        }
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::details:
        add(HintButton::accept, tr(L"Wybierz"));
        if (pad) add(HintButton::menu, tr(L"Menu gry"));
        addTrailerHint();
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::library:
    case ScreenMode::search:
    case ScreenMode::store:
    case ScreenMode::platform_games:
        if (finderShown() && finder_.installed_focus) { add(HintButton::accept, tr(L"Przełącz")); add(HintButton::back, tr(L"Wstecz")); return; }
        play();
        if (searchBackFocused() || (libraryControls() && library_controls_.focus == library_ui::back_button)) return;
        if (recentSearchFocused()) {
            if (finderShown()) hints.push_back({HintButton::stick_left, tr(L"Zainstalowane"), L"F6"});
            add(HintButton::back, tr(L"Wstecz")); return;
        }
        if (finderShown() && !recentSearchesShown() && !finder_.rows.empty()) add(HintButton::shoulders, tr(L"Rodzaj"));
        else if (storeTabsShown() && storeTabCount() > 1) add(HintButton::shoulders, tr(L"Sklepy"));
        else if (mainTabsShown()) add(HintButton::shoulders, tr(L"Zakładki"));
        else if (libraryTabsShown() || catalogShown()) add(HintButton::shoulders, tr(L"Kategorie"));
        if (finderShown()) hints.push_back({HintButton::stick_left, tr(L"Zainstalowane"), L"F6"});
        if (pad && !searching()) add(HintButton::search, tr(L"Szukaj"));
        else if (!pad && screen_ == ScreenMode::library && !settings_.qe_categories) add(HintButton::type, tr(L"Szukaj"));
        if (game && isGame(*game) && !finderItem() && !finderActions() && !catalogFocused() && !libraryBandFocused()) {
            if (bigBoxReachable()) hints.push_back({HintButton::stick_press, tr(L"Obróć pudełko"), L"F2"});
            else addTrailerHint();
        }
        add(HintButton::back, tr(L"Wstecz"));
        return;
    case ScreenMode::shelves:
        if (scanning_ || (cards_.empty() && libraryLoading())) return;
        // Enter / A as the focus target takes it: a category of the rail or a tab returns to its
        // tiles, PSfive's buttons and top bar act themselves; a tile its game's action.
        if (placesFocused()) add(HintButton::accept, tr(L"Otwórz"));
        else if (cards_.empty()) add(HintButton::accept, empty_library::label(empty_focus_)); // Empty library: its focused button.
        else if ((categoryRailActive() && category_rail_focus_) || metroTabsFocused()) add(HintButton::accept, tr(L"Wybierz"));
        else if (psfiveTopFocused()) add(HintButton::accept, psfive_top_ < static_cast<int>(psfiveTabs().size()) ? tr(L"Wybierz") : tr(L"Otwórz"));
        else if (psfiveActions()) {
            if (psfive_action_ == 0) { add(HintButton::accept, actionLabel(cards_[selected_].game)); if (pad) add(HintButton::menu, tr(L"Menu gry")); }
            else add(HintButton::accept, psfive_action_ >= psfive_layout::action_count ? tr(L"Zmień") : tr(L"Menu gry"));
        } else if (glassyTopFocused()) add(HintButton::accept, tr(L"Otwórz"));
        else if (glassyActionsFocused()) {
            const bool real_game = selected_ < cards_.size() && isGame(cards_[selected_].game) && !appEntry(cards_[selected_].game);
            if (!real_game || glassy_action_ == 0) add(HintButton::accept, actionLabel(cards_[selected_].game));
            else if (glassy_action_ == 1) add(HintButton::accept, tr(L"Szczegóły"));
            else add(HintButton::accept, tr(L"Menu gry"));
        } else if (showcaseActive() && bigBoxReachable()) { // Gablota: R3 turns the box, as in the library.
            add(HintButton::accept, showcaseAction() == 1 ? tr(L"Menu gry") : isGame(cards_[selected_].game) ? actionLabel(cards_[selected_].game) : tr(L"Otwórz"));
            if (pad && showcaseAction() != 1 && isGame(cards_[selected_].game)) add(HintButton::menu, tr(L"Menu gry"));
            hints.push_back({HintButton::stick_press, showcaseConsoleTurns() ? tr(L"Obróć konsolę") : tr(L"Obróć pudełko"), L"F2"});
        } else play();
        add(HintButton::search, tr(L"Szukaj"));
        if (!cards_.empty() && !placesFocused()) addTrailerHint();
        // LB/RB, Page Up/Down: Metro's pages, the categories everywhere else (Snitch has none).
        if (mainTabs()) add(HintButton::shoulders, tr(L"Zakładki"));
        else if (metroActive() || bladesActive()) add(HintButton::shoulders, tr(L"Strony"));
        else if (!snitchActive() && categories_.size() > 1 && !cards_.empty()) add(HintButton::shoulders, tr(L"Kategorie"));
        if (panelCombined() && !snitchActive()) add(HintButton::drawer, tr(L"Panel")); // Both buttons open the one panel.
        else {
            add(HintButton::drawer, tr(L"Widżety"));
            add(HintButton::home, mainTabs() ? tr(L"Więcej") : tr(L"Menu"));
        }
        return;
    default:
        return;
    }
}
