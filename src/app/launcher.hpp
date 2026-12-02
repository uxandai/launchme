#pragma once

#include "../platform/audio.hpp"
#include "../platform/handheld.hpp"
#include "../platform/video_player.hpp"
#include "../platform/background_work.hpp"
#include "../platform/change_watch.hpp"
#include "../platform/updater.hpp"
#include "../platform/launch.hpp"
#include "../model/game_card.hpp"
#include "../artwork/text_crop.hpp"
#include "../model/notification.hpp"
#include "../model/lru_cache.hpp"
#include "../platform/system_audio.hpp"
#include "../platform/volume_monitor.hpp"
#include "../platform/game_controllers.hpp"
#include "../platform/device_service.hpp"
#include "../platform/library_state.hpp"
#include "../platform/launch_scripts.hpp"
#include "../platform/nfc_reader.hpp"
#include "game_mods_state.hpp"
#include "nfc_state.hpp"
#include "../friends/steam_friends.hpp"
#include "../library/collections.hpp"
#include "../library/versions.hpp"
#include "../library/shortcuts.hpp"
#include "../library/store_adapter.hpp"
#include "../library/pc_platforms.hpp"
#include "../library/custom_games.hpp"
#include "../library/emulation_scan.hpp"
#include "../library/metadata_overrides.hpp"
#include "../library/metadata_sources.hpp"
#include "../library/drm_free.hpp"
#include "../library/steam_achievements.hpp"
#include "../library/steam.hpp"
#include "../library/steam_accounts.hpp"
#include "../platform/steam_library_sync.hpp"
#include "../library/rawg.hpp"
#include "../library/game_index_service.hpp"
#include "../library/organization.hpp"
#include "../library/smart_filter.hpp"
#include "../ui/library_manager_view.hpp"
#include "../library/play_journal.hpp"
#include "../library/studios.hpp"
#include "../net/companion_memory.hpp"
#include "../net/companion_mood.hpp"
#include "../net/companion_photos.hpp"
#include "../net/companion_tools.hpp"
#include "../net/remote_server.hpp"
#include "../artwork/identified_artwork.hpp"
#include "../ui/identify_view.hpp"
#include "../ui/game_case_view.hpp"
#include "../ui/game_manual_view.hpp"
#include "../platform/pdf_pages.hpp"
#include "../ui/theme_studio.hpp"
#include "../ui/bulk_covers_view.hpp"
#include "../ui/achievements_view.hpp"
#include "../platform/file_dialog.hpp"
#include "../plugins/jobs.hpp"
#include "../plugins/time_comparison.hpp"
#include "../store/add_requests.hpp"
#include "../store/gog_account.hpp"
#include "../store/epic_account.hpp"
#include "../store/amazon.hpp"
#include "../store/xbox_account.hpp"
#include "../store/ea_account.hpp"
#include "../store/web_import.hpp"
#include "../library/recent_games.hpp"
#include "../net/protondb.hpp"
#include "../model/game_details.hpp"
#include "../model/game_session.hpp"
#include "../platform/game_activity.hpp"
#include <deque>
#include <set>
#include "../platform/process_freeze.hpp"
#include "../ui/context_menu.hpp"
#include "../ui/power_menu.hpp"
#include "../ui/onscreen_keyboard.hpp"
#include "../ui/renderer.hpp"
#include "../ui/metro_layout.hpp"
#include "../ui/home_widgets.hpp"
#include "../ui/screensaver.hpp"
#include "../ui/spring.hpp"
#include "../ui/psfive_details_layout.hpp"
#include "../platform/power.hpp"
#include "../platform/discord.hpp"
#include "../platform/sensors.hpp"
#include "hold_gesture.hpp"
#include "pad_key_echo.hpp"
#include "worker_messages.hpp"
#include "launcher_queues.hpp"
#include "launcher_backends.hpp"
#include "screensaver_state.hpp"
#include "tour_state.hpp"
#include "update_state.hpp"
#include "transfer_state.hpp"
#include "companion_state.hpp"
#include "screenshots_state.hpp"
#include "library_preview.hpp"
#include "profile_scan.hpp"
#include "../library/system_requirements.hpp"
#include "../platform/hardware_profile.hpp"
#include "../ui/overlay_window.hpp"
#include "../ui/browser_window.hpp"
#include "../ui/guide_motion.hpp"
#include "../platform/game_overlay_monitor.hpp"
#include "../platform/frame_limiter.hpp"
#ifndef _WIN32
#include "../library/compat_tools.hpp"
#include "../library/launch_options_store.hpp"
#include "compat_state.hpp"
#include "steam_game_state.hpp"
#endif
#include "store_hub_state.hpp"
#include "tray_menu.hpp"

#include <Windows.h>
#include <shellapi.h> // HDROP: files dropped on the desktop window.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <random>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Launcher {
    friend class LauncherUiTest;
