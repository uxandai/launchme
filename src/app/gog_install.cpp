#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include "../store/store_updates.hpp"
#include "../ui/install_card.hpp"
#include <shlobj.h>
#ifdef _WIN32
#include <shobjidl.h>
#else
#include "../library/xdg_paths.hpp"
#include "../platform/file_dialog.hpp"
#endif
#include <algorithm>

namespace {
std::filesystem::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &path))) return userConfigDirectory();
    std::filesystem::path result(path); CoTaskMemFree(path); return result;
}
std::filesystem::path pickFolder(HWND owner, const wchar_t* title, const std::filesystem::path& initial) {
#ifndef _WIN32
    return pickPath(owner, true, title ? title : L"", {}, {}, false, initial); // The desktop's folder dialog (a portal on Wayland).
#else
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())))) return {};
    DWORD options = 0; dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT);
    dialog->SetTitle(title);
    Microsoft::WRL::ComPtr<IShellItem> folder;
    if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(folder.GetAddressOf())))) dialog->SetFolder(folder.Get());
    if (FAILED(dialog->Show(owner))) return {};
    Microsoft::WRL::ComPtr<IShellItem> result;
    PWSTR path = nullptr;
    if (FAILED(dialog->GetResult(result.GetAddressOf())) || FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
    std::filesystem::path selected(path); CoTaskMemFree(path); return selected;
#endif
}
}
std::filesystem::path Launcher::defaultStoreInstallRoot(GameSource source) const {
#ifdef _WIN32
    (void)source;
    return knownFolder(FOLDERID_Profile) / L"Games";
#else
    auto home = xdg_paths::home();
    if (home.empty()) home = userConfigDirectory();
    const wchar_t* sub = source == GameSource::epic ? L"Epic" : source == GameSource::gog ? L"GOG" :
                         source == GameSource::amazon ? L"Amazon" : source == GameSource::xbox ? L"Xbox" :
                         source == GameSource::itch ? L"itch" : L"";
    return *sub ? (home / L"Games" / sub) : (home / L"Games");
#endif
}
std::filesystem::path* Launcher::storeInstallFolderSetting(GameSource source) {
    switch (source) {
    case GameSource::gog: return &settings_.gog_install_folder;
    case GameSource::epic: return &settings_.epic_install_folder;
    case GameSource::amazon: return &settings_.amazon_install_folder;
    case GameSource::xbox: return &settings_.xbox_install_folder;
    case GameSource::ubisoft: return &settings_.ubisoft_install_folder;
    case GameSource::itch: return &settings_.itch_install_folder;
    default: return nullptr;
    }
}
const std::filesystem::path* Launcher::storeInstallFolderSetting(GameSource source) const {
    return const_cast<Launcher*>(this)->storeInstallFolderSetting(source);
}
std::filesystem::path Launcher::storeInstallRoot(GameSource source) const {
    if (const auto* custom = storeInstallFolderSetting(source); custom && !custom->empty() && custom->is_absolute())
        return *custom;
    return defaultStoreInstallRoot(source);
}
void Launcher::openGogInstall(const Game& game) {
    if (!profileMay(profiles::Action::install)) return;
    if (!gog_service_ || gog_state_.account.empty()) return;
    // Another game downloads (here or in Epic, Amazon, Xbox): this one waits its turn (install_queue.cpp).
    const bool same = gog_install_ui_.game.source == game.source && gog_install_ui_.game.source_id == game.source_id;
    if ((epic_service_ && epic_service_->busy()) || (storeInstallBusy() && !same)) { queueInstall(game); return; }
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    if (gog_install_ui_.game.source != game.source || gog_install_ui_.game.source_id != game.source_id || gog_install_ui_.snapshot.state == gog::InstallState::none) {
        gog_install_ui_ = {};
        gog_install_ui_.game = game;
        auto& request = gog_install_ui_.request;
        request.product = game.source_id;
        request.download_root = knownFolder(FOLDERID_Downloads);
        request.install_directory = game.installed && game.install_directory.is_absolute() ? game.install_directory.get() : // Aktualizuj: where it is.
            storeInstallRoot(GameSource::gog) / amazon::folderName(game.name, game.source_id);
        request.owner_window = reinterpret_cast<uintptr_t>(hwnd_);
        gog_install_ui_.snapshot.product = game.source_id;
        gog_install_ui_.snapshot.state = gog::InstallState::loading;
        gog_service_->install(request);
    }
    gog_install_ui_.open = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::gogInstallKey(WPARAM key, bool repeated) {
    if (!gogInstallOpen()) return;
    if (key == VK_F8 && !repeated) { togglePerformance(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    if ((key == VK_ESCAPE || key == VK_BACK) && gog_install_ui_.picking && !gog_install_ui_.extras_only) {
        gog_install_ui_.picking = false; gog_install_ui_.row = install_card::extras; // Back to the dialog itself.
    }
    else if (key == VK_ESCAPE || key == VK_BACK) {
        gog_install_ui_.open = false; mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    }
    else if ((key == VK_LEFT || key == VK_RIGHT) && gog_install_ui_.row == 0 && gog_install_ui_.steam) {
        // Steam: the next library folder.
        const int count = static_cast<int>(gog_install_ui_.libraries.size());
        if (count > 1 && !gog_install_ui_.steam_busy && !gog_install_ui_.steam_sent) gog_install_ui_.library = (gog_install_ui_.library + count + (key == VK_LEFT ? -1 : 1)) % count;
    }
    else if ((key == VK_LEFT || key == VK_RIGHT) && gog_install_ui_.row == 0 && !gog_install_ui_.snapshot.busy() && !gog_install_ui_.snapshot.choices.empty()) {
        const int count = static_cast<int>(gog_install_ui_.snapshot.choices.size());
        gog_install_ui_.variant = (gog_install_ui_.variant + count + (key == VK_LEFT ? -1 : 1)) % count;
        if (count > 1) { askEpicExtras(); syncGogExtras(); } // The other system's build has its own.
    } else if (key == VK_UP || key == VK_DOWN || key == VK_LEFT || key == VK_RIGHT || key == VK_TAB) {
        // Among the card's rows and buttons, by where they are; Tab goes on along the buttons.
        const auto view = dialogViewport();
        const auto to = [&](int dx, int dy) { return install_card::move(gog_install_ui_, view.width, view.height, dx, dy); };
        int row = to(key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : 0, key == VK_UP ? -1 : key == VK_DOWN || key == VK_TAB ? 1 : 0);
        if (key == VK_TAB && row == gog_install_ui_.row) row = to(1, 0);
        if (row == gog_install_ui_.row) navigationBoundary(); else { gog_install_ui_.row = row; audio_.navigate(); }
        gog_install_ui_.first = install_card::first(gog_install_ui_, view.width, view.height);
    } else if ((key == VK_RETURN || key == VK_SPACE) && !repeated) gogInstallAccept();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::gogInstallAccept() {
    auto& ui = gog_install_ui_;
    if (!ui.open) return;
    ui.row = install_card::current(ui);
    if (ui.row == install_card::play) {
        if (const auto* game = installedCopy(ui.game)) { const auto ready = *game; gogInstallKey(VK_ESCAPE, false); launchGame(ready); }
        return;
    }
    if (ui.steam) { steamInstallAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; } // src/app/steam_install.cpp
    const bool amazon = ui.game.source == GameSource::amazon, xbox = ui.game.source == GameSource::xbox;
    const bool bnet = ui.game.source == GameSource::battlenet, itch = ui.game.source == GameSource::itch;
    if (bnet && ui.row == 0 && ui.snapshot.playable && !ui.snapshot.waiting_for_game) {
        auto game = ui.game;
        game.install_directory = ui.request.install_directory;
        game.installation = ui.snapshot.progress();
        game.installed = false;
        gogInstallKey(VK_ESCAPE, false);
        launchGame(game);
        return;
    }
    const bool epic = gog_install_ui::helperInstall(ui.game.source); // One game folder, the helper downloads.
    if (bnet || itch || ui.game.source == GameSource::ubisoft ? false : xbox ? !xbox_service_ : amazon ? !amazon_service_ : ui.game.source == GameSource::epic ? !epic_service_ : !gog_service_) return;
    if (ui.picking && ui.row != install_card::action && ui.row != install_card::close) {
        auto& items = ui.extras.items;
        if (ui.row == install_card::picked) { ui.picking = false; ui.row = install_card::action; }
        else if (ui.row == install_card::pick_all) {
            const bool on = !std::all_of(items.begin(), items.end(), [](const auto& item) { return item.on; });
            for (auto& item : items) item.on = on || item.fixed;
        } else if (ui.row >= install_card::extra0) epic::toggleExtra(ui.extras, static_cast<size_t>(ui.row - install_card::extra0));
        audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (ui.row == install_card::extras) {
        if (!ui.snapshot.busy() && !ui.extras.items.empty()) { ui.picking = true; ui.row = install_card::extra0; ui.first = 0; audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    if (ui.row == 4) { gogInstallKey(VK_ESCAPE, false); return; }
    if (ui.row == 3) {
        if (!ui.snapshot.busy() && ui.snapshot.state != gog::InstallState::completed &&
            (ui.update || ui.extras_only) && gameInUse(ui.game)) {
            showNotification(NotificationKind::error, ui.game.name, tr(L"Gra jest uruchomiona"));
            return;
        }
        if (bnet) { bnetInstallAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (amazon) { amazonInstallAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (xbox) { xboxInstallAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
#ifdef _WIN32
        if (ui.game.source == GameSource::ubisoft) { ubiAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
#endif
        if (itch) { itchInstallAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (epic) { epicInstallAccept(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
        if (ui.snapshot.state == gog::InstallState::installing) return;
        if (ui.snapshot.busy()) { gog_service_->cancelInstall(); return; }
        if (ui.snapshot.state == gog::InstallState::completed || ui.snapshot.error == gog::InstallError::cleanup) { gogInstallKey(VK_ESCAPE, false); return; }
        ui.request.variant = ui.snapshot.choices.empty() ? std::string{} : ui.snapshot.choices[ui.variant].id;
        ui.request.extras.reset();
        ui.request.extras_only = false;
        if (ui.asked == gog_install_ui::State::Asked::known) {
            if (ui.extras_only && !gog_install_ui::extrasChanged(ui)) return;
            ui.request.extras = epic::extrasChoice(ui.extras);
            ui.request.extras_only = ui.extras_only;
            ui.picking = false;
        }
        if (gog_service_->install(ui.request)) {
            downloadQueued(ui.game.name);
            ui.snapshot.state = gog::InstallState::loading; ui.snapshot.error = gog::InstallError::none;
        }
    } else if (!ui.snapshot.busy()) {
        if (ui.game.source == GameSource::ubisoft && ui.update) return;
        if ((bnet && ui.update) || (epic && ((ui.row == 0 && ui.snapshot.choices.size() < 2) || ui.row == 2))) return;
        if (ui.row == 0) { gogInstallKey(VK_RIGHT, false); return; }
        const bool game = ui.row == 1;
        const std::wstring title = ui.game.source == GameSource::ubisoft ? tr(L"Wybierz folder gry") : bnet ? tr(L"Wybierz folder nadrzędny gry - Launchme doda podfolder OpenBNet") : xbox ? tr(L"Wybierz folder nadrzędny gry - Launchme doda podfolder Xbox") : amazon ? tr(L"Wybierz folder nadrzędny gry - Launchme doda podfolder Amazon") :
                                   itch ? tr(L"Wybierz folder nadrzędny gry - Launchme doda podfolder itch.io") :
                                   epic ? tr(L"Wybierz folder nadrzędny gry - Launchme doda podfolder Epic") :
                                   game ? tr(L"Wybierz folder nadrzędny gry - Launchme doda podfolder GOG") :
                                          tr(L"Wybierz folder na pobierane części instalatora");
        const auto initial = game ? ui.request.install_directory.parent_path() : ui.request.download_root;
        file_browser::Request request;
        request.mode = file_browser::Mode::folder;
        request.title = title;
        request.initial = initial;
        request.native = [this, title, initial] { return pickFolder(hwnd_, title.c_str(), initial); };
        const auto product = ui.request.product;
        const auto subfolder = bnet ? ui.request.install_directory.filename().wstring() :
                               xbox ? xbox_account::folderName(ui.game.name, ui.game.xbox_product) :
                               amazon::folderName(ui.game.name, product);
        openFileBrowser(std::move(request), [this, game, product, subfolder](const std::filesystem::path& folder) {
            auto& install = gog_install_ui_;
            if (!install.open || install.request.product != product || install.snapshot.busy()) return;
            if (game) {
                install.request.install_directory = folder / subfolder;
                if (install.game.source == GameSource::battlenet) {
                    install.resuming = install.request.install_directory == install.game.install_directory;
                    install.snapshot.state = gog::InstallState::ready;
                    install.snapshot.error = gog::InstallError::none;
                }
            }
            else install.request.download_root = folder;
            InvalidateRect(hwnd_, nullptr, FALSE);
        });
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
// GOG's list of installers names the DLC of each: the chosen one's become the dialog's Dodatki.
void Launcher::syncGogExtras() {
    auto& ui = gog_install_ui_;
    using Asked = gog_install_ui::State::Asked;
    if (ui.game.source != GameSource::gog || ui.steam || ui.snapshot.busy()) return;
    const auto& choices = ui.snapshot.choices;
    if (choices.empty()) { if (ui.extras_only && ui.snapshot.state == gog::InstallState::error) ui.asked = Asked::failed; return; }
    for (const auto& item : ui.extras.items) if (!item.fixed) ui.dlc_switched[item.id] = item.on;
    const auto& build = choices[static_cast<size_t>(std::clamp(ui.variant, 0, static_cast<int>(choices.size()) - 1))];
    ui.extras = epic::gogExtras(build, ui.game.name, ui.snapshot.dlc, ui.dlc_switched, ui.game.installed);
    ui.extras_before.dlc.clear(); // What the game has: Zastosuj waits for something more.
    for (const auto& item : ui.extras.items) if (item.fixed) ui.extras_before.dlc.push_back(item.id);
    ui.asked = Asked::known;
}
// Dodatki gry… of a GOG game: the DLC it does not have yet, added to its folder.
void Launcher::openGogExtras(const Game& game) {
    dismissMenu(); closeQuick(); closeFriends(); closeCategoryMenu(); cancelEnterHold();
    auto& ui = gog_install_ui_;
    ui = {}; ui.game = game;
    ui.request.product = game.source_id; ui.request.install_directory = game.install_directory;
    ui.request.download_root = knownFolder(FOLDERID_Downloads);
    ui.request.owner_window = reinterpret_cast<uintptr_t>(hwnd_);
    ui.snapshot.product = game.source_id; ui.snapshot.state = gog::InstallState::loading;
    ui.extras_only = ui.picking = true; ui.asked = gog_install_ui::State::Asked::waiting;
    ui.row = install_card::close;
    gog_service_->install(ui.request);
    ui.open = true; InvalidateRect(hwnd_, nullptr, FALSE);
}
// The library's own, installed copy of a game (what its installation just became); null while there is none.
const Game* Launcher::installedCopy(const Game& game) const {
    const auto key = gameKey(game);
    for (const auto* list : {&public_library_, &store_library_, &itch_library_, &custom_library_, &installed_library_, &store_private_library_})
        for (const auto& item : *list) if (item.installed && gameKey(item) == key) return &item;
    return nullptr;
}
void Launcher::applyGogInstallProgress() {
    const auto& status = gog_install_ui_.snapshot;
    if (status.product.empty()) return;
    const auto update = [&](Game& game) {
        if (game.source != gog_install_ui_.game.source || game.source_id != status.product) return;
        if (game.source == GameSource::battlenet) {
            if (!game.openbnet_managed || !status.busy()) return;
            game.install_directory = gog_install_ui_.request.install_directory;
            game.play_action = gog_install_ui_.game.play_action;
        }
        game.installation = status.progress();
        if (game.source == GameSource::battlenet && status.state == gog::InstallState::loading)
            game.installation.phase = InstallPhase::allocating;
        if (game.installation.active()) game.installed = false;
    };
    for (auto* list : {&store_library_, &itch_library_, &store_private_library_, &public_library_, &grouped_library_, &pc_library_, &search_results_, &search_library_, &detail_games_, &store_results_, &private_category_.games})
        for (auto& game : *list) update(game);
    for (auto* list : {&categories_, &library_categories_}) for (auto& category : *list) for (auto& game : category.games) update(game);
    for (auto& card : cards_) update(card.game);
    if (pending_launch_) update(pending_game_);
}
void Launcher::pollGogInstall() {
    if (!gog_service_) return;
    auto next = gog_service_->takeInstall();
    if (!next) return;
    if (gog_install_ui::helperInstall(gog_install_ui_.game.source) || gog_install_ui_.steam) return;
    const bool was_active = gog_install_ui_.snapshot.progress().active();
    if (next->product.empty()) {
        gog_install_ui_.snapshot.state = gog::InstallState::none;
        applyGogInstallProgress(); gog_install_ui_ = {}; return;
    }
    if (next->product != gog_install_ui_.game.source_id) return;
    const auto previous_state = gog_install_ui_.snapshot.state;
    gog_install_ui_.snapshot = std::move(*next);
    auto& status = gog_install_ui_.snapshot;
    gog_install_ui_.variant = std::clamp(gog_install_ui_.variant, 0, std::max(0, static_cast<int>(status.choices.size()) - 1));
    if (previous_state == gog::InstallState::loading && status.state == gog::InstallState::ready && gog_install_ui_.game.installed) {
        // The installed build's own row (its variant was written down), not the first one.
        if (const auto here = store_updates::readGogInstalled(userConfigDirectory(), status.product))
            for (size_t i = 0; i < status.choices.size(); ++i) if (status.choices[i].id == here->variant) gog_install_ui_.variant = static_cast<int>(i);
    }
    if (status.state == gog::InstallState::ready || (gog_install_ui_.extras_only && status.state == gog::InstallState::error)) {
        syncGogExtras();
        if (gog_install_ui_.picking && previous_state == gog::InstallState::loading) {
            gog_install_ui_.first = 0;
            gog_install_ui_.row = gog_install_ui_.extras.items.empty() ? install_card::close : install_card::extra0;
        }
    }
    applyGogInstallProgress();
    if (was_active != status.progress().active()) {
        const auto selected = cards_.empty() ? std::string{} : gameKey(cards_[selected_].game);
        buildShelves();
        if (screen_ == ScreenMode::shelves) {
            rebuildCards();
            const auto found = std::find_if(cards_.begin(), cards_.end(), [&](const GameCard& card) { return gameKey(card.game) == selected; });
            if (found != cards_.end()) focusCard(static_cast<size_t>(found - cards_.begin()), false);
        }
    }
    if (status.state == gog::InstallState::completed || status.error == gog::InstallError::cleanup) {
        markCompletedInstall(gog_install_ui_.game); storeUpdateInstalled(gog_install_ui_.game);
        refreshPcLibraries();
        if (status.error == gog::InstallError::cleanup) showNotification(NotificationKind::error, L"GOG", gog::installStatusText(status));
        else if (previous_state != gog::InstallState::completed) downloadFinished(gog_install_ui_.game.name, &gog_install_ui_.game);
    } else if (status.state == gog::InstallState::cancelled || status.state == gog::InstallState::error) refreshPcLibraries();
    InvalidateRect(hwnd_, nullptr, FALSE);
}
