// Renderer core: start-up and resize, artwork slots (covers, posters, logos, heroes), the frame
// (paint: every screen and overlay in their layering order), shapes, image state and test capture.
// Drawing lives in the sibling files: renderer_text.cpp, background_renderer.cpp, card_renderer.cpp,
// menus_renderer.cpp, home_chrome_renderer.cpp, friends_renderer.cpp, quick_menu_renderer.cpp,
// grid_renderer.cpp and the per-screen *_renderer.cpp files (declared in renderer.hpp).
#include "renderer.hpp"
#include "renderer_internal.hpp"
#include "ui_motion.hpp"
#include "boot_logo.hpp"
#include <dwmapi.h>
#include "carousel.hpp"
#include "category_rail.hpp"
#include "../platform/user_config.hpp"

#include <d2d1helper.h>
#ifdef _WIN32
#include <d2d1_1helper.h>
#endif

#include <algorithm>
#include <cmath>
#include <numbers>

using Microsoft::WRL::ComPtr;
using namespace render_detail;

namespace {
float signedPower(float v, float exponent) { return std::copysign(std::pow(std::abs(v), exponent), v); }
constexpr auto reveal_duration = std::chrono::milliseconds(140);
// Squircle corner as a fraction of the tile's shorter side: 0.5 is the full superellipse of the
// default shelves; XMB and Flix use smaller corners (posters, capsules and small tiles).
constexpr float full_corner = 0.5f, compact_corner = 0.4f;

// Rectangle with superellipse corners of `radius` (the squircle's exponent) joined by straight
// edges; a square with radius = half its side is the full squircle.
ComPtr<ID2D1PathGeometry> squircleRect(ID2D1Factory* factory, float width, float height, float radius) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (!factory || FAILED(factory->CreatePathGeometry(path.GetAddressOf())) || FAILED(path->Open(sink.GetAddressOf()))) return {};
    const float r = std::clamp(radius, 0.0f, std::min(width, height) * 0.5f);
    constexpr float quarter = std::numbers::pi_v<float> * 0.5f;
    constexpr int steps = 24; // Per corner: the full squircle's 96 segments.
    const D2D1_POINT_2F centres[] = {{width - r, r}, {width - r, height - r}, {r, height - r}, {r, r}};
    for (int corner = 0; corner < 4; ++corner)
        for (int i = 0; i <= steps; ++i) {
            const float theta = -quarter + corner * quarter + quarter * i / steps;
            const auto point = D2D1::Point2F(centres[corner].x + r * signedPower(std::cos(theta), 0.26f),
                                            centres[corner].y + r * signedPower(std::sin(theta), 0.26f));
            if (!corner && !i) sink->BeginFigure(point, D2D1_FIGURE_BEGIN_FILLED);
            else sink->AddLine(point);
        }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    return SUCCEEDED(sink->Close()) ? path : ComPtr<ID2D1PathGeometry>{};
}
}

bool Renderer::initialize(HWND hwnd, bool layered, bool composition) {
    layered_ = layered;
    composition_ = layered && composition;
#ifdef LAUNCHME_UI_TEST
    if (std::getenv("LAUNCHME_UI_SQUARE")) corners::square = true; // Every UI case with square corners.
#endif
    BOOL composed = FALSE;
    immediate_present_ = SUCCEEDED(DwmIsCompositionEnabled(&composed)) && composed;
    wchar_t present[4]{};
    if (GetEnvironmentVariableW(L"LAUNCHME_PRESENT_IMMEDIATE", present, 4) == 1 && (present[0] == L'0' || present[0] == L'1')) immediate_present_ = present[0] == L'1';
#ifdef _WIN32
    // Asked for explicitly (the uncapped benchmark): frames as fast as they come, torn if need be.
    tearing_wanted_ = present[0] == L'1';
    wchar_t option[4]{};
    if (GetEnvironmentVariableW(L"LAUNCHME_SWAPCHAIN", option, 4) == 1 && option[0] == L'0') swap_wanted_ = false;
    if (GetEnvironmentVariableW(L"LAUNCHME_VIDEO_GPU", option, 4) == 1 && option[0] == L'0') gpu_video_ = false;
#endif
    hwnd_ = hwnd;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()))) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic_.GetAddressOf())))) return false;
#ifndef LAUNCHME_UI_TEST
    // UI tests decode inline so native snapshots stay deterministic.
    decoder_.start(hwnd);
#endif
    updateViewport();
    loadLocalFonts();
    return createShape() && createFonts();
}

void Renderer::loadLocalFonts() {
    ComPtr<IDWriteFactory3> modern;
    if (FAILED(dwrite_.As(&modern))) return;
    ComPtr<IDWriteFontSetBuilder> builder;
    if (FAILED(modern->CreateFontSetBuilder(builder.GetAddressOf()))) return;
    unsigned loaded = 0;
    const auto fonts = userConfigDirectory() / L"fonts";
    for (const auto* file : {L"SSTRg.TTF", L"SSTLight.TTF", L"SSTMedium.TTF", L"SSTBold.TTF"}) {
        const auto path = fonts / file;
        if (!std::filesystem::exists(path)) continue;
        ComPtr<IDWriteFontFaceReference> reference;
        if (SUCCEEDED(modern->CreateFontFaceReference(path.c_str(), nullptr, 0,
                                                     DWRITE_FONT_SIMULATIONS_NONE, reference.GetAddressOf())) &&
            SUCCEEDED(builder->AddFontFaceReference(reference.Get()))) ++loaded;
    }
    if (loaded) {
        ComPtr<IDWriteFontSet> set;
        if (SUCCEEDED(builder->CreateFontSet(set.GetAddressOf())))
            modern->CreateFontCollectionFromFontSet(set.Get(), sst_fonts_.GetAddressOf());
    }
    // Lexend: the weights the interface asks for, from assets/fonts beside the program (or ../share/launchme/assets/fonts).
    ComPtr<IDWriteFontSetBuilder> lexend;
    if (FAILED(modern->CreateFontSetBuilder(lexend.GetAddressOf()))) return;
    wchar_t program[32768]{};
    GetModuleFileNameW(nullptr, program, static_cast<DWORD>(std::size(program)));
    unsigned found = 0;
    for (const auto& place : {std::filesystem::path(program).parent_path() / L"assets" / L"fonts",
                              std::filesystem::path(program).parent_path() / L".." / L"share" / L"launchme" / L"assets" / L"fonts"}) {
        if (found) break;
        for (const auto* file : {L"Lexend-ExtraLight.ttf", L"Lexend-Light.ttf", L"Lexend-Regular.ttf", L"Lexend-Medium.ttf", L"Lexend-SemiBold.ttf", L"Lexend-Bold.ttf"}) {
            const auto path = place / file;
            if (!std::filesystem::exists(path)) continue;
            ComPtr<IDWriteFontFaceReference> reference;
            if (SUCCEEDED(modern->CreateFontFaceReference(path.c_str(), nullptr, 0, DWRITE_FONT_SIMULATIONS_NONE, reference.GetAddressOf())) &&
                SUCCEEDED(lexend->AddFontFaceReference(reference.Get()))) ++found;
        }
    }
    if (found) {
        ComPtr<IDWriteFontSet> lexend_set;
        if (SUCCEEDED(lexend->CreateFontSet(lexend_set.GetAddressOf())))
            modern->CreateFontCollectionFromFontSet(lexend_set.Get(), lexend_fonts_.GetAddressOf());
    }
}