public:
    ~Launcher();
    bool initialize(HWND hwnd);
    void onLibrary(std::unique_ptr<LibraryMessage> library);
    void onLibraryWorkerError(std::unique_ptr<LibraryWorkerErrorMessage> message);
    void onCover(std::unique_ptr<CoverMessage> cover);
    void openBulkCovers(std::vector<Game> games = {}, bool start = false); // Every public game when empty; start: no Start step.
    void onBulkCovers(std::unique_ptr<BulkCoversMessage> message);
    void onSteamSync(std::unique_ptr<SteamSyncMessage> message);
    bool bulkCoversOpen() const { return bulk_ui_.open; }
    void bulkCoversKey(WPARAM key, bool repeated);
    void bulkCoversClose();
    void onFriends(std::unique_ptr<FriendsMessage> message);
    void onAvatar(std::unique_ptr<AvatarMessage> message);
    void onAudio(std::unique_ptr<AudioMessage> message);
    void onMetadata(std::unique_ptr<MetadataMessage> message);
    void rebuildUninstalledSteamGames(const std::unordered_map<uint32_t, std::wstring>& cached_names = {});
    void onStore(std::unique_ptr<StoreMessage> message);
    void onArtworkBrowser(std::unique_ptr<ArtworkBrowserMessage> message);
    void onPcLibrary(std::unique_ptr<PcLibraryMessage> message);
    // A store's installation data changed (registry/manifests, startPcWatcher): one rescan.
    void onStoreChange(std::unique_ptr<StoreChangeMessage> message);
    void onStoreImport(std::unique_ptr<StoreImportMessage> message);
    void onCrop(std::unique_ptr<CropMessage> message);
    void onGameActivity(std::unique_ptr<GameActivityMessage> message);
    // Games started outside the launcher become sessions ("W grze"), as if launched here.
    void onRunningGames(std::unique_ptr<RunningGamesMessage> message);
    void onPlugins(std::unique_ptr<PluginsMessage> message);
    void onCustomGames(std::unique_ptr<CustomGamesMessage> message);
    void onDrmFree(std::unique_ptr<DrmFreeMessage> message);
    void onDashboard(std::unique_ptr<DashboardMessage> message);
    void onScreensaver(std::unique_ptr<ScreensaverMessage> message);
    void onPreview(std::unique_ptr<PreviewMessage> message);
    void onAchievements(std::unique_ptr<AchievementsMessage> message);
    void onControllerCount(size_t count);
    void onControllers(std::unique_ptr<ControllersMessage> message);
    void onHeadphones(std::unique_ptr<HeadphonesMessage> message);
    // Screensaver (src/app/screensaver.cpp). Keyboard and mouse messages pass this gate
    // first; true = swallowed (it is running, or the input that ended it is still arriving).
    bool screensaverActive() const { return saver_.active; }
    // Tryb TV: the mouse pointer hides after a few seconds without moving (a pad in hand); it comes back with the mouse.
    bool pointerIdle() const;
    bool launchAnimationActive() const { return launch_animation_started_.has_value(); }
    bool screensaverInput(UINT message, WPARAM wparam, LPARAM lparam);
    // User-added games: Settings → Library editor panel (src/app/my_games.cpp).
    // Edytuj metadane opened over it (Identyfikuj grę under its poster) takes the input; the panel waits beneath.
    bool customEditorOpen() const { return custom_editor_.open && !desktop_meta_.open; }
    // Tryb TV's Edytuj metadane (the game's menu): the desktop window's dialog as a layer.
    bool metadataOpen() const { return desktop_meta_.open && !desktop_mode_; }
    bool libraryDialogOpen() const { return library_dialog_.open; }
    void libraryDialogKey(WPARAM key, bool repeated);
    void customEditorKey(WPARAM key, bool repeated);
    void customEditorPaste();
    // The launcher's own file/folder picker (src/app/file_browser.cpp), over every screen and panel.
    bool fileBrowserOpen() const { return file_browser_.open; }
    void fileBrowserKey(WPARAM key, bool repeated);
    void fileBrowserWheel(int amount);
    bool cropOpen() const { return screen_ == ScreenMode::crop; }
    bool downloadsOpen() const { return screen_ == ScreenMode::downloads; }
    bool glanceOpen() const { return screen_ == ScreenMode::glance; }
    bool screenshotsOpen() const { return screen_ == ScreenMode::screenshots; }
    void openScreenshots(std::string game_filter = {});
    void closeScreenshots();
    void refreshScreenshots();
    void captureScreenshot(bool manual_button = false);
    void deleteSelectedScreenshot();
    void openScreenshotFolder();
    bool tickScreenshots(float dt);
    void screenshotsSetFilter(std::string game_filter = {});
    void screenshotsOpenDropdown(bool open);
    void screenshotsOpenConfirm();
    void screenshotsArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image);
    void screenshotsMove(int dx, int dy);
    void screenshotsAccept();
    bool screenshotsBack();
    void screenshotsKey(WPARAM key);
    void screenshotsClick(float x, float y);
    void screenshotsHover(float x, float y);
    void screenshotsWheel(int delta);
    void desktopScreenshotsHit(const desktop_ui::SheetHit& hit);
    bool screenshotsRecordKey(WPARAM key);
    void screenshotKeyboardHotkey();
    bool screenshotKeyBinding(uint32_t& mods, uint32_t& vk) const;
    bool screenshotPadBinding(uint32_t& buttons, bool& lt) const;
    std::wstring screenshotKeyLabel() const;
    std::wstring screenshotPadLabel() const;
    void configureScreenshotHotkey();
    void updateScreenshotHotkey();
    bool pollScreenshotPad(const PadReading& reading);
    bool glanceAvailable(bool allow_closing = false) const;
    void openGlance();
    void closeGlance();
    void requestGlance(bool refresh = false);
    void onGlance(std::unique_ptr<GlanceMessage> message);
    void glanceMove(int dx, int dy);
    void glanceSection(int section);
    void glanceStepSection(int amount);
    std::vector<glance::OwnedGame> glanceGames() const;
    void syncGlanceLibrary();
    bool tickGlance(float dt);
    void glanceAccept();
    void openGlanceBrowser(const std::wstring& url, bool embedded = false);
    void companionVideo(const std::wstring& url);
    void glanceClick(float x, float y);
    // Co nowego (src/app/updates.cpp): the new version's changes once after an update (Modal::whats_new).
    bool whatsNewOpen() const { return whats_new_.open; }
    void whatsNewScroll(float amount); // Logical pixels; the mouse wheel.
    // Tarot (src/app/tarot.cpp): a card reading over the home that ends with up to three games.
    // A modal layer while open (Modal::tarot); T, the pad's View button or the desktop top bar.
    bool tarotOpen() const { return tarot_.open; }
    bool tarotAvailable() const;
    void openTarot();
    void closeTarot();
    void tarotKey(WPARAM key, bool repeated);
    void tarotClick(float x, float y);   // Logical coordinates, as the renderer's viewport.
    void tarotPointer(float x, float y); // Hover.
    bool tarotPointerOver(float x, float y) const;
    bool tickTarot(float dt);
    // The case in the hand, on Półka and in Cover Flow (src/app/game_case.cpp, src/ui/game_case_view.hpp):
    // Enter on the focused game holds its case up in 3D, turned by the right stick, LB / RB or a drag;
    // Graj, Otwórz (the lid opens, the medium slides out), Instrukcja and Szczegóły on the right. A modal
    // layer while open (Modal::game_case); Back shuts an open case, then puts the case back.
    bool gameCaseOpen() const { return game_case_.open; }
    bool gameCaseShown() const { return game_case_.shown(); }
    bool gameCaseLibrary() const; // Półka or Cover Flow: the views a case is held in.
    game_case::Layout gameCaseLayout() const;
    void openGameCase();
    void closeGameCase(bool at_once = false);
    void gameCaseBack();
    void gameCaseKey(WPARAM key, bool repeated);
    void gameCaseAccept();
    void gameCaseShowInside();
    void gameCaseHints(ViewContext& context) const; // input_hints.cpp // Pokaż środek (R3, O, a click on the case): opens it, or shuts it again.
    void gameCaseTurn(int quarters);
    void gameCaseStick(int16_t x, int16_t y);
    void gameCaseClick(float x, float y);
    void gameCasePointer(float x, float y);
    void gameCaseRelease();
    void gameCaseWheel(int delta);
    bool gameCasePointerOver(float x, float y) const;
    bool tickGameCase(float dt);
    game_case::Kind gameCaseKind() const;
    // The back of its box and its manual (src/app/game_manual.cpp, src/artwork/case_extras.hpp), and
    // Instrukcja: the manual read like its booklet over the case (src/ui/game_manual_view.hpp).
    void requestCaseExtras(const Game& game);
    void caseExtrasArrived(uint32_t generation, const std::string& key, std::vector<uint8_t> back, std::vector<uint8_t> side,
                           const std::filesystem::path& manual);
    std::filesystem::path gameManualFile(const Game& game) const;
    bool gameManualAvailable(const Game& game) const;
    void openGameManual(const Game& game);
    void closeGameManual();
    void requestManualPages();
    void manualPageArrived(uint32_t generation, int page, int count, std::vector<uint8_t> png);
    void manualTurn(int spreads);
    void manualKey(WPARAM key, bool repeated);
    void manualClick(float x, float y);
    bool tickGameManual(float dt);
    // Disc art is wanted: Coverflow's discs, or a disc sliding out of Półka's open case.
    bool discArt() const;
    // Profil (src/app/profile.cpp): the player's page over the launcher, a modal layer
    // (Modal::profile) opened from its widget in the drawer and the desktop window's widgets.
    bool profileOpen() const { return profile_.open; }
    bool profileAvailable() const;
    void openProfile();
    void closeProfile();
    void profileKey(WPARAM key, bool repeated);
    void profileClick(float x, float y);   // Logical coordinates, as the renderer's viewport.
    void profilePointer(float x, float y); // Hover.
    bool profilePointerOver(float x, float y) const;
    void profileScroll(float amount);      // Logical pixels; the mouse wheel and the shoulders.
    // Optional Aurelia pages share one modal and the same controls on desktop and TV.
    void openAurelia(const Game* game = nullptr, bool intro = false);
    void closeAurelia();
    void aureliaKey(WPARAM key, bool repeated);
    void aureliaClick(float x, float y);
    void aureliaScroll(int rows);
    void aureliaCharacter(wchar_t character);
    bool aureliaTyping() const { return aurelia_ui_.open && aurelia_ui_.input_focus && !aurelia_ui_.confirmation; }
    void aureliaDesktopClick(desktop_ui::SheetHit hit); // The desktop dialog's recorded controls.
    // A Steam friend's conversation in the drawer (src/app/friend_chat.cpp, ui/friend_chat_view.hpp).
    bool friendChatOpen() const { return friends_open_ && friends_list_ && friend_chat_.open; }
    bool friendChatTyping() const { return friendChatOpen() && !friend_chat_.back_focus; }
    void openFriendChat(uint64_t id, const std::wstring& name, const std::wstring& presence);
    void closeFriendChat(); // Back to the list (its draft kept for this account).
    void friendChatKey(WPARAM key, bool repeated);
    void friendChatCharacter(wchar_t character);
    void friendChatClick(float x, float y); // Drawer-relative.
    void friendChatScroll(float amount);
    void friendChatSend();
    void friendChatReconnect();
    bool tickProfile(float dt);
    // The home (any layout) with no menu, panel or dialog over it: Glance's and the companion's tiles.
    bool homeOverlayAvailable(bool allow_closing = false) const;
    // Where this layout puts Glance and Towarzyszka (src/ui/home_widgets.hpp), and their free-standing
    // tiles or Flix pills (none on Metro and XMB, where they are tiles of the layout).
    home_widgets::Placement homeWidgets() const;
    home_widgets::Spots homeWidgetSpots() const;
    // Flix → Pasek boczny (src/app/flix_rail.cpp): the focused and hovered icon (-1: none).
    int flix_rail_focus_ = -1, flix_rail_hover_ = -1;
    bool flixRailShown() const;
    bool flixRailFocused() const;
    void flixRailInset() const; // flix_layout::rail for this frame.
    std::vector<flix_rail::Item> flixRailItems() const;
    int flixRailActive(const std::vector<flix_rail::Item>& items) const;
    void flixRailFocus(int index); // -1: back to the tile.
    void flixRailMove(int amount);
    void flixRailAccept(int index);
    int flixRailAt(float x, float y) const; // Layout coordinates; -1: none.
    // The icon of a default category (Platformy PC, Emulacja, Wydawcy, Developerzy, Ulubione); 0 otherwise.
    wchar_t categoryGlyph(size_t category) const;
    // The TV home without games (src/ui/empty_library.hpp): its reason, its buttons and their focus.
    empty_library::Reason emptyLibraryReason() const;
    bool emptyHomeActive() const;
    empty_library::Layout emptyHomeLayout() const;
    void emptyHomeMove(int amount);
    void emptyHomeActivate(int action);
    bool emptyHomeClick(float x, float y, bool double_click);
    int empty_focus_ = 0, empty_hover_ = -1;
    // Glance's shortcut on the default home: atop the right column, or under the companion's tile while she is on.
    float glanceTop() const { return settings_.companion ? companion_ui::glance_top : glance_ui::shortcut_top; }
    // Towarzyszka: her home tile and tick (companion.cpp), requests to her model
    // (companion_request.cpp), her answers (companion_answer.cpp), the chat (companion_chat.cpp,
    // companion_input.cpp) and her mind's screen (companion_mind_view.cpp).
    bool companionOpen() const { return screen_ == ScreenMode::companion; }
    bool companionAvailable(bool allow_closing = false) const;
    bool companionTyping() const {
        if (companionOpen() && companion_.chat.feed) return !friends_open_ && companion_.feed.view.typing();
        return companionOpen() && !friends_open_ && companion_.chat.focus == companion_ui::focus_input && !companion_.chat.ended && !companion_.chat.archive &&
               !companion_.chat.viewer && !companion_.chat.mind && !companion_.chat.feed && !companion_.picker.open;
    }
    void openCompanion();
    void closeCompanion();
    void companionMove(int dx, int dy);
    void companionAccept();
    void companionClick(float x, float y);
    std::wstring companionGameUrl(const std::wstring& title) const;
    bool companionLinkClick(float x, float y);
    void companionPointer(float mouse_x, float mouse_y);
    // Settings → Interfejs → Dostosuj wygląd (theme_studio.cpp).
    bool themeStudioOpen() const;
    void themeStudio(bool open);
    void themeStudioKey(WPARAM key, bool repeated);
    void themeStudioChar(wchar_t ch);
    void themeStudioWheel(float amount);
    void themeStudioClick(float x, float y);
    void themeStudioDrag(float x, float y);
    void themeStudioRelease();
    void themeStudioHover(float x, float y);
    bool themeStudioHot(float x, float y) const;
    bool themeAnimate(float dt);
    void themeTouch();     // The user did something: the preview's demo stops and the home returns to where it was.
    void themeDemoStep();
    void themeRefreshHome(bool black);
    int themeWantedExample() const;
    void themeSyncExample();
    void themeClearWallpaper();
    void themeApplyExample();
    void themeBuildOptions();
    void themeEnsureVisible();
    void themeSetTab(int tab);
    void themeChooseCard(int option, int card);
    void themeToggle(int option);
    void themeSetLevel(int option, float level);
    void themeAction(int option);
    void themeApplyLook(const AppSettings& look);
    void themeRevert();
    void themeBeginSave();
    void themeSaveLook();
    void themeLoadLook(int index);
    void themeDeleteLook(int index);
    void themeActivateBar();
    void themeRefreshActive();
    theme_ui::State theme_;
    AppSettings theme_backup_;
    void companionPicker(bool open);
    void companionPickerKey(WPARAM key, bool repeated);
    void companionPickerClick(float x, float y);
    void companionChoose(companion::Look look);
    // Her photo of this chat enlarged over it (a click on it, or the "…" menu); a click, Back, Enter or A closes it.
    void companionViewer(bool open);
    bool companionPhotoShown() const; // The log shows her photo (and its picture is here).
    // "…" → "Umysł i pamięć": 3D holographic memory/knowledge sphere and character telemetry panel.
    void companionMind(bool open);
    void companionMindDeleteConfirm(bool open);
    void companionMindDeletePick(bool remove);
    // Her hidden thoughts are masked: Pokaż shows the selected one (Ukryj masks it again), the live
    // bar's click the one she is thinking now. Shown only for this visit of the screen.
    void companionMindReveal();
    void companionMindLiveReveal();
    bool companionThoughtShown(uint64_t at, std::wstring_view text) const;
    std::vector<CompanionView::MindNode> companionMindNodes() const;
    CompanionView::MindTelemetry companionMindTelemetry() const;
    void companionApplyCollections(const std::vector<companion::tools::CollectionMutation>& mutations);
    void companionType(wchar_t character);
    bool companionPasteKey(WPARAM key, bool repeated);
    void companionPaste();
    void companionErase();
    void companionSend(std::wstring text);
    void companionQuick(); // Pad Y: "W co mam zagrać?".
    void companionScroll(int amount); // + towards older messages; on her mind screen it turns the sphere.
    // The mouse wheel (WHEEL_DELTA units): scrolls her chat; on her mind screen it zooms the sphere.
    void companionWheel(int delta);
    void companionTest();
    void companionReset(bool keep_screen = false); // Another account, character or the feature switched off.
    bool tickCompanion(float dt);
    void onCompanion(std::unique_ptr<CompanionMessage> message);
    // Phone access (companion_remote.cpp): the server's work on the UI thread, as JSON for her page.
    void onRemote(std::unique_ptr<RemoteMessage> message);
    std::string remoteState();
    std::string remoteSend(std::wstring text);
    std::string remoteLook(const std::string& key);
    std::string remoteRestart();
    void companionRemoteSync(); // Starts or stops the server as Settings say.
    bool remote_key_checked_ = false; // Its key read from (or moved to) companion_remote.key once.
    std::vector<companion::GameFact> companionGames() const;
    companion::Look companionLook() const;       // The host: the look chosen in Settings.
    companion::Persona companionPersona() const; // Hers.
    companion::Persona companionPersonaOf(companion::Look look) const; // Every companion keeps her own.
    avatar::Rig& companionRig(companion::Look speaker); // The guest's rig for her lines, else the host's.
    void companionFlush(); // Her reply said at once: the line being typed and every message still waiting.
    void companionBegin(); // A new conversation: she opens it (a hidden first turn).
    void companionBeginAwake(); // The same, unless she is asleep: then the empty chat waits, ended, for her morning.
    // The chat's "…" menu (Zawołaj / Pożegnaj, Wyczyść czat).
    void companionMenu(bool open);
    std::vector<companion_ui::MenuItem> companionMenuItems() const;
    void companionMenuPick(int row);
    void companionClear(); // A new conversation: the log and her context go (the old one stays in her history).
    // Her conversations between starts (src/app/companion_chat_store.cpp, net/companion_chats.hpp).
    uint64_t companionNow() const;            // Local wall-clock seconds (companion_.clock).
    void companionLoadChat();                 // Opening the chat: hers resumed, or a new day's.
    void companionSaveChat();                 // On a worker, in order.
    int companionMessages() const;            // Everything in the conversation (the cap counts it).
    int companionMessageLimit() const;        // 30 / 45 / 90, read live from the reply-length setting.
    void companionTrimTurns();                // Keep the opening and recent context, with room for her reply.
    bool companionResting() const;            // Ended, and her rest (or her night) is not over.
    // Her night by her own clock (src/app/companion_mind.cpp, mind::nightAt): in bed ~23:00–7:00
    // (an owl ~2:00–10:00), ±30 min a night; now and then a sleepless one. Asleep: nobody to talk to.
    std::optional<companion::mind::Night> companionNight(companion::Look look) const;
    bool companionAsleep(companion::Look look) const;
    bool companionBedtime() const;            // The host is off to bed now (or within the hour): her goodbye is goodnight.
    using CompanionAway = ::CompanionAway; // companion_state.hpp
    CompanionAway companionAway() const;      // Until the host can talk again (her rest after a conversation, her night).
    // The conversation ends: her goodbye (said already, or `farewell` added now) and her rest.
    void companionEnd(bool farewell);
    void companionRestart();                  // "Nowa rozmowa", once her rest is over.
    std::wstring companionChatNote() const;   // The ended field's text.
    void companionHistoryMenu();              // "…" → "Historia czatu": the menu lists them.
    void companionOpenArchive(int index);     // One of them, read only.
    void companionCloseArchive();             // Back to the live conversation.
    // Gamification (src/app/companion_affinity.cpp): each companion's sympathy and level (1–50,
    // affinity::max_level), the streak of days and her suggestions that pay when played.
    companion::affinity::State& companionAffinity(); // Loaded on first use (companion_affinity.txt).
    int companionLevel(companion::Look look) const;  // 1 until loaded.
    // Their stage (affinity::effectiveStage; gamification off: affinity::unlevelled_stage) and how
    // much jealousy fits her now (affinity::jealousy: her character's exclusivity, her day).
    companion::affinity::Stage companionStage(companion::Look look) const;
    companion::affinity::Jealousy companionJealousy(companion::Look look) const;
    // Who she talks with (companion_person.hpp): Settings → "Twoje imię lub ksywka" and "Twoja
    // płeć", else the gender she learnt from the chat. companionSyncPerson hands it to every request.
    companion::Person companionPerson() const;
    void companionSyncPerson() const;
    // The host's, while Settings → "Grywalizacja" is on; `reason` shows a toast (games, not messages).
    void companionAffinityGain(int64_t points, const wchar_t* reason = nullptr);
    void companionAffinityGainFor(companion::Look look, int64_t points, const wchar_t* reason = nullptr);
    void companionAffinityReset();                    // The host's back to level 1.
    // Her [granica] in a chat reply (alone, below affinity::boundary_level): a yellow card first,
    // then a red one with a small penalty that never takes a level; a toast and the badge's card.
    void companionBoundary();
    void companionRelationshipShift(const companion::Reply& reply);
    void companionRelationMenu();  // "…" → "Relacja i dystans": track, player distance cap and player gender.
    void companionRelationPick(int code);
    void saveCompanionAffinity();
    void companionLevelUp(companion::Look look, int from, int level); // Toast, badge pulse, her remark.
    void companionAffinitySuggested(const std::vector<std::wstring>& titles); // [[Titles]] of her reply.
    // A finished session: her suggestion (lately) or a first go at a never-played game pays.
    void companionAffinityPlayed(const std::string& key, uint64_t played_ms, const companion::Progress& before);
    companion::PromptExtras::Bond companionBond() const; // Her prompt's stage (level 0: gamification off).
    // Her costumes (companion_costumes.hpp): every character's from the embedded manifest, or a test's.
    const std::vector<companion::costumes::Costume>& companionCostumes() const;
    int companionCostume(companion::Look look) const; // The slot she wears (a locked choice: 0).
    std::wstring companionCostumeName(const companion::costumes::Costume& costume) const;
    bool companionCostumeUnlocked(const companion::costumes::Costume& costume) const;
    void companionCostumeMenu();   // "…" → "Zmień strój": the menu lists her costumes.
    void companionWear(int slot);
    // "…" → "Zresetuj sympatię": a dialog asks first (its red button resets, Anuluj keeps it).
    void companionResetConfirm(bool open);
    void companionResetPick(bool reset);
    std::vector<std::wstring> companionDiagnosticsLines() const; // "Pokaż diagnostykę": where the last answer's time went.
    // Her guests (src/app/companion_guest.cpp): another companion in the chat for a while.
    std::vector<companion::Look> companionGuestCandidates() const; // Every look but the host's and those asleep now.
    std::optional<companion::Guest> companionGuestPrompt() const;  // The guest the next request writes for.
    void companionInvite();     // "Zawołaj": one of the others comes in (she stays until sent off).
    void companionDismiss();    // "Pożegnaj": she says goodbye and goes.
    // After the player's message: a guest may drop in (once a day) or run off; returns the offline
    // line for that moment (empty: her usual answer).
    std::wstring companionGuestTyped();
    void companionGuestLeave(companion::GuestMoment moment); // Her goodbye asked for; she goes once it is said.
    void companionGuestGone(bool told); // She has left; `told`: the model hears it in a hidden turn.
    int companionGuestDay();    // yyyymmdd of the last visit on her own (companion_guest.txt).
    bool tickCompanionGuest(float dt);
    // A request on a worker. `kickoff` replaces the hidden opening turn of home and test requests;
    // `fallback` replaces her offline line (both for events and the roulette).
    void requestCompanion(CompanionMessage::Purpose purpose, std::wstring kickoff = {}, std::wstring fallback = {}, std::wstring shared_text = {});
    void companionChips(const std::vector<std::wstring>& titles, const std::vector<std::wstring>& prompts = {});
    // A title she wrote in [[ ]] → its library game: the digest she saw, else the game index.
    std::string companionGameKey(const std::wstring& title) const;
    using CompanionAccess = ::CompanionAccess; // companion_state.hpp
    CompanionAccess companionAccess() const;
    // Her memory (src/net/companion_memory.hpp): loaded on first use, saved on a worker.
    companion::Memory& companionMemory();
    std::shared_ptr<companion::semantic::Service> companionSemantic(bool start = true);
    void saveCompanionMemory();
    companion::cognition::State& companionCognition();
    void saveCompanionCognition();
    // Her mind (src/app/companion_mind.cpp, net/companion_mind.hpp): its state per companion, its
    // context and the moments that move it - the player's message (System 1, her face), her reply
    // (her appraisal), a conversation's start (gossip leaks) and end, a game session - her workspace
    // candidates for a prompt, her background web reading, her life for her diary and her Mind view.
    companion::mind::State& companionMindState();
    void saveCompanionMind();
    void companionSocialPrepare(companion::Look look);
    void companionSocialApply(const CompanionMessage& message, const companion::mind::Appraisal& appraisal);
    void companionSocialAxes(companion::Look look, companion::social::Delta delta, const std::wstring& reason, const std::string& turn);
    companion::mind::Context companionMindContext(companion::Look look) const;
    std::vector<companion::mind::Candidate> companionMindCandidates(companion::Look look, const std::wstring& query, bool chatting);
    void companionMindHeard(const std::wstring& text);
    void companionMindReplied(const CompanionMessage& message);
    void companionMindBegin();
    void companionMindEnd();
    void companionMindPlayed(const std::string& key, uint64_t played_ms);
    void companionDailyReading();
    // Her life in the background, while the launcher runs: a look every ten minutes (tick) - her
    // web reading when due, her diary filling in a long gap (companionLifeFill).
    void pollCompanionLife();
    void companionLifeFill();
    bool tickCompanionInitiative(float dt); // Spontaneous initiative (#21) when the chat pauses or after rest ends.
    // Her diary's plans or a gap filled in (lines: mind::parseEpisodes): into her life, and into
    // another companion's when she is in one.
    void companionMindEpisodes(std::string_view look_key, std::wstring_view lines, bool planned, uint64_t from);
    std::wstring companionOthersText(companion::Look look) const; // "Saki (Paryż), …": the other companions and their cities.
    std::wstring companionMindLife(companion::Look look, bool* invite);
    std::wstring companionPlanRules(companion::Look look) const;  // Her diary's plans: mind::planRules (empty: her day is planned).
    bool companionMindPeek(std::string_view id);                  // The Mind view's Odkryj: a private episode opened.
    using CompanionMindItem = ::CompanionMindItem; // companion_state.hpp
    std::vector<CompanionMindItem> companionMindItems(companion::Look look) const;
    // The real weather where she is (src/net/companion_weather.hpp): her trip's town or her home city
    // (`travelling` says which), refreshed in the background every 45 minutes or when she moves.
    std::wstring companionWeatherPlace(companion::Look look, bool* travelling) const;
    // Settings → Gdzie mieszkają into companion::setHomeCities (their clocks, homes and weather).
    void companionApplyHomes();
    void companionWeatherRefresh();
    // Her current report when it is fresh (three hours) and still where she is; nullptr otherwise.
    const companion::weather::Report* companionWeatherNow(companion::Look look) const;
    void companionForget();          // Settings → "Wyczyść pamięć".
    void requestCompanionSummary(bool reflection_trigger = false); // Finished chat or accumulated significant events.
    void companionRemember(const CompanionMessage& message); // Her reply, suggestions and notes.
    // Her mood as a conversation starts (src/net/companion_mood.hpp, memory on): loaded on first
    // use from companion_mood.txt, saved on a worker in order.
    companion::mood::State& companionMoodState();
    void saveCompanionMood();
    void companionMoodPlayed(const std::string& key, uint64_t played_ms); // A session ended: her suggestion? a late night?
    // Her reply arriving word by word (Gemini streaming): her last message grows as it comes.
    void companionStream(const std::wstring& heard);
    // Her photos (src/app/companion_photos.cpp): once per chat after the player's 2nd/3rd/5th
    // message, at most one a day; from her own subfolder of the chosen folder.
    void companionPhotoChat();          // A conversation begins: when she will send one.
    void companionFeed(bool open);
    void companionFeedReset();
    void pollCompanionFeed(bool force = false);
    void onCompanionFeed(std::unique_ptr<CompanionFeedMessage> message);
    void companionFeedImages();
    void companionFeedScroll(float amount);
    void companionFeedDiscuss(int index);
    void companionFeedAction(int hit);
    void companionFeedMove(int dx, int dy);
    void companionFeedComment();
    void companionFeedBack();
    bool tickCompanionFeed(float dt);
    std::vector<companion::feed::CommentAuthor> companionFeedAuthors(uint32_t seed);
    void companionPhotoTyped();         // The player sent a message.
    void onCompanionPhoto(std::unique_ptr<CompanionPhotoMessage> message);
    bool tickCompanionPhoto(float dt);  // A waiting photo appears once her line is out.
    std::vector<settings_ui::Row> companionPhotoRows() const;
    bool companionPhotoSetting(const settings_ui::Row& row); // Settings rows of hers; true when handled.
    void companionView(CompanionView& view) const;
    void companionMindFilter(companion_ui::MindFilter filter);
    void companionMindNextFilter();
    void companionBackup();
    void onCompanionBackup(std::unique_ptr<CompanionBackupMessage> message);
    std::optional<companion::chats::Conversation> companionChatSnapshot() const;
    std::vector<settings_ui::Row> companionSettingsRows() const; // Asystent (companion_settings.cpp).
    void browseCompanionImport(); // Folder picker for the open import-path dialog; fills its draft.
    std::vector<settings_ui::Row> companionVoiceRows() const;    // Its voice rows (ElevenLabs).
    std::vector<settings_ui::Row> companionModelRows() const;    // Provider, model, credentials, test.
    std::vector<settings_ui::Row> companionRemoteRows() const;   // Phone access: the switch and its addresses.
    bool companionSetting(const settings_ui::Row& row);          // Enter on one of those rows; true when handled.
    // Kopia i przenoszenie (transfer.cpp): its pages' rows, Enter on them, the background job.
    bool transferPage() const;
    std::vector<settings_ui::Row> transferSettingsRows() const;
    bool transferSetting(const settings_ui::Row& row);
    void transferMeasure();
    void transferProgress(uint32_t generation, uint64_t done, uint64_t total);
    void transferFinished(uint32_t generation, const profile_transfer::Result& result, bool staged);
    void transferExport(const std::filesystem::path& folder);
    void transferStage();
    void transferPickBackup();
    void transferReadPlaynite(const std::filesystem::path& source);
    void transferStagePlaynite();
    void announceImport();   // The first start after an import: a notification.
    bool restartForImport(); // Starts Launchme again (updates.cpp) and closes this one.
    // Her reactions to the launcher (src/app/companion_events.cpp): the game hooks of
    // game_sessions.cpp and library_view.cpp report what happened; pumpCompanionEvents lets her
    // say one remark at a time in the home bubble while the player is looking.
    void companionNotice(companion::Event event);
    void companionSessionStarted(const Game& game, bool launched_here);
    void companionSessionEnded(const Game& game, uint64_t played_ms);
    void companionLibraryChanged(std::vector<std::string> added_keys);
    std::vector<companion::RosterEntry> companionRoster() const;
    void requestCompanionPremieres();
    void onCompanionEvent(std::unique_ptr<CompanionEventMessage> message);
    void pumpCompanionEvents();
    static std::vector<std::wstring> glancePremieres(bool english, int today_yyyymmdd); // Once a day, from Glance's calendar.
    // Her voice (src/app/companion_voice.cpp): ElevenLabs reads her line in the interface's
    // language while her text appears; in a duet each companion speaks with her own voice.
    bool companionVoiceFor(bool chat) const; // Voice on for the chat, or for her home remarks too.
    void companionSpeakLines(const std::vector<companion::Line>& lines);
    void companionHush();
    void companionVoiceTest();
    void requestCompanionVoiceStatus();
    void onCompanionVoice(std::unique_ptr<CompanionVoiceMessage> message);
    bool tickCompanionVoice(float dt);       // Her mouth follows the audio; true while she speaks.
    bool companionVoiceHolding() const { return companion_.voice.pending && companion_.voice.waited < 4.0f; } // Text waits for audio.
    // Who speaks for a companion: Settings' voice and model, else her character.txt's, then a built-in voice.
    elevenlabs::Speaker companionVoiceSpeaker(companion::Look look) const;
    std::wstring companionVoiceName(companion::Look look) const; // The voice she speaks with now ("Zofia").
    std::wstring companionVoiceProblem() const; // What went wrong, in words (empty: nothing).
    // The game index (src/app/game_index.cpp): what the launcher knows about each library game -
    // dates, genres, tags, studios, scores, HowLongToBeat - for her tools, Szczegóły and the
    // library's year sort and genre filter. Its worker reads the caches and fills gaps slowly.
    void startGameIndex();
    void syncGameIndex();     // The library changed: a snapshot goes out once it settles.
    void tickGameIndex();
    void gameIndexTouch(std::vector<std::string> keys); // Their cached descriptions changed.
    void gameIndexMerge(const std::string& key, game_index::Source source, game_index::Patch patch);
    void onGameIndex(std::unique_ptr<GameIndexMessage> message);
    // Szczegóły: the fields the store page/local data left empty, from the index; true when filled.
    bool completeDetails(GameDetails& details, const Game& game) const;
    std::vector<game_index::LibraryGame> gameIndexGames() const;
    // The game roulette in her chat (src/app/companion_roulette.cpp); her verdict waits in
    // companion_.held until the reel stops.
    void companionRoulette();
    bool companionRouletteSpinning() const;
    bool tickCompanionRoulette(float dt);
    // Pobierania (src/app/downloads.cpp): the games with an install in progress and their rows.
    std::vector<Game> collectDownloads(std::vector<downloads_ui::Row>& rows) const;
    int downloadsMoving() const;
    void openDownloads();
    void refreshDownloads();
    void requestDownloadsArt();
    void tickDownloadBars(float dt, bool& needs_paint); // Pobierania: the bars ease to their share.
    void requestDownloadArt(const Game& game);
    void pollDownloadArt();
    void onDownloadArt(std::unique_ptr<DownloadArtMessage> message);
    download_art::Target downloadArtTarget(const Game& game) const;
    void downloadsMove(int amount);
    void downloadsAccept();
    void downloadsClick(float x, float y);
    bool downloadsHover(float x, float y) const;
    bool artworkOpen() const { return screen_ == ScreenMode::artwork; }
    void artworkMove(int horizontal, int vertical);
    void artworkAccept();
    void artworkPage(int amount);
    // Metro home: LB/RB, Page Up/Down move a whole page (and keep each page's focused tile).
    void homePage(int amount);
    void artworkWheel(float mouse_x, int amount);
    void deviceWheel(float mouse_x, int amount);
    void resize();
    void tick();
    void navigate(int amount, bool edge_menu = true);
    // Details: one step by screen position (top row, button column, info column) instead of action index.
    void detailsMove(int dx, int dy);
    void wheel(int amount, float mouse_x = -1); // Mouse wheel on card screens; optional client coordinate.
    void changeCategory(int amount);
    bool quickOpen() const { return quick_open_; }
    void openQuick();
    void closeQuick();
    void quickMove(int amount);
    void quickAccept();
    // `escape`: the Esc key; on the home screen, with nothing left to close, it opens Zasilanie.
    void back(bool escape = false);
    void onCharacter(wchar_t character);
    // `repeated`: a held Backspace; it erases, but never closes a field or leaves a screen.
    void eraseSearchCharacter(bool repeated = false);
    // Text input goes to a search field: the search screen, Store, the library's own filter or a
    // plugin page's search field.
    bool searching() const { return screen_ == ScreenMode::search || screen_ == ScreenMode::store || libraryTyping() || pluginPageTyping() || companionTyping(); }
    bool libraryTyping() const { return screen_ == ScreenMode::library && library_controls_.typing(); }
    bool pluginPageTyping() const { return screen_ == ScreenMode::plugin_page && !plugin_drawer_active_ && !friends_open_ && plugin_page_.typing(); }
    // Library screen: a typed character opens its search field (so A/D do not navigate there
    // and Space does not pick a game).
    bool libraryScreen() const { return screen_ == ScreenMode::library; }
    bool libraryTypeAhead() const;
    bool editingSecret() const;
    bool editingArtworkSearch() const { return artworkOpen() && artwork_state_.search_focus; }
    void clearArtworkQuery(); // "Wyczyść" / Delete in the artwork search field.
    void selectSecret();
    void pasteSecret();
    void eraseSecret();
    void retryStore();
    bool settingsOpen() const { return screen_ == ScreenMode::settings; }
    void openSettingsSearch(); // F3, Ctrl+F or Y in Settings (src/app/settings_search.cpp).
    bool gogInstallOpen() const { return gog_install_ui_.open; }
    void gogInstallKey(WPARAM key, bool repeated);
    void settingsMove(int amount);
    void settingsAdjust(int amount);
    void settingsActivate();
    void settingsReorder(int amount);
    // LB/RB, PgUp/PgDn: reorder a collection, or the focused sound source's volume (5% steps).
    void settingsShoulder(int amount);
    // Kinowy / Przegląd: the category tab strip over the library (LB/RB, PgUp/PgDn, click).
    bool libraryTabsShown() const;
    void switchLibraryTab(int amount);
    bool jumpLibraryLetter(int direction); // A-Z quick jump in alphabetical TV library; shows frosted letter overlay.
    // The library's tab of every game (empty id) or of a shelf, in `view` (its own order and filters stay).
    bool showLibraryCategory(const std::string& id, library_view::View view);
    // Siatka's "Kolekcje jako kafle" (src/app/library_collections.cpp).
    struct BandTile { std::string id; std::wstring name; size_t count = 0; std::array<const Game*, 4> games{}; };
    bool libraryBandShown() const;
    bool libraryBandFocused() const;
    std::vector<BandTile> libraryBandTiles() const;
    int libraryBandHit(float x, float y) const;
    void libraryBandFocus(int index);
    void libraryBandMove(int amount);
    void libraryBandOpen(int index);
    bool libraryBandReturn();
    void requestBandArt();
    void libraryBandContext(ViewContext& context);
    // Stores: every "menu" plugin shares one dock entry / desktop tool. Its page carries a tab strip (as the
    // library's) that switches between the plugins; with none it is a page saying so.
    void openStores();
    void openSearch();
    bool storeTabsShown() const;
    int storeTabIndex() const;
    void switchStoreTab(int amount);
    bool storeTabClick(float x, float y);
    // The two built-in tabs before the plugins' (src/app/store_hub.cpp): Launchery and Promocje.
    int storeHubTabs() const;
    int storeTabCount() const;
    int storeTabOf(const std::string& owner) const;
    void openStoreTab(int tab);
    bool storeHubPage() const;
    void openStoreHub(int tab, bool refreshed = false);
    void storeHubRefresh();
    void storeHubReload();
    void storeHubDetect();
    void storeHubLoadPromos(bool refresh);
    void storeHubAccept();
    // A launcher's card: the dialog a tile opens, with what can be done with it now (confirm: "Odinstalować?").
    void openLauncherCard(const std::string& id, bool confirm = false);
    void storeHubChoice(const std::string& choice);
    void storeHubUninstall(const launchers::Entry& entry, launchers::Removal removal);
    // The home screen's Launchery row (AppSettings::show_launchers): a tile per installed launcher.
    std::vector<Game> launcherTiles() const;
    void openLauncher(const std::string& id);
    void storeHubInstall(const launchers::Entry& entry, std::vector<launchers::Method> methods, std::filesystem::path prefix, bool new_prefix);
    void storeHubInstalled(const std::string& id, const launcher_install::Result& result);
    void pollStoreHub();
    void arrangeStoreHub();
    void requestStoreHubArt();
    plugin_ui::Page launchersPage() const;
    plugin_ui::Page promosPage();
    bool gridBackHit(float x, float y) const;
    void settingsWheel(float mouse_x, int amount);
    void mouseMove(float mouse_x, float mouse_y);
    void mouseLeave();
    void pointerUp(bool cancelled = false);
    void saveSettings();
    // Ctrl+H: the hidden and private games as one more category at the bottom (every layout).
    void togglePrivateCategory();
    bool categoryMenuOpen() const { return category_menu_open_; }
    void categoryMenuMove(int amount);
    void categoryMenuHorizontal(int amount, bool repeated); // Keyboard Left/Right (also A/D).
    void scrollCategoryMenu(int amount);
    void categoryMenuAccept();
    void closeCategoryMenu();
    bool overCategoryMenu(float mouse_x) const;
    void tabDown(bool repeated);
    void tabUp();
    void cancelTabHold();
    // Keyboard Home mirrors the pad Guide/PS button: short = menu, hold = power.
    void homeDown(bool repeated);
    void homeUp();
    bool powerMenuOpen() const { return power_menu_.has_value(); }
    bool promptHasBody() const {
        return prompt_kind_ == PromptKind::uninstall || prompt_kind_ == PromptKind::uninstall_prefix ||
               prompt_kind_ == PromptKind::remove || prompt_kind_ == PromptKind::forget_search ||
               prompt_kind_ == PromptKind::exclude || prompt_kind_ == PromptKind::delete_collection ||
               prompt_kind_ == PromptKind::blocking_games
#ifndef _WIN32
               || prompt_kind_ == PromptKind::steam_game_save
#endif
               ;
    }
    void powerMenuKey(WPARAM key, bool repeated);
    // Right drawer (src/app/friends.cpp): dashboard tiles, the Steam friends list inside it.
    bool friendsOpen() const { return friends_open_; }
    void closeFriends();
    // Back: from the friends list to the tiles, from the tiles closes the drawer.
    void friendsBack();
    void scrollFriends(int amount);
    void friendsMove(int amount); // Vertical: list rows or tile rows.
    void friendsAccept();         // A/Enter/Space: activate the tile or chat with the friend.
    void friendsChat();
    bool overFriends(float mouse_x) const;
    // Where the friends list and the conversation are: the drawer at the right edge, or the desktop
    // window's Znajomi page in the library's place (origin: the page's corner; list at 0, chat beside).
    struct FriendsFrame {
        bool docked = false;
        float origin_x = 0, origin_y = 0, height = 900, list_left = 0;
        friend_chat::Layout chat;
    };
    FriendsFrame friendsFrame() const;
    // The pointer in the friends layer's own units: the docked page's (origin at its corner) or the drawer's.
    std::pair<float, float> friendsPoint(float mouse_x, float mouse_y) const;
    bool friendsDocked() const; // The Znajomi page (desktop window, from the sidebar) rather than the drawer.
    bool friends_docked_ = false;
    void enterDown(bool repeated);
    void enterUp();
    void cancelEnterHold();
    bool acceptHoldsForMenu() const;
    // On-screen keyboard for the pad (src/app/keyboard.cpp).
    bool keyboardOpen() const { return keyboard_.open; }
    // Keys or the mouse: a text field reached from them does not open the keyboard by itself.
    void noteDesktopInput() { pad_input_ = false; }
    void autoKeyboard(); // A field entered from the pad shows the keyboard (tick()).
    size_t keyboardPreviewCaret() const; // Insertion point within keyboardPreview().
    bool textFieldActive() const;
    void openKeyboard();
    void closeKeyboard();
    void keyboardMove(int dx, int dy);
    void keyboardPress(const osk::Key& key);
    void keyboardBackspace();
    void keyboardDone();
    void keyboardCaret(int amount);
    std::wstring keyboardPreview() const;
    bool keyboardClick(float x, float y); // Logical coordinates; true when the keyboard took it.
    bool menuOpen() const { return menu_open_; }
    // Okna i podpowiedzi → Duże menu gry: the home screen's game menu is the large dialog.
    bool menuDialog() const { return settings_.menu_dialog && !desktop_mode_; } // Every TV screen's game menu (home, Szczegóły, libraries).
    void menuMove(int amount);
    void menuAccept();
    void openContextMenu();
    void contextClick(float mouse_x, float mouse_y);
    void dismissMenu();
    void launch();
    // Picking the focused card (Enter, A, Space, double click): a game's details when Appearance →
    // "Domyślna akcja gry" asks for them, otherwise launch() (launch/install, tiles, dialogs).
    void accept();
    void click(float mouse_x, float mouse_y, bool double_click);
    bool hoverButton(float mouse_x, float mouse_y) const;
    void toggleFullscreen();
    void focusRegained();
    // Windows is ending the session (WM_QUERYENDSESSION/WM_ENDSESSION): play time, places and
    // settings reach the disk now, because the process ends without running ~Launcher.
    void saveSessionState();
    // Resolution, monitor layout or DPI changed: full-screen Tryb TV covers its monitor again.
    void displayChanged();
    bool coversMonitor() const { return !desktop_mode_ && fullscreen_; }
    void placeOnTvMonitor();  // Start: the monitor Tryb TV covered last, when it is connected.
    void rememberTvMonitor();
    bool applyAutostart(bool enabled);
    // Back from sleep/hibernation: audio output and pads are found again.
    void resumedFromSleep();
    // GUID_CONSOLE_DISPLAY_STATE: the screen Windows switched off (or back on).
    void displayPower(bool on) { display_off_ = !on; if (on && hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    bool displayOff() const { return display_off_; }
    bool display_off_ = false;
    void paint(bool overlay = false);
    // Paints follow the frame clock. A WM_PAINT between two frames (a decoded image, a wheel
    // notch, an arrived cover) is folded into the next frame instead of presenting an extra,
    // unpaced one: those starved the frame loop and showed the same scroll position twice.
    // deferPaint(): true when the next frame will paint (the caller validates the window);
    // false inside updateFrame(), while moving/sizing, or when frames stopped (modal loops).
    bool deferPaint();
    // After tick(): paints now if anything asked for a paint since the last frame.
    void updateFrame();
    void sizeMove(bool active) { size_move_ = active; }
    static constexpr UINT_PTR guide_timer = 0x4C47;
    static constexpr UINT_PTR foreground_scan_timer = 0x4C48;
    static constexpr int guide_hotkey = 0x4C47;
    static constexpr int screenshot_hotkey = 0x4C49;
    // EVENT_SYSTEM_FOREGROUND from the WinEvent hook (main.cpp): another program's `window` came to
    // the front. A game may have started; returnFromGame also learns when that window arrived.
    void foregroundChanged(HWND window);
    void foregroundScanDue();
    void pollGuideInput();
    void toggleGameOverlay(bool widgets_first = false);
    void guideKeyboardHotkey();
    bool gameOverlayOpen() const { return overlay_target_.has_value(); }
    HWND frameWindow() const { return gameOverlayOpen() && game_overlay_ ? game_overlay_->handle() : hwnd_; }
    void togglePerformance();
    void noteUserInput();
    bool homeUntouched() const; // Before the first key, click or pad press, on the home's first row.
    // Start-up: the libraries come in one after another (Steam, GOG, Epic, the PC stores, ROMs) and
    // re-sort Ostatnio grane. The tiles wait (the loading state) until they are all in, at most
    // startup_hold_ms after the first cards or until the first input, then enter once.
    bool startupHold();
    static constexpr ULONGLONG startup_hold_ms = 2000;
    bool startup_hold_ = true;
    ULONGLONG startup_hold_until_ = 0;
    bool identifyOpen() const { return identify_state_.open; }
    void identifyKey(WPARAM key, bool repeated);
    void onRatings(std::unique_ptr<RatingsMessage> message);
    void onVideo(std::unique_ptr<VideoMessage> message);
    void onScreenScraperTest(std::unique_ptr<ScreenScraperTestMessage> message);
    void onVideoMove(std::unique_ptr<VideoMoveMessage> message);
    void onCacheCompacted(std::unique_ptr<CacheCompactedMessage> message);
    void identifySwitchSource(); // The provider: Wszyscy dostawcy → RAWG → ScreenScraper (emulated games).
    void identifyManual();       // "Dopasuj ręcznie": the title, provider and list.
    void pollIdentifyAccept();   // The automatic match, once the dialog has shown for 3 s.
    void identifySetSource(identify_ui::State::Source source);
    void identifyToggleMenu();   // The provider dropdown.
    void identifyPickProvider(int index);
    void identifyApplyText(metadata_sources::Offer offer); // By value: it closes the dialog, whose state may hold the offer.
    void testScreenScraper();  // Settings → ScreenScraper → "Sprawdź połączenie" (ssuserInfos.php).
    void clearScreenScraper(); // "Wyczyść dane ScreenScraper": identifications and pauses.
    void applyEmulationNames(); // emulation_names: ES-DE/ScreenScraper titles on emulated shortcuts.
    void onIdentify(std::unique_ptr<IdentifyMessage> message);
    // Saves an identification (ScreenScraper's `picked`, else RAWG's `rawg_id`) on a worker; identifyApplied takes it in.
    void startIdentification(const Game& game, uint32_t rawg_id, std::optional<screenscraper::GameInfo> picked);
    void identifyApplied(const Game& game, IdentifyMessage& message);
    void focusLibraryControls();
    void setFrameRate(int target, int refresh) { target_hz_ = target; refresh_hz_ = refresh; }
    // The frame clock's bound for this launcher's ticks (FrameClock::limit): fewer wake-ups while
    // the screen stands still or a game is in front.
    int frameLimit() const { return frame_limit_; }
    bool bootVideoActive() const { return !boot_video_pending_.empty() || boot_video_playing_; }
    bool bootVideoVisible() const { return bootVideoActive() || boot_video_alpha_ > 0.001f; }
    void dismissBootVideo();
#ifdef _WIN32
    void controllerDeviceChanged(HANDLE device) { controller_input_.deviceChanged(device); controller_rescan_->request(); }
#endif
    // WM_DEVICECHANGE: a device arrived or left (a Bluetooth headset, a pad Raw Input misses).
    void devicesChanged() { controller_rescan_->request(); headphones_rescan_->request(); }
    bool devicesOpen() const { return screen_ == ScreenMode::devices; }
    // Dźwięk systemowy: the focus rests on a volume slider (Left/Right change the volume).
    bool volumeSliderFocused() const {
        return devicesOpen() && device_state_.panel == devices::Panel::audio && device_state_.selected >= 0 &&
            device_state_.selected < static_cast<int>(device_state_.rows.size()) &&
            device_state_.rows[device_state_.selected].kind == device_ui::Kind::volume;
    }
#ifdef _WIN32
    void rawControllerInput(HRAWINPUT input) { controller_input_.rawInput(input); }
#endif
    // Experimental quick resume (src/app/quick_resume.cpp).
    // WM_CLOSE: true while confirming suspended games or playing the exit animation.
    bool requestClose();
    bool closing() const { return closing_; }
    bool exitPromptOpen() const { return exit_prompt_.has_value(); }
    void exitPromptKey(WPARAM key, bool repeated);
    // First-run walkthrough (src/app/tour.cpp): while open it takes every key, click and pad button.
    bool tourOpen() const { return tour_.open; }
    void tourKey(WPARAM key, bool repeated);
    // Modal layers (src/app/input.cpp), topmost first: the order Renderer::paint draws them in, the
    // exit prompt over the power menu over the walkthrough … the GOG/Epic installer lowest. The
    // topmost open one takes keys, pad buttons, the wheel and clicks before any screen, drawer or
    // menu. The on-screen keyboard is not a layer: it types into the field of the layer beneath.
    enum class Modal { none, exit_prompt, power_menu, tour, file_browser, library_dialog, custom_editor, bulk_covers, identify, gog_install, companion_picker, tarot,
                       whats_new, profile, metadata, aurelia, theme_studio, game_case };
    Modal topModal() const;
    // The topmost of the dialogs under the walkthrough (file picker … installer): Back and typed
    // characters reach it even under the exit prompt or the power menu.
    Modal topDialog() const;
    // A key while a layer is open goes to that layer's handler (true). False: no layer is open, or
    // Home is the Guide gesture there.
    bool modalKey(WPARAM key, bool repeated);
    // Keyboard Home acts as the pad's Guide button (homeDown) unless a field or a dialog uses it.
    bool homeKeyIsGuide() const;
    // Logoff, shutdown, launcher exit or the feature turned off: games must not stay suspended.
    void resumeFrozenGames();
    // Desktop mode (src/app/desktop.cpp, desktop_window.cpp; src/ui/desktop_view.hpp): the windowed
    // library for the mouse. The console layouts are Tryb TV. desktopActive(): its library is shown
    // (Settings, Glance, Szczegóły… stay the TV screens, inside the window).
    bool desktopMode() const { return desktop_mode_; }
    bool desktopActive() const { return desktop_mode_ && screen_ == ScreenMode::shelves; }
    void setDesktopMode(bool desktop);
    bool startMaximized() const { return desktop_mode_ && settings_.desktop_maximized; }
    void claimStartupForeground(); // Tryb TV started with Windows: takes the screen (game_sessions.cpp).
    // The taskbar's Jump List (src/app/jump_list.cpp): a picked entry's command ("launch:<hex key>",
    // "settings", "tv"), from this process's arguments or a second one (WM_COPYDATA).
    // "play:<hex key>" (Linux: Launchme's shortcut in Steam) launches it too, and the process that
    // sent it waits until the game's session ends: finishedPlays() lists those commands once.
    void jumpCommand(const std::wstring& command);
    std::vector<std::string> finishedPlays();
    // The window's own top bar (WM_NCCALCSIZE, WM_NCHITTEST in main.cpp): client pixels → HTCAPTION
    // over its empty parts, HTMAXBUTTON over maximize (Windows 11 snap layouts), else HTCLIENT.
    LRESULT desktopNonClientHit(int x, int y) const;
    void desktopMaximizeHover(bool hover);
    void desktopMaximizePress(bool down);
    void windowPlacementChanged();
    void windowActivated(bool active);
    void minimumWindowSize(MINMAXINFO& info) const;
    void dropFiles(HDROP drop);
    // Keys, the pointer and the wheel while the desktop library is shown; false: not handled.
    bool desktopKey(WPARAM key, bool repeated);
    void desktopPointerUp(float mouse_x, float mouse_y);
    bool desktopWheel(float mouse_x, float mouse_y, int delta, bool control);
    LPCWSTR desktopCursor(float mouse_x, float mouse_y) const; // nullptr: the usual cursor.
    // Urządzenia, kadrowanie and plugin pages inside a desktop sheet (desktop_settings.cpp): client
    // pixels → their canvas's pixels (unchanged elsewhere).
    bool desktopEmbedded() const;
    bool desktopStorePage() const;
    void desktopEmbedMap(float& mouse_x, float& mouse_y) const;
    // "Chowaj do zasobnika podczas gry" (src/app/tray.cpp): once a game started here is confirmed
    // running, the window leaves the taskbar and Alt+Tab and an icon in the notification area stands
    // in for it. The last game's end, the icon, a second instance or Guide bring it back.
    // "Zamknięcie okna chowa do zasobnika": the icon stays while the launcher runs, and closing the
    // window hides it there (only the icon, a second instance or Guide bring it back).
    static constexpr UINT tray_message = WM_APP + 60; // The icon's callback (worker messages use 1…42).
    void trayIconEvent(WPARAM wparam, LPARAM lparam);
    void taskbarCreated(); // Explorer restarted: the icon is added again.
    bool inTray() const { return in_tray_; }
    void showFromTray() { leaveTray(); } // Shown again (a second instance's request); focus is the caller's.
    // --minimized (started with the system) with "Zamknięcie okna chowa do zasobnika": the desktop window
    // starts hidden in the tray instead of minimized. False: shown as before (Tryb TV, no tray).
    bool startInTray();

private:
    // Worker queues (app/launcher_queues.hpp).
    using Job = launcher_queues::Job;
    using JobQueue = launcher_queues::JobQueue;
    using StoreRequest = launcher_queues::StoreRequest;
    using StoreQueue = launcher_queues::StoreQueue;
    using MusicQueue = launcher_queues::MusicQueue;
    using TrackedGame = launcher_queues::TrackedGame;
    using GameActivityQueue = launcher_queues::GameActivityQueue;
    using RunningScanQueue = launcher_queues::RunningScanQueue;
    using ArtworkBrowserJob = launcher_queues::ArtworkBrowserJob;
    using ArtworkBrowserQueue = launcher_queues::ArtworkBrowserQueue;
    using AchievementsJob = launcher_queues::AchievementsJob;
    using AchievementsQueue = launcher_queues::AchievementsQueue;
    using DashboardQueue = launcher_queues::DashboardQueue;
    using ScreensaverRequest = launcher_queues::ScreensaverRequest;
    using ScreensaverQueue = launcher_queues::ScreensaverQueue;
    using SteamSyncQueue = launcher_queues::SteamSyncQueue;
    using EsdeWatch = launcher_queues::EsdeWatch;
    // Towarzyszka (app/companion_state.hpp; her code: src/app/companion*.cpp).
    CompanionState companion_;
    // Phone access (companion_remote.cpp): the server, this computer's addresses and its public one.
    std::unique_ptr<remote::Server> remote_;
    std::vector<remote::Address> remote_addresses_;
    std::wstring remote_public_;
    bool remote_failed_ = false; // The port was taken.
    bool remote_loopback_ = false; // UI tests: 127.0.0.1 only, no public-address lookup.
    // Glance (src/app/glance.cpp) and its in-app browser.
    std::unique_ptr<BrowserWindow> browser_;
    std::function<void(const std::wstring&)> browse_; // Offline UI tests capture the action.
    glance_ui::State glance_;
    bool glance_hover_ = false, glance_busy_ = false, glance_pending_ = false;
    bool glance_pending_refresh_ = false;
    std::shared_ptr<std::atomic_int> glance_image_focus_ = std::make_shared<std::atomic_int>(0);
    Spring glance_hover_motion_;
    float glance_shortcut_progress_ = 1;
    std::vector<glance::OwnedGame> glance_roster_;
    uint32_t glance_generation_ = 0;
    ULONGLONG glance_requested_ = 0;
    std::shared_ptr<std::atomic_bool> glance_cancel_ = std::make_shared<std::atomic_bool>(false);
    // Injectable transport; the UI and parser tests never contact real providers.
    glance::Get glance_get_ = httpGet;
    game_case_ui::State game_case_; // The case in the hand.
    std::string case_extras_key_;   // The game whose back and manual were asked for last.
    uint32_t case_extras_generation_ = 0;
    std::unordered_map<std::string, std::filesystem::path> case_manuals_; // Game key -> its manual (a PDF).
    manual_ui::State manual_;       // Instrukcja.
    std::set<int> manual_pending_;  // Pages asked of the worker.
    // Tests: pages drawn at once, without the system's PDF engine.
    std::function<pdf_pages::Page(const std::filesystem::path&, int, uint32_t)> manual_render_;
    // Tarot (src/app/tarot.cpp): the reading on screen, its seed, the store search in flight.
    tarot_ui::State tarot_;
    uint32_t tarot_seed_ = 0, tarot_generation_ = 0;
    std::shared_ptr<std::atomic_bool> tarot_cancel_ = std::make_shared<std::atomic_bool>(false);
    std::vector<tarot::Pick> tarot_pending_; // Picks waiting for the shuffle to end.
    glance::Get tarot_get_ = httpGet;        // Steam's search; UI tests answer it themselves.
    void tarotAgain();
    void tarotMove(int dx, int dy);
    void tarotAccept();
    void tarotChoose(int card);
    void tarotBack();
    void tarotDivine();
    void tarotStoreFinished(uint32_t generation, std::vector<tarot::Pick> picks, bool failed);
    void tarotReveal();
    void tarotOpenResult(int index);
    std::vector<tarot::Pick> tarotLibraryPicks(const tarot::Wish& wish) const;
    void bindTarotArt();
    // A poster or cover that arrived (onCover): bound to the result showing that game.
    void tarotArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image);
    // Profil (src/app/profile.cpp): the page, its pictures (the player's, game covers, achievement
    // icons), the background read in flight, and the journal and achievement history it shows.
    profile_ui::State profile_;
    struct ProfileSlot {
        enum class Kind { avatar, cover, icon } kind = Kind::cover;
        std::string key;  // cover: the game.
        std::wstring url; // icon: the achievement's picture.
    };
    std::vector<ProfileSlot> profile_slots_; // Renderer::setProfileImage indices.
    std::vector<uint8_t> profile_avatar_;
    std::map<std::wstring, std::vector<uint8_t>> profile_icons_;
    uint32_t profile_generation_ = 0;
    aurelia_ui::State aurelia_ui_;
    // Tryb TV: its entrance and exit (0 hidden … 1 shown) and its last state, drawn while it fades away.
    float aurelia_motion_ = 0;
    aurelia_ui::State aurelia_closing_;
    aurelia::Transport aurelia_transport_;
    aurelia::InstallationInfo aurelia_installation_;
    std::function<aurelia::Reply(const aurelia::Release&, const aurelia::Cancel&, const std::function<void(uint64_t, uint64_t)>&)> aurelia_installer_;
    SteamHttp aurelia_get_;
    std::shared_ptr<std::atomic_uint32_t> aurelia_epoch_ = std::make_shared<std::atomic_uint32_t>(0);
    // The drawer's conversation: its listener's cancel flag, its generation (a late reply of a
    // closed or other conversation is dropped) and the drafts of this account's session.
    friend_chat::State friend_chat_;
    std::shared_ptr<std::atomic_bool> friend_chat_cancel_ = std::make_shared<std::atomic_bool>(false);
    uint32_t friend_chat_generation_ = 0;
    std::map<uint64_t, std::wstring> friend_chat_drafts_;
    bool aurelia_active_ = false, aurelia_authenticated_ = false, aurelia_helper_busy_ = false, aurelia_download_poll_ = false;
    // Aurelia's list is the Steam library only without a local Steam client (initializeAurelia);
    // otherwise its worker only follows the session, woken by its own signal.
    bool aurelia_library_source_ = false;
    bool aurelia_steam_client_ = false; // A Steam client with a signed-in account here (at start).
    std::shared_ptr<WakeSignal> aurelia_rescan_ = std::make_shared<WakeSignal>();
    void aureliaRescan() { steam_rescan_->wake(); aurelia_rescan_->wake(); }
    uint64_t aurelia_account_ = 0, aurelia_poll_at_ = 0, aurelia_cloud_at_ = 0;
    uint32_t aurelia_page_generation_ = 0;
    std::wstring aurelia_account_name_, aurelia_version_, aurelia_setup_status_;
    bool aurelia_version_told_ = false; // aureliaVersionNotice: once a run.
    void aureliaVersionNotice();
    std::map<uint32_t, aurelia::Cloud> aurelia_cloud_;
    std::map<uint32_t, aurelia::Download> aurelia_downloads_;
    std::set<uint32_t> aurelia_operations_;
    std::set<uint32_t> aurelia_playing_;
    std::map<uint32_t, uint64_t> aurelia_stopping_; // Zamknij grę through Aurelia: the deadline (0 while asked).
    uint64_t aurelia_catch_up_at_ = 0;
    bool aurelia_catch_up_busy_ = false;
    std::unordered_set<std::string> aurelia_caught_up_; // Pending uploads tried in this run.
    json::Value aurelia_page_data_;
    aurelia_ui::Action aurelia_library_action_ = aurelia_ui::Action::install;
    const wchar_t* aureliaLibraryTitle() const;
    void aureliaReportDuplicates();
    void initializeAurelia();
    void startAureliaLibraryWorker();
    void toggleAurelia();
    void installAurelia();
    void aureliaRows();
    void aureliaPage(aurelia_ui::Page page);
    void aureliaActivate(aurelia_ui::Row row, bool confirmed = false);
    void aureliaSubmit();
    // The in-app sign-in page (Steam's QR code and the account's name and password together, Steam
    // Guard by stdin): one `login` runs at a time; its stdin and cancel flag, and its generation (a
    // later one drops the earlier's replies).
    void aureliaOpenSignIn();
    void aureliaLoginProcess(aurelia::Request request);
    void aureliaStopLoginProcess();
    void aureliaCancelLogin();
    bool aurelia_session_known_ = false; // Aurelia answered whether the session is signed in.
    std::shared_ptr<aurelia::Input> aurelia_login_input_;
    std::shared_ptr<std::atomic_bool> aurelia_login_cancel_;
    uint32_t aurelia_login_generation_ = 0;
    // Steam Family Sharing: the games the account borrows (Aurelia's list), added to the Steam library.
    std::vector<Game> aurelia_family_;
    void mergeAureliaFamily(LibraryMessage& library) const;
    void aureliaRequest(aurelia::Request request, std::function<void(Launcher&, aurelia::Reply)> done,
                       std::function<void(Launcher&, json::Value)> progress = {}, std::shared_ptr<std::atomic_bool> cancel = {});
    void aureliaOperation(aurelia::Request request, const Game& game);
    void aureliaLaunch(const Game& game);
    void aureliaStop(const Game& game);
    void aureliaUninstall(const Game& game);
    void aureliaAnswer(bool yes);
    void aureliaBrowseLibrary();
    bool aureliaManaged(const Game& game) const;      // Installed, launched and removed through Aurelia.
    bool aureliaCloudEnabled() const;
    bool aureliaCloudFor(const Game& game) const;     // Its cloud state is checked and shown.
    int aureliaVisibleRows() const;
    void aureliaPoll(uint64_t now);
    void aureliaApplyDownloads(const json::Value& data);
    void aureliaSyncInstallations(const std::set<uint32_t>& released = {});
    void aureliaCheckCloud(const Game& game, bool force = false);
    std::wstring aureliaCloudText(const Game& game) const;
    // A game switched to Aurelia by hand (its launch options, its Aurelia page): its cloud saves synced
    // at once (aurelia.cpp); a conflict or failure opens its cloud page.
    void aureliaManagedNow(const Game& game);
    void aureliaCloudFailed(const Game& game, const std::wstring& title, const std::wstring& reason);
    // Its saves synced now (both ways, or up alone), told in notifications; a failure as above.
    void aureliaCloudSync(const Game& game, bool upload);
    // Standalone sessions Launchme did not see end (AppSettings::aurelia_cloud_pending): their saves go up
    // once Aurelia no longer runs the game, asked every minute, once per game in a run.
    void aureliaCloudCatchUp(uint64_t now);
    void aureliaCloudSettled(uint32_t app); // Its saves are in the cloud: nothing pending.
    // Opcje uruchamiania → Zapisuj log Aurelii: a new log in the game's aurelia/ log folder for one of its
    // commands, its first line saying what for; empty when the switch is off.
    std::filesystem::path aureliaLog(const Game& game, std::wstring_view what);
    std::shared_ptr<std::atomic_bool> profile_cancel_ = std::make_shared<std::atomic_bool>(false);
    // Czy to u mnie zadziała (src/app/hardware_check.cpp): the desktop pane's check of a PC game's
    // requirements against this PC. Read on a worker once per game; UI tests answer it themselves.
    struct HardwareData { sysreq::Requirements needs; HardwareProfile machine; };
    struct HardwareAsk { std::string key; uint32_t app_id = 0; std::string gog_id; };
    using HardwareReader = std::function<HardwareData(const HardwareAsk&)>;
    struct HardwareEntry { sysreq::Requirements needs; sysreq::Verdict verdict; std::optional<bool> assessed_installed; };
    HardwareReader hardware_reader_;
    std::map<std::string, HardwareEntry> hardware_;
    std::set<std::string> hardware_asked_;
    sysreq::Machine hardware_machine_;
    bool desktop_hardware_open_ = false;
    void hardwareView(const Game& game, desktop_ui::Hardware& view);
    void hardwareArrived(const std::string& key, HardwareData data);
    ProfileReader profile_reader_; // UI tests answer it; empty: readProfile on a worker (the running launcher only).
    play_journal::Journal journal_;
    bool journal_loaded_ = false, journal_dirty_ = false;
    bool journal_readable_ = true; // false: play-journal.tsv was there but unreadable at load (profile.cpp).
    uint64_t next_journal_save_ = 0;
    achievement_history::History history_;
    bool history_loaded_ = false;
    void loadProfileData();
    void journalPlayed(const std::string& key, const std::wstring& name, uint64_t ms);
    void journalLaunched(const std::string& key, const std::wstring& name);
    void saveJournal();
    void recordAchievements(const std::string& key, const std::wstring& name, const SteamAchievements& list);
    void rebuildProfile();
    void bindProfileArt();
    void profileArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image);
    void startProfileScan(bool steam);
    void profileScanned(uint32_t generation, bool steam, ProfileScanResult result);
    void profileMove(int dx, int dy);
    void profileAccept();
    std::wstring profileName();
    std::wstring profile_name_;
    uint64_t profile_name_account_ = 0;
    DrawerDashboard profile_tile_; // The drawer's tile, refreshed every few seconds (profileTile).
    uint64_t profile_tile_at_ = 0;
    void profileTile(DrawerDashboard& tile);
    // Her premiere remarks from Glance's calendar (companion_events.cpp); UI tests read no calendar.
