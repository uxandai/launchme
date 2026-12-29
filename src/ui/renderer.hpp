#pragma once

#include "sparse_slots.hpp"
#include "../model/game_card.hpp"
#include "../i18n/i18n.hpp"
#include "../artwork/animated_image.hpp"
#include "../artwork/text_crop.hpp"
#include "image_decoder.hpp"
#include "swap_chain.hpp"
#include "box3d.hpp"
#include "showcase_layout.hpp"
#include "console3d.hpp"
#include <future>
#include "crt_view.hpp"
#include "crt_filter.hpp"
#include "upscale_filter.hpp"
#include "gpu_bitmap.hpp"
#include "view_context.hpp"
#include "controller_art.hpp"
#include "text_layout_cache.hpp"
#include "psfive_layout.hpp"
#include "game_details_layout.hpp"
#include "quick_menu.hpp"
#include "palette.hpp"
#include "scheme.hpp"
#include "desktop_theme.hpp"
#include "components.hpp"
#include "corners.hpp"
#include "disc_light.hpp"
#include "media_relief.hpp"
#include "avatar.hpp"
#include "package_look.hpp"
#include "../platform/user_config.hpp"
#include "../platform/performance.hpp"
#include "../platform/layered_surface.hpp"

#include <Windows.h>
#include <d2d1.h>
#include <d2d1_1.h>
#include <d2d1_2.h>
#include <dwrite.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#ifdef LAUNCHME_UI_TEST
#include <functional>
#include <future>
#endif
struct ID3D11Device; // Renderer::device3d (Windows; none elsewhere).

struct Viewport {
    float scale = 1;
    float width = 1600;
    float height = 900;
};

namespace achievement_toast { struct View; }