void Renderer::resize() {
    updateViewport();
    if (layered_ && !composition_) { discardTarget(); return; }
    RECT rect{};
    GetClientRect(hwnd_, &rect);
    const auto width = static_cast<UINT32>(std::max(1L, rect.right)), height = static_cast<UINT32>(std::max(1L, rect.bottom));
#ifdef _WIN32
    if (swap_) {
        if (!swap_.resize(width, height)) discardTarget();
        return;
    }
#endif
    if (window_target_ && FAILED(window_target_->Resize(D2D1::SizeU(width, height)))) discardTarget();
}

void Renderer::paint(const std::vector<GameCard>& cards, size_t selected, bool scanning,
                    float elapsed, float detail, const ViewContext& context) {
    rating_link_ = {};
    companion_bubble_ = {}; // Set again by whichever tile of hers shows her line this frame.
    companion_links_.clear();
    companion_videos_.clear();
    marquee_active_ = false; // Set again by a gliding name (fadingLine).
    // Gliding names not drawn last frame start from their beginning when they come back.
    std::erase_if(marquees_, [](const auto& entry) { return !entry.second.used; });
    for (auto& [text, marquee] : marquees_) marquee.used = false;
    const auto started = std::chrono::steady_clock::now();
    PAINTSTRUCT ps{};
    BeginPaint(hwnd_, &ps);
    if (createTarget()) {
        updateViewport();
        const bool exit_snapshot = context.exit_progress >= 0 && exit_frame_;
        if (!exit_snapshot) { uploadDecoded(); stepArtworkAnimations(context.artwork_motion_index); }
        // The start's logo or video, or an emulator's, before it lets the screen behind it through.
        const bool intro = !exit_snapshot && ((context.boot_logo_seconds >= 0 && context.boot_logo_seconds < boot_logo::opens) || context.boot_video_alpha >= 0.999f);
        if (exit_snapshot || intro || (context.screensaver && context.screensaver->opacity >= 0.999f)) {
            // A captured exit frame, an intro or an opaque screensaver covers everything. Skip
            // the launcher scene and leave its selection/hero handoff untouched.
            context_ = &context;
            beginFrame();
            target_->BeginDraw();
            if (intro) crtBegin(); // Through the CRT filter, as the frames after it.
            target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale));
            target_->Clear(color(0, 0, 0));
            if (!exit_snapshot && !intro) drawScreensaver(*context.screensaver);
            if (context.boot_video_alpha > 0.001f) drawBootVideo(context.boot_video_alpha, context.boot_video_fill, context.boot_video_color);
            if (context.boot_logo_seconds >= 0) drawBootLogo(context.boot_logo_seconds);
            if (context.exit_progress >= 0) drawExitTransition(context.exit_progress);
            if (intro) crtFinish();
            const auto submitted = std::chrono::steady_clock::now();
            const auto result = finishFrame(target_->EndDraw());
#ifdef LAUNCHME_UI_TEST
            draw_result_for_test = result; if (intro) ++intros_for_test;
#endif
            if (profiling_) {
                timing_ = {std::chrono::duration<double, std::milli>(submitted - started).count(),
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitted).count(), pending_upload_ms_, pending_uploads_};
                pending_upload_ms_ = 0; pending_uploads_ = 0;
            }
            if (result == D2DERR_RECREATE_TARGET) discardTarget();
            context_ = nullptr;
            EndPaint(hwnd_, &ps);
            return;
        }
        cards_ = &cards;
        ++frame_seq_;
        ui_animating_ = false;
        if (hover_anims_.size() > 768) std::erase_if(hover_anims_, [&](const auto& one) { return one.second.last_frame + 2 < frame_seq_; }); // Places left behind.
        wallpaper_drawn_ = false; // Set again by whatever draws the wallpaper this frame.
        context_ = &context;
        if (desktop_style_ != context.desktop_window) editor_scene_.Reset();
        desktop_style_ = context.desktop_window;
        desktop_modal_ = desktop_ui::DialogKind::none; // Set again by the desktop dialog drawn this frame.
        desktop_modal_hotspots_.clear();
        selected_ = selected;
        screen_changed_ = painted_screen_ != context.screen;
        painted_screen_ = context.screen;
        scanning_ = scanning;
        if (!scanning) scanning_since_ = {};
        else if (scanning_since_ == std::chrono::steady_clock::time_point{}) scanning_since_ = std::chrono::steady_clock::now();
        elapsed_ = elapsed;
        detail_ = detail;
        beginFrame();
        target_->BeginDraw();
        beginFrameFade();
        crtBegin(); // Tryb TV's CRT filter: the frame goes into its own bitmap first.
        const float scale = viewport_.scale;
        target_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        target_->Clear(shown(color(0.025f, 0.030f, 0.036f)));
        theme_scene_bitmap_.Reset();
        const bool theme_scene = context.theme_scene && context.theme_studio && context.launch_animation_seconds < 0 && beginThemeScene();
        const bool cache_editor = editorSceneReady(context);
        const bool reuse_editor = cache_editor && editor_scene_;
        if (reuse_editor) {
            target_->DrawBitmap(editor_scene_.Get(), D2D1::RectF(0, 0, viewport_.width, viewport_.height), 1,
                                D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        } else if (context.launch_animation_seconds >= 0) {
            drawBackground();
            drawLaunchAnimation();
        } else if (context.theme_studio && context.theme_studio->current() == theme_ui::Tab::audio) {
            // The opaque audio panel has no live home preview.
        } else if (context.desktop) { drawDesktop(); captureDesktopBackdrop(); }
        else if (context.desktop_sheet && context.screen == ScreenMode::settings) drawDesktopSettings();
        else if (context.desktop_sheet && context.screen == ScreenMode::details) drawDesktopDetails();
        else if (context.desktop_sheet && context.screen == ScreenMode::artwork) drawDesktopArtwork();
        else if (context.desktop_sheet && context.screen == ScreenMode::downloads) drawDesktopDownloadsPage();
        else if (context.desktop_sheet && context.screen == ScreenMode::glance) drawDesktopGlance();
        else if (context.desktop_sheet && context.screen == ScreenMode::screenshots) drawDesktopScreenshots();
        else if (context.desktop_sheet && context.screen == ScreenMode::music) drawDesktopMusicPlayer();
        else if (context.desktop_sheet && context.screen == ScreenMode::store) drawDesktopStore();
        else if (context.desktop_sheet && context.screen == ScreenMode::plugin_page) drawDesktopStorePage();
        else if (context.desktop_embed) drawDesktopEmbedded();
        else if (context.finder) drawFinder();
        else if (context.screen == ScreenMode::settings) drawSettings();
        else if (context.screen == ScreenMode::plugin_page) drawPluginPage();
        else if (context.screen == ScreenMode::downloads) drawDownloads();
        else if (context.screen == ScreenMode::glance) drawGlance();
        else if (context.screen == ScreenMode::screenshots) drawScreenshots();
        else if (context.screen == ScreenMode::music) drawMusicPlayer();
        else if (context.screen == ScreenMode::companion) drawCompanion();
        else if (context.screen == ScreenMode::artwork) drawArtworkBrowser();
        else if (context.screen == ScreenMode::details) { if (context.details_modal) drawDetailsModal(); else drawDetails(); if (context.achievements) drawAchievements(); }
        else if (context.screen == ScreenMode::devices) drawDevices();
        else if (context.screen == ScreenMode::crop) drawCropEditor();
        else if (gridScreen(context.screen)) {
            drawGrid();
        } else if (context.snitch) {
            drawSnitch();
        } else if (context.glassy) {
            drawGlassy();
        } else if (context.hub && !scanning_ && !cards.empty()) {
            drawBlades();
        } else if (context.strips && !scanning_ && !cards.empty()) {
            drawStrips();
        } else if (context.showcase && !scanning_ && !cards.empty()) {
            drawShowcase();
        } else if (context.flix && !scanning_ && !cards.empty()) {
            squircle_corner_ = compact_corner;
            drawFlix();
            squircle_corner_ = full_corner;
        } else if (context.metro && !scanning_ && !cards.empty()) {
            squircle_corner_ = compact_corner;
            corner_reference_ = metro_layout::cell_h; // The large tiles keep the small ones' corners.
            drawMetro();
            corner_reference_ = 0;
            squircle_corner_ = full_corner;
        } else if (context.psfive && !scanning_ && !cards.empty()) {
            squircle_corner_ = compact_corner;
            drawPsfive();
            squircle_corner_ = full_corner;
            if (context.achievements) drawAchievements();
        } else {
            if (context.xmb) squircle_corner_ = compact_corner; // Cards only; drawers and panels keep the full shape.
            if (context.shelf_posters) {
                // Posters: round corners kept round (not the square card's squircle stretched), the
                // large focused one no rounder than the small ones.
                squircle_corner_ = compact_corner;
                corner_reference_ = 140;
            }
            // PSfive still loading (the start-up hold, an empty home): its own shade and dim already,
            // so the picture does not turn darker in one frame when the row comes.
            if (context.psfive) drawPsfiveBackdrop(0);
            else drawBackground();
            beginScreenForeground();
            if (!context.xmb) drawHero(); // XMB labels sit next to the tiles instead.
            drawQuickShade();
            const float rail_clip_x = context.category_rail ? category_rail::Layout{viewport_.width, viewport_.height}.contentClip() : 0.0f;
            if (context.category_rail)
                target_->PushAxisAlignedClip(D2D1::RectF(rail_clip_x, 0, viewport_.width, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (scanning_ || cards.empty()) drawEmptyState();
            else if (context.xmb) drawXmb();
            else {
                drawLeavingCards();
                for (size_t i = 0; i < cards.size(); ++i) if (i != selected_) drawCard(cards[i], i);
                const float focus = smoothFade(context.launch_progress);
                if (focus > 0.001f) {
                    brush(color(0.008f, 0.012f, 0.016f, focus * 0.82f));
                    target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
                }
                const bool release_clip = context.category_rail && cards[selected_].x >= rail_clip_x - 1.0f;
                if (release_clip) target_->PopAxisAlignedClip();
                drawCard(cards[selected_], selected_);
                if (release_clip)
                    target_->PushAxisAlignedClip(D2D1::RectF(rail_clip_x, 0, viewport_.width, viewport_.height), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            }
            if (context.category_rail) target_->PopAxisAlignedClip();
            squircle_corner_ = full_corner;
            corner_reference_ = 0;
        }
        if (!reuse_editor && context.music_bar.shown && (context.desktop || context.desktop_sheet) && context.launch_animation_seconds < 0)
            drawDesktopMusicBar();
        const auto screen_viewport = viewport_;
        if ((context.desktop || context.desktop_sheet) && context.launch_animation_seconds < 0) {
            // Tryb TV's menus, drawers and dialogs over a desktop page: the same layouts (and hit
            // tests, through viewport()) on a compact canvas.
            viewport_ = desktopModalViewport();
            target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale));
        }
        HRESULT foreground_result = S_OK;
        if (context.launch_animation_seconds < 0) {
            if (!reuse_editor && !context.desktop && !context.desktop_sheet && !context.desktop_embed) { // Desktop mode draws its own chrome (desktop_renderer.cpp).
                // Gablota's page has colours of its own: what stands on it is dark on paper and light elsewhere, whatever the interface.
                const bool light = std::exchange(light_, context.showcase && !scanning_ && !cards.empty() ? showcaseDarkInk() : light_);
                drawFooter();
                drawCategoryRail();
                drawPlatformBadge();
                drawLibraryControls();
                if (!context.flix_rail.empty() && context.screen == ScreenMode::shelves) drawFlixRail();
                if (!context.home_tabs.empty() && context.screen == ScreenMode::shelves && (context.flix || context.metro || context.psfive || context.mist_top || context.strips || context.showcase || context.hub)) drawHomeTabs();
                drawMainTabs(1 - std::clamp(context.quick_progress * 1.6f, 0.0f, 1.0f));
                if (context.glance_shortcut) drawGlanceShortcut();
                if (context.companion && (context.companion->tile || context.companion->pill)) drawCompanionTile();
                light_ = light;
            }
            foreground_result = endScreenForeground();
            if (cache_editor && !reuse_editor && SUCCEEDED(foreground_result)) captureEditorScene();
            keepScene();
            if (theme_scene) {
                // Dostosuj wygląd: the bar and side panel belong to the home in the preview, not over the studio;
                // on the Nakładka options the Guide overlay stands there instead.
                if (context.theme_overlay > 0.003f) drawThemeOverlayPreview();
                else if (overlay_picture_.loaded()) overlay_picture_ = {};
                else {
                    if (!context.snitch) drawQuickPanel();
                    if (context.friends_progress > 0.003f) drawFriends();
                }
                const auto scene = endThemeScene(); if (FAILED(scene)) foreground_result = scene;
            }
            drawContextMenu();
            if (!context.snitch && !theme_scene && !context.desktop && !context.desktop_sheet) { drawQuickPanel(); drawDevicePopup(); drawMusicPopup(); } // snitch's permanent dock belongs below overlays.
            drawCategoryMenu();
            if (!theme_scene) drawFriends();
            drawRecomp(); // Recompy's game screen and installer.
            if (context_->emulator_setup) drawInstallCard(*context_->emulator_setup, {viewport_.width, viewport_.height, 0.26f}, modalEntrance(0x5EC2u, 0.2f), install_motion_, nullptr);
            drawGogInstall();
            drawDualSenseSetup();
            drawBulkCovers();
            dialog_motion_ = context.editor_motion;
            drawCustomGameEditor();
            dialog_motion_ = context.meta_motion;
            // Edytuj metadane from the game's menu (the window's: over Dodaj / Edytuj grę, else drawn with the window).
            if (context.tv_meta) { if (desktopDialogs()) drawDesktopMeta(*context.tv_meta); else drawTvMeta(*context.tv_meta); }
            if (!context.meta_shown) { // Its pictures go with it.
                if (meta_poster_.loaded()) meta_poster_ = {};
                for (auto& image : find_thumbs_) if (image.loaded()) image = {};
            }
            if (!context.band && !band_covers_.empty()) band_covers_.clear(); // Siatka's collection tiles' covers go with them.
            dialog_motion_ = 1;
            if (context.identify) drawIdentify(); // Over Dodaj / Edytuj grę, which opens it.
            drawLibraryManager();
            // Opened from the panels above; the power menu and exit prompt stay over it (over Aurelia, below).
            if (!context.aurelia) { drawFileBrowser(); drawKeyboard(); } // Aurelia's field belongs above its page.
            drawCompanionPicker();
            drawThemeStudio();
            drawGameManual(); // Instrukcja, below every dialog.
            drawStreamDialog(); // Moonlight streaming dialog.
            drawProfile(); // Over any screen, from the drawer: the lowest dialog.
            drawRecap();
            drawNotificationCenter(); // Notification Center (Centrum powiadomień).
            dialog_motion_ = context.aurelia_motion;
            drawAurelia();
            dialog_motion_ = 1;
            if (context.aurelia) { drawFileBrowser(); drawKeyboard(); } // Inny folder… opens the picker over it.
            drawWhatsNew(); // After an update's restart: the top dialog; the walkthrough and prompts above it.
            drawTour(); // Over the panels it opens; notifications and the exit prompt stay above it.
            // Wallpaper screens animate only their foreground (above); opaque panels
            // retain the whole-screen entrance. A failed foreground target stays live.
            const bool wallpaper = context.desktop_sheet || context.desktop_embed || context.screen == ScreenMode::shelves || context.screen == ScreenMode::platform_games ||
                                   context.screen == ScreenMode::details || context.screen == ScreenMode::glance ||
                                   context.screen == ScreenMode::companion || gridScreen(context.screen) ||
                                   (context.screen == ScreenMode::plugin_page && !context.store_tabs.empty());
            if (!wallpaper && context.screen_transition < 0.999f) drawScreenTransition(context.screen_transition);
            drawTrailerFullscreen();
            drawNotification();
            drawVolumeIndicator();
            drawSignIn(); // Notifications wait beneath it too: they may be the last person's.
            drawExitPrompt();
            {
                const bool light = std::exchange(light_, context.showcase && !scanning_ && !cards.empty() && context.screen_transition >= 0.999f && context.menu_progress < 0.5f ? showcaseDarkInk() : light_); // On Gablota's page.
                drawHints();
                light_ = light;
            }
            drawWindowStrip();
            drawPadCursor();
            if (!context.performance.empty()) {
                brush(color(0.015f, 0.02f, 0.025f, 0.94f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(viewport_.width - 676, 20, viewport_.width - 20, 144), 10, 10), solid_.Get());
                text(context.performance, viewport_.width - 658, 31, 620, 110, settings_body_font_.Get(), color(0.92f, 0.96f, 0.94f));
            }
            if (!context.launcher_fps.empty()) {
                const OwnColours own(*this);
                const float top = !context.performance.empty() ? 152.0f : (context.desktop || context.window_strip) ? 46.0f : 16.0f;
                const float w = std::max(84.0f, textAdvance(context.launcher_fps, settings_body_font_.Get()) + 24.0f);
                const float h = 28.0f;
                const auto r = D2D1::RectF(viewport_.width - 16.0f - w, top, viewport_.width - 16.0f, top + h);
                brush(D2D1::ColorF(0.02f, 0.03f, 0.04f, 0.84f));
                target_->FillRoundedRectangle(D2D1::RoundedRect(r, 8, 8), solid_.Get());
                brush(D2D1::ColorF(1, 1, 1, 0.14f));
                target_->DrawRoundedRectangle(D2D1::RoundedRect(r, 8, 8), solid_.Get(), 1.0f);
                const int v = context.launcher_fps_value;
                const auto ink = v <= 0 ? D2D1::ColorF(0.62f, 0.66f, 0.70f, 0.95f) :
                                 v >= 55 ? D2D1::ColorF(0.45f, 0.96f, 0.62f, 1.0f) :
                                 v >= 30 ? D2D1::ColorF(0.98f, 0.78f, 0.34f, 1.0f) :
                                           D2D1::ColorF(0.98f, 0.42f, 0.40f, 1.0f);
                textLine(context.launcher_fps, r.left, (r.top + r.bottom) * 0.5f, w, settings_body_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            if (context.screensaver) { // Dimming in above the launcher screen.
                target_->SetTransform(D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale));
                drawScreensaver(*context.screensaver);
            }
        }
        viewport_ = screen_viewport;
        if (context.boot_video_alpha > 0.001f) drawBootVideo(context.boot_video_alpha, context.boot_video_fill, context.boot_video_color);
        if (context.boot_logo_seconds >= 0) drawBootLogo(context.boot_logo_seconds);
        if (context.exit_progress >= 0) drawExitTransition(context.exit_progress);
        const bool filtered = crt_frame_;
        crtFinish();
        if (filtered) fading_frame_.Reset(); // The filter ends the frame: a picture over it would go without.
        else drawFrameFade();
        keepFrame();
        const auto submitted = std::chrono::steady_clock::now();
        const auto result = finishFrame(target_->EndDraw());
#ifdef LAUNCHME_UI_TEST
        draw_result_for_test = FAILED(foreground_result) ? foreground_result : result;
#endif
        if (profiling_) {
            timing_ = {std::chrono::duration<double, std::milli>(submitted - started).count(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitted).count(), pending_upload_ms_, pending_uploads_};
            pending_upload_ms_ = 0; pending_uploads_ = 0;
        }
        if (result == D2DERR_RECREATE_TARGET || foreground_result == D2DERR_RECREATE_TARGET || refusedFrame(FAILED(result) ? result : foreground_result)) discardTarget();
        else if (screen_changed_) releaseIdleCaches();
        cards_ = nullptr;
        context_ = nullptr;
    }
    EndPaint(hwnd_, &ps);
}

bool Renderer::createShape() {
    if (FAILED(factory_->CreatePathGeometry(squircle_.GetAddressOf()))) return false;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(squircle_->Open(sink.GetAddressOf()))) return false;
    constexpr int segments = 96;
    for (int i = 0; i <= segments; ++i) {
        const float theta = -std::numbers::pi_v<float> * 0.5f + 2.0f * std::numbers::pi_v<float> * i / segments;
        const auto point = D2D1::Point2F(0.5f + 0.5f * signedPower(std::cos(theta), 0.26f),
                                        0.5f + 0.5f * signedPower(std::sin(theta), 0.26f));
        if (!i) sink->BeginFigure(point, D2D1_FIGURE_BEGIN_FILLED);
        else sink->AddLine(point);
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return false;
    sink.Reset();
    squircle_compact_ = squircleRect(factory_.Get(), 1, 1, compact_corner);
    if (FAILED(factory_->CreatePathGeometry(play_glyph_.GetAddressOf())) || FAILED(play_glyph_->Open(sink.GetAddressOf()))) return false;
    // Optically centred: the centroid of the triangle sits on the origin.
    sink->BeginFigure(D2D1::Point2F(-0.34f, -0.5f), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine({0.56f, 0.0f}); sink->AddLine({-0.34f, 0.5f});
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    return SUCCEEDED(sink->Close());
}

#ifdef LAUNCHME_UI_TEST
bool Renderer::captureForTest(const std::filesystem::path& file, const std::function<void()>& draw) {
#ifdef LAUNCHME_UI_TEST
    if (before_capture) before_capture();
#endif
    discardTarget();
    // Drawn into a picture, not the window: no frame Windows refused (compositionFailed).
    struct Uncounted { int& count; const int before; ~Uncounted() { count = before; } } uncounted{composition_refused_, composition_refused_};
    if (!ensureFactory()) return false;
    RECT bounds{};
    GetClientRect(hwnd_, &bounds);
    const auto width = static_cast<UINT>(std::max(1L, bounds.right));
    const auto height = static_cast<UINT>(std::max(1L, bounds.bottom));
    ComPtr<IWICBitmap> bitmap;
#ifdef _WIN32
    if (capture_gpu_) {
        // A device of its own: Direct2D draws on it through a device context, the frame comes back through memory.
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> immediate;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<ID2D1Factory1> factory1;
        ComPtr<ID2D1Device> device2d;
        ComPtr<ID2D1DeviceContext> context;
        ComPtr<ID2D1Bitmap1> canvas, readable;
        const auto make = [&](D3D_DRIVER_TYPE type) {
            return SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                               device.ReleaseAndGetAddressOf(), nullptr, immediate.ReleaseAndGetAddressOf()));
        };
        const auto pixels = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        const auto drawable = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, pixels, 96, 96);
        const auto mapped_properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, pixels, 96, 96);
        if ((!make(D3D_DRIVER_TYPE_HARDWARE) && !make(D3D_DRIVER_TYPE_WARP)) || FAILED(device.As(&dxgi)) || FAILED(factory_.As(&factory1)) ||
            FAILED(factory1->CreateDevice(dxgi.Get(), device2d.GetAddressOf())) ||
            FAILED(device2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.GetAddressOf())) ||
            FAILED(context->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0, &drawable, canvas.GetAddressOf()))) return false;
        context->SetDpi(96, 96);
        context->SetTarget(canvas.Get());
        capture_device_ = device;
        target_ = context;
        if (!createTargetResources()) { discardTarget(); capture_device_.Reset(); return false; }
        draw();
        D2D1_MAPPED_RECT mapped{};
        const bool read = SUCCEEDED(context->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0, &mapped_properties, readable.GetAddressOf())) &&
                          SUCCEEDED(readable->CopyFromBitmap(nullptr, canvas.Get(), nullptr)) && SUCCEEDED(readable->Map(D2D1_MAP_OPTIONS_READ, &mapped));
        if (read) {
            wic_->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, mapped.pitch, mapped.pitch * height, mapped.bits, bitmap.GetAddressOf());
            readable->Unmap();
        }
        discardTarget();
        capture_device_.Reset();
        if (!bitmap) return false;
    } else