#ifdef LAUNCHME_UI_TEST
    std::function<std::vector<std::wstring>(bool, int)> companion_premieres_ = [](bool, int) { return std::vector<std::wstring>{}; };
#else
    std::function<std::vector<std::wstring>(bool, int)> companion_premieres_ = &Launcher::glancePremieres;
#endif
    bool controller_left_trigger_ = false; // L2/LT held: its press opens and closes her chat.
    // The game index (src/app/game_index.cpp).
    std::shared_ptr<game_index::Service> game_index_;
    bool game_index_dirty_ = false, game_index_filling_ = false;
    std::chrono::steady_clock::time_point game_index_changed_{};
    ULONGLONG game_index_started_ = 0, game_index_later_at_ = 0;
    std::vector<std::string> game_index_later_; // Touched once game_index_later_at_ passes.
    uint64_t game_index_revision_ = 0;
    // Game lengths for the index (game_index.cpp): the HowLongToBeat plugin asked about one owned
    // game at a time, quietly, while nothing else needs it; installed and recently played first.
    void fillGameLengths();
    ULONGLONG length_fill_at_ = 0;
    int length_fill_misses_ = 0;                  // Lookups in a row that found no time: a long pause after a few.
    static constexpr int length_fill_pause_after = 6;
    std::unordered_set<std::string> length_fill_tried_; // This start's attempts.
    std::shared_ptr<std::atomic_bool> game_index_posted_ = std::make_shared<std::atomic_bool>(false);
    // Tests adjust the worker (transports, no background requests).
#ifdef LAUNCHME_UI_TEST
    std::function<void(game_index::ServiceConfig&)> game_index_configure_ = [](game_index::ServiceConfig& config) {
        config.background = false; config.steam_root.clear(); config.steam_stats = {}; config.rawg_key.clear(); // Never this machine's Steam or the network.
    };
#else
    std::function<void(game_index::ServiceConfig&)> game_index_configure_;
#endif
    // Pobierania (src/app/downloads.cpp).
    downloads_ui::State downloads_state_;
    std::vector<Game> downloads_games_;
    std::chrono::steady_clock::time_point downloads_refreshed_{};
    struct PluginComparison {
        plugins::TimeComparison value;
        std::wstring name;
        std::string locale;
        uint32_t generation = 0;
        uint64_t checked_at = 0;
        bool pending = false;
    };
    struct PluginPlaytime {
        std::optional<uint64_t> seconds, session_started;
        uint64_t session_ms = 0, checked_at = 0;
        bool pending = false;
    };
    std::map<std::string, PluginComparison> plugin_comparisons_;
    std::map<std::string, PluginPlaytime> plugin_playtimes_;
    uint32_t plugin_details_generation_ = 0, plugin_widget_generation_ = 0;
    uint64_t next_plugin_widget_refresh_ = 0;
    std::string plugin_widget_scope_;
    Game plugin_page_game_;
    std::optional<Game> pluginActiveGame() const;
    std::string pluginWidgetScope() const;
    std::optional<plugins::Action> pluginDetailProvider() const;
    int pluginDetailAction() const;
    void openPluginDetail();
    void pollPluginGameViews();
    void requestGameComparisons(const Game& game, bool force = false);
    static std::string pluginComparisonKey(const std::string& plugin, const Game& game);
    const PluginComparison* pluginComparison(const std::string& plugin, const Game& game) const;
    void ensurePluginPlaytime(const Game& game);
    std::optional<uint64_t> pluginPlaytimeSeconds(const Game& game) const;
    json::Value pluginGameParams(const Game& game) const;
    bool receivePluginGameView(const plugins::Result& message);
    std::wstring pluginWidgetText(size_t index) const;
    // Achievements of games outside Steam from a plugin (src/app/plugin_achievements.cpp): the
    // last answer per game key, the list the achievements screen shows and the counts the card,
    // the game index and the previews use. Store requests go through store_gateway_.
    struct PluginAchievements {
        std::string plugin, locale;
        std::wstring name;               // The game's title when asked (a rename asks again).
        SteamAchievements list;          // Empty: none for this game, or not known yet.
        std::wstring source, message;
        uint32_t generation = 0;
        uint64_t checked_at = 0;
        bool pending = false, answered = false;
    };
    std::map<std::string, PluginAchievements> plugin_achievements_;
    // Local achievements of DRM-free games (src/app/local_achievements.cpp):
    // the last list read from its saves per game key. They win over an achievements plugin.
    struct LocalAchievements {
        SteamAchievements list;
        uint32_t app_id = 0;    // The game's Steam AppID; 0 unknown.
        uint64_t checked_at = 0;
        bool pending = false, answered = false, found = false; // found: the folder has local achievements.
    };
    std::map<std::string, LocalAchievements> local_achievements_;
    std::filesystem::path localAchievementsFolder(const Game& game) const; // Empty: not a local game.
    const LocalAchievements* localAchievements(const Game& game) const; // Answered, with local achievements found.
    void requestLocalAchievements(const Game& game, bool force = false);
    void receiveLocalAchievements(std::unique_ptr<AchievementsMessage> message);
    // Unlocks while such a game runs (src/app/achievement_toasts.cpp): its saves are looked at every
    // few seconds; each new one slides in as a card at the bottom right of the game's screen.
public:
    struct AchievementToast {
        std::wstring name, description;
        std::shared_ptr<const std::vector<uint8_t>> icon;
        bool rare = false;
    };
    struct AchievementWatchAnswer {
        std::string key;
        uint32_t generation = 0;
        std::filesystem::path state;    // The unlocks file the worker read (empty: none yet).
        uint32_t app_id = 0;
        bool searched = false;          // The game folder was walked again.
        bool changed = false;           // The file was read: `unlocked` holds every earned id.
        std::filesystem::file_time_type written{};
        std::set<std::string> unlocked;
        std::vector<AchievementToast> toasts; // The ones earned since the last answer.
    };
    void achievementWatchAnswered(AchievementWatchAnswer answer);
    void testAchievementToast(const std::wstring& command); // "achievement-test[:name]" (--jump=…).
private:
    struct AchievementWatch {
        std::filesystem::path folder, state;
        uint32_t app_id = 0;
        std::filesystem::file_time_type written{};
        std::set<std::string> unlocked;
        bool baseline = false, pending = false;
        uint32_t generation = 0;
        uint64_t next_at = 0, searched_at = 0;
    };
    std::map<std::string, AchievementWatch> achievement_watch_;
    uint32_t achievement_watch_generation_ = 0;
    std::deque<AchievementToast> achievement_toasts_;
    std::unique_ptr<OverlayWindow> toast_window_;
    AchievementToast toast_current_;
    uint64_t toast_id_ = 0, toast_shown_at_ = 0;
    float toast_scale_ = 1;
    bool toast_visible_ = false;
    // The screen under the card, blurred (frosted glass); taken again while shown when the card's
    // window is kept out of screen captures, else once before it comes.
    std::shared_ptr<const std::vector<uint8_t>> toast_backdrop_;
    uint32_t toast_backdrop_width_ = 0, toast_backdrop_height_ = 0;
    RECT toast_rect_{}, toast_backdrop_rect_{};
    uint64_t toast_captured_at_ = 0;
    bool toast_live_backdrop_ = false;
    void captureToastBackdrop();
    void watchLocalAchievements();
    void queueAchievementToast(AchievementToast toast);
    void showNextAchievementToast();
    LRESULT toastMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    uint32_t plugin_achievements_generation_ = 0;
    std::shared_ptr<launcher_queues::StoreGateway> store_gateway_ = std::make_shared<launcher_queues::StoreGateway>();
    std::optional<plugins::Action> pluginAchievementsProvider(const Game& game) const;
    const PluginAchievements* pluginAchievements(const Game& game) const;
    // Launchme's own updates (src/app/updates.cpp, src/platform/updater.hpp): a look at GitHub's
    // latest release now and then, a notification pointing to Ustawienia → System → Aktualizacje
    // (and the desktop top bar's icon), then one click downloads, checks, swaps the files in and
    // restarts; the new version shows its changes once (Modal::whats_new).
    using UpdateState = launcher_state::UpdateState; // update_state.hpp
    UpdateState update_;
    launcher_state::TransferState transfer_; // Kopia i przenoszenie (transfer.cpp).
    std::wstring app_version_;                      // diagnostics::version(); tests set their own.
    std::filesystem::path update_app_dir_;          // Where launchme.exe lives; tests use a folder of theirs.
    std::function<HttpResponse(const std::wstring&)> update_get_;  // Tests: GitHub's answers.
    std::function<bool(const updater::Release&, const std::filesystem::path&, const std::function<void(uint64_t)>&)> update_download_; // Tests: the package.
    std::function<bool(const std::filesystem::path& exe)> update_restart_; // Starts the new launchme.exe; tests record it.
    update_ui::WhatsNew whats_new_;
    void initializeUpdates();       // At start: the previous update's files away, its changes shown once.
    void tickUpdates();             // The periodic look (never while a game runs).
    void checkForUpdate(bool manual);
    void updateFound(uint32_t generation, std::optional<updater::Release> release, bool failed);
    void updateAction();            // The row's or the icon's one click.
    void startUpdate();
    void updateProgress(uint32_t generation, uint64_t done);
    void updateStaged(uint32_t generation, std::wstring error, std::vector<std::filesystem::path> files);
    void installUpdate();
    bool updateAvailable() const;   // A newer version than this one is known.
    float updateFraction() const;   // The download's share, -1 when none runs.
    // System → Aktualizacje's row: its title, help and button.
    std::tuple<std::wstring, std::wstring, std::wstring> updateRow() const;
    void openWhatsNew(std::wstring version, std::wstring text);
    void closeWhatsNew();
    void whatsNewKey(WPARAM key);
    void whatsNewClick(float x, float y);
    // background: the desktop pane's selected game; a newer selection drops it from the queue.
    void requestPluginAchievements(const Game& game, bool force = false, bool background = false);
    std::string plugin_achievements_focus_; // The pane's game last asked about (once per selection).
    void requestFocusedAchievements(const Game& game);
    bool receivePluginAchievements(const plugins::Result& message);
    // A list (or its failure) arrived in plugin_achievements_[key]: the open card and screen take it.
    void achievementsArrived(const std::string& key);
    // Achievements from outside Steam and the game's saves: Xbox Live's or a plugin's.
    bool externalAchievements(const Game& game) const { return xboxAchievements(game) || pluginAchievementsProvider(game).has_value(); }
    void showAchievementList(const SteamAchievements& list, bool final); // Fills achievements_ (the open screen).
    library_manager_ui::State library_dialog_;
    void openCollectionManager(std::optional<Game> game = {});
    void rebuildCollectionDialog();
    void collectionDialogAccept();
    void collectionDialogBack();
    void collectionDialogEdit(wchar_t ch);
    void collectionDialogClick(float x, float y);
    // Kolekcje dynamiczne and Zaawansowany filtr (src/app/smart_collections.cpp, library/smart_filter.hpp).
    using RuleTarget = library_manager_ui::RuleTarget;
    SmartMembers smart_members_;          // What each dynamic collection's rules match (refreshSmartMembers).
    smart_filter::Rules library_rules_;   // Tryb TV's library: Zaawansowany filtr for this session.
    smart_filter::Rules desktop_rules_;   // The desktop window's games: likewise.
    smart_filter::Facts smartFacts(const Game& game, const game_index::Record* record) const;
    std::unordered_set<std::string> smartMatches(const smart_filter::Rules& rules, const std::vector<Game>& games) const;
    void refreshSmartMembers();
    void applySmartRules(std::vector<Game>& games, const smart_filter::Rules& rules) const;
    void openRuleEditor(RuleTarget target, std::string collection = {});
    smart_filter::Rules editedRules() const;               // The rules page's rules as they stand.
    void storeRules(const smart_filter::Rules& rules);     // Into its target; the games beneath follow at once.
    void rebuildRulePages();                               // rebuildCollectionDialog's part for the rule pages.
    void ruleDialogAccept(const library_manager_ui::Row& row);
    bool ruleDialogBack();                                 // False: not a rule page.
    // Ulubione switched off (hidden like any collection, Biblioteka → Kolekcje): no stars, no Ulubione shelf
    // or desktop section, nothing to add to it; what it holds stays for when it is on again.
    bool favoritesShown() const;
    // Emulator per gra (src/app/game_emulator.cpp): a ROM game's own emulator over its system's, chosen in
    // Opcje uruchamiania only (launch_choices.cpp).
    struct EmulatorChoice { std::wstring label; std::string id; std::filesystem::path program; bool pick = false; };
    std::vector<EmulatorChoice> gameEmulatorChoices(const Game& game) const; // Empty: no emulated game.
    int gameEmulatorIndex(const Game& game, const std::vector<EmulatorChoice>& choices) const;
    bool gameEmulatorEditable(const Game& game) const;
    GameAction gameEmulatorAction(const Game& game) const;  // Its own emulator's command; empty: the system's.
    void applyGameEmulators(std::vector<Game>& games) const;
    void setGameEmulator(const Game& game, std::optional<LibraryState::GameEmulator> choice);
    void pickGameEmulator(const Game& game, const std::filesystem::path& initial, std::function<void(const std::filesystem::path&)> done);
    bool isFavorite(const Game& game) const;
    void toggleFavorite(const Game& game);
    int favoriteDetailAction() const;
    int collectionsDetailAction() const;
    void collectionChanged();
    // An own collection (local:…) goes: its games' membership, its name, its place and visibility.
    void deleteCollection(const SteamCollection& collection);
    void askDeleteCollection(const std::string& key); // The question first (Usuń kolekcję / Ukryj / Anuluj).
    // Szczegóły → "…" → "Ukryj" / "Pokaż": local visibility; Steam choices are account-scoped.
    // Copies: the game, or every copy of its version group; empty when any of them cannot be
    // hidden here (a Steam shortcut, a catalog entry, hidden or private in its store).
    std::string hiddenKey(const Game& game) const;
    bool locallyHidden(const Game& game) const;
    bool hiddenInSteam(const Game& game) const;
    void startSteamSync();
    void requestSteamSync(bool force = false);
    std::wstring steamSyncStatus() const;
    std::shared_ptr<SteamSyncQueue> steam_sync_queue_ = std::make_shared<SteamSyncQueue>();
    std::optional<steam_sync::Snapshot> steam_sync_snapshot_;
    std::string steam_sync_error_;
    bool steam_sync_cloud_pending_ = false;
    std::vector<Game> hideableCopies(const Game& game) const;
    bool hiddenByFlag(const Game& game) const;
    bool hiddenInLauncher(const Game& game) const;
    void toggleHidden(const Game& game);
    // Wyklucz grę (any store, a scanned DRM-free or ROM copy; not a game added by hand, which is removed
    // instead): gone from every view until restored in Biblioteka → Co pokazywać → Wykluczone.
    bool canExclude(const Game& game) const;
    bool excludedGame(const Game& game) const;
    void askExcludeGame(const Game& game); // The question first (PromptKind::exclude).
    void excludeGame(const Game& game);
    void restoreExcludedGame(const std::string& key);
    void openExcludedGames(GameSource source);
    uint32_t localPlaytime(const Game& game) const; // Launchme's own count (minutes), never Steam's.
    // Czas gry shown for a game: Steam's value (`steam`), the store's or Launchme's count, the player's own.
    std::optional<uint32_t> gamePlaytime(const Game& game, std::optional<uint32_t> steam = std::nullopt) const;
    // Ostatnio zainstalowane / Najdłużej grane: each game's install time or play time by gameKey for
    // library_view::arrange (library_view.cpp); empty for the other orders.
    std::unordered_map<std::string, uint64_t> orderValues(const std::vector<Game>& games, library_view::Order order) const;
    uint64_t installTime(const Game& game) const;
    mutable std::unordered_map<std::wstring, uint64_t> install_times_; // By path: a folder's creation, read once.
    std::optional<uint32_t> automaticPlaytime(const Game& game, std::optional<uint32_t> steam = std::nullopt) const; // Without the player's own.
    bool playtime_dirty_ = false;
    uint64_t next_playtime_save_ = 0;
    versions::Index versions_;
    std::vector<Game> grouped_library_;
    bool detail_version_selected_ = false;
    int versionsDetailAction() const;
    void openVersions(const Game& game, bool launch);
    // versions_ from public_library_ (Ustawienia → Biblioteka → Łącz wersje tej samej gry; off: no groups).
    void indexVersions();
    void chooseVersion();
    // via_steam: the Steam client even where Aurelia would launch it (its standalone path refused).
    void launchGame(const Game& game, bool via_steam = false);
    void beginClose();
    void tickClose(std::chrono::steady_clock::time_point now);
    void configureGameOverlay();
    bool guideHotkeyWanted() const;
    void updateGuideHotkey();
    void pollGameOverlay();
    bool openGameOverlay(const GameWindow& target, bool widgets_first = false);
    void openOverlayDrawer();
    void closeGameOverlay(bool return_to_game);
    void dismissGameOverlay();
    void tickGameOverlay(uint64_t now);
    void overlayDashboard();
    // Controllers, Sound and Settings opened from Guide over a game: leaving them (back on the home screen) returns to
    // that game instead of staying in the launcher.
    std::optional<GameWindow> overlay_return_;
    void pollOverlayReturn();
    void overlayKey(WPARAM key, bool repeated = false);
    // `chord`: exactly the modifiers of the configured keyboard shortcut are held (Settings, AppSettings::overlay_key).
    void overlayKeyboard(WPARAM key, bool repeated, bool chord);
    bool overlayChordModifiers() const;
    // The pad pair that opens the overlay instead of Guide (AppSettings::overlay_pad); 0 for Guide itself.
    WORD overlayPadPair() const;
    void overlayClick(float x, float y);
    void overlayAccept();
    bool overlayForeground(HWND window) const {
        return gameOverlayOpen() && (window == overlay_target_->window || (game_overlay_ && window == game_overlay_->handle()));
    }
    LRESULT overlayMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    // Widgets kept on the game's screen (AppSettings::hud_pins): a click-through window over the game's monitor.
    void updateHud();
    // Ustawienia -> FPS i limiter: the limit for the game in front, and what the limiter says about it.
    void updateLimiter();
    int gameFpsLimit(const std::string& game_key) const;
    std::vector<std::wstring> hudBadges() const;
    std::wstring limiterStatus() const;
    std::wstring libraryGameName(const std::string& game_key) const;
    void toggleHudPin(const std::string& id);
    LRESULT hudMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    std::unique_ptr<OverlayWindow> hud_window_;
    bool hud_visible_ = false, hud_polling_ = false;
    mutable frame_limiter::Controller limiter_;
    frame_limiter::State limiter_seen_ = frame_limiter::State::off;
    uint64_t next_hud_at_ = 0;
    std::wstring hud_signature_;
    int dashboardTileCount() const;
    Viewport drawerViewport() const { return gameOverlayOpen() && game_overlay_ ? game_overlay_->renderer().viewport() : renderer_.viewport(); }
    void invalidateGameOverlay() { if (gameOverlayOpen() && game_overlay_) game_overlay_->invalidate(); }
    std::unique_ptr<OverlayWindow> game_overlay_;
    GameOverlayBackend overlay_backend_;
    GameOverlayMonitor overlay_monitor_;
    GameOverlayMonitor::Snapshot overlay_snapshot_;
    std::optional<GameWindow> overlay_target_;
    int overlay_selected_ = 0;
    // Guide's Przełącz grę (src/app/game_switcher.cpp): the chosen row while its list is open, and the games in it.
    std::optional<int> game_switcher_;
    bool switcher_release_ = false; // A went down on a row: the pick waits for its release (input.cpp).
    std::vector<Game> switcher_games_;
    std::vector<Game> switcherGames() const;
    void openGameSwitcher();
    void closeGameSwitcher();
    void gameSwitcherKey(WPARAM key);
    void gameSwitcherAccept();
    void gameSwitcherContext(ViewContext& context); // The art cache marks what it hands out as used.
    bool overlay_opening_ = false;
    bool overlay_closing_ = false;
    GuideMotion overlay_motion_;
    uint64_t overlay_tick_at_ = 0;
    float overlay_ring_time_ = 0; // Guide over a game: the clock of the quick bar's travelling ring light.
    bool guide_timer_active_ = false, guide_hotkey_active_ = false;
    uint64_t next_overlay_poll_ = 0;
    uint64_t next_guide_hotkey_retry_ = 0;
    ScreenshotsState screenshots_;
    std::vector<screenshots::GameInfo> screenshotGameCatalog() const;
    void syncScreenshotThumbnails(bool reset);
    void syncScreenshotGroupCovers();
    void requestScreenshotFull();
    // Empties settings_secret_input_ (a saved key or sign-in code) after wiping its characters.
    void clearSecretInput();
    void startRatings();
    std::wstring ratingLabel() const;
    std::wstring ratingUrl() const;
    int ratingDetailAction() const;
    void openRatingSource();
    // Linux (src/app/compat_ratings.cpp): ProtonDB's tier and the Steam Deck rating of a Steam game or
    // a Windows game umu-database knows, once fetched (asked for on a worker the first time; cached
    // for three days); empty until then and on Windows. openProtonDb opens the game's ProtonDB page.
    std::wstring protonDbLabel(const Game& game);
    void openProtonDb(const Game& game);
    int identifyDetailAction() const;
    void openIdentify();
    void openIdentifyFor(const Game& game); // Also from Settings (DRM-free game options).
    // A game Zidentyfikuj grę can name and nothing has yet: no RAWG match the user confirmed, no
    // ScreenScraper / ES-DE details. The game's menu offers it then.
    bool unidentifiedGame(const Game& game) const;
    void closeIdentify();
    void identifySearch();
    void identifyAccept();
    void identifyMove(int amount);
    void identifyClick(float x, float y);
    void identifyEdit(wchar_t character);
    bool libraryControls() const;
    std::string libraryScope() const;
    library_view::Options libraryOptions() const;
    // Settings → Interfejs → Widoki biblioteki: Tryb TV's view of a console's, a collection's or a
    // publisher's library without a view of its own (AppSettings::default_view_*), how many have one,
    // and the reset that makes them all follow it again. kind: "console", "collection", "studio".
    library_view::View defaultLibraryView() const;
    int libraryViewOverrides(std::string_view kind) const;
    void resetLibraryViews(std::string_view kind);
    void recordLibraryGames();
    void refreshRecentGames();
    // Its time in Ostatnio grane: last played; a game not installed, when it was added (only with
    // AppSettings::recent_uninstalled, else 0: not listed).
    uint64_t recentTime(const Game& game) const;
    bool recentHidden(const Game& game) const; // Usuń z ostatnio granych, not played since.
    bool inRecent(const Game& game) const;
    void forgetRecent(const Game& game);
    void rememberPlace();
    void restorePlace();
    void saveLibraryPreferences();
    void initializeLibraryPreferences();
    void pollLibrarySave();
    void focusCard(size_t index, bool reveal = true);
    void applyLibraryOptions();
    bool libraryHorizontal(int amount, bool edge_menu = true);
    bool libraryVertical(int amount);
    bool libraryAccept();
    bool libraryClick(float x, float y, bool double_click = false);
    // Current library presentation (other screens use grid geometry).
    bool libraryList() const;
    library_view::View libraryView() const;
    library_view::Options libraryPresentation() const;
    bool libraryGridPosters() const;
    bool libraryGridLandscape() const; // Siatka (or the search results) with 920:430 landscape tiles.
    bool libraryGridBackdrop() const; // TV library grid: the focused game's background behind the covers.
    bool libraryHorizontalCinematic() const;
    bool adjustLibraryView(int amount);
    bool library_view_drag_ = false;
    bool libraryPreview() const;
    bool libraryCinematic() const;
    bool libraryOverview() const;
    bool libraryBookshelf() const; // Półka.
    bool libraryLandscape() const; // Kinowy or Przegląd: 920:430 tiles.
    // The categories of the tab strip: "Wszystkie gry" (empty id), then every shelf with games.
    struct LibraryTab { std::string id; std::wstring title; size_t count = 0; std::wstring mark; }; // mark: a studio's logo.
    std::vector<LibraryTab> libraryTabs() const;
    int libraryTabIndex(const std::vector<LibraryTab>& tabs) const;
    bool libraryListPlus() const;
    bool libraryCoverflow() const;
    bool libraryCarousel() const;
    bool selectedLogoPending() const;
    bool selectedHeroPending() const; // The focused game's own background is on its way (artwork_requests.cpp).
    float library_focus_age_ = 0;
    bool libraryActions() const;
    // Buttons beside the games that take the focus (library_controls_.action): Szczegółowy's
    // primary action (0) and "…" (1), Przegląd's "Szczegóły" (0) and primary action (1).
    bool libraryButtons() const;
    settings_ui::Rect libraryButton(int index) const;
    void bindLibraryLandscape(size_t index, bool replace = false);
    void bindLibraryPoster(size_t index, bool replace = false);
    int libraryColumns() const;
    void openLibraryPanel(library_ui::Panel panel);
    void closeLibraryPanel();
    // The library's own search field (src/app/library_view.cpp): filters the games in place.
    void openLibrarySearch();
    void closeLibrarySearch();
    void applyLibraryQuery();
    // Hit test of a card as drawn: list rows, Flix posters, square cards.
    bool cardHit(size_t index, float x, float y) const;
    // The game menu opens beside the card (XMB, Flix, list) rather than above it.
    bool menuBeside() const;
    std::optional<settings_ui::Rect> libraryMenuAnchor() const;
    bool library_menu_from_action_ = false;
    // Focused game's description in the list view (worker, debounced).
    void requestPreview();
    bool heroFactsShown() const; // Default home: the focused game's facts under its logo.
    bool psfiveSummaryShown() const; // PSfive: the focused game's short summary over Graj / … (Krótki opis).
    std::wstring gameSummary(const Game& game); // Krótki opis' text (PSfive, Scena): one language, never switching.
    void applyLibraryFilters(std::vector<Game>& games, uint32_t filters) const; // Filtry (library_view::Filter bits).
    bool desktopFiltered() const; // The desktop window's Zainstalowane or Filtry in force.
    std::vector<desktop_ui::FilterChip> desktopFilterChips() const;
    void desktopOpenFiltersMenu();
    // Szczegóły → Osiągnięcia (src/app/achievements.cpp).
    void initializeAchievements();
    bool achievementsOpen() const { return achievements_.open && (screen_ == ScreenMode::details || psfiveActive()); }
    int achievementsDetailAction() const; // Details action index of the achievements row; -2 without one.
    void openAchievements();
    void closeAchievements();
    void openAchievementCard(int index);  // The achievement's card: larger icon, name, description, date and rarity.
    void closeAchievementCard();          // Back to the list, on the same row.
    void achievementsMove(int amount);
    void achievementsFilterStep(int delta);
    void setAchievementFilter(achievements_ui::Filter filter);
    void applyAchievementFilter();
    void achievementsClick(float x, float y);
    void requestAchievementIcons();
    // Quick vertical scrolling in the library: the screen dims under the focused initial.
    void noteFastScroll();
    std::wstring scrollLetter() const;
    // A card by its identity; in Flix the focused row is searched first (a game can
    // sit in "recently played" and in a collection).
    std::optional<size_t> findCard(const std::string& key, bool selection_key) const;
    // background: the part of the game's background a screen shows ("Popraw kadr" on Tło), else its
    // cover's square.
    void openCropEditor(const Game& game, bool background = false);
    crop_ui::Layout cropLayout() const; // On the current canvas, shaped like the edited window.
    void cropShowFocus();                // The edited focus on the picture being edited.
    ImageBytes crop_background_;         // The background being edited: its saved focus is bound to it.
    void closeCropEditor();
    void cropMove(int horizontal, int vertical);
    void cropTab(int amount);
    void cropReset();
    void cropAccept();
    void cropClick(float x, float y);
    void cropDrag(float x, float y);
    void controller();
    // A direction held while a dialog, menu or screen opens is latched until released, so it
    // does not run on into the new layer; then controllerInput() acts on the reading.
    void controller(const PadReading& state);
