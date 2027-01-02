// DialogMotion and private fields of Renderer (included inside class Renderer).
    class DialogMotion {
    public:
        DialogMotion(Renderer& renderer, settings_ui::Rect panel);
        ~DialogMotion();
        DialogMotion(const DialogMotion&) = delete;
        DialogMotion& operator=(const DialogMotion&) = delete;
    private:
        Renderer& renderer_;
        bool active_ = false, was_layered_ = false;
        D2D1::Matrix3x2F transform_{};
    };
    void desktopSelection(const std::wstring& value, float left, float cy, float width, IDWriteTextFormat* format); // Its highlight, if any.
    void desktopFill(settings_ui::Rect r, float radius, D2D1_COLOR_F ink);
    void desktopStroke(settings_ui::Rect r, float radius, D2D1_COLOR_F ink, float width = 1);
    void desktopShadow(settings_ui::Rect r, float radius, float strength);
    void desktopCornerGlow(settings_ui::Rect r, float radius, float strength = 1.0f);
    // Szkło (desktop_glass_): one background and one light for the whole window, without dividers between
    // its regions; desktopWindowGlow lays that light (desktop_renderer.cpp).
    bool desktopSeamless() const { return desktop_glass_; }
    void desktopWindowGlow(float strength = 0.85f);
    void desktopSpecularRim(settings_ui::Rect r, float radius, float strength = 1.0f);
    void desktopGlassPanel(settings_ui::Rect r, float radius, D2D1_COLOR_F surface, float blur = 18.0f, float glow_strength = 1.0f, float opacity = 1.0f);
    void desktopCard(settings_ui::Rect r, float radius, float hover = 0.0f, float glow_strength = 0.75f);
    void desktopFocusRing(settings_ui::Rect r, float radius);
    // style: 0 plain, 1 outlined, 2 primary (Kolor przycisku Graj), 3 white, 4 removes something, 5 the same asked
    // to confirm, 6 the red answer which does it.
    void desktopButton(settings_ui::Rect r, int style, float hover, bool pressed, bool enabled, wchar_t glyph, const std::wstring& label);
    // The primary button as an installation: its share fills it (an unknown one sweeps), its state the label.
    void desktopInstallButton(settings_ui::Rect r, float fraction, const std::wstring& label); // fraction < 0: unknown.
    void desktopArc(float cx, float cy, float radius, float start, float sweep, D2D1_COLOR_F ink, float width);
    float desktopCenteredText(const std::wstring& value, float cx, float top, float width, IDWriteTextFormat* format, D2D1_COLOR_F ink, int max_lines);
    void desktopBitmapFill(ID2D1Bitmap* bitmap, D2D1_RECT_F box, float opacity);
    void drawXmb();
    void drawBackdropDirectionFade(float strength);
    void drawXmbCaption();
    void drawXmbPlatform(const std::wstring& platform, float x, float y, float width, float alpha, bool centered);
    void drawXmbProgress(float x, float y, float width, float alpha);
    void drawXmbLabels();
    void drawXmbGlowText(const std::wstring& value, float x, float y, float width, float height, IDWriteTextFormat* format,
                         D2D1_COLOR_F ink, float glow_alpha, std::optional<DWRITE_TEXT_ALIGNMENT> alignment = std::nullopt);
    // The focused game's logo in a bottom-right box at most max_width x max_height whose right
    // and bottom edges it touches (trimmed to its ink bounds). XMB: above the platform badge.
    std::optional<D2D1_RECT_F> cornerLogoRect(float max_width, float max_height, float right, float bottom) const;
    void drawCornerLogo(std::optional<D2D1_RECT_F> box);
    std::optional<D2D1_RECT_F> xmbLogoRect() const;
    void drawXmbLogo() { drawCornerLogo(xmbLogoRect()); }
    void drawXmbTileIcon(const GameCard& card, size_t index, float x, float y, float size, float transparency, D2D1_COLOR_F tone = D2D1::ColorF(0.94f, 0.94f, 0.94f));
    float xmbTransparency(size_t index, bool selected) const;
    float focusY() const;
    int distance(size_t index) const;
    // Screensaver (src/ui/screensaver_renderer.cpp). saver_alpha_ is the intro fade.
    void drawScreensaver(const screensaver::View& view);
    void drawSaverGlow(D2D1_COLOR_F ink, float cx, float cy, float radius, float alpha);
    void drawSaverHero(const screensaver::View::Item& item, float alpha);
    void drawSaverVisualizer(const screensaver::View::Item& item, float alpha, const screensaver::View& view);
    void drawSaverTitle(const std::wstring& title, float alpha);
    bool createSaverResources();

    HWND hwnd_ = nullptr;
    bool layered_ = false, composition_ = false;
    int composition_refused_ = 0; // Frames of the composed overlay in a row that Windows did not take.
    bool low_memory_ = false, block_compress_ = false; // setLowMemory.
    bool bc1_supported_ = false; // The target samples BC1 bitmaps (ID2D1DeviceContext, Windows 8.1+).
    bool bc3_supported_ = false; // BC3 too (logos with transparency); not on Linux.
#ifdef _WIN32
    SwapChainTarget swap_;    // The window's target (createTarget); empty: the HWND target below or none.
    Box3D box3d_;             // Big Box's box in 3D (box3d.hpp), on swap_'s device.
    Console3D console3d_;     // Gablota's console (console3d.hpp).
    Box3D medium3d_;          // What the game came on, beside it.
    Microsoft::WRL::ComPtr<ID3D11Device> capture_device_; // captureForTest's GPU target (tests).
    bool capture_gpu_ = false;
    bool swap_wanted_ = true; // LAUNCHME_SWAPCHAIN=0: the HWND target, for comparisons.
    bool swap_failed_ = false; // Could not be made: the HWND target until releaseGraphics.
    bool tearing_wanted_ = false; // LAUNCHME_PRESENT_IMMEDIATE=1 (the uncapped benchmark).
    bool gpu_video_ = true;   // LAUNCHME_VIDEO_GPU=0: video frames copied through memory.
    // videoTexture: a texture of the swap chain's device the player draws into, and its bitmap
    // (the shown one once the first frame is there).
    struct VideoSurface {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        void reset() { texture.Reset(); bitmap.Reset(); }
    };
    VideoSurface video_surfaces_[4]; // By VideoSlot.
    VideoSurface& videoSurface(VideoSlot slot) { return video_surfaces_[static_cast<size_t>(slot)]; }