#endif
    {
        if (FAILED(wic_->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.GetAddressOf())) ||
            FAILED(factory_->CreateWicBitmapRenderTarget(bitmap.Get(), D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE),
                                                         target_.GetAddressOf())) || !createTargetResources()) return false;
        draw();
    }
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    auto format = GUID_WICPixelFormat32bppBGRA;
    const bool saved = SUCCEEDED(wic_->CreateStream(stream.GetAddressOf())) &&
        SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(wic_->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        SUCCEEDED(frame->WriteSource(bitmap.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    discardTarget();
    return saved;
}
#endif

float Renderer::reveal(const Cover& cover) const {
    if (cover.revealed == std::chrono::steady_clock::time_point{}) return 1.0f;
    const auto age = std::chrono::steady_clock::now() - cover.revealed;
    return age >= reveal_duration ? 1.0f : smoothFade(std::chrono::duration<float>(age) / reveal_duration);
}

bool Renderer::animating() const {
    // A cached page cannot advance its hero or wallpaper until properties close.
    if (editor_scene_) return ui_animating_ || decoder_.pending() > 0 || decoder_.completed() != decoded_seen_ || uploads_left_ ||
                              std::chrono::steady_clock::now() - last_reveal_ < reveal_duration ||
                              std::chrono::steady_clock::now() - skeleton_at_ < std::chrono::milliseconds(150); // A spinner over it.
    return ui_animating_ || status_fading_ || decoder_.pending() > 0 || decoder_.completed() != decoded_seen_ || uploads_left_ ||
           std::chrono::steady_clock::now() - cinematic_changed_ < std::chrono::milliseconds(350) || cinematic_waiting_ ||
           hero_mix_ < 1 || hero_waiting_ ||
           std::chrono::steady_clock::now() - hero_zoom_at_ < std::chrono::duration<float>(hero_zoom_seconds) || std::abs(home_wallpaper_mix_ - home_wallpaper_target_) > 0.002f ||
           (desktop_viewport_ && std::chrono::steady_clock::now() - desktop_hero_changed_ < std::chrono::milliseconds(320)) ||
           (desktop_viewport_ && std::chrono::steady_clock::now() - desktop_ambient_at_ < std::chrono::milliseconds(320)) ||
           std::chrono::steady_clock::now() - last_reveal_ < reveal_duration ||
           std::chrono::steady_clock::now() - skeleton_at_ < std::chrono::milliseconds(150);
}

ID2D1StrokeStyle* Renderer::roundStroke() {
    if (!round_stroke_ && factory_)
        factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                D2D1_LINE_JOIN_ROUND), nullptr, 0, round_stroke_.GetAddressOf());
    return round_stroke_.Get();
}