public:
    // WM_KEYDOWN / WM_CHAR from Steam's echo of the pad: true when dropped (main.cpp).
    bool padKeyEcho(WPARAM key);
    bool padCharEcho(wchar_t character);
private:
    void controllerInput(const PadReading& state);
    int pad_layer_ = -1;
    bool pad_direction_latched_ = false, pad_direction_held_ = false;
    ULONGLONG pad_direction_since_ = 0; // When the held direction began: repeats speed up after 1.5 s.
    // Pad buttons while a modal layer or the on-screen keyboard is open; false: the screen takes them.
    bool modalPad(const PadReading& state, WORD buttons, ULONGLONG now);
    // Tryb TV's pad cursor (pad_cursor.cpp): L3 + R3 turns it on and off; the left stick moves the pointer,
    // R2 clicks, L2 goes back, the right stick scrolls. Returns the reading left for the screens: without
    // the sticks and triggers it took (and without L3 / R3 until the pair that toggled it is let go).
    PadReading padCursor(const PadReading& state);
    void padCursorOff();
    // Tryb TV's CRT filter (crt.cpp): the settings to the renderer, and a window pixel to where the bent
    // picture drawn there comes from (every pointer position goes through it while the filter is on).
    void applyCrt();
    crt_view::Settings crtSettings() const;
public:
    void crtPoint(float& x, float& y) const;
private:
    struct PadCursor {
        bool on = false, sticks_latched = false, clicking = false, back_held = false;
        float x = 0, y = 0, wheel = 0, click_x = 0, click_y = 0;
        WORD buttons = 0;
        ULONGLONG tick = 0, clicked_at = 0;
    } pad_cursor_;
    void controllerNavigate(int direction); // ±1 horizontal, ±2 vertical, 0 releases the edge latch.
    void navigationBoundary() { navigation_edge_ = true; focusBoundary(); }
    // Focus motion (src/app/focus_motion.cpp): quick bar circle, Settings highlights and the
    // experimental spring outline of the focused cover (settings focus_spring).
    void animateMenuFocus(float dt, bool& needs_paint);
    void animateFocus(float dt, float target_x, float target_y, float target_w, float target_h, bool& needs_paint);
    void focusContext(ViewContext& context) const;
    void focusBoundary(); // A list edge was hit in nav_direction_: the outline bumps and glows.
    bool cardFocusVisible() const;
    // Guide/PS short press: back to the home row with the quick bar open (toggle).
    void openGuideMenu();
    // Start/Options short press and short TAB: friends drawer (toggle).
    void toggleFriendsDrawer();
    // Start/Options hold and TAB hold: audio devices panel.
    void openAudioShortcut();
    void pollHoldGestures();
    void openPowerMenu();
    void closePowerMenu();
    void powerMenuMove(int amount);
    void powerMenuAccept();
    void powerMenuClick(float x, float y);
    // The widget on the game's screen: its options in the power menu's layer (src/app/hud_menu.cpp).
    enum class HudAction { master, pin, fps_low, frametime, frametime_spike, graph, layout, colors, size, limiter, limit, mode, close, suspend_game, close_game };
    enum class MenuKind { hud, game_close }; // What the layer shows: the widget options, or the close menu of the game behind Guide.
    struct HudMenuRow { HudAction action; std::wstring label; wchar_t icon; bool gap; std::string key; int toggle = -1; std::wstring value; bool danger = false; }; // toggle: -1 none, 0 off, 1 on; value: shown with arrows.
    static constexpr int hud_menu_window = 8; // Rows shown at once; more scroll.
    void openHudMenu();
    void openGameCloseMenu(); // Guide's "Zamknij grę": Wstrzymaj (when quick resume is on), Zamknij grę, Anuluj.
    void closeOverlayGame();
    void suspendOverlayGame();
    void buildHudMenu();
    void hudMenuApply(int direction); // 0: choose; -1 / +1: Left / Right.
    void hudMenuFollow();
    int hudMenuVisible() const;
    power_menu::Geometry powerMenuGeometryFor(float width, float height) const;
    size_t powerMenuCount() const;           // Rows of whichever dialog the layer shows.
    std::vector<bool> powerMenuGaps() const; // power_menu::gaps of those rows.
    power_menu::Geometry powerMenuGeometry() const; // Tryb TV's Zasilanie on the current canvas.
    // Steam scan, installation/account poller and artwork downloaders (src/app/library_worker.cpp).
    void startLibraryWorker();
    void initializeMusic();        // music.cpp
    void initializeGameSessions(); // game_sessions.cpp
    // How long a started game's window is handed the focus: normally 15 s; a silent Steam
    // launch (Steam has no foreground permission) waits up to a minute for slow starts.
    static constexpr uint64_t default_focus_ms = 15000, silent_focus_ms = 60000;
    void beginGameSession(const Game& game, uint64_t focus_ms = default_focus_ms, std::shared_ptr<void> job = {});
    // The last game started here ended (`ended_at`, GetTickCount64): the launcher returns to the
    // front when what the game left there holds it: a store client, the desktop, nothing, or the
    // window Windows activated when the game's went away. Never over another program the user chose
    // during play (in front since well before the end); the window then waits behind it.
    void returnFromGame(uint64_t ended_at);
    // Restored, in front and focused now. Windows may refuse a background process the foreground
    // (or a client take it back): retried for return_focus_ms (pollReturnFocus).
    void bringToFront();
    // A program that came to the front at most this long before the game's session ended was put
    // there by the game's end (its window closing, the process shutting down, the 1.5 s stop check).
    static constexpr uint64_t game_exit_window_ms = 10000;
    static constexpr uint64_t return_focus_ms = 2000, return_focus_retry_ms = 250;
    HWND foreground_seen_ = nullptr; // foregroundChanged: the last program window in front, and when.
    uint64_t foreground_seen_at_ = 0;
    uint64_t return_focus_until_ = 0, return_focus_next_ = 0;
    HWND return_focus_from_ = nullptr; // What held the front when the return began.
    void pollReturnFocus();
    // Started with Windows in Tryb TV: the screen is the launcher's, as a console's after power-on.
    // At logon Explorer and other startup programs come forward; the launcher takes the front back
    // until it has held it for startup_front_held_ms, for at most startup_claim_ms, never once a game runs
    // (claimStartupForeground, public: main starts it).
    void pollStartupForeground(uint64_t now);
    static constexpr uint64_t startup_claim_ms = 30000, startup_front_held_ms = 4000, startup_claim_retry_ms = 500;
    uint64_t startup_claim_until_ = 0, startup_claim_next_ = 0, startup_held_since_ = 0;
    bool takeForeground(); // take_foreground_(hwnd_); true once the launcher holds the foreground.
    // Tests record the attempts; empty = takeForegroundWindow (game_sessions.cpp), which UI test
    // builds never run: they never take the user's real foreground.
    std::function<bool(HWND)> take_foreground_;
    HWND frontWindow() const { return foreground_window_ ? foreground_window_() : GetForegroundWindow(); }
    std::set<std::string> launched_here_; // Sessions started by the launcher itself (not adopted).
    // The tray (src/app/tray.cpp). hideToTray: only with the setting on and the icon added. leaveTray:
    // the icon goes and the window is shown again without taking the foreground: on top, or right
    // behind `behind` (a program that keeps the screen).
    bool guideOverlayOn() const { return settings_.guide_overlay && settings_.guide_menu; }
    void hideToTray(const std::wstring& game);
    void leaveTray(HWND behind = nullptr);
    // Each tick: hides once a game started here runs and something else (the game) is in front;
    // shows again when no session is left or the setting was turned off.
    void pollTray();
    void removeTrayIcon();
    bool addTrayIcon();
    bool in_tray_ = false, tray_icon_ = false;
    std::wstring tray_game_;
    // Zamknięcie okna chowa do zasobnika (tray.cpp). closeToTray: requestClose hides the window instead
    // (false: no setting or no icon, it closes). Zamknij launchme (the icon's menu, the power menu) sets
    // quit_requested_ so that the next WM_CLOSE quits.
    bool closeToTray();
    bool tray_closed_ = false;      // Hidden by a close: a game's end leaves it there.
    bool tray_unavailable_ = false; // The icon could not be added (no tray host): no permanent icon.
    bool tray_never_shown_ = false; // Started in the tray: shown the first time in the window's own state.
    bool quit_requested_ = false;
    // The icon's menu (tray_menu.hpp) and what its entries stand for.
    std::vector<tray_menu::Entry> trayMenu();
    void trayCommand(unsigned command);
    std::vector<Game> trayRecentGames() const;
    std::optional<Game> trayPlayingGame() const;
    std::optional<std::wstring> trayDownloads() const;
    std::vector<Game> tray_recent_;
    std::optional<Game> tray_playing_;
    // Each second while the icon is there: its tooltip (the game being played) and, on Linux, its menu.
    void refreshTray();
    std::wstring trayTip() const;
    void trayBalloon(const std::wstring& title, const std::wstring& text);
    std::wstring tray_tip_;
    uint64_t tray_refresh_at_ = 0;
    std::vector<tray_menu::Entry> tray_menu_shown_; // Linux: the menu the tray host has.
    // Shell_NotifyIconW; UI tests record the calls instead of touching the notification area.
    std::function<BOOL(DWORD, NOTIFYICONDATAW*)> tray_call_ = [](DWORD message, NOTIFYICONDATAW* data) { return Shell_NotifyIconW(message, data); };
    void requestGameFocus(const Game& game, uint64_t focus_ms = default_focus_ms);
    void cancelGameFocus();
    void pollGameFocus();
    void applyGameFocus(const GameActivityMessage& message);
    std::string launch_focus_key_;
    uint64_t launch_focus_id_ = 0, launch_focus_until_ = 0;
    // The library's installed games handed to the running-game scan (after buildShelves).
    void updateRunningCandidates();
    void pokeRunningScan();
    void requestMusic();
    void requestSound(SoundCue cue, int index, bool preview);
    void openDevices(devices::Panel panel);
    void deviceMove(int amount);
    void deviceAdjust(int amount);
    void deviceColumn(int direction);
    void deviceSetVolume(bool input, float value);
    void endAudioEditing();
    void deviceDrag(float x, float y);
    void deviceAccept();
    void deviceClick(float x, float y);
    void pollDevices();
    void initializeControllerMonitor();
    void initializeHeadphoneMonitor();
    void requestHeadphonePicture();
    void requestControllerPicture(devices::Picture picture);
    void focusCouchCategory();
    void showCategory(size_t index);
    void rebuildCards(bool preserve_background = true);
    void requestVisibleArt();
    // True when a new download job was queued. `ready_at` delays a background job.
    bool requestArt(const Game& game, CoverMessage::Kind kind, bool background = false,
                    std::chrono::steady_clock::time_point ready_at = {});
    std::vector<Game> backdropGames(const Game& tile);
    void prefetchLibraryArt();
    void prefetchPosters();
    void invalidateArtwork(const Game& game, CoverMessage::Kind kind);
    void retryGameArtwork(const Game& game, bool notify = true);
    void showNotification(NotificationKind kind, std::wstring title,
                          std::wstring subtitle, float level = 0);
    void showVolume(float level, bool muted, bool input = false);
    void pollVolume();
    void finishLaunch();
    void startLaunchAnimation(const Game& game);
    void stopLaunchAnimation();
    void tickLaunchAnimation(std::chrono::steady_clock::time_point now);
    void endLaunchAnimation(); // Its time is up or Back hid it: the home with the started game in front.
    void fadeLaunchAnimation(std::chrono::steady_clock::time_point now); // Starts its fade-out (ends in tick).
    bool launchAnimationMoving(std::chrono::steady_clock::time_point now) const; // A frame is worth painting.