class Renderer {
public:
    bool initialize(HWND hwnd, bool layered = false, bool composition = false);
    bool paintOverlay(const ViewContext& context);
    bool paintHud(const ViewContext& context); // The pinned widgets, small, in a corner of the game's screen.
    bool paintAchievementToast(const achievement_toast::View& toast); // An unlocked achievement over the game.
    void setDrawerStyle(DrawerStyle style) { drawer_style_ = style; }
    void setFontFamily(std::wstring family);
    void setCoverAccent(uint32_t rgb) { cover_accent_ = rgb; }
    std::optional<uint32_t> focusAccent() const; // The focused tile's dominant colour (0x00RRGGBB) once its cover is there.
    void setUiAccent(uint32_t rgb) { ui_accent_ = rgb ? rgb : AppSettings{}.ui_accent_rgb; }
    void setExitColor(uint32_t rgb);
    // Settings → Interfejs → Kolor przycisków: the focused button's fill (0 = the interface accent)
    // and the tint of the others; captions take dark or light ink, whichever contrasts more.
    void setButtonTheme(uint32_t focus_rgb, AppSettings::ButtonIdle idle) { button_rgb_ = focus_rgb; button_idle_ = idle; }
    void setLight(bool light); // The light interface (scheme.hpp).
    bool light() const { return light_; }
    void setDesktopTheme(int theme); // The desktop window's colours (desktop_theme.hpp).
    void setDesktopGlass(bool enabled); // Frosted glass, corner glow and specular rims in desktop mode.
    // Settings → Interfejs → Zaznaczona okładka: an empty band between the focus outline and the picture.
    void setFocusGap(AppSettings::FocusGap gap) { focus_gap_ = gap; }
    // Settings → Interfejs: halo strength (0..2), mutually exclusive outline animations, and optional TV artwork glow.
    void setGlow(float level, bool pulse, bool trace = false, bool art_glow = false) {
        glow_level_ = std::clamp(level, 0.0f, 2.0f); glow_trace_ = trace; glow_pulse_ = pulse && !trace; cover_art_glow_ = art_glow;
    }
    void setGlassSweep(bool on) { glass_sweep_ = on; }
    // Whether the pointer (layout pixels) is where it makes the disc or cartridge on screen lean: worth a new frame.
    bool medalNear(float x, float y) const {
        return medal_spot_.frame && medal_spot_.frame + 1 >= frame_seq_ && std::hypot(x - medal_spot_.x, y - medal_spot_.y) < medal_spot_.reach;
    }
    // Settings → Interfejs → Siatka na tle: strength of the dot grid over background video (0..1).
    void setBackgroundGrid(float level, AppSettings::GridStyle style = AppSettings::GridStyle::dots) {
        background_grid_ = std::clamp(level, 0.0f, 1.0f); background_grid_style_ = style;
    }
    void setWallpaperUpscale(bool enabled) { wallpaper_upscale_ = enabled; if (!enabled) sharpened_ = {}; }
    // Tła gier: the whole picture instead of a cropped one, and how clear it is (AppSettings::artwork_clarity).
    // `zoom`: AppSettings::artwork_zoom, percent.
    void setArtworkFit(AppSettings::ArtworkFit fit, float clarity, AppSettings::BackdropFade fade = AppSettings::BackdropFade::bottom, int zoom = 100) {
        artwork_fit_ = fit; artwork_clarity_ = std::clamp(clarity, 0.0f, 1.0f); backdrop_fade_mode_ = fade;
        artwork_zoom_ = static_cast<float>(std::clamp(zoom, 100, 150)) / 100.0f;
    }
    void companionPicturesChanged(); // Her pictures were downloaded or updated: looked up again.
    void setTileShape(AppSettings::TileShape shape) { tile_shape_ = shape; }
    // Dostosuj wygląd → Inne → Filtr CRT (Tryb TV only): the whole frame through crt_filter.cpp.
    void setCrt(const crt_view::Settings& crt) { crt_ = crt; }
    // The phosphor still fading after the last change: the frame loop keeps painting; crtGlowFrame()
    // marks the next frame as only that (it does not start the glow again).
    bool crtGlowing() const;
    void crtGlowFrame() { crt_glow_only_ = true; }
    void setPanelBorders(bool enabled) { panel_borders_ = enabled; }
    // Settings → Interfejs → Efekt szkła: 0 = solid panels, 1 = the strongest frosted glass.
    void setGlass(float level) { glass_level_ = std::clamp(level, 0.0f, 1.0f); }
    void setGlassColour(uint32_t rgb, float level) { glass_colour_ = rgb; glass_colour_level_ = std::clamp(level, 0.0f, 1.0f); } // Odcień szkła; 0: none.
    // System → Wydajność → Efekty wysokiej jakości (Windows only): Gaussian shadows, a quality blur with more
    // colour under the glass and blurred focus glows (src/ui/effects_renderer.cpp).
    void setHighQualityEffects(bool enabled) {
#ifdef _WIN32
        hq_effects_ = enabled;
#else
        (void)enabled;
#endif
    }
    void setConsoleColors(bool enabled) { console_colors_ = enabled; }
    void resize();
    // Desktop mode (src/ui/desktop_*renderer.cpp): its library is laid out in DIPs at the window's DPI
    // (a responsive layout) instead of on the 1600 × 900 TV canvas. desktopViewport() is that
    // viewport whatever the current screen (hit tests between two frames).
    void setDesktopViewport(bool desktop) { if (desktop_viewport_ != desktop) { desktop_viewport_ = desktop; updateViewport(); } }
    // Tryb TV on a handheld's small screen (Steam Deck 1280x800): the layout on a 1280x720 canvas
    // instead of 1600x900, scaling covers and controls 25% larger while keeping TV text at 1.0x.
    void setHandheld(bool handheld);
    // Tryb TV's larger text: a smaller canvas (everything grows) and letters a little larger still.
    void setTextSize(int size);
    bool handheld() const { return handheld_; }
    Viewport desktopViewport() const;
    // As drawn last: the pane's content height and its collection chips, "+" chip, rating link and
    // achievements number (empty when the game has none: nothing to open).
    float desktopPaneHeight() const { return desktop_pane_height_; }
    const std::vector<settings_ui::Rect>& desktopChips() const { return desktop_chips_; }
    const std::vector<settings_ui::Rect>& desktopFilterChips() const { return desktop_filter_chips_; }
    settings_ui::Rect desktopChipAdd() const { return desktop_chip_add_; }
    const std::vector<settings_ui::Rect>& desktopPluginChips() const { return desktop_plugin_chips_; }
    float detailPillWidth(const std::wstring& label, bool icon); // Szczegóły: a plugin's pill among the buttons.
    settings_ui::Rect desktopRating() const { return desktop_rating_; }
    settings_ui::Rect desktopProtonDb() const { return desktop_protondb_; }
    settings_ui::Rect desktopHardware() const { return desktop_hardware_; }
    const std::array<settings_ui::Rect, 2>& desktopSections() const { return desktop_sections_; }
    // The pane's Developer and Wydawca values: a click shows that studio's games.
    const std::array<settings_ui::Rect, 2>& desktopStudios() const { return desktop_studios_; }
    settings_ui::Rect desktopAchievements() const { return desktop_achievements_; }
    settings_ui::Rect desktopBackup() const { return desktop_backup_; } // The pane's Ludusavi line, as last drawn.
    settings_ui::Rect desktopAutoBackup() const { return desktop_auto_backup_; } // And its switch.
    settings_ui::Rect desktopCloud() const { return desktop_cloud_; } // The pane's cloud saves (Aurelia), as last drawn.
    // Desktop dialogs measured while drawn: their controls (topmost last) and content height.
    const std::vector<desktop_ui::SheetHotspot>& desktopHotspots() const { return desktop_hotspots_; }
    // Tryb TV's dialogs drawn as desktop dialogs in the last frame (Kolekcje, Dodaj grę, Zidentyfikuj
    // grę): which one, and its controls in desktop DIPs (desktop_dialogs_renderer.cpp).
    desktop_ui::DialogKind desktopModal() const { return desktop_modal_; }
    // Tryb TV's Urządzenia, kadrowanie and plugin pages inside a desktop sheet: their canvas, and the
    // sheet body's top-left corner in client pixels (the launcher maps the pointer through it).
    Viewport desktopEmbedViewport() const;
    D2D1_POINT_2F desktopEmbedOrigin() const;
    settings_ui::Rect desktopEmbedArea() const;
    const std::vector<desktop_ui::SheetHotspot>& desktopModalHotspots() const { return desktop_modal_hotspots_; }
    float desktopSheetHeight() const { return desktop_sheet_height_; }
    void armDesktopBackdrop() { desktop_backdrop_armed_ = true; } // The next library frame is kept.
    bool hasDesktopBackdrop() const { return desktop_backdrop_ && desktop_backdrop_fresh_; }
    bool hasEditorScene() const { return editor_scene_ != nullptr; }
    // The caret index nearest to x (DIPs from where the text starts) in a desktop field's text.
    size_t desktopCaretAt(const std::wstring& value, float x, bool title_font);
    void resetCovers(size_t count, bool preserve_background = true);
    // Keeps the first `keep` cards' bitmaps (XMB top row) and clears the rest, so a column
    // change does not decode the whole row again.
    void keepCovers(size_t keep, size_t count);
    // A rebuilt card list over the same screen: slot i takes over old slot from[i] (out of range =
    // empty), so unchanged tiles keep their decoded art instead of fading in one by one again.
    void leaveCard(const GameCard& card, size_t index); // Gone from the row: it fades where it stood. Before remapCovers.
    void remapCovers(const std::vector<size_t>& from, bool preserve_background = true);
    // Changes with every reset/keep/remap: equal values mean the slots still belong to the same list.
    uint64_t slotGeneration() const { return slot_generation_; }
    // Artwork setters share the caller's encoded buffer (ImageBytes); the vector overloads
    // take ownership of a buffer nobody else keeps.
    // 2x2 preview inside an XMB collection tile.
    void setTileThumbnail(size_t index, int slot, ImageBytes pixels, CropFocus focus);
    void setTileThumbnail(size_t index, int slot, std::vector<uint8_t> pixels, CropFocus focus) { setTileThumbnail(index, slot, shareImage(std::move(pixels)), focus); }
    bool hasTileThumbnail(size_t index, int slot) const {
        return index < tile_thumbnails_.size() && slot >= 0 && slot < 4 && tile_thumbnails_[index][slot].loaded();
    }
    // `short_edge`: the decode cap (0: the default for covers and posters, 1024 px). The desktop
    // grid asks for its cell size; the same bytes asked for at another size decode again while
    // the shown bitmap stays until the new one is uploaded.
    void setCover(size_t index, ImageBytes pixels, CropFocus focus, uint32_t short_edge = 0);
    void setCover(size_t index, std::vector<uint8_t> pixels, CropFocus focus) { setCover(index, shareImage(std::move(pixels)), focus); }
    // Desktop grid: decodes and uploads of this card's poster/cover come in `rank` order (lower
    // first; 0 is every other image); see DecodeTicket::priority.
    void rankArt(size_t index, int rank);
    // A card's poster or cover bitmap is on screen-ready (uploaded), and the pixel bytes of both.
    bool artShown(size_t index) const {
        return (index < posters_.size() && posters_[index].bitmap) || (index < covers_.size() && covers_[index].bitmap);
    }
    size_t artBytes(size_t index) const;
    void setCoverFocus(size_t index, CropFocus focus) { if (index < covers_.size()) covers_[index].focus = focus; }
    // System → Wydajność → Tryb niskiego zużycia RAM (AppSettings::low_memory): card art is decoded at
    // the size it is drawn (and again larger when drawn larger), and covers, posters, logos and discs let
    // their encoded bytes go once uploaded (the launcher's cache or the disk has them). block_compress
    // (AppSettings::texture_compression): opaque art goes to the GPU as BC1 blocks and logos as BC3 where
    // the device samples them; backgrounds only in the low memory mode (smooth gradients over the whole
    // screen show BC1's steps most). From the next decode on.
    void setLowMemory(bool enabled, bool block_compress = false) { low_memory_ = enabled; block_compress_ = block_compress; limitTextureMemory(); }
    bool lowMemory() const { return low_memory_; }
    // Compressed art kept on disk in this folder (texture_cache.hpp; empty: none).
    void setTextureCache(const std::filesystem::path& folder) { decoder_.useTextureCache(folder, texture_cache_budget); }
    // Behind a game (src/app/memory.cpp): Direct2D's caches and the driver's temporary allocations go
    // back; the bitmaps stay (the low memory mode releases those too, releaseGraphics).
    void trimGraphics();
    void trimIdle(); // Nobody has touched it for a while: what the last screens left on the graphics card goes, once.
    // Game videos straight on the GPU (game_video.cpp, Windows): the window's Direct3D 11 device
    // (null without the swap chain target, or with LAUNCHME_VIDEO_GPU=0), a BGRA texture of this size
    // the next frame is drawn into, and that frame shown once it is there. Linux copies frames
    // (setVideoFrame). deviceGeneration() changes with every new device. The wallpaper's and the
    // startup video's frames come the same way, each into a texture of its own (VideoSlot).
    enum class VideoSlot { game, wallpaper, boot, preview };
    void* videoDevice();
    void* videoTexture(uint32_t width, uint32_t height, VideoSlot slot = VideoSlot::game);
    void showVideoTexture(VideoSlot slot = VideoSlot::game);
    uint64_t deviceGeneration() const { return device_generation_; }
    // The launcher waits behind a game: every device resource goes (bitmaps, brushes, the Direct2D
    // target and with it its GPU device), and so do the card art slots and cached text layouts. The
    // next paint makes the target again; takeArtLost() then asks the launcher to bind the art again.
    void releaseGraphics();
    // Card art slots emptied since the last call (releaseGraphics, or a slot whose bytes were let go
    // and whose bitmap went with the device): the launcher binds them again from its cache or disk.
    bool takeArtLost() { const bool lost = art_lost_; art_lost_ = false; return lost; }
    // A card's background picture given back (low memory: only the focused card's neighbours keep one).
    void releaseHero(size_t index) { heroes_.drop(index); }
    // A card's cover, poster or disc still holds its encoded bytes (waiting for its decode or upload).
    bool artPending(size_t index) const;
    // True once bytes were handed over; the bitmap itself may still be decoding.
    bool hasCover(size_t index) const { return index < covers_.size() && covers_[index].loaded(); }
    // Drops a card's cover bitmap and bytes (a grid card scrolled far away); set again to show it.
    void releaseCover(size_t index) { covers_.drop(index); }
    void releasePreview(size_t index) { heroes_.drop(index); logos_.drop(index); }
    // The cards with a picture of any kind, each once: what a long library lets go is looked for among these.
    void usedCards(std::vector<uint32_t>& cards) const;
    void setUploadBudget(int hz, bool moving); // Of the frames from now on.
    size_t pictureSlots() const { return covers_.live() + logos_.live() + heroes_.live() + posters_.live() + discs_.live() + tile_thumbnails_.live() * 4; }
    // Flix artwork per card (src/ui/flix_renderer.cpp): the vertical poster, or in the first
    // row the landscape capsule (a background image stands in until it arrives).
    // `focus`: where a crop keeps its subject (the desktop grid's squares draw the cover here, cropped as Tryb TV does).
    void setPoster(size_t index, ImageBytes pixels, uint32_t short_edge = 0, CropFocus focus = {});
    bool hasPoster(size_t index) const { return index < posters_.size() && posters_[index].loaded(); }
    CropFocus posterFocus(size_t index) const { return index < posters_.size() ? posters_[index].focus : CropFocus{}; }
    CropFocus desktopRecentFocus(size_t slot) const { return slot < desktop_recent_.size() ? desktop_recent_[slot].focus : CropFocus{}; }
    void releasePoster(size_t index) { posters_.drop(index); }
    void setDisc(size_t index, ImageBytes pixels);
    void setLaunchArt(ImageBytes picture, CropFocus focus, ImageBytes disc); // The launch screen's own copies: a card's may be of another shape.
    // Big Box (big_box_renderer.cpp): the back of its box, by game; the manual's
    // pages (a few kept, the farthest from the newest let go).
    void setCaseFront(const std::string& key, ImageBytes pixels); // The real box's front (box_scans.hpp).
    void setCaseBack(const std::string& key, ImageBytes pixels);
    // A scan given to it for that game is not a picture yet.
    bool caseScansDecoding(const std::string& key) const;
    void setCaseSide(const std::string& key, ImageBytes pixels); // The spine's scan (box-2D-side).
    // Gablota: the card whose name is under a point, the button there (0 Graj, 1 "…"), and where a button stands.
    int showcaseRowAt(float x, float y) const;
    int showcaseActionAt(float x, float y) const;
    std::optional<settings_ui::Rect> showcaseActionRect(int action) const;
    void setCaseMedium(const std::string& key, ImageBytes pixels, std::optional<media_relief::Tint> shell); // Its cartridge's sticker, or its disc (medium_scan.hpp).
    void setManualPage(int page, ImageBytes pixels);
    void clearManualPages();
    bool hasManualPage(int page) const;
    bool hasDisc(size_t index) const { return index < discs_.size() && discs_[index].loaded(); }
    void releaseDisc(size_t index) { discs_.drop(index); }
    // Przegląd: the focused game's vertical poster in the panel; empty bytes clear it.
    void setPlatformCover(size_t index, ImageBytes pixels);
    void setPlatformCover(size_t index, std::vector<uint8_t> pixels) { setPlatformCover(index, shareImage(std::move(pixels))); }
    void setLogo(size_t index, ImageBytes pixels);
    void setLogo(size_t index, std::vector<uint8_t> pixels) { setLogo(index, shareImage(std::move(pixels))); }
    // focus: the part of the background a screen of another shape shows (background_focus.hpp).
    void setHero(size_t index, ImageBytes pixels, HeroTone tone = HeroTone::full, bool force = false, CropFocus focus = {});
    void setHero(size_t index, std::vector<uint8_t> pixels, HeroTone tone = HeroTone::full, bool force = false, CropFocus focus = {}) {
        setHero(index, shareImage(std::move(pixels)), tone, force, focus);
    }
    // The crop editor moves the focus of the background shown (no new decode).
    void setHeroFocus(size_t index, CropFocus focus);
    // Game video over the focused game's background (src/app/game_video.cpp): BGRA frames,
    // stride width * 4. It fades in over the picture; clearVideo removes it at once.
    void setVideoFrame(const uint8_t* bgra, uint32_t width, uint32_t height);
    void clearVideo();
    // Interfejs → Tapeta (wallpaper_renderer.cpp): the picture (null removes it), the video's
    // frames, where it shows, and whether the last frame drew it.
    void setWallpaperImage(ImageBytes pixels);
    void setSignInImage(ImageBytes pixels); // "Kto gra?": the pointed person's wallpaper (a video: the preview's frames).
    bool signInImageReady() const { return sign_in_picture_.bitmap || wallpaper_preview_video_; }
    void setWallpaperFrame(const uint8_t* bgra, uint32_t width, uint32_t height, bool preview = false);
    void clearWallpaperVideo(bool preview = false);
    void setWallpaperPlaces(bool menus, bool artwork, bool tiles);
    bool wallpaperVisible() const { return wallpaper_drawn_; }
    bool hasWallpaperVideo() const { return wallpaper_video_ != nullptr; }
    bool hasWallpaper() const;
    // Interfejs → Start → Wideo startowe (src/app/boot_video.cpp): full-screen startup animation.
    void setBootVideoFrame(const uint8_t* bgra, uint32_t width, uint32_t height);
    void clearBootVideo();
    bool hasBootVideoFrame() const { return boot_video_ != nullptr; }
    // Metro's light theme (Opcje układu → Jasny motyw): a white page with dark text.
    void setMetroLight(bool light) { metro_light_ = light; }
    // PSfive's details under the row (psfive_details_renderer.cpp): screenshots, similar games'
    // covers and the screenshot shown full screen.
    void resetPsfiveDetails(size_t shots, size_t similar);
    void setPsfiveShot(size_t index, ImageBytes pixels);
    void setPsfiveSimilar(size_t index, ImageBytes pixels, CropFocus focus = {});
    bool hasPsfiveSimilar(size_t index) const;
    void setPsfiveShotFull(ImageBytes pixels);
    bool videoShown() const { return video_bitmap_ != nullptr; }
    bool marqueeActive() const { return marquee_active_; } // The last frame had a gliding name (fadingLine): paint the next one too.
    float videoFade() const; // 0..1: the playing video's 600 ms fade-in (0 without one).
    // The playing video cover-fitted into `rect` (clipped to clip when given), faded in; false when none shows.
    bool drawVideoIn(D2D1_RECT_F rect, ID2D1Geometry* clip, float opacity);
    void setFriendAvatar(uint64_t id, std::vector<uint8_t> pixels);
    void clearFriendAvatars();
    void resetPluginThumbnails(size_t count) { plugin_thumbnails_.clear(); plugin_thumbnails_.resize(count); }
    void setPluginThumbnail(size_t index, ImageBytes pixels, CropFocus focus);
    void resetGlanceThumbnails(size_t count) { glance_thumbnails_.clear(); glance_thumbnails_.resize(count); }
    void setGlanceThumbnail(size_t index, ImageBytes pixels);
    void resetScreenshotThumbnails(size_t count) { screenshot_thumbs_.clear(); screenshot_thumbs_.resize(count); screenshots_first_ = 0; screenshots_last_ = -1; }
    void releaseScreenshotThumbnail(size_t index) { if (index < screenshot_thumbs_.size()) screenshot_thumbs_[index] = {}; }
    // The first and last tile the last frame drew (the last before the first: none yet).
    std::pair<int, int> screenshotsShown() const { return {screenshots_first_, screenshots_last_}; }
    void setScreenshotThumbnail(size_t index, ImageBytes pixels);
    D2D1_SIZE_U screenshotThumbnailSize(size_t index) const { return index < screenshot_thumbs_.size() && screenshot_thumbs_[index].bitmap ? screenshot_thumbs_[index].bitmap->GetPixelSize() : D2D1_SIZE_U{0, 0}; }
    void resetScreenshotGroupCovers(size_t count) { screenshot_group_covers_.clear(); screenshot_group_covers_.resize(count); }
    void setScreenshotGroupCover(size_t index, ImageBytes pixels, CropFocus focus = {});
    void setScreenshotFull(ImageBytes pixels);
    void clearScreenshotFull() { screenshot_full_ = {}; }
    void setScreenshotFrame(const uint8_t* bgra, uint32_t width, uint32_t height); // Of the clip in the viewer.
    void measureGlance(glance_ui::State& state);
    const glance_ui::Grid& glanceGrid() const { return glance_grid_; } // The desktop window's.
    // Tryb TV's rows with tags (Pluginy): Row::lines from the description's wrapped length at the
    // row's text width, so the row grows to hold it above its tags. The desktop window and thin
    // rows keep the default (their descriptions end with an ellipsis).
    void fitSettingsDescriptions(std::vector<settings_ui::Row>& rows, const settings_ui::State& state, bool desktop);
    // Profil's pictures (src/ui/profile_renderer.cpp): the player's, game covers, achievement icons.
    void resetProfileImages(size_t count) { profile_images_.clear(); profile_images_.resize(count); }
    // Desktop mode's recent games (Launcher::desktopBindRecentArt): 0-2 square covers, 3-5 landscape pictures.
    void setDesktopRecent(size_t slot, ImageBytes pixels, CropFocus focus = {}); // A square cover: its crop, as the grid's.
    void clearDesktopRecent(size_t slot) { if (slot < desktop_recent_.size()) desktop_recent_[slot] = {}; }
    void setProfileImage(size_t index, ImageBytes pixels);
    void resetRecapImages(size_t count); // Podsumowanie's games.
    void setRecapImage(size_t index, ImageBytes pixels);
    // The film's frames drawn with the last paint, BGRA at recap_ui's canvas size; nullopt when they cannot be read.
    std::optional<std::vector<std::vector<uint8_t>>> takeRecapFilm();
    bool profileImage(size_t index) const { return index < profile_images_.size() && profile_images_[index].loaded(); }
    // Recompy's screen (src/ui/recomps_renderer.cpp): the open game's cover, key art and logo.
    void resetRecompImages(size_t count) { recomp_images_.clear(); recomp_images_.resize(count); }
    void setRecompImage(size_t index, ImageBytes pixels);
    void setInstallArt(const std::string& key, const ImageBytes& pixels, const ImageBytes& scan); // Null: none (yet). `scan`: the disc's real print.
    // Storage Manager game cover thumbnails (src/app/storage.cpp).
    void resetStorageCovers(size_t count) { storage_covers_.clear(); storage_covers_.resize(count); }
    void setStorageCover(size_t index, ImageBytes pixels);
    // Soundtrack Player album/game cover & backdrop slots (src/app/music_player.cpp).
    void resetMusicCovers(size_t count) { music_covers_.clear(); music_covers_.resize(count); }
    void setMusicCover(size_t index, ImageBytes pixels, CropFocus focus = {}, uint32_t short_edge = 512);
    std::pair<ImageBytes, CropFocus> musicCover(int index) const { // Its picture as it came, for another renderer or a larger place.
        if (index < 0 || static_cast<size_t>(index) >= music_covers_.size()) return {};
        const auto& cover = music_covers_[static_cast<size_t>(index)];
        return {cover.encoded(), cover.focus};
    }
    bool hasMusicCover(size_t index) const { return index < music_covers_.size() && music_covers_[index].loaded(); }
    void setTileBackdrop(ImageBytes bytes);
    void setPlatformBadge(const std::wstring& platform, std::vector<uint8_t> pixels);
    // The same badge as `from` has (the Guide overlay's renderer gets the controller photos of the main one).
    void shareBadge(const Renderer& from, const std::wstring& key);
    void resetArtworkThumbnails(size_t count);
    void growArtworkThumbnails(size_t count); // A further page: the pictures there stay.
    void releaseArtworkThumbnail(size_t index);
    // The file picker's image preview (src/ui/file_browser_renderer.cpp); empty bytes clear it.
    void setFileBrowserPreview(std::vector<uint8_t> bytes);
    void resetFileThumbnails(size_t count);
    void setFileThumbnail(size_t index, std::vector<uint8_t> bytes);
    void keepFileThumbnails(size_t first, size_t last, std::vector<bool>& asked); // The others are let go, to be asked for again.
    // Dodaj / Edytuj grę: its poster still decoding (the launcher paints until it shows).
    bool customPosterPending() const {
        if (custom_poster_.loaded() && !custom_poster_.bitmap) return true;
        for (const auto& slot : props_art_) if (slot.loaded() && !slot.bitmap) return true;
        return false;
    }
    bool dialogImagesPending() const {
        if (meta_poster_.loaded() && !meta_poster_.bitmap) return true;
        for (const auto& image : find_thumbs_) if (image.loaded() && !image.bitmap) return true;
        return false;
    }
    void setArtworkThumbnail(size_t index, ImageBytes bytes, bool logo);
    void setArtworkThumbnail(size_t index, std::vector<uint8_t> bytes, bool logo) {
        setArtworkThumbnail(index, bytes.empty() ? ImageBytes{} : shareImage(std::move(bytes)), logo);
    }
    // Zmień grafikę: an animated asset's tile plays its short loop in place of a still
    // (animated_art_renderer.cpp); artworkAnimationDue tells the launcher a tile's next frame is due.
    void setArtworkThumbnailAnimation(size_t index, std::shared_ptr<const animated_image::Frames> frames);
    bool artworkAnimationDue() const;
    // A card's animated artwork (src/app/animated_art.cpp): its frames stand in for the still `still`
    // in card `index`'s cover, poster or background slot holding it, until clearAnimatedArt puts the
    // still back. animatedArtSize: that slot's bitmap size (0 x 0 while none holds the still).
    D2D1_SIZE_U animatedArtSize(size_t index, const ImageBytes& still) const;
    bool setAnimatedArtFrame(size_t index, const ImageBytes& still, const uint8_t* pixels, uint32_t width, uint32_t height);
    void clearAnimatedArt();
    bool animatedArtShown() const;
    // Screensaver (src/ui/screensaver_renderer.cpp): three image slots, decoded off the UI thread.
    static constexpr int screensaver_slots = 3;
    enum class SlotState { empty, pending, ready, failed };
    void setScreensaverImage(int slot, std::vector<uint8_t> bytes, bool hero, CropFocus focus = {});
    void clearScreensaver();
    SlotState screensaverSlot(int slot) const;
    // True when the last game box was drawn in perspective (ID2D1DeviceContext), false for the flat fallback.
    bool perspectiveBoxes() const { return perspective_boxes_; }
    void paint(const std::vector<GameCard>& cards, size_t selected, bool scanning,
               float elapsed, float detail, const ViewContext& context);
    Viewport viewport() const { return viewport_; }
    Viewport desktopModalViewport() const; // Tryb TV's dialogs over desktop pages: a compact canvas.
    int noticeHit(float x, float y) const { // The toast's button there; -1 none.
        for (size_t i = 0; i < notification_buttons_.size(); ++i)
            if (const auto& r = notification_buttons_[i]; x >= r.left && x < r.right && y >= r.top && y < r.bottom) return static_cast<int>(i);
        return -1;
    }
    // The achievements row of the last painted details screen (empty without one), for hit tests.
    settings_ui::Rect detailsAchievements() const { return details_achievements_; }
    settings_ui::Rect detailsComparison() const { return details_comparison_; }
    settings_ui::Rect ratingLink() const { return rating_link_; }
    // Towarzyszka: her home bubble as last painted (clicks open the chat) and how far her chat scrolls.
    // The stars of a plugin page's rating row as drawn, in the page's units; empty when none is.
    struct RatingStars {
        settings_ui::Rect box{};
        int row = -1;
        // Halves, 0..10, at x: left of the first star none.
        int at(float x) const { return box.right <= box.left ? 0 : std::clamp(static_cast<int>(std::ceil((x - box.left) / (box.right - box.left) * 10)), 0, 10); }
    };
    const RatingStars& ratingStars() const { return rating_stars_; }
    settings_ui::Rect companionBubble() const { return companion_bubble_; }
    float companionScrollLimit() const { return companion_scroll_limit_; }
    // Her photo in the chat's log as last painted (its visible part; empty when none is in view): a click enlarges it.
    settings_ui::Rect companionPhoto() const { return companion_photo_rect_; }
    // The visible glyph rectangles from the last frame, including wrapped titles.
    std::wstring companionLinkAt(float x, float y) const {
        for (const auto& link : companion_links_) if (link.rect.contains(x, y)) return link.title;
        return {};
    }
    std::wstring companionVideoAt(float x, float y) const {
        for (const auto& link : companion_videos_) if (link.rect.contains(x, y)) return link.title;
        return {};
    }
    // The Metro tab under a point of the last painted home screen; -1: none.
    int metroTabAt(float x, float y) const {
        for (size_t i = 0; i < metro_tab_rects_.size(); ++i) if (metro_tab_rects_[i].contains(x, y)) return static_cast<int>(i);
        return -1;
    }
    // The PSfive tab under a point of the last painted home screen; -1: none.
    void armScene(bool on = true) { keep_scene_armed_ = on; } // The next frame is kept for Szczegóły w oknie.
    int finderChip(float x, float y) const { // Szukaj: the group under the pointer.
        for (size_t i = 0; i < finder_chips_.size(); ++i) if (finder_chips_[i].contains(x, y)) return static_cast<int>(i);
        return -1;
    }
    int psfiveTabAt(float x, float y) const {
        for (size_t i = 0; i < psfive_tab_rects_.size(); ++i) if (psfive_tab_rects_[i].contains(x, y)) return static_cast<int>(i);
        return -1;
    }
    std::optional<settings_ui::Rect> psfiveTabRect(int index) const {
        if (index < 0 || static_cast<size_t>(index) >= psfive_tab_rects_.size()) return std::nullopt;
        const auto& r = psfive_tab_rects_[static_cast<size_t>(index)];
        if (r.right <= r.left) return std::nullopt;
        return r;
    }
    psfive_layout::MoreMenu psfiveMoreMenu(size_t categories, size_t first = psfive_layout::visible_tabs) const {
        const float left = psfive_tab_rects_.size() > first ? psfive_tab_rects_[first].left : psfive_layout::tabs_left;
        return {viewport_.width, viewport_.height, categories, left, first};
    }
    // Images are still decoding or fading in; the frame loop should keep painting.
    // The composed overlay (OverlayWindow) could not be made, or its frames keep being refused: nothing of it is seen.
    bool compositionFailed() const { return composition_ && composition_refused_ >= 3; }
#ifdef LAUNCHME_UI_TEST
    bool refuse_composition_for_test = false;
#endif
    bool animating() const;
    // Text still on its way (a game's description or facts): faint bars, a soft light sweeping
    // them left to right while they wait (keeps animating() true while drawn).
    void drawSkeleton(D2D1_RECT_F area, int lines, float step, float alpha = 1);
    void drawSkeletonRect(D2D1_RECT_F rect, float radius, float alpha = 1);
    // Live "in-game" indicator: emerald dot with a gentle pulsing halo (static in UI tests).
    void drawRunningDot(float cx, float cy, float radius, float alpha = 1);
    // Uploaded card artwork (covers, logos, heroes, XMB thumbnails): bitmaps and their pixel bytes.
    struct TextureStats { size_t bitmaps = 0, bytes = 0; };
    TextureStats textureStats() const;
    void profile(bool enabled) { profiling_ = enabled; }
    RenderTiming timing() const { return timing_; }
#ifdef LAUNCHME_UI_TEST
    D2D1_COLOR_F buttonInkForTest(float focus) const { return buttonInk(focus); }
    int overlayAlphaForTest(int x, int y) const;
    std::pair<float, float> medalForTest() const { return {medal_spot_.x, medal_spot_.y}; }
    bool scene_cache_for_test_ = false; // The page under a layer is kept at once (editorSceneReady); else always live in tests.
    std::optional<float> disc_side_for_test_; // Where the installer's disc is in its turning over (recomps_ui::discAngle).
    float discSideForTest() const { return download_motion_.side; }
    float medalRadiusForTest() const { return medal_spot_.reach / 1.7f; }
    float medalLeanForTest() const { return std::hypot(recomp_motion_.lean_x, recomp_motion_.lean_y); }
    void exitAgainForTest() { exit_capture_attempted_ = false; exit_frame_.Reset(); } // Each capture has a target of its own.
    bool exitSnapshotForTest() const { return exit_frame_ != nullptr; }
    bool screenSnapshotForTest() const { return screen_frame_ != nullptr || screen_ui_target_ != nullptr; }
    bool frame_fade_for_test = false; // Fades run in tests that ask for them.
    float fade_at_for_test = -1;      // 0…1: a fade stands there.
    float motion_at_for_test = -1;    // Seconds: what moves by motionAge stands there.
    size_t leavingCardsForTest() const { return leaving_cards_.size(); }
    D2D1_RECT_F finderRingForTest() const { return {finder_ring_.left.value, finder_ring_.top.value, finder_ring_.right.value, finder_ring_.bottom.value}; }
    size_t leavingRowsForTest() const { return finder_gone_.size(); }
    bool leavingLogoForTest() const { return hero_name_left_.alpha > 0; }
    bool frameFadingForTest() const { return fading_frame_ != nullptr; }
    Microsoft::WRL::ComPtr<ID2D1Bitmap>& fadingFrameForTest() { return fading_frame_; } // A capture draws on a target of its own.
    bool captureForTest(const std::filesystem::path& file, const std::function<void()>& draw);
#ifdef LAUNCHME_UI_TEST
    std::function<void()> before_capture; // LAUNCHME_UI_SETTLE: every motion ends before the picture is taken.
#endif
    // Zmień grafikę: the tile shows its loop's bitmap (animated_art_renderer.cpp), at this frame.
    bool artworkThumbnailMovingForTest(size_t index, size_t* frame = nullptr) const {
        if (index >= artwork_animations_.size() || index >= artwork_thumbnails_.size() || !artwork_animations_[index].bitmap) return false;
        if (frame) *frame = artwork_animations_[index].shown;
        return artwork_thumbnails_[index].bitmap == artwork_animations_[index].bitmap;
    }
    // Captures through a Direct3D 11 device (hardware, else WARP) and a Direct2D device context, as the
    // window draws: what needs Direct3D (the held case in 3D) shows in the picture.
#ifdef _WIN32
    void gpuCaptureForTest(bool on) { capture_gpu_ = on; }
#else
    void gpuCaptureForTest(bool) {} // Every capture is drawn as the window is.
#endif
    uint32_t uiAccentForTest() const { return ui_accent_; }
    float glowLevelForTest() const { return glow_level_; }
    float backgroundGridForTest() const { return background_grid_; }
    AppSettings::GridStyle backgroundGridStyleForTest() const { return grid_mask_style_; }
    int backgroundGridCellForTest() const { return grid_mask_ ? grid_mask_cell_ : 0; }
    bool glowPulseForTest() const { return glow_pulse_; }
    bool glowTraceForTest() const { return glow_trace_; }
    bool fileThumbnailForTest(size_t index) const { return index < file_thumbs_.size() && file_thumbs_[index].loaded(); }
    bool fileBrowserPreviewForTest() const { return file_browser_preview_.loaded(); }
    bool flat_boxes_for_test = false; // Draw game boxes through the fallback even when perspective works.
    bool glance_frosted_for_test = false;
    bool launchArtForTest() const { return launch_art_[0].loaded(); }
    bool steelbook_for_test = true; // Comparison captures of the original print and its subtle finish.
    bool posterReadyForTest(size_t index) const { return index < posters_.size() && posters_[index].bitmap; }
    bool coverReadyForTest(size_t index) const { return index < covers_.size() && covers_[index].bitmap; }
    // Low memory (low_memory_ui_cases.hpp).
    ID2D1Bitmap* coverBitmapForTest(size_t index) const { return index < covers_.size() ? covers_[index].bitmap.Get() : nullptr; }
    bool coverBytesDroppedForTest(size_t index) const { return index < covers_.size() && covers_[index].dropped && !covers_[index].pixels; }
    bool coverCompressedForTest(size_t index) const {
        return index < covers_.size() && covers_[index].bitmap && covers_[index].bitmap->GetPixelFormat().format == DXGI_FORMAT_BC1_UNORM;
    }
    bool bc1ForTest() const { return bc1_supported_; }
#ifdef _WIN32
    bool swapChainForTest() const { return static_cast<bool>(swap_); }
#endif
    bool targetForTest() const { return target_ != nullptr; }
    ID2D1RenderTarget* targetOfTest() const { return target_.Get(); }
    ID2D1Factory* factoryForTest() const { return factory_.Get(); }
    IDWriteFactory* writeForTest() const { return dwrite_.Get(); }
    void discardTargetForTest() { discardTarget(); } // As on device loss.
    uint32_t coverEdgeForTest() const { return coverEdge(); }
    void wantEdgeForTest(size_t index, float magnify) { if (index < covers_.size()) wantEdge(covers_[index], magnify); }
    bool steelbookReadyForTest(size_t index) const {
        return index < posters_.size() && posters_[index].steelbook && posters_[index].steelbook->brush;
    }
    bool steelbookShaderForTest(size_t index) const {
        return index < posters_.size() && posters_[index].steelbook && posters_[index].steelbook->masked && posters_[index].steelbook->printed;
    }
    bool steelbookGlossForTest(size_t index) const {
        return index < posters_.size() && posters_[index].steelbook && posters_[index].steelbook->gloss;
    }
    bool steelbookReliefForTest(size_t index) const {
        return index < posters_.size() && posters_[index].steelbook && posters_[index].steelbook->rim_light && posters_[index].steelbook->rim_shade;
    }
    // Every drawn controller family in a grid (inside captureForTest); true when all geometry was built.
    bool paintControllerGalleryForTest();
    // Benchmark only: decode on the worker threads like the app instead of inline.
    void startDecoderForTest() { decoder_.start(hwnd_); }
    const ImageDecoder& decoderForTest() const { return decoder_; }
    // Background layers: visible level of the shown picture and whether another one fades out.
    float heroLevelForTest() const { return hero_shown_.pixels ? hero_shown_.level : 0; }
    bool heroShownForTest() const { return hero_shown_.bitmap != nullptr; }
    void settleVideoForTest() { video_started_ -= std::chrono::seconds(2); } // Past its fade-in.
    bool heroLeavingForTest() const { return hero_leaving_.pixels != nullptr; }
    ID2D1Bitmap* heroBitmapForTest(size_t index) const { return index < heroes_.size() ? heroes_[index].bitmap.Get() : nullptr; }
    ID2D1Bitmap* heroShownBitmapForTest() const { return hero_shown_.bitmap.Get(); }
    ID2D1Bitmap* heroLeavingBitmapForTest() const { return hero_leaving_.bitmap.Get(); }
    D2D1_COLOR_F platformTileFillForTest(const Game& game) const { return platformTileFill(game, 1); }
    HRESULT draw_result_for_test = S_OK;
    int intros_for_test = 0; // Frames with nothing drawn but the start's logo or video.
    double sharpenCostForTest(unsigned width, unsigned height, unsigned to_width, unsigned to_height); // Milliseconds a pass, the GPU's work awaited.
    void waitForGpuForTest(); // Until the graphics card has drawn everything sent to it.
    unsigned sharpened_for_test = 0; // Passes of the sharpening shader, added up.
    float psfiveClockAdvanceForTest(const std::wstring& value) { return psfive_clock_font_ ? textAdvance(value, psfive_clock_font_.Get()) : 0; }
#endif

#include "renderer_draw_decls.inc"
#include "renderer_fields.inc"
};