float Renderer::modalEntrance(uint32_t id, float duration) {
#ifdef LAUNCHME_UI_TEST
    (void)id; (void)duration;
    return 1.0f;
#else
    if (ui_motion::reduced) return 1.0f; // Mniej ruchu.
    const auto now = std::chrono::steady_clock::now();
    auto& entry = modal_anims_[id];
    if (entry.last_frame == 0 || entry.last_frame + 1 < frame_seq_) entry.started = now;
    entry.last_frame = frame_seq_;
    const float t = duration > 0.001f ? std::clamp(std::chrono::duration<float>(now - entry.started).count() / duration, 0.0f, 1.0f) : 1.0f;
    if (t < 1.0f) ui_animating_ = true;
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv; // Crisp cubic ease-out.
#endif
}

float Renderer::smoothHover(uint64_t key, bool hovered) {
#ifdef LAUNCHME_UI_TEST
    (void)key;
    return hovered ? 1.0f : 0.0f;
#else
    const auto now = std::chrono::steady_clock::now();
    auto& entry = hover_anims_[key];
    const float target = hovered ? 1.0f : 0.0f;
    if (entry.last_frame == 0 || entry.last_frame + 2 < frame_seq_) {
        entry.value = target;
        entry.stamp = now;
        entry.last_frame = frame_seq_;
        return entry.value;
    }
    const float max_step = editor_scene_ && (entry.value == 0 || entry.value == 1) ? 1.0f / 60 : 0.05f;
    const float dt = std::clamp(std::chrono::duration<float>(now - entry.stamp).count(), 0.0f, max_step);
    entry.stamp = now;
    entry.last_frame = frame_seq_;
    if (std::abs(entry.value - target) > 0.003f) {
        entry.value += (target - entry.value) * ui_motion::share(dt, 18.0f);
        if (std::abs(entry.value - target) <= 0.003f) entry.value = target;
        else ui_animating_ = true;
    } else entry.value = target;
    return entry.value;
#endif
}