public:
    // Back while it plays (main.cpp: Esc/Backspace, the pad: B); false while too young to dismiss.
    bool dismissLaunchAnimation(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
private:
    void loadFriends(bool retry = false); // retry: the same open drawer asking again after a roster without statuses.
    void loadFriendAvatars(std::vector<SteamFriend> people, uint32_t generation); // On a worker, one message per avatar.
    // Aurelia's roster with everyone offline (its session announces no presence of its own, so Steam
    // sends none): the friends' public profiles say who is online and in which game, then the avatars.
    void loadFriendPresence(std::vector<SteamFriend> people, uint32_t generation);
    void friendPresenceFound(uint32_t generation, std::vector<SteamFriend> people);
    void startDashboardPoll();
    void stopDashboardPoll();
    void dashboardMove(int horizontal, int vertical);
    void dashboardActivate(int tile);
    friends_layout::dashboard::Layout dashboardLayout() const;
    void dashboardEnsureVisible();
    void dashboardEdit(bool editing);
    void dashboardReorder(int target);
    bool dashboardEditing() const;
    bool dashboardPress(int source, bool down, uint64_t now);
    void dashboardPollHold(uint64_t now);
    void dashboardCancelPress();
    void dashboardPointerDown(float x, float y);
    void dashboardPointerMove(float x, float y);
    void openDiscord();
    void openLibrary();
    void openPcLibrary(GameSource source);
    void refreshPcLibraries();
    void pollPcInstallations();
    void startPcWatcher();
    void initializeGog();
    // EA / Battle.net libraries copied from the store's website (src/app/web_imports.cpp).
    struct WebImportState {
        std::optional<web_import::Snapshot> snapshot; // Last saved import, as read by the PC scan.
        bool awaiting = false;                        // Browser opened, paste field shown.
        bool busy = false;                            // Importing or clearing on a worker.
        uint32_t generation = 0;
    };
    WebImportState& webImport(GameSource source);
    const WebImportState& webImport(GameSource source) const;
    void startWebImport(GameSource source);
    void cancelWebImport(GameSource source);
    void submitWebImport(GameSource source);
    void clearWebImport(GameSource source);
    void initializeEpic();
    void epicCommand(epic::Command command);
    void pollEpic();
    void openEpicInstall(const Game& game);
    void epicInstallAccept();
    void startEpicGame(const Game& game);
    // Amazon Games through the optional Nile helper (src/app/amazon.cpp, src/store/amazon.hpp).
    void initializeAmazon();
    void amazonCommand(amazon::Command command);
    void pollAmazon();
    void openAmazonInstall(const Game& game);
    void amazonInstallAccept();
    bool amazonConnected() const { return !amazon_state_.account.empty(); }
    // The Xbox account through Launchme's Xodus-based helper (src/app/xbox.cpp, src/store/xbox_account.hpp).
    void initializeXbox();
    void xboxCommand(xbox_account::Command command);
    void pollXbox();
    void openXboxInstall(const Game& game);
    void xboxInstallAccept();
    bool xboxConnected() const { return !xbox_state_.account.empty(); }
    // Instalacja przez Launchme is on and the helper can install this account game itself.
    bool xboxOwnInstall(const Game& game) const;
    // Xbox Live's achievements of an account game (helper `achievements`), kept in plugin_achievements_
    // (plugin "xbox") so Details, the achievements screen and the pane show them like a plugin's.
    bool xboxAchievements(const Game& game) const;
    void requestXboxAchievements(const Game& game, bool force);
    void receiveXboxAchievements(xbox_account::AchievementsAnswer answer);
    std::map<uint32_t, std::string> xbox_achievement_keys_; // Title id → the game key asked about.
    // A game Launchme installed whose package has a newer version: Aktualizuj installs into its folder.
    bool xboxUpdateAvailable(const Game& game) const;
    void openXboxUpdate(const Game& game);
    // The stored offline lease's end for this game on this PC (0: none, or it ended).
    uint64_t xboxOfflineUntil(const Game& game) const;
    // Szczegóły' badges of an Xbox game: Game Pass, Offline do <data>, Aktualizacja.
    std::vector<std::wstring> xboxBadges(const Game& game) const;
    // Biblioteka → Xbox → Gra offline: asks Microsoft, or (pressed twice) changes the designation.
    void xboxOfflineAction();
    bool xbox_offline_asked_ = false; // Asked once per sign-in.
    void updateSteamInstallations(const LibraryMessage& library);
    void pollGog();
    void openGogInstall(const Game& game);
    // Steam in Launchme's hands (src/app/steam_install.cpp): the install dialog picks the library
    // (gog_install_ui_ with `steam`), Play on another remembered account's game switches Steam to it.
    bool steamInstallDialogWanted(const Game& game) const;
    bool openSteamInstall(const Game& game); // false: no library known, Steam's own window instead.
    void steamInstallAccept();
    void steamInstallFinished(uint32_t generation, bool ok);
    std::optional<steam_accounts::Account> steamSwitchTarget(const Game& game, bool& unremembered) const;
    bool beginSteamAccountSwitch(const Game& game); // false: the launch must not go on.
    void steamSwitchFinished(uint32_t generation, bool ok, const std::wstring& persona);
    bool steamGameRunning() const;
    void gogInstallAccept();
    void pollGogInstall();
    // Kolejka instalacji (src/app/install_queue.cpp): GOG, Epic, Amazon and Xbox games waiting for the one
    // installer slot, started in turn with the dialog's default folders.
    std::deque<Game> install_queue_;
    std::optional<std::string> queue_starting_; // The queued game the slot was just prepared for.
    bool storeInstallBusy() const;
    int installQueuePosition(const Game& game) const; // 1-based; 0: not queued.
    void queueInstall(const Game& game);
    bool unqueueInstall(const Game& game);
    void openStoreInstall(const Game& game);
    void pumpInstallQueue();
    void applyGogInstallProgress();
    void gogCommand(gog::Command command);
    // GOG achievements without Galaxy (src/app/gog_comet.cpp): comet beside a GOG game.
    bool gogCometWanted(const Game& game) const;
    void startGogComet(const Game& game);
    void gogCometPrepared(uint64_t generation, const std::filesystem::path& exe);
    void gogCometStarted(uint64_t generation, std::shared_ptr<gog::Comet> comet);
    void tickGogComet();
    void stopGogComet();
    // GOG Galaxy's stand-in service (src/store/gog_galaxy_service.hpp): Windows installs or removes it
    // once (UAC) from the GOG page; Linux adds it to a GOG game's prefix before the game starts.
    void gogGalaxyServiceRow(std::vector<settings_ui::Row>& rows);
    void gogGalaxyServiceActivate();
    void gogGalaxyServiceFinished(bool install, bool ok);
    void gogGalaxyServiceIntoPrefix(const CompatLaunch& launch);
    // GOG Galaxy's own overlay through comet (src/app/gog_comet.cpp): fetched when switched on;
    // Windows starts it as the game opens its session, Linux runs the game through galaxy-helper.
    bool gogOverlayReady() const;
    void gogOverlayRow(std::vector<settings_ui::Row>& rows);
    void gogOverlayActivate();
    void gogOverlayPrepared(bool ok);
    void gogOverlaySession(uint64_t generation, uint32_t pid);
    void gogOverlayWrap(GameAction& action);
    bool gogOverlayOwnsShiftTab() const; // Shift+Tab belongs to GOG's overlay in its game.
    // User-added games ("Moje gry", src/app/my_games.cpp).
    void loadCustomGames();
    void refreshCustomGames();
    void rebuildCustomLibrary();
    void applyCustomGames();
    void forgetCustomArtwork(const Game& game, bool selections);
    // PC games added by hand identified like DRM-free games (src/app/my_games_identify.cpp): once each,
    // a game without a match again after a week. custom_identified_: the startup pass ran.
    void identifyCustomGames(const std::vector<custom_games::Entry>& entries);
    void customGameIdentified(const std::string& key, const std::optional<rawg::Metadata>& metadata, const GameDetails& details, bool artwork);
    bool custom_identified_ = false;
    // `focus`: where the panel opens (a new game: "Wybierz…"; an existing one: its name).
    void openCustomEditor(const std::string& id, std::optional<custom_game_ui::Item> focus = std::nullopt);
    // Dodaj grę deciding by itself: a program (PC), a ROM or disc image (emulated, its console guessed) or a
    // folder (PS3/Wii U, one game's ROM, a PC game's program) (add_game.cpp).
    bool addableFile(const std::filesystem::path& path) const;
    void customEditorApplyFile(const std::filesystem::path& picked);
    void customEditorCyclePlatform(int step);
    // The edited game as the library would hold it (its key: the saved ID or, while adding, the one
    // it will be saved under), named as typed: the poster preview and "Zidentyfikuj grę" use it.
    Game customEditorGame() const;
    // The poster beside the fields: matched by the typed name a moment after typing stops (or the
    // game's own artwork while the name is the one it was matched or identified for).
    void pollCustomEditorPoster();
    void customEditorPosterFound(uint64_t generation, std::wstring name, std::vector<uint8_t> bytes);
    void customEditorIdentify();                     // "Zidentyfikuj grę" under the poster.
    void customEditorIdentified(const std::string& key); // Zidentyfikuj grę finished: its artwork is the game's.
    // Removes a user-added game with its artwork and history; false when the list could not be saved.
    bool removeCustomGame(const std::string& id);
    // "Usuń z biblioteki" (the game's menu, TV and desktop): a user-added game, after a question.
    bool canRemoveFromLibrary(const Game& game) const;
    void askRemoveFromLibrary(const Game& game);
    // "Opcje uruchamiania…" of a library game (my_games.cpp): user-added, DRM-free and Steam games.
    bool launchEditable(const Game& game) const;
    void openLaunchEditor(const Game& game, custom_game_ui::Tab initial_tab = custom_game_ui::Tab::general);
    // Unified Game Properties helpers (src/app/game_properties.cpp): Ogólne, Grafika, Zapisy i Skróty.
    void propsPanelOpen(const Game& game, custom_game_ui::Tab initial_tab);
    void propsLoadMetadata(const Game& game);
    bool propsSaveMetadata();
    void propsRestoreMetadata();
    void propsIdentify();
    void propsLoadArtwork(const Game& game);
    void propsArtAction(custom_game_ui::Item item);
    void propsRefreshExtras();
    void propsExtraAccept(int row);
    void propsReturnIfPending();
    void customEditorCancel(); // Warns once when text fields have unsaved edits.
    // Opcje uruchamiania → Uruchamianie's options (launch_choices.cpp): the emulator, the Steam account,
    // FPS limit, Aurelia, the logs and HDR; the game they belong to and what was chosen.
    struct LaunchChoices {
        Game game;
        std::vector<EmulatorChoice> emulators;
        int emulator = -1;
        std::filesystem::path picked; // "Inny program…", once picked.
        std::vector<uint64_t> accounts;
        int account = -1;
        std::vector<int> fps_limits;  // -1 = global, 0 = unlimited, >0 = cap.
        int fps_index = 0;
        bool aurelia = false, aurelia_shown = false;
        std::string launch_provider; // A plugin launch provider offered for the game (empty: none).
        bool launch_on = false;      // It is the chosen launch route.
    } launch_choices_;
    void customEditorFlags(custom_game_ui::State& ui, const Game& game);
    void launchChoicesShow(custom_game_ui::State& ui) const;
    void customEditorOption(int index); // Focus on that option.
    void customEditorOptionStep(int step);
    void customEditorOptionAccept();
    // The list a choice or a mod's method opens (custom_game_ui::Dropdown): its items, a step, a pick.
    void customEditorDropdown(custom_game_ui::Item owner, int index);
    void customEditorDropdownMove(int step);
    void customEditorDropdownChoose(int item);
    void customEditorDropdownClose();
    void customEditorOptionMore();   // Aurelia's "…": Zarządzaj · Aurelia over the panel.
    void launchChoicesAureliaClosed(); // Its page closed: the switch shows what it left.
    unsigned customEditorFlagBits() const;
    void launchChoicesSave(const std::string& key); // The switches, the scripts, the choices.
    void launchEditorSave();
    std::wstring launchArguments(const Game& game) const; // A Steam game's own launch options; empty: none.
    void closeCustomEditor();
    void customEditorFocus(custom_game_ui::Item item);
    void customEditorMove(int horizontal, int vertical);
    void customEditorAccept();
    void customEditorInsert(std::wstring_view text);
    void customEditorBrowse(bool folder);
    // File picker (src/app/file_browser.cpp). `done` runs once with the chosen path; cancelling
    // never calls it.
    void openFileBrowser(file_browser::Request request, std::function<void(const std::filesystem::path&)> done);
    void closeFileBrowser();
    void fileBrowserPlaces();
    void fileBrowserOpenFolder(const std::filesystem::path& folder, const std::filesystem::path& select = {});
    void fileBrowserSelect(int index);
    void fileBrowserMove(int amount);
    void fileBrowserHorizontal(int amount);
    void fileBrowserAccept();
    void fileBrowserUp();
    void fileBrowserButton(file_browser::Button button);
    void fileBrowserPick(const std::filesystem::path& path);
    void fileBrowserCharacter(wchar_t character);
    void fileBrowserClick(float x, float y, bool double_click);
    void fileBrowserHover(float x, float y);
    void fileBrowserPreview();
    void pollFileBrowserPreview();
    // Settings → "Inny…" colour (settings_color.cpp): live preview, saved by A/Save, dropped by B.
    void openColorEditor(const settings_ui::Row& row);
    void closeColorEditor(bool save);
    void colorEditorPreview();
    void applyAccentColors(); // The renderer's accent and button fill: the desktop window's pair or Tryb TV's.
    void colorEditorMove(int amount);
    void colorEditorAdjust(int amount);
    void colorEditorClick(float x, float y);
    void colorEditorDrag(float x);
    void customEditorSave();
    void customEditorRemove();
    void customEditorClick(float x, float y);
    // DRM-free folders (src/app/drm_free.cpp): catalog, scans (manual, after startup, while
    // idle) and the Settings → Platformy PC → DRM-free page.
    void loadDrmFree();
    void rebuildDrmLibrary();
    void applyDrmFree(const std::vector<std::string>& artwork_reset = {});
    bool saveDrmFree();
    // manual: every folder again, normal priority. Otherwise only changed folders, gently;
    // idle scans end at the first input.
    void startDrmScan(bool manual, bool idle = false);
    void pollDrmFree();
    void drmSettingsRows();
    bool drmSettingsActivate(const settings_ui::Row& row);
    void drmAddRoot();
    void drmAddRoot(const std::filesystem::path& picked);
    void drmIdentified(const Game& game, const rawg::Metadata& metadata);
    std::wstring drmSummary() const;
    void openPlatform(const std::wstring& name);
    // Wydawcy and Developerzy (src/app/studio_libraries.cpp): the studios with a logo, from the game index.
    bool refreshStudios();                       // True when the studios changed.
    bool studiosShown() const { return settings_.show_publishers || settings_.show_developers || settings_.show_companies; }
    // Settings → Biblioteka: Wydawcy, Developerzy, the Steam rows, a hidden studio shown again, the tab
    // icons; false: not one of them.
    bool studioSettingsToggle(const settings_ui::Row& row);
    bool studioMenuTile(const Game& tile) const; // A publisher's or developer's logo (its menu: move, hide).
    // Ikony zamiast nazw (native PSfive and Metro tabs): the icon of a category's tab, 0 for its name.
    wchar_t homeTabGlyph(size_t category) const;
    std::vector<Game> studioGames(const std::string& key) const;
    const std::vector<Game>* consoleGames(const std::wstring& name) const; // A console's or a studio's games.
    Game studioTile(studios::Role role, const studios::Entry& entry) const;
    void requestStudioBadges();
    void showStudios();                          // Every hidden one again (Ustawienia).
    void hideStudio(const std::string& key);
    void moveStudio(const std::string& key, int direction);
    void desktopFilterStudio(const std::wstring& name, std::optional<studios::Role> role = std::nullopt);
    std::unordered_set<std::string> studioSearch(const std::wstring& typed, std::vector<std::pair<std::wstring, size_t>>* names = nullptr) const;
    bool studioBoard() const { return screen_ == ScreenMode::library && studioCategory(library_category_); }
    static bool studioCategory(const std::string& id) { return id == "publishers" || id == "developers"; }
    // Szukaj gier: the last searches that opened a game (recent_searches.txt), listed under the empty field.
    static constexpr size_t recent_search_limit = 8;
    void loadRecentSearches();
    void saveRecentSearches();
    void rememberSearch();
    bool recentSearchesShown() const;
    bool recentSearchFocused() const;
    bool recentSearchMove(int amount);
    void useRecentSearch();
    void askForgetSearch();
    void forgetSearch(bool all);
    void openSettings();
    // Ustawienia → Asystent (desktop: the companion card's "…" menu).
    void openCompanionSettings();
    void initializeStore();
    void initializePlugins();
    void submitPlugin(plugins::Job job);
    void pluginSettingsRows();
    void pcSettingsRows();
    std::vector<GameSource> platformOrder() const; // Settings → Biblioteka: Steam, DRM-free, then by name.
    bool pcSettingsActivate(const settings_ui::Row& row);
    void openPlatformSettings(GameSource source);
    void cancelPlatformSignIn(GameSource source);
    void setMultimcPath(const std::filesystem::path& picked); // Empty: forget it.
    bool pluginSettingsActivate(const settings_ui::Row& row);
    // A game that runs a Windows program on Linux (a store's, a .exe added by hand or found in a
    // DRM-free folder): its Wine/Proton options apply. Always false on Windows.
    bool compatGame(const Game& game) const;
    // Linux: a Steam game whose own Proton version and launch options Launchme edits where Steam keeps
    // them (steam_game.cpp); false on Windows. compatMenu: the game's menu has "Proton / Wine…".
    bool steamGameConfigurable(const Game& game) const;
    bool compatMenu(const Game& game) const;
    void openSteamGameSettings(const Game& game);
    // Changes waiting for Steam to close: at start and after a queued change, written once it is gone.
    void steamGamePendingWatch();
    // Linux: Ustawienia → Biblioteka → Proton i Wine with a game's own options open (its menu's
    // "Proton / Wine…"); Back from that page leaves Settings.
    void openGameCompatSettings(const Game& game);
    // Linux, a Windows game in the "Opcje uruchamiania" panel: its WINEDLLOVERRIDES and Wine/Proton
    // launch options as Steam writes them (compat_settings.cpp); write false only checks them. A
    // field left as it opened is not saved. No-ops on Windows.
    void compatEditorFill(custom_game_ui::State& ui, const Game& game) const;
    bool compatEditorApply(const custom_game_ui::State& ui, bool write, std::wstring& error, custom_game_ui::Item& field);
#ifndef _WIN32
    // Ustawienia → Proton i Wine: the tools, their downloads, the prefix manager and the Wine/Proton
    // options as an accordion (compat_settings.cpp; workers and installers: compat_workers.cpp;
    // rows: compat_rows.cpp; actions: compat_activate.cpp).
    bool compatSettingsPage() const;
    void compatSettingsRows();
    bool compatSettingsActivate(const settings_ui::Row& row);
    void compatLoadTools();
    void compatLoadReleases(const std::string& source, bool refresh);
    void compatInstall(const compat_tools::Release& release);
    void compatMeasure(const std::filesystem::path& prefix);
    void compatPrefixAction(const std::filesystem::path& prefix, const std::string& action, const std::vector<std::string>& arguments = {});
    std::wstring compatPrefixName(const launch_options_store::PrefixEntry& entry) const;
    std::wstring compatToolName(const std::string& id) const;
    bool compatSaveOptions(const std::string& key, const std::function<bool(LaunchOptions&)>& change);
    CompatLaunch compatPrefixLaunch(const std::filesystem::path& prefix) const;
    // A game's own override (Row::reset) back to the default.
    bool compatResetOption(const settings_ui::Row& row);
    // Protontricks for any game: winetricks with the game's own Proton or Wine, prefix and umu ID
    // ("winetricks"), or a Wine program ("winecfg"...) in its prefix.
    void compatGameTool(const Game& game, const std::string& action, const std::vector<std::string>& arguments = {});
    // Dodaj grę z instalatora: the installer runs in a new prefix named after the game; once it ends
    // the game's program is picked inside that prefix and added as a game of its own, in it.
    void compatInstallGame();
    void compatRunInstaller(const std::filesystem::path& installer, const std::string& store = {});
    void compatInstallerFinished(const std::filesystem::path& prefix, const std::wstring& name, uint64_t started, const std::string& store);
    // Sklepy i launchery: a store launcher's official installer, downloaded, then compatRunInstaller.
    void compatInstallStore(const std::string& id);
    // A Windows game's Proton or Wine is on this computer (its own, the default, or any found).
    bool compatToolReady(const Game& game) const;
    void compatRefreshDatabase(); // umu-database's CSV (protonfixes IDs of store games), once a day.
    // GE-Proton → Aktualizuj automatycznie: the newest release downloaded when one is in use (once a day; `now`: at once).
    void compatAutoUpdate(bool now = false);
    // None is: the newest GE-Proton is downloaded (as from Settings) and the game starts after it.
    void compatProvision(const Game& game);
    // The anti-cheat runtime (compat_tools::eac_runtime / battleye_runtime) the game's options ask for
    // that neither Steam nor Launchme has; empty when none is missing.
    std::string compatMissingRuntime(const Game& game) const;
    void compatProvisionRuntime(const Game& game, const std::string& name); // Downloads it, then starts the game.
    // An Xbox game Launchme installed names Microsoft's Visual C++ runtime as a package dependency the
    // Xbox app would add: winetricks puts vcrun2022 into its prefix once (winetricks checks its
    // downloads' SHA-256), then the game starts. Without winetricks the game starts as it is.
    bool compatNeedsVcRuntime(const Game& game) const;
    void compatProvisionVcRuntime(const Game& game);
#endif
    // A game added without the editor (from an installer): saved and in the library; its id, or
    // empty when the list cannot be saved.
    std::string addCustomGame(custom_games::Entry entry);
    // Kopie zapisów (src/app/save_backups.cpp): Ludusavi backs up or restores a game's saves; quiet: no
    // notice unless it worked (after a game).
    std::filesystem::path ludusaviProgram() const;
    void installLudusavi();
    void openLudusavi();
    void gameSaves(const Game& game, bool restore, bool quiet);
    void askRestoreSaves(const Game& game); // A question first: restoring overwrites the current saves.
    std::map<std::string, std::wstring> ludusavi_titles_; // Game key → Ludusavi's title, once found.
    bool ludusavi_busy_ = false;                          // Its download.
    Game restore_game_;
    // Skróty (src/app/game_links.cpp): the game's shortcut on the desktop, in the Start menu (Linux:
    // the applications menu) and in Steam. Each starts the game through Launchme, with its launch
    // options.
    enum class ShortcutPlace { desktop, menu, steam };
    void openGameShortcuts(const Game& game); // Tryb TV: Details "…" → Skróty, a Settings page.
    Game shortcuts_game_;                     // The game of that page (Page::game_shortcuts).
    bool shortcutAvailable(const Game& game, ShortcutPlace place) const;
    bool shortcutAvailableAnywhere(ShortcutPlace place) const; // The place exists here (Steam: installed).
    struct ShortcutPlaceState { uint64_t checked = 0; bool available = false; };
    mutable std::array<ShortcutPlaceState, 3> shortcut_places_{};
    bool hasShortcut(const Game& game, ShortcutPlace place) const;
    void setShortcut(const Game& game, ShortcutPlace place, bool add);
    const wchar_t* shortcutPlaceName(ShortcutPlace place) const;
    // What shortcuts start: launchme.exe; Linux: the helper script that execs the current Launchme
    // (written when `create`).
    std::filesystem::path shortcutProgram(bool create) const;
    // The game's icon for its shortcuts: its own .exe (Windows), else its cover on a square canvas
    // (.ico on Windows, PNG on Linux) in <data>/shortcut-icons; empty for none.
    std::filesystem::path shortcutIcon(const Game& game) const;
    // Dodaj do Steam: Launchme's shortcut of the game in Steam (it starts the game through Launchme,
    // with its options, and lasts as long as the game); its appid, 0 when the game has none.
    uint32_t steamShortcut(const Game& game) const;
    bool setSteamShortcut(const Game& game, bool add, bool notify = true);
    void addShortcutsForAll(ShortcutPlace place); // Every installed game of the library (Steam, the menu).
    void removeShortcuts(const Game& game);       // Its shortcuts go with a game removed from the library.
    // query: a plugin page's search text (params.query). background: the page's periodic refresh,
    // which neither blocks nor outlives a command picked meanwhile.
    void pluginAction(const plugins::Action& action, const Game& game = {}, bool refresh = false,
                      const std::wstring* query = nullptr, bool background = false);
    std::vector<plugins::Action> pluginContext(const Game& game) const;
    // Opcje uruchamiania → Uruchamianie: the launch provider chosen for a game (settings_.plugin_launch),
    // when its plugin is still enabled and matches the game. pluginLaunch starts the game through it and
    // lets the activity watch follow the real process; onPluginLaunch handles the provider's reply.
    std::optional<plugins::Action> selectedLaunchProvider(const Game& game) const;
    void pluginLaunch(const Game& game, const plugins::Action& provider);
    void onPluginLaunch(const PluginsMessage& message);
    void refreshPluginContributions();
    void refreshPluginLibraries();
    void pollPluginLibraries();
    void refreshPluginWidgets(bool active_only = false);
    void openPluginPage(const std::string& owner, const json::Value& page, bool drawer = false, bool refreshed = false);
    // The same for a page already built (the Stores' built-in tabs).
    void showPluginPage(const std::string& owner, plugin_ui::Page page, bool drawer, bool refreshed);
    void pluginPageMove(int direction);
    void pluginPageSide(int direction);
    void pluginPageAccept();
    void pluginPageCommand(const std::string& command, const std::wstring* query = nullptr);
    bool pluginPageBack();
    void pluginPageType(wchar_t character);
    void pluginPageErase();
    void pollPluginPageRefresh();
    void pollPluginDownloads();
    void downloadQueued(const std::wstring& title);
    void downloadFinished(const std::wstring& title, const Game* game = nullptr);
    void receivePluginDownloads(const std::string& owner, const json::Value& response);
    bool registerPluginGame(const plugins::RegisteredGame& info, bool notify);
    void openPluginSettings(const std::string& plugin_id);
    bool refreshPluginPage(bool background);
    void pluginPageClick(float x, float y);
    void requestPluginPageArt();
    json::Value pluginLibrary() const;
    bool storeEnabled() const;
    void initializeArtworkBrowser();
    void openArtworkBrowser(const Game& game, std::optional<ArtworkKind> initial = std::nullopt);
    void closeArtworkBrowser();
    // A game that is gone (account change, removed folder or entry, excluded from Steam): the
    // artwork browser, then the crop editor showing it close.
    void closeEditorsFor(const std::function<bool(const Game&)>& gone);
    void loadArtworkPage();
    // Zmień grafikę: the art in use for the type in view (from memory, else the disk cache), shown first at once.
    bool artworkInUse(GridAsset& asset, std::vector<uint8_t>& bytes);
    void requestArtworkThumbnails();
    void artworkClick(float x, float y, bool double_click);
    // "Z dysku…": the type panel, then an image file applied like a SteamGridDB pick.
    void openLocalArtwork();
    void openArtworkCrop(); // "Kadruj" beside the artwork browser's "Szukaj" (covers and backgrounds).
    void cycleArtworkProvider(); // "Źródło": SteamGridDB → ScreenScraper → ES-DE (emulated shortcuts).
    void openArtworkProviders();          // Tryb TV: "Źródło"'s list, right of the search field.
    void chooseArtworkProvider(int index); // Its row picked (artwork_ui::providers order); closes the list.
    void closeLocalArtwork();
    void refreshArtworkSet();
    void pickLocalArtwork();
    void applyLocalArtwork(const std::filesystem::path& picked);
    void leaveArtworkSearch(); // Field → types; an unsearched edit gets the gallery back.
    void searchArtwork();
    void editArtworkQuery();
    // The "Źródło" list of the game (Media i dane → Źródła grafik) or of the wallpaper type in view.
    std::vector<ArtworkProvider> artworkChoices(const artwork_ui::State& state) const;
    void showArtworkCategory(int category);
    // Interfejs → Tapeta (src/app/wallpaper.cpp): the picker (the artwork browser's wallpaper mode),
    // "Z dysku…" there, the chosen wallpaper applied, a video's frames and the picker's preview.
    void openWallpaperBrowser();
    void pickLocalWallpaper();
    void applyWallpaper();
    void stopWallpaperVideo();
    void showWallpaperPreview(const std::filesystem::path& file, double volume = 0.0, uint32_t asset_id = 0);
    void stopWallpaperPreview();
    void syncBootVideoPreview();
    void tickWallpaper(bool& needs_paint);
    std::wstring wallpaperLabel() const;
    std::wstring wallpaperDescription() const;
    VideoPlayer wallpaper_player_;
    std::vector<uint8_t> wallpaper_frame_;
    double wallpaper_preview_volume_ = 0.0;
    // Interfejs → Start → Wideo startowe (src/app/boot_video.cpp): startup video from SteamDeckRepo / disk.
    void openBootVideoBrowser();
    void pickLocalBootVideo();
    void clearBootVideo();
    void prepareBootVideo();
    void previewBootVideo();
    void cancelBootVideo();
    void finishBootVideo();
    void tickBootVideo(float dt, bool& needs_paint);
    bool hasStoredBootVideos() const;
    double bootVideoVolume() const;
    std::filesystem::path chooseBootVideoFile() const;
    std::wstring bootVideoLabel(bool compact = false) const;
    std::wstring bootVideoDescription() const;
    VideoPlayer boot_video_player_;
    std::vector<uint8_t> boot_video_frame_;
    std::filesystem::path boot_video_pending_;
    bool boot_video_playing_ = false;
    bool boot_video_from_preview_ = false;
    float boot_video_alpha_ = 0.0f;
    std::chrono::steady_clock::time_point boot_video_started_{};
    // Animated SteamGridDB picks (src/app/animated_art.cpp): the card with the focus (in the desktop
    // window the one under the pointer first) plays its animated cover, poster or background after
    // a short rest; the still comes back when the focus leaves.
    void tickAnimatedArt(bool& needs_paint);
    void stopAnimatedArt();
    void forgetAnimatedArt(const std::string& key); // A pick changed: its animations are looked up again.
    const std::filesystem::path& animatedArtFile(const Game& game, ArtworkKind kind);
    struct AnimatedArtPlay {
        ArtworkKind kind = ArtworkKind::cover;
        ImageBytes still; // The picture its frames stand in for (art_'s bytes of that type).
        animated_image::Player player;
        std::vector<uint8_t> frame;
    };
    std::vector<std::unique_ptr<AnimatedArtPlay>> animated_art_plays_;
    std::unordered_map<std::string, std::array<std::filesystem::path, 6>> animated_art_files_; // By game key, per ArtworkKind.
    std::vector<ArtworkKind> animated_art_failed_; // Of the card in focus: files that would not play.
    size_t animated_art_index_ = SIZE_MAX;
    std::string animated_art_key_;
    std::chrono::steady_clock::time_point animated_art_since_{};
    std::filesystem::path wallpaper_playing_, wallpaper_preview_, wallpaper_failed_;
    uint32_t wallpaper_preview_id_ = 0;
    uint32_t wallpaper_preview_active_id_ = 0;
    // 0.4.9's settings rows (src/app/settings_extras.cpp); false: not theirs.
    bool settingsExtraToggle(const settings_ui::Row& row);
    bool settingsExtraChoose(const settings_ui::Row& row);
    bool settingsExtraActivate(const settings_ui::Row& row);
    // Wszystkie gry, and with Kafle Wszystkie, Glance… Glance, Tarot, Towarzyszka (and Dodaj grę) for the first row.
    std::vector<Game> homeSpecialTiles() const;
    // PSfive → Szczegóły pod rzędem (src/app/psfive_details.cpp): -1 hidden; else the focused
    // section (0 information, 1 screenshots, 2 similar games).
    bool psfiveDetailsShown() const;
    void psfiveOpenDetails();
    void psfiveCloseDetails(bool to_buttons);
    void psfiveDetailsBack();
    void psfiveLoadDetails(const Game& game);
    void psfiveShotsArrived(uint32_t generation, std::vector<std::wstring> fulls, std::vector<std::vector<uint8_t>> pictures);
    void psfiveViewShot();
    void psfiveDetailsVertical(int amount);
    void psfiveDetailsHorizontal(int amount);
    void psfiveDetailsAccept();
    bool psfiveDetailsClick(float x, float y);
    void tickPsfiveDetails(float dt, bool& needs_paint);
    // The hub (psfive_layout::hub_lift): 0 the row, 1 the focus on "Graj" / "…" or the details.
    bool psfiveHubWanted() const;
    float psfiveRaise() const; // How far the logo and buttons stand over their place now (hub and details), pixels.
    float psfiveDetailsLeft() const; // The sheet's margin: the focused tile's (psfive_layout::anchorX).
    float psfive_hub_ = 0, psfive_corner_ = 0; // Clamped 0..1 values of the springs below (psfive_layout::hubEase).
    Spring psfive_hub_motion_, psfive_corner_motion_;
    int psfive_details_ = -1;
    float psfive_details_progress_ = 0, psfive_details_scroll_ = 0;
    Spring psfive_details_motion_;     // Critically damped spring for the sheet's rise (no double easing).
    std::vector<psfive_details::Card> psfiveCards();
    std::pair<uint32_t, uint32_t> psfiveAchievements(); // Unlocked, total (0: none known). // The game's activity cards (psfive_details_layout.hpp).
    size_t psfive_card_ = 0;           // The focused activity card.
    bool psfive_text_view_ = false;    // Its Opis card opened: the whole description over the screen.
    int psfive_card_modal_ = 0;        // 0 none, 1 description, 2 playtime, 3 facts (unified glass modal).
    float psfive_modal_scroll_ = 0;    // Vertical scroll inside open Opis / Informacje modal.
    bool details_text_view_ = false;   // Szczegóły: the Opis card opened, the same way.
    int details_card_modal_ = 0;       // Szczegóły: 0 none, 1 description, 2 playtime, 3 facts (unified glass modal).
    int detail_hover_ = -3;            // Szczegóły: action under the pointer (-3 none).
    Spring details_focus_radius_{20.0f}; // Szczegóły: morphed corner radius for details_glide_.
    int psfive_details_hover_section_ = -1, psfive_details_hover_index_ = -1; // Pointer hover over PSfive details.
    Spring psfive_page_motion_;        // The page's scroll between sections (psfive_details::sectionScroll).
    float psfive_similar_up_ = 0; // psfive_details::similarShift: no screenshots, the similar games in their place.
    size_t psfive_shot_ = 0, psfive_similar_ = 0;
    bool psfive_shot_view_ = false, psfive_shots_loading_ = false;
    std::string psfive_details_key_;
    uint32_t psfive_details_generation_ = 0;
    std::vector<std::wstring> psfive_shot_full_urls_; // "<cache file>|<URL>" of each shown screenshot's full picture.
    std::vector<Game> psfive_similar_games_;
    std::array<bool, 10> psfive_similar_bound_{};
    bool psfive_focus_glide_ = false;              // The strips' focus frame, gliding (tickPsfiveDetails).
    std::array<float, 4> psfive_focus_box_{};
    SpringBox psfive_focus_spring_;                // Real spring physics (respects settings_.focus_spring).
    Spring psfive_focus_radius_{20.0f};            // Morphed corner radius between cards (20), shots (14), similar tiles.
    float psfive_shots_scroll_ = 0, psfive_similar_scroll_ = 0; // The strips' slide, in pixels (eased like tiles).
    void openStore();
    void searchStore();
    void openDetails(const Game& game);
    void requestDetails();
    void suspendDetails();
    void catalogAction(const Game& game);
    context_menu::Rows menuRows() const;
    // Experimental quick resume (src/app/quick_resume.cpp).
    SessionState sessionState(const Game& game) const;
    bool anyActiveSession() const;
    struct BlockingGame { std::string key; Game game; std::wstring name; bool frozen = false; };
    enum class BlockedAction { update, steam_install, steam_switch };
    // Every game seen running or suspended (steam_only: Steam games or shortcuts).
    std::vector<BlockingGame> blockingGames(bool steam_only = false) const;
    // The name of a game seen running or suspended (steam_only: a Steam game or shortcut), if any.
    std::optional<std::wstring> blockingGame(bool steam_only = false) const;
    // Ask the user to close or exclude blocking games before continuing an update or Steam restart.
    void askCloseBlockingGames(BlockedAction action, const Game& switch_game = {});
    // A tile stands for the game `key` (itself, or the version group it was launched from).
    bool sameTile(const Game& tile, const std::string& key) const;
    // The running, starting or suspended session of a tile's game, if any.
    const GameSession* tileSession(const Game& tile) const;
    // A game was started or switched to: Home, its tile at the front of Recent takes the focus.
    void focusPlayedGame(const std::string& key);
    void trackSession(const std::string& key, const Game& game, std::vector<GameProcess> processes, std::shared_ptr<void> job = {});
    Game trackedGame(const std::string& key) const;
    bool freezeGame(const std::string& key, bool notify);
    void freezeOthers(const std::string& except);
    void resumeGame(const Game& game);
    void closeGame(const Game& game);
    bool switchToGame(const Game& game);
    // An optional pending suspension is journaled before touching its processes.
    bool persistFrozenGames(const FrozenGame* pending = nullptr);
    void restoreFrozenGames();
    void exitPromptMove(int amount);
    void exitPromptAccept();
    void exitPromptClick(float x, float y);
    std::filesystem::path quickResumeFile() const;
    Game installedCatalogGame(const Game& game) const;
    std::wstring actionLabel(const Game& game) const;
    bool actionEnabled(const Game& game) const;
    // "Otwórz folder" in details: install directory of an installed game (no disk access).
    std::filesystem::path gameFolder(const Game& game) const;
    int lastDetailAction() const;
    int closeDetailAction() const; // ✕ Zamknij grę beside Wróć; -2 while the game does not run.
    int cloudDetailAction() const; // The cloud icon after "…" (games Aurelia manages); -2 without.
    details_layout::Actions detailsActions() const; // What the details screen shows (ui/game_details_layout.hpp).
    // Szczegóły → Zrzuty ekranu i podobne gry (src/app/details_media.cpp): the strips under the cards.
    bool detailsMedia() const;
    bool detailsMediaReady() const; // On, and PSfive's loader holds this game's.
    bool detailsMediaFocused() const;
    details_layout::Layout detailsLayout() const; // With the page's scroll.
    void detailsMediaActions(details_layout::Actions& actions) const;
    void detailsMediaOpened();
    bool detailsMediaAccept();
    bool detailsMediaBack();
    bool detailsMediaWheel(int amount);
    void detailsCloseShot();
    void detailsShotStep(int amount);
    void bindSimilarCovers(bool& needs_paint);
    void tickDetailsMedia(float dt, bool& needs_paint);
    float details_scroll_ = 0; // Szczegóły moved up to the strips (details_layout::Layout::scroll).
    void updateSearch();
    void buildShelves();
    void buildSettingsRows();
    std::string settingsPage() const; // Category and open sub-page; equal pages keep the focused row.
    // Settings → Dźwięk / Kontrolery read the device service while shown (settings_devices.cpp).
    std::optional<devices::Panel> settingsDevicePanel() const;
    void syncSettingsDevices();
    void pollSettingsDevices();
    bool settingsTileActivate(const settings_ui::Row& row);
    void settingsPickSource(const settings_ui::Row& row, int choice);
    void settingsChoose(const settings_ui::Row& row); // A choice row's picked option (settingsActivate).
    void settingsToggle(const settings_ui::Row& row); // A switch row; saves and repaints itself.
    bool settingsResetRow(const settings_ui::Row& row); // Its badge button (Row::reset): back to the default.
public:
    void recentSearchDelete() { if (recentSearchFocused()) askForgetSearch(); } // Delete on Szukaj gier's recent list.
    bool settingsResetFocused(); // Delete or the pad's X on the focused row; false when it has no reset.
private:
    // A text row (settings_text.cpp): the first Enter edits `current`, the next trims spaces and
    // quotes (unless !unquote) and hands it to `commit`; true closes the field and saves Settings,
    // false keeps it open (commit showed the error).
    void settingsTextRow(std::wstring current, const std::function<bool(const std::wstring&)>& commit, bool unquote = true);
    // Opens a page of the current category from the focused row (settings_ui::State::open); Back
    // returns to that row.
    void openSettingsPage(settings_ui::Page page, std::string key = {}, int value = 0);
    // Back from the innermost page to the row it was opened from.
    void closeSettingsPage();
    std::wstring settingsPageTitle() const; // The open page's heading; empty on a category's list.
    std::wstring settingsPageTitle(const settings_ui::PageFrame* frame) const;
    std::wstring settingsParentTitle() const; // The page under it; empty: the category.
    // Focuses the row `id` (and `key`) of the current category, opening the page it is on; false: none.
    bool revealSetting(settings_ui::Id id, const std::string& key = {});
    // Search in Settings (src/app/settings_search.cpp): every setting of every category (and of the pages behind
    // their tiles) is indexed when the search opens; the page lists the ones that match the typed words.
    struct SettingsHit {
        int category = 0;
        std::vector<settings_ui::Page> path; // The tiles opened on the way.
        settings_ui::Id id = settings_ui::Id::font;
        std::string key, plugin_setting;
        std::wstring title, description, where, value;
    };
    std::vector<SettingsHit> settings_hits_;
    std::wstring settings_search_query_;
    void buildSettingsSearchIndex();
    void settingsSearchRows(const std::function<void(settings_ui::Row)>& add);
    // Biblioteka → Ekran główny i kolekcje (src/app/home_rows.cpp): every row the home screen can have
    // (the fixed ones, then the collections), whether it is on the home screen and a tab of Wszystkie gry.
    struct HomeRowEntry {
        std::string id; // Its category's id ("recent", "pc-platforms", a collection's id...).
        std::wstring title;
        const SteamCollection* collection = nullptr;
        size_t games = 0;
    };
    std::vector<HomeRowEntry> homeRowEntries() const;
    const SteamCollection* homeRowCollection(const std::string& id) const;
    // Shown at all ("Emulacja", the studios, the Steam rows): the switch the rest of the launcher reads.
    const bool* homeRowMaster(const std::string& id) const;
    bool homeRowHasTab(const std::string& id) const { return id != "pc-platforms" && id != "emulation" && id != "launchers"; }
    bool homeRowOnHome(const std::string& id) const;
    bool homeRowTab(const std::string& id) const;
    std::wstring homeRowPlace(const std::string& id) const; // "Wszędzie", "Ekran główny", "Zakładka", "Ukryty".
    void setHomeRow(const std::string& id, bool home, bool tab);
    void toggleHomeRow(const std::string& id, bool tab);
    bool moveHomeRow(const std::string& id, int amount);
    bool homeRowMovable(const std::string& id) const; // Every row but Ostatnio grane.
    void homeRowsSettingsRows(const std::function<void(settings_ui::Row)>& add);
    void homeRowSettingsRows(const std::string& id, const std::function<void(settings_ui::Row)>& add);
    bool homeRowActivate(const settings_ui::Row& row);
    std::wstring homeRowTitle(const std::string& id) const;
    // A collection's games or its new name in the collection dialog, Back returning to Settings.
    void openCollectionPage(const std::string& id, bool rename);
    std::string home_row_confirm_; // Przywróć przypisania Steam: the second press does it.
    // Ekran główny i kolekcje → Kolejność: the collection lifted on the list; ↑↓ carry it, Enter, Back or a click put it down.
    std::string home_row_moving_;
    bool homeRowMoving(); // Also drops a lift the list is no longer open for.
    // A held A / Enter on a row of the list lifts it (enter_hold_seconds); let go sooner, it opens the row's page.
    bool settings_hold_ = false;
    std::chrono::steady_clock::time_point settings_hold_started_{};
    bool homeRowHoldable() const;
    void beginSettingsHold();
    void tickSettingsHold(std::chrono::steady_clock::time_point now);
    void stopHomeRowMove();
    void liftHomeRow(std::string key);
    bool steam_rows_available_ = false; // buildShelves: Ostatnio zaktualizowane and Jeszcze niegrane can be rows.
    void settingsSearchEdited(); // The typed words changed: the list follows.
    void settingsSearchJump(size_t hit);
    void openSettingsCollections();
    // Bottom-right button hints (input_hints.cpp): for the screen and the last used input.
    void inputHints(ViewContext& context) const;
    HintDevice hintDevice() const; // Keys, or the last used pad's family (or the chosen symbols).
    void settingsClick(float x, float y);
    void settingsChanged(bool shelves = false);
    void settingsSetLevel(float level);
    void ensureSettingVisible();
    void settingsPreviewFocus();
    void setHomeLayout(int option);
    // Applies settings_.language to tr(); true when the UI language changed (callers rebuild shelves).
    bool applyLanguage();
    // Default layout with "Pionowe plakaty": the shown shelf holds games (stores and consoles keep
    // their square logo tiles), drawn as 2:3 posters.
    bool shelfPosters() const; // Posters bind through bindLibraryPoster.
    bool shelfSteamRow() const;             // Wygląd Steam on Ostatnio grane: carousel::steam_row.
    bool shelfWideCard(size_t index) const; // Its first tile, when a game: the wide capsule.
    void steamTarget(size_t index, const Viewport& view, float inset, float& x, float& y, float& size, float& aspect) const;
    // Default layout with "Kafelek „Wszystkie” w rzędach": the shown game shelf starts with a
    // tile that opens its category's library (as on Flix).
    bool shelfAllTile() const;
    // Its picture: a 2x2 preview of the category's covers, or (posters) a random game's background.
    void bindShelfAllTile(size_t index, bool replace = false);
    // XMB home (src/app/xmb.cpp). cards_ = top-row tiles followed by the focused column's games.
    bool xmbActive() const;
    const std::vector<Game>* xmbColumn(const Game& tile) const;
    void buildXmbPcColumns(const std::vector<Game>& stores);
    static constexpr size_t xmb_pc_limit = 12;            // Games under a PC platform's XMB tile.
    static constexpr const char* xmb_see_all = "xmb:all"; // The source_id of its "Zobacz wszystkie" tile.
    std::string xmbKey(const Game& tile) const;
    void rebuildXmb(bool keep_top, bool preserve_background = true);
    void xmbFocus(size_t column, int row);
    void xmbFocusCard(size_t index);
    void xmbHorizontal(int amount);
    void xmbVertical(int amount, bool edge_menu = true);
    void xmbClick(size_t index, bool double_click);
    void xmbTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void bindXmbArt(size_t index, bool replace = false);
    void xmbRequestArt();
    void xmbBindThumbnails(size_t tile);
    // Flix home (src/app/flix.cpp). cards_ = every row's games, row after row (flix_rows_);
    // category_ follows the focused row, each category's `selected` is its row position.
    bool flixActive() const;
    void rebuildFlix(bool preserve_background = true);
    void flixFocus(size_t row, size_t column);
    void flixFocusCard(size_t index);
    void flixHorizontal(int amount);
    void flixVertical(int amount, bool edge_menu = true);
    void flixClick(size_t index, bool double_click);
    void flixTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    // The focused game of a poster row, rested on long enough (flix_layout::unfold_rest) with no
    // menu, drawer or dialog over the page: its tile unfolds into the wide card.
    bool flixUnfoldReady(std::chrono::steady_clock::time_point now) const;
    bool tickFlixUnfold(std::chrono::steady_clock::time_point now, float dt); // true while it moves.
    void flixRequestArt();
    // Binds the card's poster (landscape in the first row) from art_ or requests it;
    // `replace` rebinds when new bytes arrived for an already bound card.
    void bindFlixArt(size_t index, bool replace = false);
    // The game whose background a category's "Wszystkie" tile shows (null: none usable).
    const Game* flixBackdrop(size_t category);
    void flixFocusArt(); // Logo and background of the focused tile (a "Wszystkie" tile: its backdrop).
    // Metro home (src/app/metro.cpp). cards_ = every page's tiles, page after page (metro_pages_);
    // category_ follows the focused page, each category's `selected` is the tile on its page.
    bool metroActive() const;
    void rebuildMetro(bool preserve_background = true);
    void metroFocus(size_t index);
    // Arrows: the nearest tile that way; past a page edge the next/previous page.
    void metroMove(int dx, int dy, bool edge_menu = true);
    void metroClick(size_t index, bool double_click);
    bool metroActivate(); // Store/console shortcuts and "Wszystkie" tiles; false: the usual handling.
    void metroTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void bindMetroArt(size_t index, bool replace = false);
    void metroRequestArt();
    void metroArtArrived(const std::string& key, CoverMessage::Kind kind);
    const Game* metroInstallGame() const; // An active installation, else the newest installed game.
    void metroFocusTabs(bool focus);
    bool metroTabsFocused() const { return metroActive() && metro_tabs_; }
    // Metro / Flix "Pasek kategorii" (AppSettings::metro_category_tabs / flix_category_tabs), src/app/metro.cpp.
    bool homeTabsShown() const;
    bool psfiveStrip() const; // PSfive with "Pasek kategorii": the strip instead of its own tabs.
    std::vector<LibraryTab> homeTabs() const;
    int homeTabIndex() const;
    bool homeTabsClick(float x, float y);
    // The default shelves, XMB and Flix: LB/RB and Page Up/Down change the category (homePage).
    bool homeShoulderCategories() const {
        return screen_ == ScreenMode::shelves && !desktopActive() && !metroActive() && !psfiveActive() && !snitchActive();
    }
    // PSfive home (src/app/psfive.cpp): the default shelf (Recent: psfive_layout::row_games games,
    // then "Wszystkie gry") as one row of tiles at the top, the focused tile pinned to the fixed
    // left margin shared with the tabs. Enter/A or a click on a game moves the focus down to its buttons
    // ("Graj", "…" = the game menu); psfive_action_ is the focused button, -1 the tiles.
    bool psfiveActive() const;
    // The launcher started on PSfive: its first row plays the start-up intro (psfive_layout::intro),
    // unless Interfejs → Pojawianie się kafli is off.
    bool psfiveIntro() const {
        return psfive_intro_ && psfiveActive() && !cards_.empty() && settings_.tile_entrance != AppSettings::TileEntrance::none;
    }
    bool snitchActive() const;
    void snitchTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    bool snitchClick(float x, float y, bool double_click);
    // Snitch's profile picture (top left): Up from the row focuses it, Enter/A/click opens Profil.
    bool snitchProfileFocused() const;
    void snitchFocusProfile(bool focus);
    void snitchLoadAvatar(); // The Steam account's picture from the client's cache, once per account.
    bool snitch_profile_focus_ = false;
    float snitch_profile_progress_ = 0; // Eased 0..1 like quick_progress_: the picture lifts and its ring fades in.
    ImageBytes snitch_avatar_;
    uint64_t snitch_avatar_account_ = ~0ULL;
    float psfiveScale() const; // psfive_layout::sizeScale of the tile size setting.
    // A game category other than Recent shown in the row: its first row_games games, then a
    // "Wszystkie" tile opening the category's library.
    bool psfiveAllTile() const;
    bool psfiveButtons() const; // The focused tile is a game with buttons.
    // The buttons have the focus (not while the details under them are shown: the sheet has it).
    bool psfiveActions() const { return psfive_action_ >= 0 && psfive_details_ < 0 && psfiveActive() && psfiveButtons(); }
    void psfiveFocusAction(int action);
    // The top bar (Up from the row): three category tabs, optional "Więcej...", Widgets (drawer)
    // and Menu (the quick bar). psfive_top_ counts them in that
    // order; -1: not focused.
    bool psfiveTopFocused() const { return psfive_top_ >= 0 && psfiveActive(); }
    bool psfiveTopAvailable() const;
    bool psfiveTopActive() const;
    float psfiveMenuScroll() const; // Animated offset, shared by drawing and pointer input.
    std::vector<size_t> psfiveTabs() const; // The first psfiveVisibleTabs() category indices, in shelf order.
    size_t psfiveVisibleTabs() const; // Three; with "Ikony zamiast nazw" every category that has an icon, before "Więcej...".
    int psfiveTabCount() const; // Includes "Więcej..." when there are more categories.
    int psfiveActiveTab() const;           // The tab of the shown category; -1: none.
    void psfiveSelectTab(int tab, bool keep_focus);
    void psfiveFocusTop(int item);
    void psfiveTopActivate();
    void psfiveTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    bool psfiveAccept(); // Enter/A: a game tile opens its details (or goes down to its buttons), a button acts.
    bool psfiveOpensDetails() const; // The focused game opens its details on Enter/A/double click (the default game action).
    void psfiveActivate();
    void psfiveHorizontal(int amount);
    void psfiveVertical(int amount);
    void psfiveClickCard(size_t index, bool double_click);
    void psfiveHover(float x, float y);
    bool psfiveClick(float x, float y, bool double_click); // The buttons; false: not on one.
    bool artBlocked(const Game& game, CoverMessage::Kind kind) const;
    // Library screen with only one shelf category's games (its own title and view options).
    void openCategoryLibrary(const std::string& id);
    // The pad's View on the home screen: the library of the focused row (Ostatnio grane: Wszystkie gry, or
    // Ostatnio grane itself when it is a tab), a console's or store's tile its own; in a library, the next tab.
    void viewButton();
    const std::vector<Game>& librarySource() const;
    void openCategoryMenu();
    void ensureCategoryCursorVisible();
    bool categoryRailActive() const;
    void focusCategoryRail(bool focus);
    // First-run walkthrough (src/app/tour.cpp). Starts over the home screen (leaving Settings).
    void startTour();
    void tourEnter(int step, bool backwards = false);
    // Opens the panel the step describes if it is not open yet; true when it opened now.
    bool tourOpenPanel();
    void tourClosePanels();
    void tourNext();
    void tourPrevious();
    void tourPress(int button);
    void tourFinish();
    void tourLayout(int option, bool keyed);
    void tourFocusButton(int amount);
    void tourClick(float x, float y);
    void tourHover(float x, float y);
    void tickTour(float dt, bool& needs_paint);
    void tourView(TourView& view) const;
    bool tourCardAtBottom() const;
    int tourIcons() const;

    struct Category {
        std::wstring title;
        std::vector<Game> games;
        size_t selected = 0;
        std::string id;
    };
    // Encoded artwork in RAM, shared with the renderer (never copied per bind). Null = none.
    struct CachedArt {
        ImageBytes cover, logo, hero;
        ImageBytes poster, landscape, disc;
        CropFocus focus;
        CropFocus hero_focus; // The part of the background a screen shows ("Popraw kadr" on Tło).
        HeroTone hero_tone = HeroTone::full;
    };
    struct CachedArtBytes {
        size_t operator()(const CachedArt& art) const {
            return imageSize(art.cover) + imageSize(art.logo) + imageSize(art.hero) + imageSize(art.poster) + imageSize(art.landscape) + imageSize(art.disc);
        }
    };
    // RAM budget of art_: past it, least recently used artwork of cards that are not bound
    // on screen is dropped and later read again from the disk cache (a worker, no network; the
    // system's file cache usually has it, and Kompresja grafik keeps the decoded blocks on disk too).
    static constexpr size_t art_budget = size_t{64} << 20;
    // Called after art_ grows: trims it to the budget and lets dropped keys be requested again.
    void trimArt();
    void forgetArtRequests(const std::vector<std::string>& keys); // Dropped from art_: requestable again.
    // System → Wydajność → Tryb niskiego zużycia RAM (src/app/memory.cpp). applyLowMemory passes
    // the setting to the renderer, art_ and the browser window.
    static constexpr size_t low_memory_art_budget = size_t{32} << 20;
    void applyLowMemory();
    // Every frame: the launcher behind a game (its window in front on this monitor, covering it) or
    // minimized for release_delay gives its graphics and artwork back (releaseMemory); in front
    // again, the next paint builds them anew (restoreMemory). Lost art slots are bound again.
    static constexpr uint64_t memory_release_delay_ms = 8000;
    void pollMemory();
    bool launcherHidden() const;
    void releaseMemory();
    void restoreMemory();
    // Low memory: background pictures only around the focused card (Flix's first row keeps its capsules').
    void releaseFarHeroes();
    bool memory_released_ = false;
    uint64_t memory_hidden_since_ = 0;
    // A game in front for a while, whatever the low memory mode (memory.cpp): background priority,
    // 10 Hz frames, nothing painted.
    static constexpr uint64_t background_delay_ms = 3000;
    void pollBackgroundMode(bool behind_game);
    bool background_mode_ = false;
    uint64_t background_since_ = 0;
    // The frame clock's bound (main.cpp): the full rate while anything moves or was touched lately,
    // 60 Hz after 3 s of a still screen, 30 Hz after 20 s, 10 Hz behind a game (end of tick()).
    int frame_limit_ = 240;
    std::chrono::steady_clock::time_point still_since_ = std::chrono::steady_clock::now();
    std::function<HWND()> foreground_window_; // Tests: the window in front; GetForegroundWindow otherwise.
#ifdef LAUNCHME_UI_TEST
    // UI tests feed pads through controller(PadReading): the machine's own pads (a stick something
    // rests on) reach tick() only in a run that asks for them, the performance profile.
    bool real_pads_ = false;
#endif
    void startArtworkWorkers(bool network = true); // Tests can run the actual disk lane alone.
    // The screensaver's slideshow (screensaver_state.hpp).
    using ScreensaverItem = launcher_state::ScreensaverItem;
    using ScreensaverState = launcher_state::ScreensaverState;
    void startScreensaver();
    // `woken`: ended by input, whose remaining messages the gate keeps swallowing.
    void stopScreensaver(bool woken);
    void updateScreensaver(std::chrono::steady_clock::time_point now, float dt);
    void screensaverAssign(ScreensaverItem& item);
    bool screensaverVerdict(screensaver::Verdict verdict);
    screensaver::View screensaverView() const;
    bool windowWatched() const { return foreground_(hwnd_); }
    bool textEntry() const;

    HWND hwnd_ = nullptr;
    ActionExecutor execute_ = executeGameAction;
    // steam.exe for Ciche uruchamianie Steam (registry + one file check, at launch time); tests inject a path.
    std::filesystem::path (*steam_executable_)() = installedSteamExecutable;
    // Steam accounts and installs (src/library/steam_accounts.hpp); tests replace each backend.
    std::function<std::vector<steam_accounts::Account>()> steam_accounts_ = [] { return steam_accounts::loginUsers(findSteamRoot()); };
    mutable std::vector<steam_accounts::Account> steam_accounts_cache_; // Remembered ones, refreshed every few seconds.
    mutable uint64_t steam_accounts_cache_at_ = 0;
    const std::vector<steam_accounts::Account>& rememberedSteamAccounts() const;
    std::vector<uint64_t> steamAccountChoices(const Game& game) const; // 0 (default), then the remembered accounts.
    std::wstring steamAccountLabel(const Game& game) const;
    void cycleSteamAccount(const Game& game);
    std::function<std::vector<steam_accounts::Folder>()> steam_libraries_ = [] { return steam_accounts::libraryFolders(findSteamRoot()); };
    // Closes Steam and makes it sign in to `account` when it next starts (a worker thread).
    std::function<bool(const steam_accounts::Account&)> steam_switcher_ = [](const steam_accounts::Account& account) {
        const auto root = findSteamRoot();
        return steam_accounts::shutdownSteam(steamExecutable(root), std::chrono::seconds(45)) && steam_accounts::prepareSignIn(root, account);
    };
    // Queues the game's install live through Steam's CEF port (zero restart) when available; otherwise
    // falls back to putting the install stub into `library` and (re)starting Steam (a worker thread).
    std::function<bool(const Game&, const std::filesystem::path&, uint64_t)> steam_installer_ =
        [](const Game& game, const std::filesystem::path& library, uint64_t owner) {
            const auto root = findSteamRoot();
            const auto exe = steamExecutable(root);
            if (exe.empty()) return false;
            const bool running = steam_accounts::runningSteamProcess() != 0;
            if (running && steam_sync::installApp(root, game.app_id, library)) return true;
            if (running && !steam_accounts::shutdownSteam(exe, std::chrono::seconds(45))) return false;
            const bool written = steam_accounts::writeInstallManifest(library, game.app_id, game.name, exe, owner);
            return steam_accounts::startSteam(exe) && written;
        };
    bool steam_switch_pending_ = false;
    uint32_t steam_switch_generation_ = 0, steam_install_generation_ = 0;
    // EA library import from a pasted sign-in page; tests replace the network backend.
    std::function<ea::Import(const std::string&)> ea_importer_ = [](const std::string& pasted) {
        return ea::importLibrary(pasted, [](const std::wstring& url, const std::wstring& headers, const std::string& body) {
            return httpPostPrivate(url, headers, body, 8 * 1024 * 1024);
        });
    };
    WebImportState ea_import_, battlenet_import_;
    std::shared_ptr<std::atomic_bool> alive_ = std::make_shared<std::atomic_bool>(true);
    std::shared_ptr<std::atomic_uint32_t> friends_token_ = std::make_shared<std::atomic_uint32_t>(0);
    std::function<std::vector<uint8_t>(const SteamFriend&)> fetch_friend_avatar_; // Tests: no network.
    std::function<std::string(uint64_t)> fetch_friend_profile_; // Tests: a profile's ?xml=1 page without the network.
    // The public profiles' presence read for Aurelia's silent roster, kept two minutes: opening the friends
    // again asks Steam only for the friends not read lately (the workers share it, hence the lock).
    struct FriendPresenceCache {
        std::mutex lock;
        std::unordered_map<uint64_t, std::pair<std::chrono::steady_clock::time_point, ProfilePresence>> entries;
    };
    std::shared_ptr<FriendPresenceCache> friend_presence_cache_ = std::make_shared<FriendPresenceCache>();
    std::shared_ptr<std::atomic_uint32_t> metadata_token_ = std::make_shared<std::atomic_uint32_t>(0);
    std::shared_ptr<std::atomic_uint32_t> pc_token_ = std::make_shared<std::atomic_uint32_t>(0);
    std::shared_ptr<JobQueue> jobs_ = std::make_shared<JobQueue>();
    std::shared_ptr<StoreQueue> store_jobs_ = std::make_shared<StoreQueue>();
    std::shared_ptr<plugins::Queue> plugin_jobs_ = std::make_shared<plugins::Queue>();
    plugins::Snapshot plugins_;
    std::vector<plugins::Action> plugin_menu_, plugin_widgets_;
    std::vector<std::wstring> plugin_widget_text_;
    std::string catalog_plugin_;
    plugin_ui::Page plugin_page_;
    bool plugin_drawer_active_ = false;
    std::string plugin_page_action_;
    bool stores_open_ = false, stores_opening_ = false; // The page was opened through the Stores entry / is being.
    int store_tab_ = 0;
    launcher_state::StoreHub store_hub_;
    // The Stores' built-in tabs' outside world; UI tests answer in its place (empty: the real one).
    promos::Get promos_get_;
    std::function<promos::Region()> promos_region_;
    std::function<launchers::Machine()> launcher_machine_;
    std::function<launchers::Probe()> launcher_probe_;
    std::function<std::vector<std::filesystem::path>()> launcher_prefixes_;
    std::function<launcher_install::Backend()> launcher_backend_;
    std::function<std::filesystem::path(const std::wstring&)> launcher_new_prefix_;
    std::function<std::vector<uint8_t>(const std::string&)> store_hub_image_;
#ifdef _WIN32
    bool launcher_windows_ = true;
#else
    bool launcher_windows_ = false;
#endif
    std::vector<Game> plugin_page_games_;
    uint32_t plugin_epoch_ = 0;
    std::map<std::string, std::vector<plugins::Download>> plugin_downloads_;
    std::map<std::string, uint32_t> plugin_download_pending_;
    uint64_t plugin_download_poll_at_ = 0;
    std::map<std::string, download_art::Target> download_art_targets_;
    std::map<std::string, std::pair<download_art::Target, Game>> download_art_queue_;
    std::map<std::string, uint64_t> download_art_retry_at_;
    std::string download_art_active_;
    uint64_t download_art_poll_at_ = 0;
    // "Dodano do kolejki pobierania" once per download: a title announced, and when it was last in Pobierania
    // (GetTickCount64). A transfer that drops out of a source's report for a moment is not announced again.
    std::map<std::wstring, uint64_t> download_announced_;
    std::unordered_map<std::string, float> download_bars_; // Pobierania: each game's bar as drawn (tickDownloadBars).
    std::function<std::vector<uint8_t>(const download_art::Target&)> download_art_fetch_; // Offline test backend.
    uint32_t plugin_command_generation_ = 0;
    uint32_t plugin_refresh_generation_ = 0; // The page refresh in flight (plugin_refresh_pending_).
    uint64_t plugin_page_refresh_at_ = 0;    // Next periodic refresh of the open page (Page::refresh).
    uint32_t plugin_library_generation_ = 0;
    std::map<std::string, std::vector<uint32_t>> plugin_library_ids_;
    uint64_t plugin_library_poll_at_ = 0;
    uint64_t plugin_library_poll_until_ = 0;
    std::unordered_map<uint32_t, std::wstring> plugin_library_pending_names_;
    bool plugins_busy_ = false, plugin_command_pending_ = false, plugin_refresh_pending_ = false;
    std::function<std::filesystem::path(HWND)> pick_plugin_; // Tests only; empty = the launcher's file picker.
    // Tests: a download's file, a game's log folder (Opcje uruchamiania's "…"); default: the file manager.
    std::function<bool(const std::filesystem::path&)> reveal_download_;
    std::shared_ptr<ArtworkBrowserQueue> artwork_jobs_ = std::make_shared<ArtworkBrowserQueue>();
    std::shared_ptr<MusicQueue> music_jobs_ = std::make_shared<MusicQueue>();
    std::shared_ptr<GameActivityQueue> game_activity_jobs_ = std::make_shared<GameActivityQueue>();
    std::shared_ptr<RunningScanQueue> running_scan_ = std::make_shared<RunningScanQueue>();
    std::shared_ptr<WakeSignal> steam_apps_wake_ = std::make_shared<WakeSignal>(); // Shutdown of the Steam Apps registry watch.
    ULONGLONG foreground_scan_at_ = 0; // foregroundChanged(): the next scan it may schedule.
    std::vector<std::string> running_candidate_keys_; // Keys of running_scan_->candidates.
    std::vector<std::pair<std::string, std::filesystem::path>> overlay_rom_ids_; // ROM games handed to overlay_monitor_ (key, ROM).
    uint32_t running_version_ = 0;                     // running_scan_->version, read on the UI thread.
    std::shared_ptr<DashboardQueue> dashboard_jobs_ = std::make_shared<DashboardQueue>();
    std::shared_ptr<ScreensaverQueue> saver_jobs_ = std::make_shared<ScreensaverQueue>();
    std::shared_ptr<AchievementsQueue> achievement_jobs_ = std::make_shared<AchievementsQueue>();
    achievements_ui::State achievements_;
    std::vector<char> achievement_icons_requested_; // Per row.
    LibraryPreview preview_;
    ScreensaverState saver_;
    screensaver::InputGate saver_gate_; // Outlives a run: the waking input's tail is swallowed after it.
    uint32_t saver_seed_ = 0;           // Shuffle seed; 0 = from the clock. Tests pin it.
    bool saver_watched_ = true;         // Last frame's windowWatched(): refocus restarts the idle period.
    std::optional<std::pair<float, float>> saver_mouse_; // Last cursor position: real moves count as input.
    // Injectable so UI tests decide whether the window counts as watched.
    std::function<bool(HWND)> foreground_ = [](HWND window) { return GetForegroundWindow() == window && !IsIconic(window); };
    // Every worker thread is owned here; ~Launcher signals them, then joins within a budget.
    BackgroundWork work_;
    // The worker → UI path (worker_messages.hpp): copy it into a worker's lambda, call it with what
    // runs on the UI thread.
    UiPost uiPost() const { return {hwnd_, alive_}; }
    // `work` on a worker, its result to `done(app, result)` on the UI thread. A start that fails or a
    // `work` that throws still reaches `done`, with nullopt: a busy or pending flag set before the
    // call is always cleared. `done` runs only while the launcher lives; check generations there.
    template <class Work, class Done> bool runOnWorker(Work work, Done done) {
        using Result = std::invoke_result_t<Work&>;
        const auto post = uiPost();
        const auto finished = std::make_shared<Done>(std::move(done));
        return work_.start([post, finished, work = std::move(work)]() mutable {
            auto result = std::make_shared<Result>(work());
            post([finished, result](Launcher& app) { (*finished)(app, std::optional<Result>(std::move(*result))); });
        }, [post, finished](std::exception_ptr) {
            post([finished](Launcher& app) { (*finished)(app, std::optional<Result>{}); });
        });
    }
    std::map<std::string, GameSession> game_sessions_;
    bool sleep_inhibited_ = false; // A game runs: SetThreadExecutionState keeps the computer and display awake.
    QuickResumeBackend quick_resume_;
    bool frozen_state_readable_ = true; // Never overwrite a journal that failed recovery.
    std::optional<int> exit_prompt_; // Selected exit_prompt::Choice while asking.
    // The same three-button prompt also asks whether downloaded videos follow a new video folder.
    // remove: "Usuń z biblioteki" of a user-added game (remove_game_); its file stays on disk.
    // delete_collection: an own collection's trash (Ustawienia → Biblioteka → Kolekcje); its key.
    enum class PromptKind { exit, move_videos, uninstall, uninstall_prefix, steam_game_save, remove, restore_saves, delete_collection, exclude, forget_search, blocking_games };
    BlockedAction blocked_action_ = BlockedAction::update;
    Game blocked_switch_game_;
    std::vector<BlockingGame> blocking_games_;
    Game remove_game_;
    Game exclude_game_; // PromptKind::exclude: Wyklucz grę, asked first (Biblioteka → Co pokazywać → Wykluczone).
    std::string delete_collection_key_;
    Game uninstall_game_; // PromptKind::uninstall: the game Launchme itself would remove (Legendary, GOG silently).
    GameAction uninstall_silent_; // ...and for a GOG game, its Inno uninstaller with the silent switches.
    // Linux, PromptKind::uninstall_prefix: the game's Wine/Proton prefix, asked about after Odinstaluj,
    // and the titles of the other games that still use it (a shared prefix).
    std::filesystem::path uninstall_prefix_;
    std::vector<std::wstring> uninstall_prefix_users_;
    // Linux: the question about the game's prefix, when it has one on disk; false: nothing to ask
    // (Windows, no prefix), the caller uninstalls at once.
    bool askUninstallPrefix(const Game& game, const GameAction& silent);
    // Szczegóły → … → Odinstaluj (also the game's menu): Steam's own dialog, GOG's Inno uninstaller
    // silently after Launchme's question, the uninstaller another installer registered in Windows
    // (EA, Ubisoft, Battle.net, Amazon…), Legendary for games Launchme installed, else the store
    // client. Never a guess.
    bool canUninstall(const Game& game) const;
    void uninstallGame(const Game& game);
    // After the question, on a worker; `prefix` (Linux) is deleted too once the game is gone.
    void uninstallManagedGame(const Game& game, const GameAction& silent = {}, const std::filesystem::path& prefix = {});
    // Injectable: UI tests never read this PC's uninstall registry or start a real uninstaller.
    std::function<std::vector<InstalledProgram>()> installed_programs_ = installedPrograms;
    std::function<UninstallResult(const GameAction&, void*, const std::function<bool()>&)> silent_uninstall_ = runSilentUninstaller;
    PromptKind prompt_kind_ = PromptKind::exit;
    std::filesystem::path video_move_from_, video_move_to_;
    uint64_t video_move_bytes_ = 0;
    // Biblioteka → Folder filmów: a new folder (empty = default); asks to move the videos already there.
    void changeVideoFolder(const std::filesystem::path& folder);
    void moveVideoFolder(const std::filesystem::path& from, const std::filesystem::path& to);
    std::filesystem::path videoFolder() const;
    bool closing_ = false, close_ready_ = false, exit_black_painted_ = false;
    std::chrono::steady_clock::time_point close_started_{};
    float exit_progress_ = 0; // One second, independent of the capped animation dt.
    std::wstring music_status_;
    uint32_t sound_generation_[4]{};
    bool boot_played_ = false;
    artwork_ui::State artwork_state_;
    // "Zmień grafikę": every gallery page seen while it is open (type, page, source) with the
    // thumbnails that arrived, so going back to Plakat after Tło shows it at once instead of asking
    // SteamGridDB and reading every thumbnail again. Freed when the browser closes.
    struct ArtworkPageCache {
        std::vector<GridAsset> assets;
        ArtworkProvider provider = ArtworkProvider::steamgriddb;
        GridSource source;
        bool more = false;
        std::wstring status;
        std::unordered_map<uint32_t, std::vector<uint8_t>> thumbnails;
        std::unordered_map<uint32_t, std::shared_ptr<const animated_image::Frames>> animations; // Moving tiles.
    };
    std::unordered_map<std::string, ArtworkPageCache> artwork_pages_;
    std::string artwork_page_key_; // The page being shown (or loaded): its entry in artwork_pages_.
    std::string artworkPageKey() const;
    ratings::Map ratings_;
    rawg::Map rawg_metadata_;
    // Emulated shortcuts identified in ES-DE's gamelist.xml by ROM file (ScreenScraper data ES-DE
    // scraped). Details only; a RAWG identification the user confirmed always wins.
    std::unordered_map<std::string, GameDetails> emulation_metadata_;
    const GameDetails* localDetails(const Game& game) const;
    // Game videos (src/app/game_video.cpp): 3 s on an emulated game, then its ES-DE/ScreenScraper
    // video replaces the background and the music is ducked until focus moves on.
    std::unordered_map<std::string, std::wstring> emulation_names_;          // Titles matched by ROM file.
    std::unordered_set<std::string> manual_names_; // Of those, the ones the player picked in Zidentyfikuj grę: shown always.
    // Emulated games' identified titles (ROM matches when chosen, the player's picks always, a RAWG
    // identification), before the player's own titles from Edytuj metadane.
    void applyIdentifiedNames(std::vector<Game>& games) const;
    std::unordered_map<std::string, std::wstring> shortcut_original_names_;  // Shortcut names from shortcuts.vdf.
    bool renameShortcuts(); // emulation_names_ or the original names on shortcut_library_; true = changed.
    // ES-DE gamelist.xml changes (ES-DE scraped meanwhile): details and missing artwork reload.
    std::shared_ptr<EsdeWatch> esde_watch_ = std::make_shared<EsdeWatch>();
    std::chrono::steady_clock::time_point esde_watch_next_{};
    void watchEsde();
    std::wstring screenscraper_status_; // Last "Sprawdź połączenie" answer, shown under that row.
    bool screenscraper_testing_ = false;
    VideoPlayer video_player_;
    bool video_silent_ = false; // The playing video is a muted store trailer.
    std::string video_key_;
    std::chrono::steady_clock::time_point video_since_{};
    bool video_requested_ = false;
    uint32_t video_generation_ = 0;
    std::vector<uint8_t> video_frame_;
    const Game* videoCandidate() const;
    bool trailerByTitle(const Game& game) const;        // Another store's PC game: the Steam trailer of its title.
    bool nintendoSwitchTrailer(const Game& game) const; // Switch / Switch 2: nintendo.com first, before ScreenScraper and Steam.
    void tickVideo(bool& needs_paint);
    void stopVideo();
    bool ratings_started_ = false;
    uint32_t ratings_generation_ = 0;
    std::shared_ptr<std::atomic_bool> ratings_alive_ = std::make_shared<std::atomic_bool>(true);
    identify_ui::State identify_state_;
    std::shared_ptr<std::atomic_uint32_t> identify_token_ = std::make_shared<std::atomic_uint32_t>(0);
    crop_ui::State crop_state_;
    std::shared_ptr<std::atomic_uint32_t> crop_token_ = std::make_shared<std::atomic_uint32_t>(0);
    ScreenMode crop_return_ = ScreenMode::shelves;
    size_t crop_return_selected_ = 0;
    float crop_return_scroll_ = 0;
    std::vector<Game> crop_games_;
    ScreenMode artwork_return_ = ScreenMode::shelves;
    size_t artwork_return_selected_ = 0;
    float artwork_return_scroll_ = 0;
    std::unordered_map<std::string, uint32_t> art_revisions_;
    std::vector<Game> store_results_, detail_games_;
    GameDetails details_;
    bool store_loading_ = false, details_loading_ = false;
    bool detail_catalog_ = false, details_requested_ = false;
    bool detail_catalog_available_ = false;
    int detail_action_ = 0;
    int detail_column_ = 0; // Details: the left-column button to return to from the info column.
    std::wstring store_status_;
    ScreenMode detail_return_ = ScreenMode::store;
    size_t detail_return_selected_ = 0;
    float detail_return_scroll_ = 0;
    AddRequests add_requests_;
    ULONGLONG next_install_poll_ = 0;
    std::vector<Category> categories_;
    // Rows the player keeps off the home screen (Biblioteka → Ekran główny i kolekcje, hidden_home_sections): still the
    // tabs of Wszystkie gry and the libraries their tiles open, in their home order.
    std::vector<Category> library_categories_;
    std::vector<std::string> category_order_; // The ids of both, in the home order (that page lists them so).
    const Category* findCategory(const std::string& id) const; // categories_, then library_categories_.
    std::vector<Game> public_library_;
    std::vector<Game> installed_library_, uninstalled_library_;
    bulk_covers_ui::State bulk_ui_;
    std::shared_ptr<bulk_covers::Control> bulk_control_;
    uint64_t bulk_generation_ = 0;
    std::vector<Game> bulk_games_;
    std::optional<bulk_covers::Operations> bulk_ops_; // Injected offline UI tests.
    std::unordered_set<uint32_t> completed_installs_;
    std::vector<Game> store_library_;
    std::vector<Game> store_private_library_;
    std::vector<StoreClient> pc_clients_;
    std::unique_ptr<gog::Service> gog_service_;
    std::unique_ptr<epic::Service> epic_service_;
    epic::Snapshot epic_state_;
    bool epic_initial_ready_ = false, epic_enable_on_connect_ = false, epic_launch_pending_ = false;
    std::unique_ptr<amazon::Service> amazon_service_;
    amazon::Snapshot amazon_state_;
    bool amazon_enable_on_connect_ = false;
    std::unique_ptr<xbox_account::Service> xbox_service_;
    xbox_account::Snapshot xbox_state_;
    bool xbox_enable_on_connect_ = false;
    gog::Snapshot gog_state_;
    gog_install_ui::State gog_install_ui_;
    std::unordered_set<std::string> completed_pc_installs_;
    bool gog_initial_ready_ = false;
    bool gog_enable_on_connect_ = false;
    std::shared_ptr<gog::Comet> gog_comet_;  // Comet for the game below (its session, then a grace).
    std::string gog_comet_key_;
    uint64_t gog_comet_generation_ = 0, gog_comet_retire_at_ = 0;
    gog::GalaxyServiceState gog_galaxy_service_state_ = gog::GalaxyServiceState::unknown;
    bool gog_galaxy_service_busy_ = false;
    std::filesystem::path gog_galaxy_service_exe_; // Linux: the stand-in, once fetched (for prefixes).
    std::shared_ptr<gog::Comet> gog_overlay_; // Windows: GalaxyOverlay.exe beside comet's game.
    // Is this PC a handheld (first start only); UI tests never read the real hardware.
    std::function<bool()> handheld_detect_ =
#ifdef LAUNCHME_UI_TEST
        [] { return false; };
#else
        handheld::detect;
#endif
    std::string gog_comet_product_;           // That game's GOG product ID.
    bool gog_overlay_busy_ = false;           // Being fetched.
    bool gog_overlay_wrapped_ = false;        // Linux: the game runs through galaxy-helper.
    // The overlay on disk, its download (comet's binary, the profile), its start for a game's process;
    // UI tests never download or start it.
    std::function<bool(const std::filesystem::path&)> gog_overlay_present_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&) { return false; };