#endif
    uint64_t device_generation_ = 0;
    std::chrono::steady_clock::time_point caches_released_{};
    bool art_lost_ = false; // takeArtLost.
    LayeredSurface layered_surface_;
    ImageDecoder decoder_;
    uint64_t decoded_seen_ = 0;
    bool uploads_left_ = false; // The last frame's upload budget left finished decodes for the next.
    std::chrono::steady_clock::time_point last_reveal_{};
    bool profiling_ = false;
    bool immediate_present_ = false;
    RenderTiming timing_;
    double pending_upload_ms_ = 0;
    unsigned pending_uploads_ = 0;
    Viewport viewport_;
    DrawerStyle drawer_style_;
    AppSettings::TileShape tile_shape_ = AppSettings::TileShape::squircle;
    // Frames around dialogs, context menus and the walkthrough (Settings → Appearance).
    bool panel_borders_ = AppSettings{}.panel_borders;
    bool console_colors_ = AppSettings{}.console_colors; // The studio → Kafle → Kolorowe kafle konsol.
    float glass_level_ = AppSettings{}.glass;
    bool desktop_glass_ = AppSettings{}.desktop_glass;
    bool hq_effects_ = false; // Efekty wysokiej jakości (setHighQualityEffects; Windows only).
    // Its Gaussian shadows: a rounded rectangle's, blurred once per size, corner, blur and scale and kept as a
    // bitmap (effects_renderer.cpp); the stalest go first.
    struct SoftShadow { Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap; float pad = 0; uint64_t used = 0; };
    std::unordered_map<uint64_t, SoftShadow> soft_shadows_;
    uint64_t soft_shadow_clock_ = 0;
    // Its blurred focus glow: the outline drawn into a half-resolution surface, baked through GaussianBlur
    // into a pool of reusable targets and drawn directly with DrawBitmap (no full-screen PushLayer).
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> glow_shape_rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> glow_shape_ink_;
    std::array<Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget>, 8> glow_targets_;
    std::array<Microsoft::WRL::ComPtr<ID2D1DeviceContext>, 8> glow_ctxs_;
    std::array<Microsoft::WRL::ComPtr<ID2D1Effect>, 8> glow_crops_;
    std::array<Microsoft::WRL::ComPtr<ID2D1Effect>, 8> glow_blurs_;
    std::array<float, 8> glow_stamps_{-1, -1, -1, -1, -1, -1, -1, -1};
    size_t glow_next_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Effect> frost_saturation_; // More colour under the glass (Efekty wysokiej jakości).
    // Scales of the frosted glass: the blur radius and how much of the tint stays over it.
    float glassBlur(float blur) const { return blur * (0.6f + 0.8f * glass_level_); }
    float glassTint() const { return std::lerp(0.92f, 0.44f, glass_level_); } // A touch clearer: frostier glass.
    std::wstring font_family_ = L"SST";
    TextLayoutCache text_layouts_;
    // TextLayoutCache variants: textAdvance's unwrapped measure, textLine (+1 + alignment override),
    // desktopCenteredText and the desktop icon glyphs; 0 is text()'s plain layout.
    static constexpr uint32_t text_variant_advance = 1, text_variant_line = 16, text_variant_centered = 32, text_variant_glyph = 48;
    uint32_t cover_accent_ = 0; // 0 = dominant poster colour.
    uint32_t ui_accent_ = AppSettings{}.ui_accent_rgb;
    uint32_t button_rgb_ = AppSettings{}.button_rgb;
    struct SceneTones { D2D1_COLOR_F ground, glow, lit, high, edge, edge_far; };
    SceneTones scene_{};                           // The pictures of layouts (picture_scenes_renderer.cpp): their colours now.
    bool scene_light_ = false;
    uint32_t glass_colour_ = 0; float glass_colour_level_ = AppSettings{}.glass_rgb_level; // Odcień szkła.
    AppSettings::ButtonIdle button_idle_ = AppSettings{}.button_idle;
    AppSettings::FocusGap focus_gap_ = AppSettings{}.focus_gap;
    float glow_level_ = AppSettings{}.glow_level;
    bool glow_pulse_ = AppSettings{}.glow_pulse;
    bool glow_trace_ = AppSettings{}.glow_trace;
    bool glass_sweep_ = AppSettings{}.glass_sweep;
    size_t glass_sweep_tile_ = 0;  // The focused tile the band passes over, and when it got the focus.
    float glass_sweep_from_ = 0;
    bool cover_art_glow_ = AppSettings{}.cover_art_glow;
    float background_grid_ = AppSettings{}.background_grid;
    // The CRT filter (crt_renderer.cpp): the frame is drawn into crt_scene_, then through the effect into
    // the real target; with the phosphor, also into the history the next frame fades from.
    crt_view::Settings crt_;
    bool crt_frame_ = false, crt_glow_only_ = false, crt_history_valid_ = false;
    std::chrono::steady_clock::time_point crt_glow_until_{}, crt_last_frame_{};
    void crtBegin();
    void crtFinish();
    void crtRelease();
#ifdef _WIN32
    Microsoft::WRL::ComPtr<ID2D1Effect> crt_effect_;
    crt_filter::Constants* crt_constants_ = nullptr;
    crt_filter::Constants crt_sent_{}; // What the effect last uploaded.
    UINT32 crt_generation_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> crt_scene_, crt_history_, crt_history_next_;
    Microsoft::WRL::ComPtr<ID2D1Image> crt_output_;
    ID2D1Factory* crt_registered_ = nullptr; // The factory the effect is registered with.
#endif
    bool wallpaper_upscale_ = AppSettings{}.wallpaper_upscale;
    AppSettings::ArtworkFit artwork_fit_ = AppSettings{}.artwork_fit;
    float artwork_zoom_ = 1;
    AppSettings::BackdropFade backdrop_fade_mode_ = AppSettings{}.backdrop_fade;
    float artwork_clarity_ = AppSettings{}.artwork_clarity;
    // Backgrounds made sharper for their place on the screen (upscale_renderer.cpp): the one shown and the one leaving.
    struct Sharpened { Microsoft::WRL::ComPtr<ID2D1Bitmap> source, bitmap; D2D1_SIZE_U size{}; uint64_t used = 0; };
    std::array<Sharpened, 2> sharpened_{};
    uint64_t sharpened_used_ = 0;
#ifdef _WIN32
    Microsoft::WRL::ComPtr<ID2D1Effect> upscale_effect_;
    upscale_filter::Constants* upscale_constants_ = nullptr;
    UINT32 upscale_generation_ = 0;
    ID2D1Factory* upscale_registered_ = nullptr;