float Renderer::ringReveal(uint32_t id, float share) {
#ifdef LAUNCHME_UI_TEST
    (void)id;
    return share;
#else
    if (ui_motion::reduced) return share;
    const auto now = std::chrono::steady_clock::now();
    auto& entry = ring_anims_[id];
    if (entry.last_frame == 0 || entry.last_frame + 2 < frame_seq_ || std::abs(entry.share - share) > 0.005f) {
        entry.started = now;
        entry.share = share;
    }
    entry.last_frame = frame_seq_;
    const float t = std::clamp(std::chrono::duration<float>(now - entry.started).count() / 0.42f, 0.0f, 1.0f);
    if (t < 1.0f) ui_animating_ = true;
    const float inv = 1.0f - t;
    return share * (1.0f - inv * inv * inv);
#endif
}

float Renderer::smoothFlow(int page, float target) {
#ifdef LAUNCHME_UI_TEST
    (void)page;
    return target;
#else
    const auto now = std::chrono::steady_clock::now();
    if (flow_page_ != page || flow_last_frame_ + 2 < frame_seq_) flow_at_ = target;
    // After a still page the time since its last paint predates the scroll input.
    // Only the first step needs a cap of one 60 Hz frame. Follow real time thereafter.
    const float dt = std::clamp(std::chrono::duration<float>(now - flow_stamp_).count(), 0.0f, flow_moving_ ? 0.05f : 1.0f / 60);
    flow_page_ = page;
    flow_stamp_ = now;
    flow_last_frame_ = frame_seq_;
    flow_at_ += (target - flow_at_) * ui_motion::share(dt, 18.0f);
    flow_moving_ = std::abs(flow_at_ - target) > 0.4f;
    if (!flow_moving_) flow_at_ = target;
    else ui_animating_ = true;
    return flow_at_;
#endif
}