#else
        [](const std::filesystem::path& root) {
            return gog::overlayInstalled(root / L"gog" / L"comet")
#ifndef _WIN32
                && gog::galaxyHelperInstalled(root)
#endif
                ;
        };
#endif
    std::function<bool(const std::filesystem::path&, const std::filesystem::path&, const std::function<bool()>&)> gog_overlay_download_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, const std::filesystem::path&, const std::function<bool()>&) { return false; };
#else
        [](const std::filesystem::path& comet, const std::filesystem::path& root, const std::function<bool()>& cancel) {
            return gog::downloadOverlay(comet, root / L"gog" / L"comet", cancel)
#ifndef _WIN32
                && !gog::prepareGalaxyHelper(root, cancel).empty()
#endif
                ;
        };
#endif
    std::function<std::shared_ptr<gog::Comet>(const std::filesystem::path&, uint32_t, std::string_view, std::wstring_view)> gog_overlay_start_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, uint32_t, std::string_view, std::wstring_view) { return std::shared_ptr<gog::Comet>{}; };
#else
        gog::startOverlay;
#endif
    // The service's state, its change (download, then UAC; true: done) and its download for prefixes;
    // UI tests never ask Windows, prompt or download.
    std::function<gog::GalaxyServiceState()> gog_galaxy_service_query_ =