#endif
    AppSettings::GridStyle background_grid_style_ = AppSettings{}.background_grid_style;
    // Focus outline of covers and tiles: the pulse phase (steady at its middle without pulsing),
    // the halo alpha scale and a halo stroke width (wider above 100%, never narrower than 60%).
    float glowPulse() const { return glow_pulse_ ? 0.5f + 0.5f * std::sin(elapsed_ * 2.5f) : 0.5f; }
    float glowAlpha() const { return glow_level_; }
    float glowWidth(float width) const { return width * (0.6f + 0.4f * std::max(glow_level_, 1.0f)); }
    bool light_ = false;  // The light interface (setLight): every colour through scheme::light on its way to the screen.
    bool own_colours_ = false; // OwnColours in force.
    D2D1_COLOR_F uiAccent(float alpha = 1) const {
        return D2D1::ColorF(((ui_accent_ >> 16) & 255) / 255.0f, ((ui_accent_ >> 8) & 255) / 255.0f,
                            (ui_accent_ & 255) / 255.0f, alpha);
    }
    const std::vector<GameCard>* cards_ = nullptr; // Borrowed only during paint().
    const ViewContext* context_ = nullptr;
    size_t selected_ = 0;
    bool scanning_ = true;
    // First frame of the startup library scan: its placeholder waits, so a quick scan shows none.
    std::chrono::steady_clock::time_point scanning_since_{};
    float elapsed_ = 0;
    struct StatusFade { float alpha = 0; SessionState session = SessionState::none; float stamp = 0; };
    mutable std::unordered_map<std::string, StatusFade> status_fades_;
    mutable bool status_fading_ = false; // A fade ran this frame: another frame follows (animating()).
    float detail_ = 0;
    // One slot a card, made for those whose pictures are used (sparse_slots.hpp).
    using CoverSlots = SparseSlots<Cover>;
    CoverSlots covers_;
    CoverSlots logos_;
    CoverSlots heroes_;
    int prune_wait_ = 0; // Frames to the next look for slots to give back (pruneSlots).
    std::vector<Cover> artwork_thumbnails_;
    // Moving tiles of Zmień grafikę, indexed like artwork_thumbnails_: one bitmap each, the loop's
    // frame of the moment copied in (stepArtworkAnimations, every paint).
    struct ThumbnailAnimation {
        bool playing = false;
        std::shared_ptr<const animated_image::Frames> frames;
        std::chrono::steady_clock::time_point started{};
        size_t shown = SIZE_MAX;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> brush;
    };
    std::vector<ThumbnailAnimation> artwork_animations_;
    void stepArtworkAnimations(size_t focus);
    void fillCell(ID2D1Bitmap* picture, D2D1_RECT_F r, D2D1_RECT_F source, float opacity);
    bool drawArtworkPreview(uint32_t id, D2D1_RECT_F r);
    // A card slot showing an animation's frame: the slot, and its still to put back.
    struct ArtFrame {
        CoverSlots* slots = nullptr;
        size_t index = 0;
        ImageBytes still_pixels;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> still_bitmap;
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> still_brush;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> frame;
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> brush;
    };
    std::vector<ArtFrame> art_frames_;
    // A bitmap animated artwork's frames are copied into (in place): drawn without the upscaler.
    bool liveBitmap(ID2D1Bitmap* bitmap) const;
    static const Cover* artHolding(const CoverSlots& slots, size_t index, const ImageBytes& still) {
        return index < slots.size() && slots[index].bitmap && slots[index].same(still) ? &slots[index] : nullptr;
    }
    Cover file_browser_preview_;
    std::vector<Cover> file_thumbs_; // Its rows' small pictures, by entry.
    Cover notification_cover_;
    std::array<D2D1_RECT_F, 2> notification_buttons_{}; // The toast's buttons as last drawn; empty without any.
    Cover snitch_avatar_; // Snitch: the profile shortcut's picture (ViewContext::snitch_avatar).
    Cover custom_poster_; // Dodaj / Edytuj grę: the poster beside the fields (ViewContext::custom_poster).
    std::array<Cover, 7> props_art_; // Właściwości gry → Grafika: cover, poster, landscape, hero, logo, disc, box scan previews.
    Cover meta_poster_;   // Edytuj metadane: the game's poster beside the fields (ViewContext::meta_poster).
    std::vector<Cover> find_thumbs_ = std::vector<Cover>(meta_find::visible); // Identyfikuj grę: each row's picture.
    std::vector<Cover> band_covers_; // Siatka's collection tiles: three covers each (ViewContext::band_tiles).
    Cover overlay_picture_; // Dostosuj wygląd → Nakładka: the game behind the preview (ViewContext::theme_overlay_picture).
    std::vector<Cover> place_images_; // The places' tiles, the side panel's rows and the running games' cards (placeImage).
    std::vector<Cover> switcher_covers_; // Guide's Przełącz grę: each running game's cover (ViewContext::game_switcher).
    Cover companion_photo_; // The picture she sent in the chat.
    // The gliding focus frame of card rows: TV settings' companions, desktop settings', the picker,
    // the TV layouts in Settings, the controller tiles (Settings → Kontrolery and the Kontrolery screen).
    static constexpr int wardrobe_surface = 5;
    std::array<SpringBox, wardrobe_surface + 1> companion_card_focus_;
    std::unordered_map<uint64_t, Spring> store_tile_springs_;
    std::unordered_map<uint64_t, float> store_tile_at_;
    SpringBox store_bar_glide_;
    float store_bar_at_ = 0;
    bool store_bar_init_ = false;
    SpringBox store_focus_ring_;
    float store_focus_at_ = 0;
    bool store_focus_init_ = false;
    std::string store_focus_owner_;
    std::wstring store_focus_title_;
    SpringBox store_menu_glide_;
    float store_menu_at_ = 0;
    bool store_menu_init_ = false;
    std::unordered_map<uint64_t, Spring> screenshot_tile_springs_;
    std::unordered_map<uint64_t, float> screenshot_tile_at_;
    SpringBox screenshot_focus_ring_;
    float screenshot_focus_at_ = 0;
    bool screenshot_focus_init_ = false;
    SpringBox screenshot_bar_glide_;
    float screenshot_bar_at_ = 0;
    bool screenshot_bar_init_ = false;
    SpringBox screenshot_drop_glide_;
    float screenshot_drop_at_ = 0;
    bool screenshot_drop_init_ = false;
    float store_search_progress_ = 0;
    float store_search_at_ = 0;
    std::string store_search_owner_;
    float plugin_scroll_smooth_ = 0;
    float plugin_scroll_at_ = 0;
    bool plugin_scroll_init_ = false;
    std::string plugin_scroll_owner_;
    std::wstring plugin_scroll_title_;
    std::array<float, wardrobe_surface + 1> companion_card_frame_{-1, -1, -1, -1, -1, -1};
    // Settings → Asystent: the cards' slider gliding to its first card (fractional), and when it last moved.
    float companion_strip_first_ = 0, companion_strip_time_ = -1;
    float layout_strip_first_ = 0, layout_strip_time_ = -1; // The layout slider (glideLayoutStrip).
    Cover companion_photo_large_; // The same, decoded larger once it is enlarged.
    std::map<std::string, Cover> companion_feed_images_; // Only the phone's visible neighbourhood.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> feed_body_font_, feed_small_font_, feed_title_font_;
    std::vector<Cover> plugin_thumbnails_; // Drawer images, independent of underlying library cards.
    glance_ui::Grid glance_grid_; // The desktop window's cards of Glance, as last drawn.
    std::vector<Cover> glance_thumbnails_;
    std::vector<Cover> screenshot_thumbs_;
    int screenshots_first_ = 0, screenshots_last_ = -1; // The tiles the last frame drew.
    std::vector<Cover> screenshot_group_covers_;
    Cover screenshot_full_;
    std::vector<Cover> recap_images_;   // Podsumowanie's games (recap_renderer.cpp).
    Microsoft::WRL::ComPtr<IDWriteTextFormat> recap_bold_font_, recap_semi_font_, recap_text_font_;
    std::wstring recap_fonts_family_;
    std::vector<std::vector<uint8_t>> recap_film_; // Drawn, not taken yet.
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> recap_surface_;
    bool recap_film_failed_ = false;
    D2D1_MATRIX_3X2_F recap_world_ = D2D1::Matrix3x2F::Identity(); // From its canvas to the target.
    std::vector<Cover> profile_images_; // Profil's pictures (Launcher::profile_slots_).
    Cover aurelia_cover_; // The game whose Aurelia pages are open.
    std::vector<Cover> recomp_images_;  // Recompy's open game: cover, key art, logo.
    Cover install_art_, install_next_, install_scan_; // The stores' install dialog: its game's cover, one that came later, the disc's real print.
    std::string install_art_key_;
    recomps_ui::Motion recomp_motion_, install_motion_, download_motion_;
    // The light on a disc (disc_light.hpp): its bare side and the lacquer's, made anew when the disc leans.
    static constexpr int disc_light_side = 128;
    disc_light::Sheet disc_sheet_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> disc_bare_, disc_gloss_;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> disc_bare_brush_, disc_gloss_brush_;
    int disc_light_x_ = 1000, disc_light_y_ = 1000; // The lean they were made for, in steps.
    // Where the last frame showed a disc or cartridge (medalNear): the frame, its centre and its reach.
    struct { uint64_t frame = 0; float x = 0, y = 0, reach = 0; } medal_spot_;
    std::vector<Cover> storage_covers_; // Pamięć masowa: square game covers for largest/library/duplicate rows.
    std::vector<Cover> music_covers_;   // Soundtrack Player & Media tile square album/game covers.
    std::vector<Cover> desktop_recent_ = std::vector<Cover>(6); // setDesktopRecent's slots.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> profile_name_font_, profile_value_font_, profile_big_font_, profile_title_font_, profile_body_font_, profile_small_font_;
    std::wstring profile_fonts_family_;
    std::unordered_map<std::string, Cover> widget_icons_;
    SparseSlots<std::array<Cover, 4>> tile_thumbnails_; // Indexed like covers_.
    CoverSlots posters_;                        // Flix posters/capsules, indexed like covers_.
    std::vector<Cover> launch_art_{2};                  // The starting game: its poster or cover, and its disc's print.
    CoverSlots discs_;                          // Coverflow: selected, retracting, and one look-ahead.
    settings_ui::Rect details_achievements_{};           // Set by drawDetails().
    settings_ui::Rect details_comparison_{};
    std::unordered_map<uint64_t, Cover> avatars_;
    std::vector<settings_ui::Rect> finder_chips_; // Szukaj's groups as drawn last (an empty one: not shown).
    settings_ui::Rect rating_link_{};
    // By companion_ui::spriteId (look, frame, emotion, costume); `missing` remembers a frame the
    // executable does not contain.
    struct CompanionSprite { Cover cover; bool missing = false; };
    std::unordered_map<int, CompanionSprite> companion_sprites_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> companion_stroke_; // Round caps and joins for her marks.
    settings_ui::Rect companion_bubble_{};
    RatingStars rating_stars_;
    settings_ui::Rect companion_photo_rect_{};
    struct CompanionLink { settings_ui::Rect rect; std::wstring title; };
    std::vector<CompanionLink> companion_links_;
    std::vector<CompanionLink> companion_videos_;
    // Her Metro tile as drawn this frame, for her bubble over the other tiles.
    struct TileMouth { D2D1_RECT_F tile; float mouth, alpha; };
    std::optional<TileMouth> companion_tile_mouth_;
    float companion_scroll_limit_ = 0;
    Cover tile_backdrop_;
    std::unordered_map<std::wstring, Cover> platform_badges_;
    // The background picture on screen and the one fading out, followed by their encoded bytes:
    // a rebuilt shelf or a new decode of the same picture continues it from its visible level
    // instead of cross-fading it into a shifted copy of itself.
    struct HeroLayer {
        ImageBytes pixels;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        HeroTone tone = HeroTone::full;
        float level = 0;       // Visible share, 0..1.
        CropFocus focus;       // Its slot's focus (Cover::focus).
        float brightness = 0.35f; // Its slot's (Cover::brightness).
    };
    HeroLayer hero_shown_, hero_leaving_;
    // The cross-fade from hero_leaving_ to hero_shown_, linear 0..1 (1: settled). It advances with
    // the frame clock or with detail_'s growth, whichever is more (a test sets detail_ directly).
    float hero_mix_ = 1;
    // PSfive: a new game's background comes in slightly enlarged and settles (hero_zoom_seconds);
    // the details' depth enlarges every picture a little more (set by drawPsfive around drawBackground).
    ID2D1Bitmap* hero_zoom_bitmap_ = nullptr; // Compared only, never used.
    std::chrono::steady_clock::time_point hero_zoom_at_{};
    static constexpr float hero_zoom_seconds = 0.9f;
    float depth_zoom_ = 1;
    // The wallpaper behind home tiles: faded in and out (it waits while the focused game's own background loads).
    float home_wallpaper_mix_ = 0, home_wallpaper_target_ = 0;
    std::chrono::steady_clock::time_point home_wallpaper_at_{};
    float hero_detail_seen_ = 0;
    std::chrono::steady_clock::time_point hero_frame_{};
    bool hero_waiting_ = false; // A ready picture waits for the focus to settle or a fade to finish.
    Cover kept_hero_; // One selected hero (including an in-flight decode) across a card rebuild.
    ScreenMode painted_screen_ = ScreenMode::shelves;
    bool screen_changed_ = false;
    ScreenMode background_screen_ = ScreenMode::shelves;
    float full_screen_from_ = 0, full_screen_mix_ = 0;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> main_target_;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext1> main_realizer_;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> screen_ui_target_;
    // Dostosuj wygląd: the home screen drawn into its own target, shown scaled in the preview.
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> theme_main_target_;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext1> theme_main_realizer_;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> theme_scene_target_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> theme_scene_bitmap_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> video_bitmap_;
    // Tapeta: its picture, its video's latest frame, where it shows, whether this frame drew it.
    Cover wallpaper_;
    Cover sign_in_picture_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> wallpaper_video_, wallpaper_preview_video_;
    float wallpaper_video_brightness_ = 0.35f; // Follows the frames; one kept on the GPU is taken as dark.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> boot_video_;
    uint32_t exit_color_ = 0x57D1F0;
    struct WallpaperPlaces { bool menus = true, artwork = true, tiles = true; } wallpaper_places_;
    bool wallpaper_drawn_ = false;
    // Gablota: its fonts (thin, heavy), the names laid out, its grain, the page's colour on its way, and what stands where.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> showcase_fonts_[2];
    std::unordered_map<std::wstring, ShowcaseName> showcase_names_;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> showcase_grain_;
    const void* showcase_grain_target_ = nullptr;
    D2D1_COLOR_F showcase_colour_{}, showcase_wanted_{};
    float showcase_at_ = -1;
    std::vector<std::pair<size_t, D2D1_RECT_F>> showcase_rows_;
    std::array<D2D1_RECT_F, 2> showcase_actions_{};
    // Its console: how it stood last, and its picture where it is not drawn in 3D.
    struct ConsolePicture {
        console_model::Exhibit of;
        console_model::View view;
        console_model::Outline outline;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    } console_;
    bool metro_light_ = false; // Metro's own light page; the light interface turns every page light by itself (metroLight()).
    bool metroLight() const { return metro_light_ && !light_; }
    bool drawWallpaperBackdrop(float opacity);
    // PSfive's details under the row (psfive_details_renderer.cpp): screenshots and similar games' covers.
    std::vector<Cover> psfive_shots_, psfive_similar_;
    Cover psfive_shot_full_;
    void drawPsfiveDetails();
    void drawPsfiveDetailsVeil(); // Under the logo and buttons.
    void drawPsfiveTextView(const std::wstring& title, const std::wstring& text, float scroll = 0);
    void drawPsfiveCardModal(const std::wstring& title, const ViewContext::PsfiveDetails& details);
    void drawGlassCardFocus(D2D1_RECT_F rect, float radius, D2D1_COLOR_F tint, float alpha);
    // An achievements card's body (PSfive's details and Szczegóły): a ring of the share with its
    // percent, the count beside it.
    void drawAchievementRing(settings_ui::Rect card, uint32_t unlocked, uint32_t total, float alpha);
    // A Czas gry card's body (both): the play time, when last played, and the details plugin's
    // comparison with the main story (HowLongToBeat) with its bar.
    void drawPlaytimeBody(settings_ui::Rect card, const std::wstring& playtime, const std::wstring& last_played,
                          const plugins::TimeComparison* comparison, std::optional<uint64_t> played, float alpha);
    void drawTrophy(float cx, float cy, float alpha); // The achievements cards' cup, before their heading.
    void drawCardIcon(int kind, float cx, float cy, float alpha); // 0 trophy, 1 clock, 2 description, 3 info.
    ID2D1StrokeStyle* roundStroke();
    // Smooth entrance (0..1) for modals/popups without launcher-side state; resets automatically after a frame gap.
    float modalEntrance(uint32_t id, float duration = 0.18f);
    // Smooth hover (0..1) for desktop controls (100 ms ease).
    float smoothHover(uint64_t key, bool hovered);
    // A control known by its place on the screen: moved, it is another one and starts where it should be.
    uint64_t placeKey(D2D1_RECT_F r) const;
    static uint64_t rowKey(std::wstring_view text, uint64_t salt = 0) { return (std::hash<std::wstring_view>{}(text) ^ (salt * 0x9E3779B97F4A7C15ull)) | 1; }
    float smoothNumber(uint64_t key, float value); // Glides to a new value within about 180 ms.
    float pressScale(bool target); // The button just pressed: to 97% and back.
    void beginFrameFade();
    void drawFrameFade();
    void keepFrame();
    // A count in its badge: a new number comes in from below, the old one leaves upwards.
    void rollCount(uint64_t key, const std::wstring& text, float left, float cy, float width, float height, IDWriteTextFormat* font, D2D1_COLOR_F ink);
    // Smooth fill reveal for achievement ring (420 ms ease-out).
    float ringReveal(uint32_t id, float share);
    // Smooth width interpolation for bottom-right hints pill.
    float smoothHintsWidth(float target);
    float smoothFlow(int page, float target);
    // A screenshot full screen (PSfive's sheet, Szczegóły): its full picture, else the strip's.
    void drawShotViewer(size_t shot, size_t shots);
    // Szczegóły's strips under the cards (details_media_renderer.cpp): Tryb TV's, and the desktop
    // sheet's sections from `y` (returns where they end).
    void drawDetailsMedia(const details_layout::Layout& layout, const details_layout::Actions& actions, int focus);
    float drawDesktopDetailsMedia(float left, float right, float y, const desktop_ui::SheetView& view);
    // The large game menu (menu_dialog_renderer.cpp).
    void drawContextMenuDialog();
    context_menu::Rows dialogMenuRows() const; // As Launcher::menuRows built them.
    context_menu::Dialog menuDialogPanel(const context_menu::Rows& rows) const;
    Microsoft::WRL::ComPtr<ID2D1Effect> video_blur_; // Fill behind 4:3 videos.
    std::chrono::steady_clock::time_point video_started_{};
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cinematic_hero_, cinematic_previous_hero_;
    CropFocus cinematic_focus_{}, cinematic_previous_focus_{};
    // Album's page colour, going over from one picture's to the next one's.
    ID2D1Bitmap* album_picture_ = nullptr; // Compared only.
    D2D1_COLOR_F album_from_{}, album_to_{}, album_tone_{};
    std::chrono::steady_clock::time_point cinematic_changed_{};
    bool cinematic_waiting_ = false; // A settled picture waits for the cross-fade under way.
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> steelbook_edge_;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> steelbook_light_, steelbook_sheen_, steelbook_haze_;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> steelbook_streak_; // A8 smooth anisotropic band across the brush lines.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> steelbook_surface_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> media_edge_, disc_metal_;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> disc_wedge_; // A 6° slice of the unit circle: the disc's rainbow sweep.
    // Cartridges and diskettes (medium_renderer.cpp): the shapes used last and their pictures under the lamp.
    struct MediumImage {
        media_relief::Shape shape{};
        int side = 0;
        uint32_t tint = 0;
        int lean_x = 0, lean_y = 0;
        uint64_t used = 0; // The last frame that showed it.
        Microsoft::WRL::ComPtr<ID2D1Bitmap> body, over;
    };
    std::vector<MediumImage> medium_images_;
    std::vector<std::pair<std::pair<media_relief::Shape, int>, media_relief::Relief>> medium_reliefs_;
    media_relief::Sheet medium_sheet_;
    // Półka (shelf_renderer.cpp): the floor under the reflections, the reflections' fade, a face's
    // shading and gloss, and the light behind the focused cover.
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> shelf_floor_, shelf_fade_, shelf_shade_, shelf_gloss_;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> shelf_glow_;
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> shelf_spines_; // shelfSpine, by content.
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> package_bands_; // packageBand, by console and logo.
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> package_light_; // A front's light from above: brighter top, darker foot.
    // fadingLine: every gliding name of the frame (a list's focused row, the category pill...), since when it shows.
    struct Marquee { std::chrono::steady_clock::time_point since{}; bool used = true; };
    std::map<std::wstring, Marquee> marquees_;
    bool marquee_active_ = false;
    uint64_t slot_generation_ = 0; // resetCovers/keepCovers/remapCovers.
    Microsoft::WRL::ComPtr<ID2D1Factory> factory_;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> target_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> window_target_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> exit_frame_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> screen_frame_;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> screen_bow_target_;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> blade_left_shape_, blade_left_rim_, blade_right_shape_, blade_right_rim_;
    float blade_cache_height_ = 0.0f;
    int blade_cache_shape_ = -1;
    // The library's last frame before a page opened over it (armed by Launcher::desktopLeaveLibrary): the
    // page sits over it, barely dimmed. Stale once the library is drawn again.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> desktop_backdrop_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> editor_scene_; // Game properties keep the page below them still.
    bool editorSceneReady(const ViewContext& context);
    void captureEditorScene();
    int scene_layer_ = 0; // The layer over the page (editorSceneReady) and since when.
    std::chrono::steady_clock::time_point scene_from_{};
    Microsoft::WRL::ComPtr<ID2D1Bitmap> kept_scene_; // Szczegóły w oknie: the screen it was opened from, until it is blurred.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> kept_blur_;  // That screen blurred, a quarter of its size: once, not in every frame.
    bool keep_scene_armed_ = false;
    std::chrono::steady_clock::time_point frame_refused_{};
    bool desktop_backdrop_armed_ = false, desktop_backdrop_fresh_ = false;
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID2D1Geometry>> brand_icons_; // Built once (device-independent).
    // desktopGlyph's Phosphor icons (src/ui/phosphor_icons.hpp) by code point, built once; empty: none (the font draws it).
    std::unordered_map<wchar_t, Microsoft::WRL::ComPtr<ID2D1Geometry>> phosphor_geometries_;
    // Tessellated once per mark and device scale (ID2D1DeviceContext1), not on every frame.
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID2D1GeometryRealization>> brand_realizations_;
    // Desktop posters: the tile shape tessellated once per poster size, tile shape and scale
    // (every poster of the grid has the same size) - its fill, 1-DIP outline and the four soft
    // shadow layers - and drawn translated, instead of new geometry on every frame.
    struct PosterShape {
        Microsoft::WRL::ComPtr<ID2D1Geometry> geometry; // At the origin, the poster's size.
        Microsoft::WRL::ComPtr<ID2D1GeometryRealization> fill, outline;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> shadow; // The four layers at full strength, drawn at the strength wanted.
        D2D1_RECT_F shadow_box{};                   // Where it lies around the poster's origin (DIPs).
        uint64_t used = 0;
    };
    std::unordered_map<uint64_t, PosterShape> poster_shapes_;
    uint64_t poster_shape_clock_ = 0;
    const PosterShape* posterShape(float width, float height);
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> desktop_shade_, desktop_fade_top_, desktop_fade_bottom_, desktop_hero_fade_, desktop_continue_fade_;
    ID2D1LinearGradientBrush* desktopGradient(Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush>& cached, D2D1_COLOR_F from, D2D1_COLOR_F to, float y0, float y1);
    bool exit_capture_attempted_ = false;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> exit_line_;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> exit_glow_;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> squircle_;
    // Unit geometry: less than a quarter pixel of flattening error at 4096 px.
    static constexpr float squircle_tolerance = D2D1_DEFAULT_FLATTENING_TOLERANCE / 4096.0f;
    // XMB and Flix: smaller squircle corners (see compact_corner in renderer.cpp). The unit square
    // for cards drawn in unit space, and per-aspect unit shapes for rectangular tiles.
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> squircle_compact_;
    mutable std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID2D1PathGeometry>> compact_shapes_; // By aspect * 256.
    mutable std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID2D1PathGeometry>> capped_shapes_; // By aspect and corner.
    float corner_reference_ = 0; // Metro: tileShape rounds corners as for this shorter side at most; 0 = off.
    float squircle_corner_ = 0.5f; // Corner / shorter side of the tiles being drawn; 0.5 = full squircle.
    // Where the screen's canvas sits in the target: a TV screen inside a desktop sheet
    // (drawDesktopEmbedded) is moved to the sheet's body. Code that sets its own transform for a
    // card (drawCard) starts from canvasBase(), never from the bare scale.
    D2D1::Matrix3x2F canvas_offset_ = D2D1::Matrix3x2F::Identity();
    D2D1::Matrix3x2F canvasBase() const { return D2D1::Matrix3x2F::Scale(viewport_.scale, viewport_.scale) * canvas_offset_; }
    // Device-dependent: made with the target, released with it.
    Microsoft::WRL::ComPtr<ID2D1DeviceContext1> realizer_;
    Microsoft::WRL::ComPtr<ID2D1GeometryRealization> squircle_fill_;
    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID2D1GeometryRealization>> squircle_strokes_; // By quantised width.
    Microsoft::WRL::ComPtr<ID2D1GeometryRealization> squircle_compact_fill_;
    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID2D1GeometryRealization>> squircle_compact_strokes_;
    Microsoft::WRL::ComPtr<ID2D1Layer> quick_layer_; // Clips the dark icon pass to the quick bar circle.
    // Device-independent: built on first use per family, kept across device loss.
    std::unordered_map<int, ControllerArt> controller_art_;
    std::unordered_map<int, std::array<Microsoft::WRL::ComPtr<ID2D1Geometry>, 2>> controller_icons_; // Ready icons: both tones.
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> controller_art_stroke_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> round_stroke_;
    uint64_t frame_seq_ = 0;
    mutable bool ui_animating_ = false;
    struct ModalAnim { std::chrono::steady_clock::time_point started{}; uint64_t last_frame = 0; };
    std::unordered_map<uint32_t, ModalAnim> modal_anims_;
    struct HoverAnim { float value = 0; std::chrono::steady_clock::time_point stamp{}; uint64_t last_frame = 0; };
    std::unordered_map<uint64_t, HoverAnim> hover_anims_;
    // motion_renderer.cpp: the last frame, the one fading out over the new ones, counts rolling to a new number.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> last_frame_, fading_frame_;
    uint32_t fade_serial_ = 0;
    std::optional<std::chrono::steady_clock::time_point> fade_started_;
    struct CountAnim { std::wstring text, old; std::chrono::steady_clock::time_point started{}; uint64_t last_frame = 0; };
    std::unordered_map<uint64_t, CountAnim> count_anims_;
    // What moves only when Animacje przejść ekranów is on and how long ago it began.
    bool moves() const { return context_ && context_->motion_enabled; }
    float motionAge(std::chrono::steady_clock::time_point from) const;
    // The home's logo or title: the last game's goes out while the new one comes in.
    struct HeroName { std::string key; Cover logo; std::wstring text; D2D1_RECT_F at{}, source{}; float alpha = 0; };
    HeroName hero_name_, hero_name_left_;
    std::chrono::steady_clock::time_point hero_name_at_{};
    uint64_t hero_name_frame_ = 0;
    bool hero_name_quick_ = false;
    float heroNameChange(const std::string& key);
    void drawLeavingHeroName(float alpha);
    struct LeavingCard { D2D1_RECT_F at{}; Cover picture; float alpha = 1; std::chrono::steady_clock::time_point started{}; };
    std::vector<LeavingCard> leaving_cards_;
    void drawLeavingCards();
    // Szukaj: where each row stood in the last frame, so that it glides to its new place.
    struct FinderSeen { uint64_t key = 0; finder::Row row; Cover picture; settings_ui::Rect at{}; D2D1_RECT_F art{}; float column = 0; bool cover = false, from_card = false; };
    std::vector<FinderSeen> finder_seen_, finder_gone_;
    std::vector<uint64_t> finder_keys_;
    std::unordered_map<uint64_t, D2D1_POINT_2F> finder_from_;
    std::chrono::steady_clock::time_point finder_moved_at_{};
    uint64_t finder_frame_ = 0;
    // The focus outline on its own springs, and how far each cover has grown under it.
    SpringBox finder_ring_;
    bool finder_ring_valid_ = false;
    float finder_ring_scroll_ = 0, finder_ring_at_ = 0;
    std::unordered_map<uint64_t, Spring> finder_lifts_;
    // The game's properties: the lit tab on its way, the page coming in from the same side.
    struct TabSlide { int tab = -1, count = 0; float left = 0, right = 0, from_left = 0, from_right = 0, way = 0; std::chrono::steady_clock::time_point started{}; uint64_t last_frame = 0; };
    TabSlide tab_slide_;
    // A list that has to be fetched: its outline after 150 ms, then the list fading in over it. {outline, list}.
    struct ListWait { bool loading = false, shown = false; std::chrono::steady_clock::time_point at{}; uint64_t last_frame = 0; };
    std::unordered_map<uint32_t, ListWait> list_waits_;
    std::pair<float, float> listWait(uint32_t key, bool loading);
    float holdScale(bool held);
    float holdDim() const { return 1 - 0.65f * std::min(1.0f, context_->enter_hold * 8); }
    void drawHoldCharge(ID2D1Geometry* shape, float alpha);
    void dropMovingPictures() { hero_name_ = {}; hero_name_left_ = {}; leaving_cards_.clear(); finder_seen_.clear(); finder_gone_.clear(); }
    struct RingAnim { float share = -1; std::chrono::steady_clock::time_point started{}; uint64_t last_frame = 0; };
    std::unordered_map<uint32_t, RingAnim> ring_anims_;
    // Bottom-right hints pill smooth width interpolation.
    // The game's panel, its scrolling column (custom_game_ui::State::flow_scroll) on its way; another page starts at its place.
    int flow_page_ = -1;
    float flow_at_ = 0;
    bool flow_moving_ = false;
    std::chrono::steady_clock::time_point flow_stamp_{};
    uint64_t flow_last_frame_ = 0;
    std::optional<AppSettings::HintStyle> hint_style_shown_; // While the studio draws a style's card.
    float hints_width_ = 0;
    std::chrono::steady_clock::time_point hints_stamp_{};
    uint64_t hints_last_frame_ = 0;
    // Shot viewer crossfade between adjacent screenshots.
    size_t shot_last_index_ = SIZE_MAX;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> shot_prev_bitmap_;
    std::chrono::steady_clock::time_point shot_changed_{};
    // Desktop grid ambient glow smooth crossfade.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> desktop_ambient_, desktop_ambient_prev_;
    std::chrono::steady_clock::time_point desktop_ambient_at_{};
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> play_glyph_; // Unit triangle around the origin.
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> solid_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> shade_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> install_vignette_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> status_shade_, column_shade_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> artwork_fade_; // The free edge of a whole background (pushArtworkFade).
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> aura_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> backdrop_fade_;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> grid_mask_; // drawBackgroundGrid's dot tile.
    int grid_mask_cell_ = 0;
    AppSettings::GridStyle grid_mask_style_ = AppSettings::GridStyle::dots;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> friends_backdrop_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> category_backdrop_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> category_rail_mask_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> quick_fade_; // Black rising from the bottom edge under the quick bar.
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> quick_ring_; // Quick bar focus ring: bright at the start point, faint opposite.
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> psfive_shade_; // PSfive: the background darker under the row and the buttons.
    // Frosted glass: copies of the scene by size (the PSfive buttons and a dialog differ every
    // frame), the blur over the last one and where it was copied from (device pixels).
    std::array<Microsoft::WRL::ComPtr<ID2D1Bitmap>, 4> frost_bitmaps_;
    size_t frost_next_ = 0;
    // gradientStops: by their stops (position and colour of each), the least recently used going past 64.
    struct GradientEntry {
        std::array<float, 20> key{};
        UINT32 count = 0;
        uint64_t used = 0;
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
    };
    std::vector<GradientEntry> gradient_cache_;
    uint64_t gradient_uses_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Effect> frost_blur_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> frost_foreground_;
    Microsoft::WRL::ComPtr<ID2D1Effect> frost_composite_;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> orbit_target_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> orbit_ink_;
    Microsoft::WRL::ComPtr<ID2D1Effect> orbit_blur_;
    D2D1_POINT_2F frost_origin_{};
    bool frost_ready_ = false;