float Renderer::smoothHintsWidth(float target) {
#ifdef LAUNCHME_UI_TEST
    return target;
#else
    const auto now = std::chrono::steady_clock::now();
    if (hints_last_frame_ == 0 || hints_last_frame_ + 2 < frame_seq_ || hints_width_ <= 1.0f) {
        hints_width_ = target;
        hints_stamp_ = now;
        hints_last_frame_ = frame_seq_;
        return target;
    }
    const float dt = std::clamp(std::chrono::duration<float>(now - hints_stamp_).count(), 0.0f, 0.05f);
    hints_stamp_ = now;
    hints_last_frame_ = frame_seq_;
    if (std::abs(hints_width_ - target) > 0.4f) {
        hints_width_ += (target - hints_width_) * ui_motion::share(dt, 16.0f);
        if (std::abs(hints_width_ - target) <= 0.4f) hints_width_ = target;
        else ui_animating_ = true;
    } else hints_width_ = target;
    return hints_width_;
#endif
}

bool Renderer::crtGlowing() const {
    return crt_.on && crt_.phosphor > 0.001f && crt_history_valid_ && std::chrono::steady_clock::now() < crt_glow_until_;
}

void Renderer::drawSkeleton(D2D1_RECT_F area, int lines, float step, float alpha) {
    const float width = area.right - area.left;
    if (width <= 0 || lines <= 0 || alpha <= 0.003f) return;
    skeleton_at_ = std::chrono::steady_clock::now();
    const float bar = std::min(12.0f, step * 0.5f);
    std::vector<D2D1_ROUNDED_RECT> bars;
    for (int i = 0; i < lines; ++i) {
        const float top = area.top + i * step + (step - bar) * 0.5f;
        if (top + bar > area.bottom) break;
        const float share = i == lines - 1 ? 0.58f : i % 3 == 1 ? 0.9f : 0.97f; // The last line shorter, as a paragraph ends.
        bars.push_back(corners::rect(D2D1::RectF(area.left, top, area.left + width * share, top + bar), bar * 0.5f, bar * 0.5f));
    }
    brush(palette::gray(1, 0.06f * alpha));
    for (const auto& r : bars) target_->FillRoundedRectangle(r, solid_.Get());
    // The sweep: a band of light crossing the whole block every ~1.6 s.
    const float band = std::max(120.0f, width * 0.35f);
    const float phase = std::fmod(elapsed_ / 1.6f, 1.0f);
    const float center = area.left - band + (width + 2 * band) * phase;
    const D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(1, 1, 1, 0)}, {0.5f, D2D1::ColorF(1, 1, 1, 0.07f * alpha)}, {1.0f, D2D1::ColorF(1, 1, 1, 0)}};
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sweep;
    if (FAILED(createStops(stops, 3, collection.GetAddressOf())) ||
        FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(center - band * 0.5f, 0), D2D1::Point2F(center + band * 0.5f, 0)),
                                                  collection.Get(), sweep.GetAddressOf()))) return;
    for (const auto& r : bars) target_->FillRoundedRectangle(r, sweep.Get());
}