#ifdef LAUNCHME_UI_TEST
        [] { return gog::GalaxyServiceState::missing; };
#else
        gog::galaxyServiceState;
#endif
    std::function<bool(const std::filesystem::path&, bool)> gog_galaxy_service_change_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, bool) { return false; };
#else
        [](const std::filesystem::path& root, bool install) {
            if (!install) return gog::removeGalaxyService();
            const auto exe = gog::prepareGalaxyService(root, [] { return false; });
            return !exe.empty() && gog::installGalaxyService(exe);
        };
#endif
    std::function<std::filesystem::path(const std::filesystem::path&, const std::function<bool()>&)> gog_galaxy_service_prepare_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, const std::function<bool()>&) { return std::filesystem::path{}; };
#else
        gog::prepareGalaxyService;
#endif
    // Fetches the pinned comet (gog::prepareComet); UI tests never download it.
    std::function<std::filesystem::path(const std::filesystem::path&, const std::function<bool()>&)> gog_comet_prepare_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, const std::function<bool()>&) { return std::filesystem::path{}; };
#else
        gog::prepareComet;
#endif
    std::optional<GameSource> pc_source_;
    std::vector<Game> pc_library_;
    // Library of one console (openPlatform): its name, the games are platform_games_[name]; empty = none.
    std::wstring library_console_;
    // Library of one shelf category (Flix "Wszystkie" tile): its id, games and title; empty = none.
    std::string library_category_;
    std::vector<Game> category_library_;
    std::wstring category_library_title_;
    bool pc_scanning_ = false;
    bool pc_refresh_pending_ = false;
    bool pc_sources_detected_ = false; // First start: stores with installed games were switched on once.
    std::string crashed_plugin_; // The plugin whose code crashed the previous run: switched off at start.
    bool session_saved_ = false;  // saveSessionState() ran (Windows is ending the session).
    // The library is still arriving: Steam's first scan, or the first PC store scan when stores
    // are on (or not yet detected). "No games" is shown only after both.
    bool libraryLoading() const {
        return scanning_ || (!pc_initial_ready_ && (!settings_.enabled_pc_sources.empty() || !settings_.pc_sources_detected));
    }
    uint32_t pc_scan_generation_ = 0; // Completion identity, even when its result has been invalidated.
    std::function<PcLibraryMessage(const PcLibraryRequest&, const std::function<bool()>&)> read_pc_library_;
    bool battlenet_available_ = true;
    bool ubisoft_account_ = false; // Ubisoft Connect's ownership cache was read in the last scan.
    ULONGLONG next_pc_poll_ = 0;
    std::vector<std::wstring> pc_scan_errors_;
    // User-added games: definitions (custom-games.json), found files by ID (absent = not
    // checked yet, treated as present) and the library games built from both.
    std::vector<custom_games::Entry> custom_games_;
    std::unordered_map<std::string, bool> custom_installed_;
    std::vector<Game> custom_library_;
    // Gry emulowane from the ROM folder (src/app/emulation_library.cpp): its games, launchme's own parsers
    // as the last scan found the setup, and the scan in flight.
    std::vector<Game> rom_library_;
    std::shared_ptr<const emulation_scan::Setup> emulation_setup_;
    uint64_t rom_scan_generation_ = 0;
    bool rom_scanning_ = false;
    // Tests: the computer the scan reads (a fixture folder, the registry off); empty: this one.
    std::function<emulation_scan::Environment()> emulation_environment_;
    bool romLibraryActive() const;     // The ROM folder's games replace SRM's emulated shortcuts.
    bool srmCollectionsHidden() const; // SRM's collections stay off the shelves (Emulacja or the ROM folder lists them).
    void startRomScan();
    void onRomScan(uint64_t generation, std::shared_ptr<const emulation_scan::Setup> setup, std::vector<Game> games);
    std::wstring emulationFolderSummary() const;
    GameAction emulationAction(const std::wstring& platform, const std::filesystem::path& rom, const std::wstring& command = {}) const;
    bool emulationSettingsChoose(const settings_ui::Row& row);
    bool emulationSettingsActivate(const settings_ui::Row& row);
    // Ustawienia → Biblioteka → Emulacja (src/app/emulation_settings.cpp): its tile, its page and a
    // system's page; games per system folder of the last scan; the other systems unfolded.
    settings_ui::Row emulationTileRow() const;
    void emulationSettingsRows();
    const emulation_scan::Rule* emulationRule(const std::string& key) const;
    std::wstring emulationSystemTitle(const std::wstring& system) const;
    std::wstring emulationFoundText(const emulation_scan::Rule& rule, const emulators::Found& found) const;
    std::map<std::wstring, size_t> rom_system_counts_;
    bool emulation_all_systems_ = false;
    // Biblioteka: the stores that are off wait in a fold ("Więcej platform"); open while this is set.
    bool platforms_all_ = false;
    bool rom_folder_notice_ = false; // A ROM folder picked in Dodaj grę: its count when the scan ends.
    std::wstring rom_rescan_system_;  // Szukaj gier ponownie on a system's page: its count when the scan ends.
    // Biblioteka → DRM-free → Gry dodane ręcznie (drm_free.cpp).
    void customGamesSettingsRows();
    // Dodaj grę → Wskaż folder (add_game.cpp): one game, a ROM folder, or a folder of games for DRM-free.
    void customEditorPickFolder();
    void addFolder(const std::filesystem::path& folder);
    std::shared_ptr<std::atomic_uint32_t> custom_token_ = std::make_shared<std::atomic_uint32_t>(0);
    custom_game_ui::State custom_editor_;
    // The editor's poster: the name it was asked for, when to ask (debounce; 0: nothing pending),
    // the request generation (a newer one discards older answers) and the image shown.
    std::wstring custom_poster_name_;
    uint64_t custom_poster_at_ = 0;
    uint64_t custom_poster_generation_ = 0;
    ImageBytes custom_poster_;
    std::array<ImageBytes, 6> props_art_; // Unified Game Properties → Grafika: cover, poster, landscape, hero, logo, disc previews.
    uint64_t props_art_generation_ = 0;
    // When Artwork Browser / Crop / Identify was launched from Game Properties, closing it returns here.
    std::optional<Game> props_return_game_;
    custom_game_ui::Tab props_return_tab_ = custom_game_ui::Tab::general;
    // Tests: answers a poster request at once instead of the artwork lookup (SteamGridDB, Steam store).
    std::function<std::vector<uint8_t>(const Game& game, bool own)> custom_poster_fetch_;
    file_browser::State file_browser_;
    std::function<void(const std::filesystem::path&)> file_browser_done_;
    uint64_t file_browser_preview_at_ = 0; // GetTickCount64() when the highlighted image is read; 0 = none.
    std::filesystem::path file_browser_preview_path_;
    settings_ui::ColorEditor color_editor_;
    // Injectable so UI tests never show a modal Windows dialog.
    std::function<std::filesystem::path(HWND, bool folder, const std::filesystem::path& initial)> pick_path_; // Tests only.
    // DRM-free folders: the catalog (drm-free.json), its library games and the one scan at a time.
    drm_free::Catalog drm_catalog_;
    std::vector<Game> drm_library_;
    std::shared_ptr<std::atomic_bool> drm_stop_;     // Interrupts the running scan (keeps its partial result).
    uint32_t drm_generation_ = 0;                     // The running scan; older messages are ignored.
    bool drm_scanning_ = false, drm_identifying_ = false, drm_idle_scan_ = false;
    bool drm_pending_ = false, drm_pending_full_ = false, drm_started_ = false;
    drm_free::Progress drm_progress_;
    ULONGLONG drm_next_idle_ = 0;
    std::string drm_confirm_; // Folder row waiting for its second "Usuń".
    // Injectable so UI tests never show a modal Windows dialog.
    std::function<std::filesystem::path(HWND)> pick_games_folder_; // Tests only.
    std::function<std::filesystem::path(HWND, const std::filesystem::path&)> pick_sound_folder_; // Tests only.
    void pickMusicFile(); // Motyw muzyczny → Własny plik… (settings.cpp).
    void applyUiSounds(); // Dźwięki interfejsu's set, switches, volume and mute into audio_ (music.cpp).
    std::vector<std::wstring> sound_files_; // Audio files of settings_.sound_folder, as listed in Settings → Dźwięk.
    std::function<std::filesystem::path(HWND)> pick_image_; // Tests only ("Zmień grafikę → Z dysku…").
    std::vector<Game> shortcut_library_, nested_games_;
    std::unordered_map<std::wstring, std::vector<Game>> platform_games_;
    // Wydawcy and Developerzy: each studio's game keys (most games first) and its games by its key
    // (L"publisher:capcom").
    std::array<std::vector<studios::Entry>, studios::role_count> studio_groups_;
    std::unordered_map<std::wstring, std::vector<Game>> studio_games_;
    std::string studio_board_return_;            // The board a studio's library was opened from (Back returns there).
    std::wstring nested_platform_;
    std::vector<SteamCollection> collections_source_, settings_collections_;
    std::unordered_set<uint32_t> excluded_ids_;
    // Asks the Steam worker for a fresh snapshot of the same account (LibraryMessage::refresh).
    // Otherwise the worker sleeps until Steam's files or registry really change.
    std::shared_ptr<WakeSignal> steam_rescan_ = std::make_shared<WakeSignal>();
    // Wakes the PC store watcher (shutdown); it rescans only after a store's data changed.
    std::shared_ptr<WakeSignal> pc_watch_wake_ = std::make_shared<WakeSignal>();
    std::vector<Game> search_results_;
    std::wstring search_shown_query_; // The query search_results_ answer: another one starts from the top.
    std::vector<std::wstring> category_titles_;
    Category private_category_; // Title follows the language in buildShelves().
    LruCache<CachedArt, CachedArtBytes> art_{art_budget};
    std::vector<GameCard> cards_;
    Audio audio_;
    VolumeMonitor volume_monitor_;
    ControllerInput controller_input_;
    // The pad and headset censuses sleep until a device change (or their slow battery refresh).
    std::shared_ptr<WakeSignal> controller_rescan_ = std::make_shared<WakeSignal>();
    std::shared_ptr<WakeSignal> headphones_rescan_ = std::make_shared<WakeSignal>();
    std::function<std::vector<devices::Controller>()> read_controllers_ = enumerateControllers;
    std::function<std::optional<headphones::State>()> read_headphones_ = [] { SystemAudio audio; return audio.headphonesState(); };
    bool headphones_connected_ = false, headphone_image_requested_ = false, headphone_image_ready_ = false;
    std::vector<devices::Controller> connected_pads_;
    size_t connected_controllers_ = 0;
    bool couch_category_pending_ = false;
    std::wstring controller_id_;
    std::wstring controller_name_;
    std::unique_ptr<DeviceService> device_service_;
    device_ui::State device_state_;
    ScreenMode device_return_ = ScreenMode::shelves;
    devices::Panel bluetooth_return_ = devices::Panel::controllers;
    bool bluetooth_from_panel_ = false; // Bluetooth opened from another device panel (Back returns there).
    ULONGLONG next_panel_poll_ = 0;
    // Settings → Dźwięk / Kontrolery: the panel the service shows for them, its latest data and
    // whether one snapshot of that panel arrived; a pending system volume command (its sequence).
    std::optional<devices::Panel> settings_device_panel_;
    devices::Snapshot settings_devices_;
    bool settings_devices_ready_ = false;
    ULONGLONG settings_device_poll_ = 0;
    std::array<uint64_t, 2> settings_volume_pending_{}; // Output, input.
    int audio_drag_column_ = -1;
    uint64_t audio_command_sequence_ = 0;
    std::unordered_set<int> controller_images_;
    std::unordered_set<int> controller_image_requests_;
    Renderer renderer_;
    FrameProfiler profiler_;
    int refresh_hz_ = 0, target_hz_ = 60;
    bool paint_deferred_ = false, frame_painting_ = false, size_move_ = false; // deferPaint()/updateFrame().
    ULONGLONG last_tick_ms_ = 0;
    std::deque<Notification> notifications_;
    std::optional<VolumeNotice> volume_notice_;
    size_t selected_ = 0;
    size_t category_ = 0;
    std::vector<Game> xmb_top_;    // XMB top row: recent games, all, collections, PC stores, consoles, settings.
    std::vector<Game> xmb_recent_games_; // Ostatnio grane's column when shown as one clock tile (xmb_recent_icon).
    size_t xmb_column_ = 0;        // Focused top-row tile.
    int xmb_row_ = -1;             // -1 = the tile itself, otherwise a game in its column.
    std::unordered_map<std::string, int> xmb_rows_; // Remembered column position per xmbKey.
    std::unordered_map<int, std::vector<Game>> xmb_pc_columns_; // A PC platform's column (GameSource), buildXmbPcColumns.
    // Identity of every XMB card (top tile or column game) and Renderer::slotGeneration() after
    // the last rebuildXmb, as flix_slots_: a rebuild over the same list keeps unchanged tiles.
    std::vector<std::string> xmb_card_keys_;
    uint64_t xmb_slots_ = ~uint64_t{0};
    // The same for the default shelves: the shelf's category id and its cards' identities.
    std::string shelf_cards_category_;
    library_view::Options shelf_cards_presentation_; // The library view the kept cards were bound for.
    std::vector<std::string> shelf_card_keys_;
    uint64_t shelf_slots_ = ~uint64_t{0};
    ScreenMode screen_ = ScreenMode::shelves;
    float grid_scroll_ = 0;
    // Siatka's collection tiles: the focused one (-1: the games have the focus), the last one, the pointer's,
    // the row's sideways slide (eased towards its target) and the collection opened from them (Back returns).
    int band_focus_ = -1, band_last_ = 0, band_hover_ = -1;
    // Siatka's collection tiles ride on the games' scroll as the game tiles do: eased towards grid_scroll_
    // at the cards' own rate, so the band and the rows below it move together instead of the band jumping.
    float band_scroll_ = 0;
    float band_slide_ = 0, band_slide_target_ = 0;
    std::string band_return_;
    std::wstring search_query_;
    size_t search_after_ = 0; // Characters after the search field's insertion point.
    size_t searchCaret() const { return search_query_.size() - std::min(search_after_, search_query_.size()); }
    bool search_dirty_ = false;
    std::vector<std::wstring> recent_searches_;
    bool recent_searches_loaded_ = false;
    int recent_search_focus_ = -1; // Row of recent_searches_ under the empty field; -1: none.
    size_t forget_search_ = 0;     // PromptKind::forget_search: the row asked about.
    std::chrono::steady_clock::time_point search_edited_{};
    std::vector<settings_ui::Row> settings_rows_;
    std::string settings_rows_page_; // settingsPage() of settings_rows_.
    settings_ui::State settings_state_;
    bool settings_dirty_ = false;
    bool settings_save_failed_ = false;
    bool settings_dragging_ = false;
    settings_ui::LayoutPreview settings_preview_;
    int settings_hover_row_ = -1;
    int settings_hover_badge_ = -1; // The row whose badge button (Row::reset) the pointer is over.
    using TourState = launcher_state::TourState; // tour_state.hpp
    TourState tour_;
    std::chrono::steady_clock::time_point settings_edited_{};
    bool settingsNeedsConfirm(const settings_ui::Row& row) const;
    std::optional<settings_ui::Id> settings_confirm_id_;
    std::string settings_confirm_key_;
    std::wstring settings_secret_input_;
    size_t settings_secret_caret_ = 0;
    bool settings_secret_selected_ = false;
    bool settings_secret_cancel_ = false; // The key/text dialog's Cancel has the focus (Left), else Save.
    bool settings_secret_browse_ = false; // Import-path dialog: Browse, before Cancel and Save.
    // The innermost page was opened from outside Settings (a game's "Proton / Wine…"): Back from it
    // leaves Settings instead of showing the page's parent.
    bool settings_page_exits_ = false;
#ifndef _WIN32
    // Ustawienia → Proton i Wine (compat_workers.cpp): what workers found and are doing.
    using CompatSettings = launcher_state::CompatSettings; // compat_state.hpp
    CompatSettings compat_;
    // A Steam game's own Proton page (steam_game.cpp).
    launcher_state::SteamGameSettings steam_game_;
    void steamGameLoad();
    void steamGameRows();
    bool steamGameActivate(const settings_ui::Row& row);
    void steamGameApply(steam_game_config::Pending change);
    void steamGameAnswer(int index); // PromptKind::steam_game_save.
    using ProtonDbEntry = launcher_state::ProtonDbEntry;
    std::map<std::string, ProtonDbEntry> protondb_;  // By game key, once fetched.
    std::set<std::string> protondb_requested_;
#endif
    AppSettings settings_;
    LibraryState library_state_;
    std::unique_ptr<LibraryStateWriter> library_writer_;
    library_ui::State library_controls_;
    float library_menu_progress_ = 0, library_views_progress_ = 0; // Filter menu, view drawer.
    float library_dropdown_progress_ = 0; // Independent selector reveal; reversible on a quick close/reopen.
    library_ui::Panel library_panel_shown_ = library_ui::Panel::none; // Last open panel, kept while it fades out.
    // Library search field: typed text is applied a moment later (like the search screen).
    bool library_query_dirty_ = false;
    std::chrono::steady_clock::time_point library_query_edited_{};
    float library_search_progress_ = 0; // The field unfolding under the title.
    // Quick scrolling: when the current run of vertical moves began, the last move, overlay opacity.
    std::chrono::steady_clock::time_point fast_scroll_started_{}, fast_scroll_at_{};
    float fast_scroll_alpha_ = 0;
    // Flix rows: category index, its cards in cards_ and the first column on screen.
    struct FlixRow {
        size_t category = 0;
        size_t begin = 0, count = 0;
        size_t first = 0;
        std::string id; // Category id: a rebuild keeps the row's scroll.
    };
    std::vector<FlixRow> flix_rows_;
    std::vector<uint32_t> flix_card_rows_; // Row of every card.
    size_t flix_row_ = 0;
    // The unfolded tile (flixUnfoldReady): its card and how far it has opened (0..1); a new focus
    // folds it back first. flix_focus_at_: when the focus last moved, the start of the rest.
    size_t flix_unfold_index_ = SIZE_MAX;
    float flix_unfold_ = 0;
    std::chrono::steady_clock::time_point flix_focus_at_{};
    // Renderer::slotGeneration() right after the last rebuildFlix: unchanged means cards_ and the
    // renderer slots are still that Flix list, so the next rebuild can keep its tiles.
    uint64_t flix_slots_ = ~uint64_t{0};
    // Category id -> game key whose background the row's "Wszystkie" tile shows this session.
    std::unordered_map<std::string, std::string> flix_backdrops_;
    std::mt19937 flix_random_{std::random_device{}()};
    // Metro pages: category index, its tiles in cards_ and their page-space extent.
    struct MetroPage {
        size_t category = 0;
        size_t begin = 0, count = 0;
        float left = 0, right = 0;
        std::string id; // Category id: a rebuild keeps the tiles of an unchanged page.
    };
    struct MetroTile {
        metro_layout::Role role = metro_layout::Role::game;
        metro_layout::Rect rect;
        uint32_t page = 0;
    };
    std::vector<MetroPage> metro_pages_;
    std::vector<MetroTile> metro_tiles_; // One per card.
    size_t metro_page_ = 0;
    float metro_scroll_ = 0; // Page-space x shown at metro_layout::left.
    float metro_tab_ = 0;    // Eased page position: the tab strip glides with the pages.
    // The tab strip has the focus (Up from a page's top row): Left/Right change the page,
    // Down, Enter/A and Back return to its remembered tile.
    bool metro_tabs_ = false;
    uint64_t metro_slots_ = ~uint64_t{0}; // As flix_slots_.
    int psfive_action_ = -1; // PSfive: 0 "Graj", 1 "…" under the row; -1 the tiles have the focus.
    int psfive_top_ = -1;    // PSfive: the focused tab, then the Widgets/Menu icons; -1 none.
    bool psfive_more_hover_ = false; // Open overflow once on pointer entry, not again after Esc.
    bool psfive_top_hover_ = false;
    bool library_state_dirty_ = false, library_state_save_failed_ = false;
    bool library_state_readable_ = true;
    bool restore_pending_ = false, library_transition_ = false, pc_initial_ready_ = false;
    ULONGLONG next_library_save_ = 0;
    uint64_t account_ = 0;
    bool metadata_ready_ = true;
    // Ctrl+H for this session: private_category_ is the last category ("private"); its games are
    // on screen legitimately, so hidden-game cleanups leave them alone.
    bool private_shelf_ = false;
    bool scanning_ = true;
    bool runtime_started_ = false;
    bool fullscreen_ = false;
    bool pad_connected_ = false;
    bool volume_initialized_ = false;
    VolumeLevel last_volume_;
    bool enter_held_ = false;
    bool pad_enter_hold_ = false; // enter_held_ was started by A on the pad; its release ends it.
    osk::State keyboard_;
    float keyboard_progress_ = 0; // Slide-in of the on-screen keyboard.
    uint64_t keyboard_erase_repeat_ = 0; // Next repeat of a held B (Backspace).
    bool pad_input_ = false;        // The last button/key came from the pad.
    bool text_field_shown_ = false; // A typing field was active on the previous frame.
    bool menu_open_ = false;
    bool quick_open_ = false;
    float quick_progress_ = 0;
    int quick_selected_ = 0;
    bool category_menu_open_ = false;
    bool category_rail_focus_ = false;
    float category_menu_progress_ = 0;
    float category_highlight_y_ = 0;
    float category_menu_scroll_ = 0;
    int category_cursor_ = 0;
    // Short/hold gestures (src/app/input.cpp). Keyboard TAB = pad Start/Options
    // (friends / audio panel), keyboard Home = pad Guide/PS (menu / power).
    HoldGesture tab_key_, home_key_, pad_start_, pad_guide_;
    // Linux with Steam running: its desktop layout echoes the pad as keys (src/app/pad_key_echo.hpp).
    PadKeyEcho pad_key_echo_;
    ULONGLONG pad_echo_checked_ = 0; // When Steam's process was last looked for.
    bool pad_echo_char_ = false;     // The key just dropped makes a WM_CHAR too (Enter, Tab, Esc…): drop it as well.
    // Power menu: selected row while open, rows offered on this machine.
    std::optional<int> power_menu_;
    std::optional<power_menu::Item> power_confirm_;
    // Its entrance (rising from below as it fades in, as the game menu does): since when it is open.
    bool power_was_open_ = false;
    std::chrono::steady_clock::time_point power_opened_at_{};
    static constexpr float power_entrance_seconds = 0.26f;
    std::vector<power_menu::Item> power_items_;
    MenuKind hud_menu_kind_ = MenuKind::hud;
    int hud_menu_first_ = 0;      // The first row of the window shown.
    bool hud_menu_ = false;       // The layer shows hud_menu_rows_ (the widget's options) instead of power_items_.
    std::vector<HudMenuRow> hud_menu_rows_;
    // Injectable so UI tests never sleep or shut down the machine.
    std::function<std::vector<PowerAction>()> power_actions_ = availablePowerActions;
    std::function<bool(PowerAction)> power_ = performPowerAction;
    bool friends_open_ = false;
    bool friends_loading_ = false;
    float friends_progress_ = 0;
    int friends_scroll_ = 0;
    size_t friends_cursor_ = 0;
    uint32_t friends_generation_ = 0;
    FriendsResult friends_;
    int friends_retries_ = 0; // Asked again after a roster without statuses (Aurelia): twice plainly, then after a reconnect.
    std::chrono::steady_clock::time_point friends_retry_at_{};
    // Drawer dashboard: tiles by default, the Steam friends list after activating its tile.
    bool friends_list_ = false;
    int dashboard_tile_ = 0;
    float dashboard_scroll_ = 0;
    bool dashboard_editing_ = false, dashboard_grabbed_ = false;
    int dashboard_press_source_ = 0, dashboard_pressed_tile_ = -1; // 1 keyboard, 2 pad, 3 mouse.
    uint64_t dashboard_pressed_at_ = 0, dashboard_edit_at_ = 0;
    float dashboard_pointer_x_ = 0, dashboard_pointer_y_ = 0;
    bool dashboard_pointer_release_ = false; // Swallow click-up even after a cancelled overlay drag.
    // Last poll; kept between openings so the tiles never flash empty.
    sensors::Reading sensors_;
    bool discord_running_ = false;
    DiscordBackend discord_;
    // Opcje uruchamiania's switches (launch_flags.cpp): a launch's log and whether it switched HDR
    // on, by gameKey, until its session ends; the display Launchme switched HDR on for (empty: none).
    struct LaunchRun { std::filesystem::path log; bool hdr = false; uint64_t started = 0; };
    std::map<std::string, LaunchRun> launch_runs_;
    std::wstring hdr_device_;
    HdrBackend hdr_;
    unsigned launchFlags(const Game& game) const;
    void setLaunchFlags(const std::string& key, unsigned flags);
    // Before a game starts: its log begun (what starts, with `action` when known), HDR switched on.
    void launchFlagsBegin(const Game& game, const GameAction* action);
    void launchFlagsNote(const std::string& key, std::wstring_view line);
    // Its launch failed or its session ended: the log's last line, HDR back off after the last such game.
    void launchFlagsEnd(const std::string& key, std::wstring_view how);
    std::filesystem::path launchLog(const std::string& key) const;
    // Opcje uruchamiania → Skrypty (launch_scripts.cpp): a game's commands before its launch (waited
    // for), after its start and after its exit (src/platform/launch_scripts.hpp), and their tests.
    const LibraryState::LaunchScripts* launchScripts(const std::string& key) const;
    void setLaunchScripts(const std::string& key, LibraryState::LaunchScripts scripts);
    // Runs one of the game's scripts on a worker; `then` runs on the UI thread once it ended (or was
    // left running), also when there is nothing to run. False: nothing ran (`then` already called).
    bool runLaunchScript(const std::string& key, const std::wstring& name, launch_scripts::Phase phase, std::function<void(Launcher&)> then = {});
    // The game's script before its launch: true when one runs and `then` continues the launch after it.
    bool launchScriptBefore(const Game& game, std::function<void(Launcher&)> then);
    void launchScriptsStarted(const Game& game);        // beginGameSession: after the start; its exit is awaited.
    void launchScriptsEnded(const std::string& key);    // launchFlagsEnd: the session ended.
    void customEditorTab(custom_game_ui::Tab tab);
    void customEditorTestScript(int field);             // "Testuj" beside a script's field.
    LibraryState::LaunchScripts customEditorScripts() const;
    bool customEditorScriptsValid();
    // Opcje uruchamiania → Mody (game_mods.cpp, game_mods_panel.cpp; Windows only): where a game's mods go,
    // its folder's scan (a worker, once per session and after each change), the badges on its page, the
    // panel's rows and the one install or removal at a time; Ustawienia → Uruchamianie → Mody gier.
    std::filesystem::path modsData() const;
    std::optional<GameModsState::Scanned> modTarget(const Game& game) const;
    void requestModScan(const Game& game);
    void forgetModScans(const std::string& key);  // Empty key: every game's.
    void modsScanArrived(const std::string& key);
    std::vector<std::wstring> modBadges(const Game& game); // Empty: none, off, or not scanned yet (asks).
    bool modBadgesShown(const Game& game) const;           // Scanned with a badge, and the badges on.
    std::vector<settings_ui::Row> gameModsSettingsRows() const;
    bool gameModsSettingsToggle(const settings_ui::Row& row);
    bool gameModsSettingsChoose(const settings_ui::Row& row);
    bool gameModsSettingsActivate(const settings_ui::Row& row);
    std::string preferredModMethod(game_mods::Mod mod) const;
    void modsPanelOpen(const Game& game);     // openLaunchEditor: offers the tab when the game has a folder.
    void modsPanelRefresh(bool scan);         // The rows from the last scan (and a new scan when asked).
    std::vector<game_mods::Mod> modsPanelMods() const; // The rows' mods, in order.
    void modsPanelMethod(int step);           // ‹ › on the focused row's method.
    std::vector<std::wstring> modsPanelMethodLabels(int* chosen) const; // The focused row's methods, for its list.
    void modsPanelChooseMethod(int index);
    void modsPanelAction(bool remove);        // Its install/update, or "Usuń" (twice).
    void modsPanelFolder();                   // "Zmień…": another folder for this game's mods.
    void customEditorTabStep(int step);       // LB / RB, Left / Right on a tab: the next tab shown.
    void modsJobDone(uint64_t generation, game_mods::Mod mod, bool remove, game_mods::Outcome outcome);
    GameModsState mods_;
    Game mods_game_; // The panel's game (mods_.key).
    // Tests: the network and the shell of an install (game_mods::defaultServices when empty).
    std::function<game_mods::Services(std::shared_ptr<std::atomic_bool>)> mod_services_;
    bool mods_wait_ = false; // Tests: run the install on the UI thread.
    // Opcje uruchamiania → NFC (src/app/nfc.cpp, src/platform/nfc_reader.hpp): physical NFC cartridges.
    void initializeNfc();
    void shutdownNfc();
    const Game* nfcFindGame(const std::string& key) const;
    std::string nfcTagForGame(const std::string& key) const;
    std::wstring nfcBind(const std::string& key, std::string_view raw_uid);
    void nfcUnbindGame(const std::string& key);
    void nfcPanelOpen(const Game& game);
    void nfcPanelRefresh();
    void nfcPanelTogglePair();
    void nfcPanelUnbind();
    void nfcPanelToggleSuspend();
    void onNfcEvent(nfc::Event event);
    NfcState nfc_;
    nfc::Reader nfc_reader_;
    // Tests: runs a script instead of launch_scripts::run (no PowerShell or shell).
    std::function<launch_scripts::Result(std::wstring command, launch_scripts::Context context)> launch_script_run_;
    bool launch_script_wait_ = false;                   // The script before a launch runs: the launch waits.
    uint64_t script_test_generation_ = 0;
    std::map<std::string, std::wstring> script_sessions_; // Games started here with scripts: gameKey → name.
    // Empty = the real PDH/D3DKMT reader, created on the poll worker. Tests inject a fixture.
    std::function<sensors::Reading()> read_sensors_;
    // Whether the poll worker takes the CPU temperature from MSI Afterburner (AppSettings::cpu_temp_source).
    std::shared_ptr<std::atomic<bool>> afterburner_cpu_ = std::make_shared<std::atomic<bool>>(true);
    // Injectable so UI tests format a fixed moment.
    std::function<SYSTEMTIME()> local_time_ = [] { SYSTEMTIME now{}; GetLocalTime(&now); return now; };
    uint64_t clock_minute_ = 0;   // drawer_clock::minute() of the painted time.
    ULONGLONG clock_check_at_ = 0; // Next GetTickCount64() to compare it with the local time.
    int menu_selected_ = 0;
    // Clock of ambient motion (drift, glow, spinning disc, caret). It only runs while
    // someone watches, so an idle or background launcher stops painting frames and
    // resumes later from the same phase instead of jumping.
    float ambient_time_ = 0;
    std::chrono::steady_clock::time_point last_input_ = std::chrono::steady_clock::now();
    bool input_seen_ = false; // Until the first key, click or pad press the home stays on its first tile, however Recent re-sorts.
    float arrived_ = 0;
    size_t entrance_selected_ = 0; // The focus the tile entrance started with (a move ends the entrance).
    // The next tile wave opens a fresh Tryb TV screen (startup, from the desktop window, a new layout):
    // the PS5-like entrance waits a moment on the bare background first. Other rebuilds (another
    // shelf, a filter) start at once.
    bool entrance_lead_ = true;
    bool psfive_intro_ = false; // Set as the launcher starts (psfiveIntro); gone once played or left.
    float detail_ = 0;
    float menu_progress_ = 0;
    float launch_progress_ = 0;
    float launch_age_ = 0;
    bool pending_launch_ = false;
    Game pending_game_;
    std::string launch_played_key_; // Focused in Recent once the cover animation ends.
    std::string launch_artwork_key_;
    std::optional<std::chrono::steady_clock::time_point> launch_animation_started_;
    std::optional<std::chrono::steady_clock::time_point> launch_animation_ending_; // Its fade-out began.
    bool launch_animation_rested_ = false; // Another window (the game) was in front: it rests behind it.
    std::wstring launch_animation_title_;
    RECT previous_rect_{};
    std::chrono::steady_clock::time_point enter_started_{};
    std::chrono::steady_clock::time_point last_frame_ = std::chrono::steady_clock::now();
    int controller_direction_ = 0;
    bool navigation_edge_ = false;
    int pad_edge_direction_ = 0;
    int nav_direction_ = 0; // Last key/pad move between cards: ±1 horizontal, ±2 vertical.
    ULONGLONG nav_direction_at_ = 0; // GetTickCount64() of that move: mouse focus changes get no glow.
    struct FocusRing {
        Spring x, y, width, height;
        float glow = 0, glow_peak = 1; // glow: 1 → 0 fade; peak: 1 at a list edge, 0.5 for a plain move.
        int glow_direction = 0;
        size_t selected = 0;
        bool valid = false;
    } focus_ring_;
    Spring quick_circle_;
    bool quick_circle_valid_ = false;
    struct SettingsMotion {
        Spring pill_top, pill_bottom, rail_focus, row, scroll, height;
        int category = -1;
        bool valid = false;
    } settings_motion_;
    // Menu highlights (focus_motion.cpp): rows by fractional index, frames by their edges.
    struct IndexGlide { Spring value; bool valid = false; };
    IndexGlide menu_glide_, power_glide_, exit_glide_, library_choice_glide_, switcher_glide_;
    IndexGlide flix_rail_glide_; // Flix → Pasek boczny: the white disc between its icons.
    IndexGlide settings_choice_glide_; // Settings picker highlight.
    IndexGlide library_tab_glide_;     // The library's category tab strip.
    IndexGlide home_tab_glide_;        // Flix's "Pasek kategorii" (Metro's glides with metro_tab_).
    IndexGlide library_flow_;          // Półka: Cover Flow's gliding centre (a fractional card index).
    // Settings picker fade (paint.cpp): open or not at the last paint, when that changed, and the
    // row/tile/choice it showed (drawn while it fades out).
    bool settings_picker_open_ = false;
    uint64_t settings_picker_changed_ = 0;
    int settings_picker_row_ = -1, settings_picker_tile_ = 0, settings_picker_choice_ = 0;