#ifdef _WIN32
    Microsoft::WRL::ComPtr<ID2D1Bitmap> frost_copy_;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> frost_down_rt_;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> frost_baked_rt_;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> frost_baked_ctx_;
    Microsoft::WRL::ComPtr<ID2D1Effect> frost_crop_;
    Microsoft::WRL::ComPtr<ID2D1Effect> frost_baked_sat_;
    Microsoft::WRL::ComPtr<ID2D1Effect> frost_baked_blur_;
    D2D1_RECT_F frost_dest_rect_{};
    D2D1_RECT_F frost_src_rect_{};
    bool frost_baked_ready_ = false;
#endif
    // Linux: the capture is Impeller's (launchme_d2d.h), drawn with a backdrop blur, not a copy.
    bool frost_native_ = false;
    D2D1_RECT_F frost_bounds_{};
    float frost_sigma_ = 0;
    // Metro shortcut tiles: Biblioteka, Platformy PC, Emulacja, Ustawienia (renderer_resources.cpp).
    std::array<Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush>, 6> metro_gradients_;
    std::vector<settings_ui::Rect> metro_tab_rects_; // As drawn last; one per page.
    std::vector<settings_ui::Rect> psfive_tab_rects_; // As drawn last; one per PSfive tab.
    Microsoft::WRL::ComPtr<ID2D1Layer> category_rail_layer_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    std::array<Microsoft::WRL::ComPtr<IDWriteTextFormat>, 7> hud_fonts_; // The counter's, by AppSettings::hud_font; made when first drawn.
    std::array<Microsoft::WRL::ComPtr<IDWriteTextFormat>, 4> font_samples_; // Dostosuj wygląd: each font in its own face.
    Microsoft::WRL::ComPtr<IDWriteFontCollection1> sst_fonts_;
    Microsoft::WRL::ComPtr<IDWriteFontCollection1> lexend_fonts_; // The Lexend files beside the program.
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
    // The achievement toast's icon (achievement_toast_renderer.cpp): for one toast, on one target.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> toast_icon_;
    const void* toast_icon_target_ = nullptr;
    uint64_t toast_icon_id_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> toast_backdrop_;
    const void* toast_backdrop_source_ = nullptr;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> hero_font_, label_font_, cd_pen_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> button_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> action_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> category_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> menu_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> sidebar_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> category_active_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> friend_name_font_, friend_status_font_, friend_section_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> toast_font_, toast_sub_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> settings_heading_font_, settings_body_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> prompt_body_font_; // A question's explanation under its panel (Wyklucz grę...).
    Microsoft::WRL::ComPtr<IDWriteTextFormat> details_body_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> clock_font_, clock_date_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> metro_tab_font_; // Metro page tabs.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> install_figure_font_; // An installation's card: how much is there.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> psfive_name_font_; // PSfive: the focused game's name beside its badge.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> psfive_clock_font_; // PSfive: the clock in the top bar.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> psfive_tab_font_, psfive_tab_idle_font_; // PSfive tabs: active, the others.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> psfive_button_font_; // PSfive "Graj".
    Microsoft::WRL::ComPtr<IDWriteTextFormat> psfive_summary_font_; // PSfive and Scena: Krótki opis.
    struct SummaryFit { std::wstring source; float width = 0; IDWriteTextFormat* font = nullptr; std::wstring text; };
    SummaryFit summary_fit_; // The last shortSummary (it measures word by word: once per game).
    Microsoft::WRL::ComPtr<IDWriteTextFormat> tile_value_font_; // All widget values/statuses, wrapping.
    Microsoft::WRL::ComPtr<IDWriteTextFormat> index_font_; // Quick scroll initial, centred.
    // Desktop mode: compact type for the mouse and the icon font (Segoe Fluent Icons / MDL2 Assets).
    Microsoft::WRL::ComPtr<IDWriteTextFormat> desktop_font_, desktop_strong_font_, desktop_small_font_, desktop_label_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> desktop_title_font_, desktop_heading_font_, desktop_button_font_, desktop_icon_font_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> desktop_body_font_; // 15 px: Kolekcje's rows.
    bool createDesktopFonts();
    bool desktop_viewport_ = false;
    bool handheld_ = false;
    int text_size_ = 0; // AppSettings::tv_text.
    float desktop_pane_height_ = 0;
    std::vector<settings_ui::Rect> desktop_chips_;
    std::vector<settings_ui::Rect> desktop_filter_chips_;
    std::vector<settings_ui::Rect> desktop_plugin_chips_;
    settings_ui::Rect desktop_chip_add_{}, desktop_rating_{}, desktop_protondb_{}, desktop_hardware_{}, desktop_auto_backup_{}, desktop_achievements_{}, desktop_cloud_{}, desktop_backup_{};
    std::array<settings_ui::Rect, 2> desktop_sections_{}; // The details column's Opis and Informacje headings (they fold).
    std::chrono::steady_clock::time_point skeleton_at_{}; // The last frame that drew a skeleton.
    std::array<settings_ui::Rect, 2> desktop_studios_{};
    std::vector<desktop_ui::SheetHotspot> desktop_hotspots_;
    desktop_ui::DialogKind desktop_modal_ = desktop_ui::DialogKind::none;
    std::vector<desktop_ui::SheetHotspot> desktop_modal_hotspots_;
    std::optional<settings_ui::Rect> desktop_modal_clip_;
    // The desktop window (ViewContext::desktop_window): Tryb TV's dialogs and screens drawn with
    // solid panels, outlined buttons and plain dimming instead of glass and pills.
    bool desktop_style_ = false;
    float desktop_sheet_height_ = 0;
    // The pane's background picture and the one it replaces, cross-faded.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> desktop_hero_, desktop_hero_previous_;
    std::chrono::steady_clock::time_point desktop_hero_changed_{};
    uint64_t desktop_pane_frame_ = 0; // The last frame the pane drew a game: a pane opening anew fades from no old picture.
    std::unordered_map<IDWriteTextFormat*, TypeMetrics> type_metrics_; // Cleared with the fonts.
    // Screensaver: image slots and resources made on first use, released with the target.
    std::array<Cover, screensaver_slots> saver_slots_;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> saver_context_; // Perspective DrawBitmap (Windows 8+).
    bool saver_context_checked_ = false;
    bool perspective_boxes_ = false;
    float saver_alpha_ = 1;
    Microsoft::WRL::ComPtr<ID2D1Layer> saver_layer_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> saver_mask_, saver_sheen_, saver_shade_;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> saver_shadow_;
    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush>> saver_glows_; // By RGB.