void Renderer::drawSkeletonRect(D2D1_RECT_F rect, float radius, float alpha) {
    const float width = rect.right - rect.left;
    if (width <= 0 || rect.bottom <= rect.top || alpha <= 0.003f) return;
    skeleton_at_ = std::chrono::steady_clock::now();
    const auto rounded = corners::rect(rect, radius, radius);
    brush(palette::gray(1, 0.055f * alpha));
    target_->FillRoundedRectangle(rounded, solid_.Get());
    const float band = std::max(140.0f, width * 0.65f);
    const float phase = std::fmod(elapsed_ / 1.6f, 1.0f);
    const float center = rect.left - band + (width + 2 * band) * phase;
    const D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(1, 1, 1, 0)}, {0.5f, D2D1::ColorF(1, 1, 1, 0.075f * alpha)}, {1.0f, D2D1::ColorF(1, 1, 1, 0)}};
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sweep;
    if (FAILED(createStops(stops, 3, collection.GetAddressOf())) ||
        FAILED(target_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(center - band * 0.5f, rect.top),
                                                                                      D2D1::Point2F(center + band * 0.5f, rect.bottom)),
                                                  collection.Get(), sweep.GetAddressOf()))) return;
    target_->FillRoundedRectangle(rounded, sweep.Get());
}

void Renderer::drawRunningDot(float cx, float cy, float radius, float alpha) {
    if (alpha <= 0.003f || radius <= 0.0f) return;
#ifdef LAUNCHME_UI_TEST
    const float pulse = 0.5f;
#else
    const float pulse = 0.5f + 0.5f * std::sin(elapsed_ * 3.4f);
#endif
    const float halo_r = radius * (1.75f + 0.65f * pulse);
    brush(D2D1::ColorF(0.24f, 0.88f, 0.52f, (0.28f - 0.14f * pulse) * alpha));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), halo_r, halo_r), solid_.Get());
    brush(D2D1::ColorF(0.32f, 0.90f, 0.56f, alpha));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get());
}

void Renderer::updateViewport() {
    if (desktop_viewport_) { viewport_ = desktopViewport(); return; }
    RECT rect{};
    GetClientRect(hwnd_, &rect);
    const float width = static_cast<float>(std::max(1L, rect.right));
    const float height = static_cast<float>(std::max(1L, rect.bottom));
    const float base_width = handheld_ ? 1280.0f : 1600.0f - 160.0f * static_cast<float>(text_size_), base_height = base_width * 0.5625f;
    viewport_.scale = std::max(0.42f, std::min(width / base_width, height / base_height));
    viewport_.width = width / viewport_.scale;
    viewport_.height = height / viewport_.scale;
}

// The window's DPI, shrunk only so the layout keeps at least 1100 × 700 DIPs (the TV dialogs that
// open over the library fit then too).
Viewport Renderer::desktopViewport() const {
    RECT rect{};
    if (hwnd_) GetClientRect(hwnd_, &rect);
    const float width = static_cast<float>(std::max(1L, rect.right));
    const float height = static_cast<float>(std::max(1L, rect.bottom));
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    const float system = dpi ? static_cast<float>(dpi) / 96.0f : 1.0f;
    Viewport view;
    view.scale = std::clamp(std::min({system, width / 1100.0f, height / 700.0f}), 0.5f, 4.0f);
    view.width = width / view.scale;
    view.height = height / view.scale;
    return view;
}

// Tryb TV's dialogs over a desktop page: their layouts on a canvas a little larger than the
// window's DIPs, so they open at desktop proportions.
Viewport Renderer::desktopModalViewport() const {
    const auto view = desktopViewport();
    constexpr float compact = 0.86f;
    Viewport modal;
    modal.scale = view.scale * compact;
    modal.width = view.width / compact;
    modal.height = view.height / compact;
    return modal;
}

float Renderer::focusY() const { return carousel::bottom(viewport_.height) - 280.0f; }
int Renderer::distance(size_t index) const { return carousel::distance(index, selected_, cards_->size()); }
void Renderer::brush(D2D1_COLOR_F value) { solid_->SetColor(shown(value)); }

HRESULT Renderer::createStops(const D2D1_GRADIENT_STOP* stops, UINT32 count, ID2D1GradientStopCollection** out) {
    if (!flipped()) return target_->CreateGradientStopCollection(stops, count, out);
    std::vector<D2D1_GRADIENT_STOP> light(stops, stops + count);
    for (auto& stop : light) stop.color = shown(stop.color);
    return target_->CreateGradientStopCollection(light.data(), count, out);
}

void Renderer::setLight(bool light) {
#ifdef LAUNCHME_UI_TEST
    if (std::getenv("LAUNCHME_UI_LIGHT")) light = true; // Every UI case in the light interface.
#endif
    if (light == light_) return;
    light_ = light;
    if (!target_) return;
    resetGradients(); // Kept from frame to frame with the other colours.
    createGradients();
}