#ifdef LAUNCHME_UI_TEST
    bool picker_motion_for_test_ = false; // Captures show pickers settled unless a test asks for the motion.
    bool screen_motion_for_test_ = false; // Captures show screens settled unless a test asks for the transition.
    bool identify_dialog_for_test_ = false; // Tests of the older Identyfikuj grę dialog (where Edytuj metadane cannot open).
#endif
    static constexpr float screen_transition_duration = 0.35f;
    void beginScreenTransition();
    void syncScreenTransition();
    void snapCardsForTransition();
    ScreenMode transition_screen_ = ScreenMode::shelves;
    float screen_transition_ = 1.0f;
    float wallpaper_zoom_ = 1.0f;
    bool settingsPicking() const;
    struct BoxGlide { SpringBox box; int key = -1; bool valid = false; };
    BoxGlide device_glide_, drawer_glide_, library_row_glide_, library_action_glide_; // Drawer: x relative to the drawer's left edge.
    BoxGlide psfive_action_glide_; // PSfive: the focus frame between "Graj" and "…".
    BoxGlide details_glide_, artwork_glide_; // Szczegóły: the focus between Back, the buttons and the cards; Zmień grafikę: its rail.
    BoxGlide library_bar_glide_, manager_glide_; // Library top bar; the Kolekcje / Wersje dialog.
    BoxGlide editor_glide_; // Dodaj grę / Opcje uruchamiania in Tryb TV.
    BoxGlide meta_glide_, artwork_cell_glide_, aurelia_glide_, band_glide_; // Edytuj metadane, Zmień grafikę's pictures, Aurelia (Tryb TV), the collection tiles.
    BoxGlide downloads_glide_; // Pobierania: Back or a row.
    BoxGlide achievements_glide_; // Osiągnięcia: Back or the focused row.
    BoxGlide psfive_tab_glide_;   // PSfive top bar: active/focused tab glass pill.
    IndexGlide psfive_top_glide_; // PSfive top bar: Search / Settings white disc.
    BoxGlide category_rail_glide_; // Category rail: focused category pill.
    Spring achievements_scroll_glide_;
    bool achievements_scroll_valid_ = false;
    Spring artwork_scroll_glide_;
    bool artwork_scroll_valid_ = false;
    int artwork_scroll_key_ = -1;
    Spring downloads_scroll_glide_;
    bool downloads_scroll_valid_ = false;
    int artwork_hover_cell_ = -1;
    int crop_hover_ = -2;
    int downloads_hover_ = -2;
    std::optional<custom_game_ui::Item> custom_editor_hover_;
    struct PsfiveMenuMotion { Spring row, scroll; bool valid = false; } psfive_menu_motion_;
    Spring psfive_top_opacity_{0.66f};
    Spring friends_scroll_glide_;
    bool friends_scroll_valid_ = false;
    bool friends_back_ = false; // Friends list: Back (top left) has the keyboard/pad focus.
    // Search and Store: Back (top left) has the focus (Up from the first row; with no results the only target).
    bool grid_back_focus_ = false;
    bool searchBackFocused() const { return grid_back_focus_ && (screen_ == ScreenMode::search || screen_ == ScreenMode::store); }
    std::function<void()> boundary_feedback_ = [this] { controller_input_.pulseBoundary(); };
    WORD controller_buttons_ = 0;
    ULONGLONG controller_repeat_ = 0;
    ULONGLONG pad_last_seen_ = 0;
    ULONGLONG mouse_transition_until_ = 0;
    // pointerIdle(): when the mouse last moved and where (client pixels); hidden_ while it is hidden.
    ULONGLONG pointer_moved_at_ = 0;
    float pointer_last_x_ = -1, pointer_last_y_ = -1;
    bool pointer_hidden_ = false;

    // ---- Desktop mode (src/app/desktop.cpp, desktop_window.cpp) ----
    // Off until initialize() reads Settings: the UI tests build a Launcher without it and see Tryb TV.
    bool desktop_mode_ = false;
    struct DesktopDrag {
        enum class Kind { none, card, entry, scrollbar, slider, pane } kind = Kind::none; // pane: its left edge.
        float x0 = 0, y0 = 0, x = 0, y = 0; // Logical (desktop) coordinates.
        bool active = false;                // Past the threshold: a drag, not a click.
        int card = -1, row = -1;            // The pressed card / sidebar row.
        float grab = 0;                     // Scrollbar: where the thumb was taken.
        std::vector<std::string> games;     // Selection keys being carried.
        int drop_row = -1;                  // Sidebar row under the pointer that accepts them.
        float reorder_y = -1;               // Collections: the line where the dragged one would land.
        int reorder_before = -1;            // …before this entry (-1: after the last collection).
    };
    std::vector<desktop_ui::Entry> desktop_entries_;
    std::string desktop_section_ = "all";
    std::array<bool, desktop_ui::group_count> desktop_collapsed_{false, false, true, true, true, true, true}; // Below Ostatnio grane: folded.
    std::array<float, desktop_ui::group_count> desktop_collapse_anim_{};
    bool desktop_collapse_valid_ = false;
    float desktop_narrow_anim_ = 0;   // The sidebar 0 wide … 1 narrow, easing to settings_.desktop_narrow.
    bool desktop_narrow_valid_ = false;
    float desktop_pane_anim_ = 1;     // The pane 0 out … 1 in, easing to desktopPaneOpen().
    bool desktop_pane_valid_ = false;
    int desktop_columns_ = 0;         // The grid's columns last laid out: a change asks for the new posters' art.
    Spring desktop_active_y_;
    bool desktop_active_y_valid_ = false;
    std::string desktop_drop_flash_id_;
    float desktop_drop_flash_ = 0;
    float desktop_refresh_spin_ = 0, desktop_refresh_angle_ = 0;
    std::unordered_map<std::string, float> desktop_mark_pulse_;
    float favorite_pulse_ = 0;
    std::string favorite_pulse_key_;
    std::unordered_map<std::string, float> settings_toggles_;
    std::string settings_toggles_page_;
    std::wstring desktop_query_;
    size_t desktop_caret_ = 0;
    bool desktop_query_dirty_ = false, desktop_search_focus_ = false;
    std::chrono::steady_clock::time_point desktop_query_edited_{};
    float desktop_scroll_ = 0, desktop_scroll_target_ = 0, desktop_scrollbar_ = 0;
    ULONGLONG desktop_scrolled_at_ = 0;
    float desktop_sidebar_scroll_ = 0, desktop_pane_scroll_ = 0;
    int desktop_zone_ = 1, desktop_sidebar_focus_ = -1, desktop_pane_focus_ = 0;
    bool desktop_keyboard_ = false;
    desktop_ui::Hit desktop_hover_, desktop_pressed_;
    ULONGLONG desktop_hover_at_ = 0;
    float desktop_tooltip_ = 0;
    std::optional<desktop_ui::Menu> desktop_menu_;
    bool desktop_downloads_open_ = false;
    std::vector<downloads_ui::Row> desktop_download_rows_;
    std::vector<Game> desktop_download_games_;
    ULONGLONG desktop_downloads_at_ = 0;
    DesktopDrag desktop_drag_;
    std::unordered_set<std::string> desktop_marked_;
    size_t desktop_anchor_ = 0;
    std::vector<std::string> desktop_keys_; // Selection keys of cards_, for rebuilds that keep the art.
    float desktop_request_scroll_ = 0; // Where desktopRequestArt last looked…
    int desktop_scroll_dir_ = 1;       // …and which way the grid went since: the look-ahead side.
    // Games whose poster the disk lane did not find (CoverMessage::cache_miss): their square
    // cover stands in until a download brings the poster.
    std::unordered_set<std::string> desktop_poster_missing_;
    uint64_t desktop_slots_ = ~uint64_t{0};
    std::vector<float> desktop_card_hover_;
    std::string desktop_focus_key_, desktop_restore_key_;
    float desktop_arrived_ = 10;
    bool desktop_max_hover_ = false, desktop_max_pressed_ = false, desktop_window_active_ = true;
    GameDetails desktop_details_;
    std::string desktop_details_key_;
    uint64_t desktop_details_revision_ = ~uint64_t{0};
    bool desktop_details_preview_ = false;
    desktop_ui::Layout desktopLayout() const;
    std::vector<desktop_ui::Tool> desktopTools() const;
    std::vector<desktop_ui::Tool> desktopMoreTools() const; // Behind "…".
    // The right pane shows the selected game: none (an empty section) or its ✕ / a click beside the games hides it.
    bool desktop_pane_closed_ = false;
    // The grid's cells (the view menu): posters, squares or landscape; the art kind each one binds.
    CoverMessage::Kind desktopCellKind() const { // The list shows the square cover beside each name.
        return settings_.desktop_view == 1 || settings_.desktop_view == 3 ? CoverMessage::Kind::cover :
               settings_.desktop_view == 2 ? CoverMessage::Kind::landscape : CoverMessage::Kind::poster;
    }
    // A card's own picture: Kontynuuj grę's tiles (the first desktop_continue_count_ cards) the wide one.
    CoverMessage::Kind desktopCardKind(size_t index) const { return index < desktop_continue_count_ ? CoverMessage::Kind::landscape : desktopCellKind(); }
    bool desktopWantsKind(const std::string& key, CoverMessage::Kind kind) const {
        if (kind == desktopCellKind()) return true;
        for (size_t i = 0; i < desktop_continue_count_ && i < cards_.size(); ++i) if (kind == desktopCardKind(i) && gameKey(cards_[i].game) == key) return true;
        return false;
    }
    void desktopOpenViewMenu();
    void desktopSetView(int view);
    bool desktopPaneOpen() const { return !cards_.empty() && !desktop_pane_closed_; }
    bool desktopPaneShown() const { return !cards_.empty() && (!desktop_pane_closed_ || desktop_pane_anim_ > 0.01f); } // Also while it slides out.
    void desktopOpenToolsMenu();
    // "Jak zacząć" (src/app/getting_started.cpp).
    static int desktopStartCount();
    int desktopStartDone() const;
    bool desktopStartStepDone(int step) const;
    bool desktopStartShown() const;
    std::wstring desktopStartTitle(int step) const;
    void desktopOpenStartMenu();
    void desktopStartPick(int step);
    void startReset();
    std::vector<desktop_ui::MenuItem> desktopGroupItems(const Game& game, int group);
    float desktopScale() const; // Client pixels per desktop DIP.
    void buildDesktopSidebar();
    std::vector<desktop_ui::Row> desktopRows() const;
    int desktopEntryIndex(const std::string& id) const;
    const desktop_ui::Entry* desktopEntry() const;
    std::vector<Game> desktopSource() const;
    std::vector<Game> desktopGames() const;
    void rebuildDesktop(bool preserve_background);
    void desktopShowSection(const std::string& id);
    // The sidebar's new parts (desktop_sidebar.cpp): Znajomi, Profil and the recent games' shortcuts,
    // the headings' cogs into Ustawienia, Kontynuuj grę above Wszystkie gry, and the library's place
    // taken by Ustawienia and Profil beside a live sidebar.
    void desktopPickEntry(const desktop_ui::Entry& entry, bool double_click = false);
    void desktopRevealGame(const std::string& key);   // Its card selected (Wszystkie gry when the section lacks it).
    void desktopOpenFriends();
    void desktopGroupSettings(desktop_ui::Group group);
    std::vector<Game> desktop_recent_games_;          // The last three played: the sidebar's and Kontynuuj grę's.
    int desktopActiveEntry() const;
    bool desktopContinueShown() const;
    void desktopRestoreGroups(); // desktop_collapsed_ from settings_ (a start in the desktop window, a switch to it).
    size_t desktop_continue_count_ = 0; // Kontynuuj grę: how many of cards_ lead as its wide tiles (rebuildDesktop).
    void desktopBindRecentArt();
    void desktopRecentArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image, CropFocus focus = {});
    std::vector<std::string> desktop_recent_keys_;    // The games of Renderer::desktop_recent_'s slots.
    std::vector<std::wstring> desktop_list_played_, desktop_list_playtime_; // The list view's columns (as cards_).
    void desktopListLabels();
    bool desktopPageDocked() const;  // A desktop page in the library's place (not a dialog).
    bool tickDesktopChrome(float dt); // The sidebar's motion (also beside a page).
    float desktopSheetDock() const;  // Its left edge (the sidebar's right), or 0 (Sheet::dock).
    bool profileDocked() const;          // Profil likewise, over the library beside the sidebar.
    desktop_ui::Rect desktopDock() const; // That place, in desktop DIPs.
    void desktopChromeView(desktop_ui::View& view);  // The sidebar and top bar only.
    bool desktopChromeClick(float mouse_x, float mouse_y, bool double_click); // A click on them over Ustawienia or Profil.
    bool desktopChromeMove(float mouse_x, float mouse_y);
    void desktopLeavePage();
    Viewport profileViewport() const;
    std::pair<float, float> profilePoint(float mouse_x, float mouse_y) const;
    void desktopFocus(size_t index, bool reveal = true);
    void desktopRequestArt();
    // The grid's cards around the view, in the order their art is wanted (desktop.cpp).
    struct DesktopArtRange { size_t first = 0, end = 0, keep_first = 0, keep_end = 0; std::vector<size_t> order; };
    DesktopArtRange desktopArtRange() const;
    uint32_t desktopArtEdge() const; // Decode cap for the grid's posters: a cell's width in pixels.
    bool tickDesktop(float dt);
    void desktopView(desktop_ui::View& view);
    const GameDetails& desktopDetails(const Game& game, bool& loading);
    desktop_ui::Hit desktopHit(float x, float y) const;
    void desktopClick(float mouse_x, float mouse_y, bool double_click);
    void desktopMouseMove(float mouse_x, float mouse_y);
    void desktopContextClick(float mouse_x, float mouse_y);
    void desktopActivate(const desktop_ui::Hit& hit);
    void desktopMove(int dx, int dy, bool extend = false);
    void desktopAccept();
    void desktopBack();
    bool desktopCharacter(wchar_t character);
    void desktopApplyQuery();
    void desktopSearchFocus(bool focus);
    void desktopLaunchSelected();
    void desktopPickSelected(); // Enter/A/double click on a card: the default game action (details or launch).
    void desktopScrollBy(float amount);
    void desktopSetPoster(float width);
    void desktopSetPane(int width);   // The pane's width by its edge; 0 automatic.
    void desktopToggleSidebar();      // Wide ↔ narrow (the toggle by the logo).
    void desktopReflow();             // After the grid's width changed: scroll kept, art asked for.
    void desktopToggleMark(size_t index);
    void desktopMarkRange(size_t from, size_t to);
    std::vector<Game> desktopTargets() const;
    std::vector<Game> desktopGamesOf(const std::vector<std::string>& keys) const;
    std::pair<bool, bool> desktopEmptyButtons() const; // The empty grid's primary and secondary buttons.
    void desktopOpenSubmenu(int index);
    // pane: from the pane's "…" beside Graj, so Szczegóły leads instead of Graj.
    void desktopOpenGameMenu(float x, float y, bool keyboard, bool pane = false);
    void desktopOpenSectionMenu(int entry, float x, float y);
    void desktopOpenSortMenu();
    void desktopOpenCollectionsMenu(float x, float y);
    std::vector<desktop_ui::MenuItem> desktopCollectionItems(const std::vector<Game>& games) const;
    void desktopMenuKey(WPARAM key);
    void desktopMenuPick(const desktop_ui::MenuItem& item, bool from_sub);
    void desktopCloseMenu();
    SteamCollection desktopFavorites() const;
    const SteamCollection* desktopCollection(const std::string& id) const;
    void desktopSetMember(const std::vector<Game>& games, const SteamCollection& collection, bool member);
    bool desktopMember(const Game& game, const SteamCollection& collection) const;
    void desktopDrop(const desktop_ui::Entry& entry, const std::vector<std::string>& keys);
    void desktopReorder(const std::string& collection, int before);
    void desktopNewCollection(std::vector<Game> games);
    void desktopCollectionDialog(const std::string& id, library_manager_ui::Page page, bool confirm = false);
    void desktopMoveCollection(const std::string& id, int amount);
    void desktopToolPick(desktop_ui::Tool tool);
    void desktopToggleDownloads();
    void desktopRefreshDownloads();
    std::wstring desktopTooltip(const desktop_ui::Hit& hit) const;
    desktop_ui::Rect desktopTooltipAnchor(const desktop_ui::Hit& hit) const;
    void desktopSaveState();
    void desktopRefreshLibraries(); // F5 and Biblioteka's refresh button (desktop_actions.cpp).
    // Pobierania's "Wyczyść listę": game key → its state when put away (shown again once it changes).
    std::unordered_map<std::string, std::wstring> desktop_cleared_downloads_;
    void openDownloadSource(const Game& game, const downloads_ui::Row& row); // Pobierania's row action (downloads.cpp).
    bool desktopDownloadsClearable() const; // The popover's Wyczyść listę: something is not moving.
    // Text selection in the desktop window's fields (desktop_text.cpp).
    struct DesktopText { std::wstring* text = nullptr; size_t* caret = nullptr; bool* all = nullptr; size_t limit = 0; bool multiline = false; int owner = 0; };
    DesktopText desktopText();
    std::pair<size_t, size_t> desktopTextSelection() const;
    void desktopTextChanged(int owner);
    bool desktopTextKey(WPARAM key);
    void desktopTextBeforeTyping();
    void desktopTextPress(float left, float x, float scale, bool double_click, bool title_font);
    bool desktopTextDrag(float mouse_x);
    void desktopTextRelease();
    const std::wstring* desktop_text_field_ = nullptr;
    size_t desktop_text_anchor_ = std::wstring::npos;
    bool desktop_text_drag_ = false, desktop_text_drag_title_ = false;
    float desktop_text_drag_left_ = 0, desktop_text_drag_scale_ = 1;
    // Edytuj metadane (desktop_metadata.cpp): the player's own title and details over the found ones.
    desktop_ui::MetaView desktop_meta_;
    std::string desktop_meta_key_;
    Game desktop_meta_game_; // The edited game, for its Identyfikuj grę.
    // Edytuj metadane's and Dodaj / Edytuj grę's entrance and exit (0 hidden, 1 shown; eased in tick). A closed
    // one is drawn from its last state (meta_closing_, editor_closing_) until it has faded away.
    float meta_motion_ = 0, editor_motion_ = 0;
    desktop_ui::MetaView meta_closing_;
    ImageBytes meta_closing_poster_;
    custom_game_ui::State editor_closing_;
    ImageBytes editor_closing_poster_;
    ImageBytes metaPoster() const; // The edited game's poster, else its cover (art_).
    mutable metadata::Overrides metadata_overrides_; // Read on first use (metadata_overrides.json).
    mutable bool metadata_loaded_ = false;
    const metadata::Override* metadataOverride(const Game& game) const;
    void applyMetadataTitles(std::vector<Game>& games) const;
    void applyMetadataToIndex(game_index::LibraryGame& item, const Game& game) const;
    void forgetTitleLookups(const std::string& key);
    void refreshTitleLookups(); // Once a start: older title overrides get fresh lookups.
    bool metadata_lookups_checked_ = false;
    void desktopMetaOpen(const Game& game);
    void openMetadata(const Game& game); // Tryb TV.
    void metadataKey(WPARAM key, bool repeated);
    void metadataClick(float x, float y);
    void metadataPointer(float x, float y);
    std::optional<uint32_t> desktopSteamPlaytime(const Game& game) const;
    void desktopMetaClose();
    void desktopMetadataChanged();
    void refreshShownNames(); // Copies the open screens hold (details, a system's games, cards) take the library's names.
    void desktopMetaSave();
    void desktopMetaActivate(int item);
    void desktopMetaInsert(std::wstring_view text);
    void desktopMetaChar(wchar_t character);
    bool desktopMetaKey(WPARAM key);
    // Identyfikuj grę in Edytuj metadane (metadata_find.cpp): the databases' games and the stores' details.
    ArtworkHttp metadata_find_get_ = httpGet; // The sources' transport; UI tests answer it themselves.
    uint32_t metadata_find_generation_ = 0;
    bool metaTextFocused() const { return desktop_meta_.find.open ? desktop_meta_.find.focus == meta_find::item::query : desktop_meta_.focus < desktop_ui::meta_fields; }
    void metaFindOpen(bool direct = false);
    void metaIdentifyOpen(const Game& game); // Edytuj metadane opened on Identyfikuj grę (the game's menu, Szczegóły, Dodaj grę).
    void metaFindClose();
    void metaFindSearch();
    void metaFindResults(uint32_t generation, std::vector<std::pair<int, meta_find::Result>> rows, std::wstring error);
    void metaFindThumbs();
    void metaFindThumb(uint32_t generation, const std::wstring& url, ImageBytes bytes);
    void metaFindApply();
    void metaFindIdentified(IdentifyMessage& message);
    std::wstring identityLabel(const Game& game) const; // Under Identyfikuj grę: "RAWG · Hades", or what is missing.
    void metaFindChoose(int index);
    void metaFindInsert();
    void metaFindActivate(int item);
    void metaFindText(std::wstring_view text);
    void metaFindChar(wchar_t character);
    bool metaFindKey(WPARAM key, bool repeated = false);
    bool metaFindPointer(float x, float y, bool press, bool double_click = false, float scale = 0);
    bool desktopMetaPointer(float mouse_x, float mouse_y, bool press, bool double_click = false);
    // Ctrl+K (desktop_quick.cpp): the quick search over the library window.
    desktop_ui::QuickView desktop_quick_;
    ULONGLONG desktop_quick_blink_ = 0; // Its caret's phase.
    void desktopQuickOpen();
    void desktopQuickClose();
    void desktopQuickUpdate();
    void desktopQuickRun(int index, bool play);
    bool desktopQuickKey(WPARAM key);
    void desktopQuickChar(wchar_t character);
    bool desktopQuickPointer(float mouse_x, float mouse_y, bool press, bool double_click = false);
    void pollJumpList();     // Waiting command run once the library holds its game; the list follows Ostatnio grane.
    std::wstring jump_pending_;
    ULONGLONG jump_pending_since_ = 0, jump_list_checked_ = 0;
    // "play:" commands whose sender waits for the game (finishedPlays): its key, when it was asked
    // (0: the game was not found), whether its session has been seen.
    struct PlayWait { std::wstring command; std::string key; ULONGLONG since = 0; bool seen = false; };
    std::vector<PlayWait> play_waits_;
    std::string jump_list_signature_;
    bool desktopOwnInstall(const Game& game) const; // GOG/Epic installed by the launcher: Anuluj opens its dialog.
    bool desktopStoreKey(WPARAM key); // Sklep: arrows walk the results, Enter, Esc; typing stays with the field.
    void desktopLeaveLibrary(); // A page opens over the library: one last frame of it is kept behind the page.
    // Installations under way now, by game key (Steam's observer, Launchme's GOG/Epic installer, Battle.net):
    // the library's cards keep the copy they were built with.
    std::unordered_map<std::string, Installation> desktopInstallations() const;
    void desktopSyncInstallations(); // Cards and the pane follow them (bar and per cent).
    ULONGLONG desktop_install_sync_ = 0;
    std::vector<Game> desktopFavoriteGames() const; // Ulubione as Tryb TV's shelf shows it.
    // Dialogs of the desktop window (desktop_settings.cpp; src/ui/desktop_sheet.hpp).
    float desktop_sheet_scroll_ = 0, desktop_sheet_scroll_target_ = 0;
    Spring desktop_sheet_nav_;
    int desktop_sheet_nav_screen_ = -1;
    desktop_ui::SheetHit desktop_sheet_hover_, desktop_sheet_pressed_;
    // Ekran główny i kolekcje in the desktop window: a home row pressed with the mouse; dragged past a few
    // pixels it is lifted and follows the pointer, let go it is put down (a plain click opens its page).
    struct { bool armed = false; float y = 0; std::string key; } desktop_row_drag_;
    bool desktop_sheet_keyboard_ = false;
    std::string desktop_sheet_page_;
    int desktop_sheet_row_ = -1;
    ULONGLONG desktop_sheet_caret_ = 0;
    bool desktopSheet() const; // A TV screen shown as a desktop dialog (Ustawienia).
    desktop_ui::settings_sheet::Layout desktopSettingsLayout() const;
    settings_ui::Rect desktopPickerAnchor(const desktop_ui::settings_sheet::Layout& layout) const;
    desktop_ui::SheetHit desktopSettingsHit(float x, float y) const;
    void desktopSettingsClick(float mouse_x, float mouse_y, bool double_click);
    desktop_ui::SheetHit desktopHotspotHit(float x, float y) const; // Szczegóły, Zmień grafikę.
    float desktopSheetViewHeight() const;
    void desktopPageActivate(const desktop_ui::SheetHit& hit, bool double_click);
    void desktopSettingsRelease(float mouse_x, float mouse_y);
    void desktopSettingsActivate(const desktop_ui::SheetHit& hit);
    void desktopSettingsMove(float mouse_x, float mouse_y);
    bool desktopSheetWheel(float mouse_x, float mouse_y, int delta);
    LPCWSTR desktopSheetCursor(float mouse_x, float mouse_y) const;
    bool tickDesktopSheet(float dt);
    std::string desktopSettingsPage() const; // Ustawienia's page key: a new one starts at its top.
    void desktopSheetView(desktop_ui::SheetView& view) const;
    // Tryb TV's dialogs drawn as desktop dialogs (desktop_dialogs.cpp): Kolekcje, Dodaj grę, Zidentyfikuj grę.
    desktop_ui::SheetHit desktop_dialog_hover_;
    ULONGLONG desktop_dialog_caret_ = 0;
    bool desktopModalShown() const;
    desktop_ui::SheetHit desktopModalHit(float mouse_x, float mouse_y) const;
    bool desktopModalClick(float mouse_x, float mouse_y, bool double_click);
    bool desktopModalMove(float mouse_x, float mouse_y);
    LPCWSTR desktopModalCursor(float mouse_x, float mouse_y) const;
    bool tickDesktopDialog();
    // The window (desktop_window.cpp).
    int desktop_strip_hover_ = -1; // Window button hovered over a TV screen in the desktop window.
    float windowDpi() const;
    int windowStripHit(float mouse_x, float mouse_y) const;
    bool windowStripClick(float mouse_x, float mouse_y);
    void applyWindowMode();
    void rememberDesktopWindow();
    RECT desktopWindowRect() const;
    void toggleMaximized();
};