void Renderer::fillSquircle(ID2D1Brush* brush) {
    if (tile_shape_ == AppSettings::TileShape::square) { target_->FillRectangle(D2D1::RectF(0, 0, 1, 1), brush); return; }
    if (tile_shape_ == AppSettings::TileShape::rounded) {
        target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, 1, 1), 0.10f, 0.10f), brush); return;
    }
    const bool compact = squircle_corner_ < full_corner && squircle_compact_;
    const auto& realization = compact ? squircle_compact_fill_ : squircle_fill_;
    if (realization && realizer_) realizer_->DrawGeometryRealization(realization.Get(), brush);
    else target_->FillGeometry(compact ? squircle_compact_.Get() : squircle_.Get(), brush);
}

void Renderer::strokeSquircle(ID2D1Brush* brush, float width) {
    if (tile_shape_ == AppSettings::TileShape::square) { target_->DrawRectangle(D2D1::RectF(0, 0, 1, 1), brush, width); return; }
    if (tile_shape_ == AppSettings::TileShape::rounded) {
        target_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, 1, 1), 0.10f, 0.10f), brush, width); return;
    }
    const bool compact = squircle_corner_ < full_corner && squircle_compact_;
    auto* geometry = compact ? squircle_compact_.Get() : squircle_.Get();
    auto& strokes = compact ? squircle_compact_strokes_ : squircle_strokes_;
    if (realizer_ && width > 0) {
        // Unit-space width in 1.5% steps (log scale): a card animating between two sizes
        // reuses a few dozen realizations instead of making one per frame.
        constexpr float step = 1.015f;
        const auto key = static_cast<uint32_t>(std::lround(std::log(width) / std::log(step)) + 100000);
        auto found = strokes.find(key);
        if (found == strokes.end()) {
            if (strokes.size() >= 256) strokes.clear();
            ComPtr<ID2D1GeometryRealization> stroke;
            const float quantized = std::pow(step, static_cast<float>(static_cast<int>(key) - 100000));
            if (SUCCEEDED(realizer_->CreateStrokedGeometryRealization(geometry, squircle_tolerance,
                                                                     quantized, nullptr, stroke.GetAddressOf())))
                found = strokes.emplace(key, std::move(stroke)).first;
        }
        if (found != strokes.end()) { realizer_->DrawGeometryRealization(found->second.Get(), brush); return; }
    }
    target_->DrawGeometry(geometry, brush, width);
}

ComPtr<ID2D1Geometry> Renderer::tileShape(D2D1_RECT_F box, AppSettings::TileShape shape) const {
    // Rectangular tiles keep circular rounded corners. Squircle keeps the same
    // superellipse as square cards. One geometry clips the image and its outline.
    const float width = box.right - box.left, height = box.bottom - box.top;
    if (!factory_ || width <= 0 || height <= 0) return {};
    if (shape == AppSettings::TileShape::square) {
        ComPtr<ID2D1RectangleGeometry> result;
        factory_->CreateRectangleGeometry(box, result.GetAddressOf());
        return result;
    }
    // corner_reference_ (Metro): corners as on a tile whose shorter side is at most that long, so a
    // large tile is not rounder than the small ones next to it.
    const float shorter = std::min(width, height);
    const float reference = corner_reference_ > 0 ? std::min(shorter, corner_reference_) : shorter;
    if (shape == AppSettings::TileShape::rounded) {
        const float radius = reference * 0.10f;
        ComPtr<ID2D1RoundedRectangleGeometry> result;
        factory_->CreateRoundedRectangleGeometry(D2D1::RoundedRect(box, radius, radius), result.GetAddressOf());
        return result;
    }
    ComPtr<ID2D1TransformedGeometry> result;
    if (squircle_corner_ >= full_corner && reference >= shorter && std::abs(width - height) < 0.01f) {
        factory_->CreateTransformedGeometry(squircle_.Get(), D2D1::Matrix3x2F::Scale(width, height) *
                                            D2D1::Matrix3x2F::Translation(box.left, box.top), result.GetAddressOf());
        return result;
    }
    if (reference < shorter || squircle_corner_ >= full_corner) {
        // Capped corner: one unit-height shape per aspect and relative corner.
        const auto aspect_key = static_cast<uint64_t>(std::max(1L, std::lround(width / height * 256.0f)));
        const auto corner_key = static_cast<uint64_t>(std::max(1L, std::lround(squircle_corner_ * reference / height * 2048.0f)));
        const uint64_t capped = aspect_key << 20 | corner_key;
        auto found = capped_shapes_.find(capped);
        if (found == capped_shapes_.end()) {
            if (capped_shapes_.size() >= 256) capped_shapes_.clear(); // Tiles easing between sizes pass many.
            auto path = squircleRect(factory_.Get(), static_cast<float>(aspect_key) / 256.0f, 1, static_cast<float>(corner_key) / 2048.0f);
            if (!path) return {};
            found = capped_shapes_.emplace(capped, std::move(path)).first;
        }
        factory_->CreateTransformedGeometry(found->second.Get(), D2D1::Matrix3x2F::Scale(width / (static_cast<float>(aspect_key) / 256.0f), height) *
                                            D2D1::Matrix3x2F::Translation(box.left, box.top), result.GetAddressOf());
        return result;
    }
    // XMB/Flix: corners sized by the shorter side and kept round (not stretched) on posters and
    // capsules. One unit-height shape per aspect, scaled uniformly (within the 1/256 quantisation).
    // Keyed by the aspect and the relative corner: views draw 0.2 and 0.4 corners of the same aspect
    // (posters, capsules, the drawer's icons), and one must never be handed the other's shape.
    const auto aspect_key = static_cast<uint32_t>(std::clamp(std::lround(width / height * 256.0f), 1L, 0xFFFFFL));
    const auto corner_key = static_cast<uint32_t>(std::clamp(std::lround(squircle_corner_ * 1024.0f), 0L, 0x7FFL));
    const uint32_t key = aspect_key << 11 | corner_key;
    auto found = compact_shapes_.find(key);
    if (found == compact_shapes_.end()) {
        if (compact_shapes_.size() >= 128) compact_shapes_.clear(); // The spring outline passes many aspects.
        const float aspect = static_cast<float>(aspect_key) / 256.0f;
        auto path = squircleRect(factory_.Get(), aspect, 1, squircle_corner_ * std::min(aspect, 1.0f));
        if (!path) return {};
        found = compact_shapes_.emplace(key, std::move(path)).first;
    }
    const float unit_width = static_cast<float>(found->first >> 11) / 256.0f;
    factory_->CreateTransformedGeometry(found->second.Get(), D2D1::Matrix3x2F::Scale(width / unit_width, height) *
                                        D2D1::Matrix3x2F::Translation(box.left, box.top), result.GetAddressOf());
    return result;
}
