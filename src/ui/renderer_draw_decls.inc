// Private drawing helpers and internal structs of Renderer (included inside class Renderer).
private:
    struct SteelbookMaterial {
        ImageBytes source;
        std::shared_ptr<DecodeTicket> decoding;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> brush;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> gloss; // A8 polished dark ink; null when the art has none.
        Microsoft::WRL::ComPtr<ID2D1Bitmap> matte; // A8 grainy matte print (neither foil nor lacquer).
        Microsoft::WRL::ComPtr<ID2D1Bitmap> relief; // Embossed high-contrast edges; null without strong edges/effects.
        Microsoft::WRL::ComPtr<ID2D1Effect> rim_light, rim_shade; // Relief . light direction -> white/black rims.
        Microsoft::WRL::ComPtr<ID2D1Effect> lighting, highlight, masked;
        Microsoft::WRL::ComPtr<ID2D1Effect> surface_transform, printed;
        std::chrono::steady_clock::time_point revealed{};
        bool failed = false;
    };
    struct Cover {
        ImageBytes pixels; // Encoded bytes; kept to rebuild the bitmap after device loss (low memory: see dropped).
        std::shared_ptr<DecodeTicket> decoding; // In flight on the decoder workers.
        std::chrono::steady_clock::time_point revealed{}; // Async arrival; drives a short fade-in.
        // Low memory: `pixels` let go once uploaded (droppable slots only). `source` still finds them
        // while the launcher's cache keeps them; size and hash recognise the same picture read again.
        bool droppable = false, dropped = false;
        bool photo = false; // A screenshot from the disk: `pixels` let go in every mode, larger sources taken (DecodeKind::photo).
        std::weak_ptr<const std::vector<uint8_t>> source;
        size_t source_size = 0;
        uint64_t source_hash = 0;
        bool loaded() const { return (pixels && !pixels->empty()) || dropped; }
        ImageBytes encoded() const { return pixels ? pixels : source.lock(); } // Null once nobody keeps them.
        // `other` is the picture bound here (the same buffer, or the same bytes read again).
        bool same(const ImageBytes& other) const {
            if (!other || other->empty()) return false;
            if (other == pixels) return true;
            if (!dropped) return false;
            if (source.lock() == other) return true;
            return other->size() == source_size && imageHash(*other) == source_hash;
        }
        CropFocus focus;
        uint32_t short_edge = 0; // Decode cap (DecodeKind::short_edge); 0 = full size.
        bool loose_edge = false; // DecodeKind::loose_edge: the desktop grid's cell size.
        bool hero = false;
        HeroTone tone = HeroTone::full;
        bool logo = false;
        bool has_ink_bounds = false;
        D2D1_RECT_F ink_bounds{};
        InkTone ink_tone = InkTone::strong;
        float brightness = 0.35f; // DecodedImage::brightness.
        D2D1_COLOR_F accent{0.94f, 0.96f, 0.97f, 1.0f};
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> brush;
        // Grayscale variant for a suspended game, decoded on first use only.
        Microsoft::WRL::ComPtr<ID2D1Bitmap> gray_bitmap;
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> gray_brush;
        bool gray_failed = false; // These pixels could not be made grey on this target: no retry per frame.
        std::shared_ptr<SteelbookMaterial> steelbook; // Allocated lazily for visible Coverflow posters.
        // Półka: a tiny copy of `bitmap` (drawn enlarged it is a soft blur), and the bitmap it was made from.
        Microsoft::WRL::ComPtr<ID2D1Bitmap> blurred, blurred_source;
        // Półka: `bitmap` without colour (made on the GPU on first use), and the bitmap it was made from.
        Microsoft::WRL::ComPtr<ID2D1Bitmap> desaturated, desaturated_source;
        // High-quality GPU Gaussian halo of `bitmap` (Desktop selected poster glow and optional TV art glow).
        Microsoft::WRL::ComPtr<ID2D1Bitmap> glow, glow_source;
        float glow_pad_x = 0, glow_pad_y = 0;
    };

    // Swap chain frames (swap_chain.hpp): waited for before drawing, shown after EndDraw; a lost
    // device turns into D2DERR_RECREATE_TARGET as an HWND target's EndDraw reports it.
    void beginFrame();
    HRESULT finishFrame(HRESULT drawn);
    // The target's Direct2D device (Windows; Impeller manages its own caches on Linux): its texture cache
    // bounded (low memory: less), and caches unused for a while let go when the screen changes (at
    // most every 10 s).
#ifdef _WIN32
    Microsoft::WRL::ComPtr<ID2D1Device> d2dDevice() const;
#endif
    void limitTextureMemory();
    void releaseIdleCaches();
    static constexpr uint64_t texture_cache_budget = uint64_t{512} << 20; // Compressed art on disk.
    bool createShape();
    bool font(Microsoft::WRL::ComPtr<IDWriteTextFormat>& destination, float size,
              DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);
    bool createFonts();
    void rebuildFonts();
    void loadLocalFonts();
    bool ensureFactory();
    bool createTarget();
    bool createTargetResources();
    void discardTarget();
    void createBitmap(Cover& cover);
    void redecode(Cover& cover, uint32_t short_edge);
    // Low memory (renderer_resources.cpp): the decode request for a slot; a new picture bound to a
    // droppable slot; the same picture bound again; bytes let go after an upload.
    DecodeKind decodeKind(const Cover& cover) const;
    void bindPicture(Cover& cover, ImageBytes pixels);
    void rebindPicture(Cover& cover, const ImageBytes& pixels);
    void dropBytes(Cover& cover);
    // Default decode caps: 1024 px covers and 256 px thumbnails; in low memory the size a card is
    // drawn at on this screen (and wantEdge raises it where one is drawn larger).
    uint32_t coverEdge() const;
    uint32_t thumbnailEdge() const;
    // Low memory: `magnify` device pixels per bitmap pixel at this draw; well above 1, the picture is
    // decoded again at the size drawn (its shown bitmap stays meanwhile).
    void wantEdge(Cover& cover, float magnify);
    void upload(Cover& cover, bool reveal);
    void uploadDecoded();
    std::chrono::microseconds upload_budget_{3000}; // setUploadBudget.
    void pruneSlots(); // Gives back the slots whose picture went.
    float reveal(const Cover& cover) const;
    ID2D1BitmapBrush* grayBrush(Cover& cover);
    void updateViewport();
    void brush(D2D1_COLOR_F color);
    // A colour as this screen shows it: the light interface's (scheme.hpp), or as written.
    bool flipped() const { return light_ && !own_colours_; }
    D2D1_COLOR_F shown(D2D1_COLOR_F color) const {
        if (!flipped() || (desktop_style_ && desktop_theme::lightSurface(color))) return color; // The window's theme has a light palette of its own.
        return scheme::light(color);
    }
    HRESULT createStops(const D2D1_GRADIENT_STOP* stops, UINT32 count, ID2D1GradientStopCollection** out); // For the screen: shown() colours.
    // While it lives, colours are drawn as written in the light interface too: on pictures, on objects, shadows.
    // Off (`false`) inside such a stretch: back to the interface's (an outline or a caption beside the picture).
    struct OwnColours {
        explicit OwnColours(Renderer& renderer, bool own = true) : renderer_(renderer), before_(renderer.own_colours_) { renderer_.own_colours_ = own; }
        ~OwnColours() { renderer_.own_colours_ = before_; }
        OwnColours(const OwnColours&) = delete;
        OwnColours& operator=(const OwnColours&) = delete;
    private:
        Renderer& renderer_;
        bool before_;
    };
    // What is drawn while it lives is moved (over the transform there is) and see-through.
    struct Moved {
        Moved(Renderer& renderer, const D2D1_MATRIX_3X2_F& way, float alpha);
        ~Moved();
        Moved(const Moved&) = delete;
        Moved& operator=(const Moved&) = delete;
    private:
        Renderer& renderer_;
        D2D1_MATRIX_3X2_F before_{};
        bool layer_ = false;
    };
    // Shadows and dims are black in both; on a light page a lighter one does the same.
    float shadowAlpha(float alpha) const { return light_ ? alpha * 0.42f : alpha; }
    float dimAlpha(float alpha) const { return light_ ? alpha * 0.26f : alpha; } // What lies under a dialog.
    // An outline's halo: a colourless one is light around the tile in the dark interface and a dark smudge in the
    // light one, so there it is only hinted at.
    float haloStrength(D2D1_COLOR_F tint) const {
        if (!light_) return 1;
        const float chroma = std::max({tint.r, tint.g, tint.b}) - std::min({tint.r, tint.g, tint.b});
        return std::lerp(0.3f, 1.0f, std::clamp(chroma / 0.25f, 0.0f, 1.0f));
    }
    // A logo (or a platform's mark) on the page: as it is in the dark interface; in the light one a white logo is
    // printed dark and a light one with colours gets a dark edge. On pictures and tiles (OwnColours): as it is.
    void drawLogo(const Cover& logo, D2D1_RECT_F dest, float opacity, const D2D1_RECT_F& source);
    void createGradients(); // The brushes kept from frame to frame (createTargetResources, setLight).
    void createPictureGradients();
    void resetGradients();
    void line(float x1, float y1, float x2, float y2, D2D1_COLOR_F ink, float width = 1);
    void text(const std::wstring& value, float x, float y, float width, float height,
              IDWriteTextFormat* format, D2D1_COLOR_F ink);
    float textAdvance(const std::wstring& value, IDWriteTextFormat* format); // One line's width with trailing spaces.
    // Field text with a blinking "│" at `caret` (drawn on its own, so the text does not shift while it blinks).
    void fieldText(const std::wstring& value, size_t caret, bool show_caret, float x, float y, float width, float height,
                   IDWriteTextFormat* format, D2D1_COLOR_F ink);
    // Typography (renderer_text.cpp). Positions come from the font's own line box, so every
    // family (SST, Segoe UI, Consolas, Arial) keeps the same rhythm.
    struct TypeMetrics {
        float line = 0, baseline = 0, cap = 0; // Line box height, baseline and capital height from its top.
        float capTop() const { return baseline - cap; }
    };
    // Line box gap between a title and the description directly beneath it; a screen
    // heading (settings_heading_font_) takes heading_group_gap.
    static constexpr float text_group_gap = 5, heading_group_gap = 8;
    TypeMetrics typeMetrics(IDWriteTextFormat* format); // Cached until the fonts are rebuilt.
    // One line whose capitals are centred on `center_y` (a row's or control's centre line).
    void textLine(const std::wstring& value, float x, float center_y, float width, IDWriteTextFormat* format,
                  D2D1_COLOR_F ink, std::optional<DWRITE_TEXT_ALIGNMENT> alignment = {});
    // textLine for the interface's own short words in a place of a fixed width (a button, a caption): in a language
    // where they are longer they get smaller, to 80 % at most, before an ellipsis. Not for games' titles.
    // A circle of the frame limit (custom_game_ui::limitRing): the chosen one in the accent, the others grey.
    void drawLimitRing(D2D1_RECT_F r, int which, const custom_game_ui::Option& option, bool open, bool hovered, IDWriteTextFormat* font);
    void labelLine(const std::wstring& value, float x, float center_y, float width, IDWriteTextFormat* format,
                   D2D1_COLOR_F ink, std::optional<DWRITE_TEXT_ALIGNMENT> alignment = {});
    // textLine for a name that may not fit: instead of an ellipsis it fades out on the right and, while
    // moving (the focused row), glides to its end and back after a 2 s rest at each end (marqueeActive).
    // `alignment`: where a name that fits sits (a long one always starts at the left).
    // The value cut at its start ("…\folder\file") until it fits width: the end of a path is what tells it apart.
    std::wstring elideStart(const std::wstring& value, float width, IDWriteTextFormat* format);
    void fadingLine(const std::wstring& value, float x, float center_y, float width, IDWriteTextFormat* format, D2D1_COLOR_F ink, bool moving,
                    std::optional<DWRITE_TEXT_ALIGNMENT> alignment = {});
    // A title (one line, ellipsis) with an optional description directly beneath it, wrapped to
    // `max_lines` and then cut with an ellipsis. The group from the title's capitals to the last
    // description baseline is centred on `y`, or starts at `y` with `top_aligned`.
    // Returns the bottom of the last line box.
    float textGroup(const std::wstring& title, const std::wstring& description, float x, float y, float width,
                    IDWriteTextFormat* title_font, D2D1_COLOR_F title_ink, IDWriteTextFormat* body_font,
                    D2D1_COLOR_F body_ink, int max_lines = 2, bool top_aligned = false, float gap = text_group_gap);
    void drawBackground();
    void drawWallpaper(ID2D1Bitmap* image, float opacity, float offset = 0, CropFocus focus = {}, float zoom = 1, bool sharpen = true);
    // Cały obraz tła gry: the whole picture at the top (a wide one) or at the right (a narrow one), its free edge
    // fading from `solid` to `edge`. Nothing: the picture is cropped (off, it fills the screen as it is, or no landscape picture).
    struct ArtworkPlace { D2D1_RECT_F dest{}; bool below = true; float solid = 0, edge = 0; };
    std::optional<ArtworkPlace> wholeArtwork(ID2D1Bitmap* image, float zoom, CropFocus focus = {}) const;
    static float artworkFall(float t) { return 1.0f - t * t * (3.0f - 2.0f * t); }
    bool pushArtworkFade(const ArtworkPlace& place); // A layer that fades that edge; PopLayer ends it.
    void drawArtworkBands(ID2D1Bitmap* image, const ArtworkPlace& place, float opacity);
    void drawArtwork(ID2D1Bitmap* image, float opacity, CropFocus focus, float zoom = 1); // A game's background, whole or filling the screen, as set.
    float artworkOpacity(float usual) const; // A game background's opacity at the chosen clarity…
    float artworkShade() const;              // …and the strength of the shades over it (1: as made).
    void drawUpscaledBitmap(ID2D1Bitmap* image, const D2D1_RECT_F& dest, float opacity);
#ifdef _WIN32
    ID2D1Bitmap* sharpenedPicture(ID2D1Bitmap* image, float width, float height);
#endif
    void upscaleRelease();
    // The light interface over a dark picture: as much of the page's white as brings it up to `floor`, so that the
    // dark words on it stay readable. `brightness` is the picture's, `opacity` how much of it shows.
    void lightVeil(float brightness, float opacity, float floor);
    // Two wallpapers mixed as one picture (a cross-fade): their opacities add up instead of the
    // upper one covering the lower, so half-way the screen never dims through to the background.
    struct Wallpaper { ID2D1Bitmap* image = nullptr; float opacity = 0; CropFocus focus{}; float zoom = 1; };
    void drawWallpapers(const Wallpaper& under, const Wallpaper& over);
    // The focused game's background (src/ui/background_renderer.cpp): a new picture waits until
    // the focus has stayed on it for hero_settle_detail and its bitmap is ready, then cross-fades
    // in over hero_fade_seconds. A cross-fade under way always finishes (or runs backwards to the
    // picture it left) before the next one starts: quick steps never leave two pictures half-shown.
    void stepHeroFade(const Cover* slot, const ImageBytes& picture);
    // Kinowy's wallpaper: the same rule, on the bitmaps it shows. Returns the cross-fade's level.
    float stepCinematicFade(ID2D1Bitmap* candidate);
    static constexpr float hero_fade_seconds = 0.3f;
    static constexpr float hero_settle_detail = 0.34f;  // About 0.2 s of detail_ (1.7 per second).
    static constexpr float cinematic_fade_seconds = 0.35f;
    void drawBackgroundGrid(float art);
    void drawTrailerFullscreen();
    void drawLaunchAnimation();
    void drawHero();
    void drawCard(const GameCard& card, size_t index);
    // The soft squircle shadow under a square card (larger under the focused one).
    void drawSquareShadow(float x, float y, float size, bool selected, float transparency);
    // Experimental spring focus (ViewContext::focus_ring): the outline on its own rectangle, zoomed
    // around its centre like the focused tile, with the inner glow of a hit list edge.
    void drawFocusRing(D2D1_COLOR_F tint, float transparency, float zoom, bool middle_glow);
    void drawCoverOutline(ID2D1Geometry* shape, D2D1_COLOR_F tint, float transparency, bool middle_glow);
    void drawOrbitOutline(ID2D1Geometry* shape, D2D1_COLOR_F tint, float alpha, float width = 3.2f);
    // The selected tile shape in unit space (under the card transform). Squircle geometry realizations
    // (ID2D1DeviceContext1, Windows 8.1+) it is tessellated once and strokes once per width;
    // otherwise D2D tessellates the 96-segment path on every call.
    void fillSquircle(ID2D1Brush* brush);
    void strokeSquircle(ID2D1Brush* brush, float width);
    Microsoft::WRL::ComPtr<ID2D1Geometry> tileShape(D2D1_RECT_F box, AppSettings::TileShape shape) const;
    // A widget is part of the interface: square with the buttons and windows, else like the tiles.
    AppSettings::TileShape widgetShape() const { return corners::square ? AppSettings::TileShape::square : tile_shape_; }
    // The session a tile shows. A status ("W grze", "Wstrzymana") fades in when it begins and out when it ends, so the
    // state lingers here (with its last value) until the fade is done; statusFade() is its opacity, 1 when steady.
    SessionState sessionOf(const Game& game) const;
    float statusFade(const Game& game) const;
    // Fill under a store or console logo tile: consoles on their platform colour (or dark with
    // console_colors_ off), stores always dark. Shared by drawCard and drawRectangularCard.
    D2D1_COLOR_F platformTileFill(const Game& game, float alpha) const;
    // Status gradient is painted beneath outlines; the badge, text and progress above it.
    void drawCardStatusShade(float x, float y, float width, float height, float transparency, ID2D1Geometry* shape = nullptr);
    void drawCardBadge(float x, float y, float width, float height, float transparency, bool frozen);
    void drawCardStatus(float x, float y, float width, float height, float transparency, const std::wstring& label,
                        std::optional<float> fraction = {}, D2D1_COLOR_F bar = {});
    // An installation in the place of a button's caption: its phase and percent above a thin track,
    // filled to the share (a sweeping segment while the total is unknown). True when drawn: the game
    // installs and is not running; otherwise the caller draws its caption.
    bool drawInstallProgress(const Game& game, D2D1_RECT_F button, D2D1_COLOR_F ink, D2D1_COLOR_F track, IDWriteTextFormat* font);
    // Cover-fit around the crop focus, or contain the entire image without cropping.
    // `realized`: `clip` already tessellated (ID2D1DeviceContext1); filled through it when given.
    void fillImage(Cover& image, D2D1_RECT_F box, float radius, float opacity, bool gray = false, ID2D1Geometry* clip = nullptr, bool contain = false,
                   ID2D1GeometryRealization* realized = nullptr);
    // A poster in a poster's frame: one of nearly its shape fills it (a sliver cut, no bands at the sides);
    // another shape (a square cover standing in) shows whole over a dimmed fill of itself.
    void fillPoster(Cover& image, D2D1_RECT_F box, float radius, float opacity, bool gray, ID2D1Geometry* clip, ID2D1GeometryRealization* realized = nullptr);
    void drawExitPrompt();
    void beginScreenForeground(); // Wallpaper/shading stay on the window; animate only the UI above them.
    HRESULT endScreenForeground();
    void drawScreenTransition(float progress, ID2D1Bitmap* ui_frame = nullptr); // The new screen fades in, rising from 98%.
    void drawExitTransition(float progress); // Frozen frame, subtle bow and one descending light.
    // The other ways out (exit_effects.hpp): `frame` leaving the box, which is black behind it.
    void drawExitEffect(ID2D1Bitmap* frame, D2D1_RECT_F box, AppSettings::ExitStyle style, float t);
    void drawBootLogo(float seconds); // launchme's logo drawing itself, then black and the screen out of it (boot_logo_renderer.cpp).
    // Its symbol alone, `size` high about (cx, cy), drawn and taken away over and over: a game is starting.
    void drawLogoLoop(float cx, float cy, float size, float seconds, D2D1_COLOR_F accent, float alpha);
    void drawMarkLight(D2D1_POINT_2F at, float radius, float strength, float white, D2D1_COLOR_F accent);
    void drawExitPreview(D2D1_RECT_F box);   // Dostosuj wygląd → Start: looping exit preview inside the monitor.
    void drawBootVideo(float alpha, bool fill, std::array<float, 3> backdrop = {0.0f, 0.0f, 0.0f});
    void drawPowerMenu(); // Zasilanie in Tryb TV (power_menu::Geometry).
    void drawRowSwitch(float right, float center_y, bool on, uint64_t key = 0); // The widget options' switch (Tryb TV).
    void drawEmptyState();
    void drawFooter();
    void drawPlatformBadge();
    // The platform's logo (as the corner badge draws it) at most `height` tall, left-aligned at x and
    // centred on center_y; its name in `fallback` while it has no logo. Returns the width used.
    bool hasPlatformMark(const std::wstring& platform) const;
    float platformMarkWidth(const std::wstring& platform, float height, float max_width) const;
    bool drawCollectionLogo(const std::wstring& key, D2D1_RECT_F box, float alpha);
    float drawPlatformMark(const std::wstring& platform, float x, float center_y, float height, float max_width, float alpha,
                           IDWriteTextFormat* fallback);
    void drawContextMenu();
    void drawNotification();
    void drawVolumeIndicator();
    void drawAudioIcon(float x, float y, bool input, bool muted, D2D1_COLOR_F ink);
    void drawControllerIcon(float x, float y, float size, D2D1_COLOR_F ink);
    // Drawn controller picture (src/ui/controller_art.cpp), centred in `box` at a shared scale.
    bool drawControllerArt(devices::Picture picture, D2D1_RECT_F box);
    bool drawReadyController(devices::Picture picture, D2D1_RECT_F box, D2D1_COLOR_F ink, D2D1_COLOR_F second); // False: no icon.
    using ControllerArt = std::array<Microsoft::WRL::ComPtr<ID2D1PathGeometry>, controller_art::layer_count>;
    const ControllerArt* controllerArt(devices::Picture picture);
    void drawFriends();
    void drawFriendsList(float x);
    // A friend's picture with their network's mark at its corner: the list's rows and the bar's Znajomi.
    void friendPicture(uint64_t id, const std::wstring& name, FriendNetwork network, D2D1_RECT_F box, float alpha = 1);
    void drawFriendChat(float x, float width = 440.0f); // A friend's conversation (friend_chat_view.hpp): the drawer's width or the page's.
    void drawFriendsPage(float progress);
    void pageBack(D2D1_RECT_F back, float focus, bool hovered);
    void pageTitle(const std::wstring& title, D2D1_RECT_F back, float width); // Beside pageBack: as Szczegóły's title in the desktop window. // Profil's Back, also the Znajomi page's. // The desktop window's Znajomi page in the library's place.
    // Drawer dashboard (src/ui/dashboard_renderer.cpp): clock header and tiles.
    void drawDashboard(float x);
    void drawDrawerPage(float x); // Zasilanie, Sieć (drawer_page_renderer.cpp).
    void drawBatteryGlyph(float x, float cy, float width, const BatteryStatus& battery, D2D1_COLOR_F ink);
    void drawSignalGlyph(float cx, float base, float size, int percent, D2D1_COLOR_F ink); // The Wi-Fi's arcs; below 0: struck through.
    // focus_frame: draw the focused tile's own highlight (false while the gliding frame is drawn).
    void drawDashboardTile(int index, float drawer_left, bool focus_frame = true);
    void drawDashboardGlyph(int tile, float x, float y, D2D1_COLOR_F ink);
    void drawPerformanceTile(const friends_layout::Rect& r, bool wide, bool focused);
    float drawLaunchPicture(float cx, float cy, float age, float scale, float alpha); // Its lower edge; 0: no such picture.
    void drawMediaTile(const friends_layout::Rect& r, bool wide, bool focused);
    void drawMediaWave(float x, float center_y, float height, bool playing, float alpha);
    void drawTileAvatars(float right, float center_y);
    // Frame times (ms, oldest first) as a line in a box; the scale steps 16.7 / 33.3 / 66.7 / 100 ms, spikes past 33 ms in red.
    D2D1_SIZE_F hudPanel(const ViewContext& context, std::optional<D2D1_POINT_2F> at);
    void hudGround(D2D1_RECT_F r, float solid, float radius);
    IDWriteTextFormat* hudFont(int index); // AppSettings::hud_font.
    void drawHudPreview(D2D1_RECT_F r, bool tv);
    void drawFrameGraph(float x, float y, float width, float height, const std::vector<float>& frame_ms);
    void drawCategoryMenu();
    void drawCategoryRail();
    void drawQuickShade();
    void drawQuickPanel();
    void drawGlassBar(); // The bar (the home's or the Guide overlay's) as the glass game bar (AppSettings::OverlayStyle::glass).
    void drawThemeOverlayPreview(); // Dostosuj wygląd → Nakładka: the overlay over the preview's home.
    // The places' tiles and the homes built on them (hub_renderer.cpp).
    Cover* placeImage(size_t slot, const ImageBytes& bytes);
    void drawPlace(const places::Tile& tile, D2D1_RECT_F r, float focus, size_t slot);
    void drawPlaceShortcut(const places::Tile& tile, D2D1_RECT_F r, float focus);
    void drawHubPage();
    // What is drawn until endEdgeFade() fades out over `reach` at the area's top and foot, and is cut at its sides; false: nothing was begun.
    bool beginEdgeFade(D2D1_RECT_F area, float reach);
    void endEdgeFade() { target_->PopLayer(); }
    void drawBlades();
    // The side panel's rail, and over a game the running games beside it (side_panel_renderer.cpp).
    void drawPanelRail(float x, float alpha);
    void drawRecentApps(float room, float alpha);
    void drawGameSwitcher(); // Guide's Przełącz grę: the list rising from its button (quick_menu_renderer.cpp).
    void drawDevicePopup(); // Kontrolery / Dźwięk as the compact menu over the bar (device_popup_renderer.cpp).
    void drawMusicPopup();  // Compact mini-player popup anchored over Tryb TV's bottom bar Muzyka button.
    void drawQuickGlyph(quick_menu::Action action, float x, float cy, D2D1_COLOR_F ink, int index, bool home);
    void drawFlixRail();  // Flix (AppSettings::flix_rail): the icons at the left edge (src/ui/flix_rail_renderer.cpp).
    void drawEmptyLibrary(); // The TV home without games: why, and its three buttons (empty_library.hpp).
    void drawGrid();
    void drawCatalog(); // Katalog's list (src/ui/catalog_renderer.cpp).
    void drawCollectionBand(); // Siatka's collection tiles above the games (src/ui/collection_band_renderer.cpp).
    void drawPluginPage(float left = 0, bool drawer = false);
    void drawStoreField(float left, float top, float right, float bottom, const std::wstring& query, const std::wstring& placeholder, bool typing, size_t caret, float alpha = 1.0f);
    void drawFilterGlyph(D2D1_RECT_F box, D2D1_COLOR_F ink);
    // A grid page's tile (the Stores' built-in tabs): its 16:9 picture (or mark on its colour) in `picture`, the
    // badge in its corner and the two caption lines below, in the given fonts.
    void drawStoreChip(const plugin_ui::Row& row, D2D1_RECT_F r, bool focused, bool hovered);
    void drawRatingRow(const plugin_ui::Row& row, int index, D2D1_RECT_F box, IDWriteTextFormat* font); // Its stars and the number (ratingStars).
    void drawStoreTile(const plugin_ui::Row& row, size_t index, D2D1_RECT_F picture, bool focused, bool hovered, IDWriteTextFormat* word_font,
                       IDWriteTextFormat* title_font, IDWriteTextFormat* note_font, float caption, bool draw_ring = true, int about_lines = 1, float about_room = 0); // about_lines: of the subtitle, in about_room more than the caption.
    void drawDownloads(); // Pobierania (src/ui/downloads_renderer.cpp).
    static std::wstring downloadsHeading(const downloads_ui::State& state);
    void drawDownloadHero(const downloads_ui::State& state, size_t index, D2D1_RECT_F box, bool tv, bool focused, float alpha);
    void drawDownloadButtons(const downloads_ui::Row& row, D2D1_RECT_F box, bool hero, bool tv, int focused, int hovered, uint64_t key, float alpha);
    void drawDownloadSpeed(D2D1_RECT_F area, const downloads_ui::Telemetry& telemetry, bool tv, float alpha);
    float drawDownloadStorage(float right, float cy, const downloads_ui::State& state, bool tv); // Its left edge.
    void drawDownloadProgressBar(float left, float right, float cy, float height, std::optional<float> fraction, bool moving, int row_index, float alpha = 1.0f);
    void drawGlance();
    void drawScreenshots();
    void fillScreenshot(Cover& shot, D2D1_RECT_F r, float radius, float alpha); // Whole when its shape is not the tile's.
    void drawMusicPlayer();
    void drawDesktopMusicPlayer();
    void drawDesktopMusicBar();
    void drawMusicCoverRounded(int slot, D2D1_RECT_F rect, float radius, float alpha = 1.0f);
    void drawMusicBackdrop(int slot, D2D1_RECT_F rect, float alpha = 1.0f);
    void drawScreenshotGlyph(float x, float y, float size, D2D1_COLOR_F ink);
    void drawClipMark(const screenshots::Entry& entry, float right, float bottom, IDWriteTextFormat* format, float alpha);
    void drawClipPaused(float cx, float cy, float radius, float alpha);
    void drawGlanceCard(const glance::Item& item, size_t index, settings_ui::Rect r, bool large, float alpha, float weight);
    void drawGlanceLeaf(const glance::ReleaseDate& date, float x, float y, float alpha);
    std::wstring glanceNotice() const;
    // Glance's free-standing home tile, or its Flix pill (home_widgets.hpp).
    void drawGlanceShortcut();
    // Towarzyszka (src/ui/companion_renderer.cpp): her free-standing tile or Flix pill.
    void drawCompanionTile();
    void drawCompanionPill(D2D1_RECT_F rect, float alpha, float hover);
    // Her picture inside one of the layouts' own tiles (Metro, XMB), clipped by `shape`: her head
    // `figure_height` tall, centred on `x`, standing on `bottom`; returns her mouth's height.
    float drawCompanionInTile(ID2D1Geometry* shape, float x, float bottom, float figure_height, float alpha);
    // Her home line beside such a tile (on the preferred side when there is room); remembered for clicks.
    void drawCompanionTileBubble(D2D1_RECT_F tile, float mouth_y, float alpha, bool prefer_left);
    // A frosted pill of the home's widgets (Flix), with its hover rim.
    void drawWidgetPill(D2D1_RECT_F rect, float alpha, float hover);
    void drawCompanion();
    void drawCompanionFeed();
    void drawCompanionDialog(D2D1_RECT_F panel, const std::wstring& title, float alpha = 1);
    void drawCompanionPicker();
    void drawThemeStudio();
    bool beginThemeScene();
    HRESULT endThemeScene();
    void drawThemePreview(float left, float top, float right, float bottom);
    void drawThemeCard(const theme_ui::Option& option, int index, float left, float top, float right, float bottom, bool chosen, bool focused, bool hovered);
    IDWriteTextFormat* fontSample(size_t index);
    // Gamification: a small "Lv 12" badge with a sympathy bar under it, starting at `left`,
    // centred on `cy`; returns its width (draw false: only measures). level 0: the host's from the
    // view (with her streak and level-up glow); else that level, and the bar only for progress ≥ 0.
    float drawCompanionAffinity(float left, float cy, float alpha, bool draw = true, int level = 0, float progress = 0);
    // The reset dialog of her "…" menu: the question and a red Zresetuj beside Anuluj.
    void drawCompanionResetDialog(const companion_ui::Layout& layout, const companion_ui::Chat& chat);
    // Her screens' questions (the reset dialog, "Usunąć to wspomnienie?"): a dim, the frosted panel
    // in `dialog`, the title, up to two lines under it, the red `action` pill beside Anuluj
    // (companion_ui::Layout::dialogButton). focus: confirm_reset/confirm_cancel; hover: confirmFocus(…).
    void drawCompanionQuestion(settings_ui::Rect dialog, const std::wstring& title, const std::wstring& body,
                               const std::wstring& action, int focus, int hover, float alpha = 1);
    // Her picture standing on (x, bottom), `height` tall, moved by her rig (companion_renderer.cpp).
    // `costume`: its slot (companion_costumes.hpp); a picture it lacks comes from her basic outfit.
    void drawCompanionFigure(companion::Look look, const avatar::Pose& pose, float x, float bottom, float height, float alpha, int costume = 0);
    // Her round avatar (desktop sidebar card, Flix pill): the settings cards' glow in her colour, her picture with
    // her face (companion_ui::faceOf) in the middle of the circle, a faint rim.
    void drawCompanionFace(companion::Look look, const avatar::Pose& pose, float cx, float cy, float radius, float alpha, int costume = 0);
    // Her anime marks around the head (anger vein, sweat drop, sparkles, "Zzz"…) for the feeling
    // she shows, in the coordinates of her picture `sprite` (src/ui/companion_marks.cpp).
    void drawCompanionMarks(const avatar::Pose& pose, D2D1_POINT_2F face, float face_size, float alpha);
    // The roulette card of her chat log, `width` wide with its bottom at `bottom`; returns its height.
    float drawCompanionRoulette(const companion_ui::Roulette& roulette, float left, float bottom, float width, float alpha);
    // A sprite of the executable's resources, decoded on first use; null until its bitmap is ready.
    Cover* companionSprite(companion::Look look, companion_ui::Frame frame, companion::Emotion emotion, int costume = 0);
    Cover* companionResource(int id); // Any companion picture by its RCDATA ID (embedded or the downloaded pack).
    // Her full-figure pose in that costume (companion_ui::poseId), fitted into `area`, standing on its
    // bottom; returns whether the costume has one (it may still be decoding).
    bool drawCompanionPose(companion::Look look, int costume, settings_ui::Rect area, float alpha, float slide);
    // "…" → "Zmień strój": her costumes as tiles (companion_ui::Layout::wardrobe).
    void drawCompanionWardrobe(const companion_ui::Layout& layout, const companion_ui::Chat& chat);
    // "…" → "Umysł i pamięć": 3D holographic sphere on the left and telemetry/inspector panel on the right.
    struct MindStar {
        size_t index = 0;
        float sx = 0, sy = 0, rz = 0, scale = 1;
        float start = 0, appear = 0;
    };
    std::vector<MindStar> drawCompanionSphere(const companion_ui::Layout& layout, const companion_ui::Chat& chat, float alpha, float build, int selected);
    void drawCompanionMind(const companion_ui::Layout& layout, const companion_ui::Chat& chat, float shown);
    // A hidden text masked like a spoiler: one capsule per word where the word would wrap (at most
    // `max_lines` lines from `top`), in `ink`, with a light sweeping across and twinkling grain.
    // Returns the height its lines take.
    float drawMaskedText(const std::wstring& value, float x, float top, float width, IDWriteTextFormat* format, int max_lines,
                         D2D1_COLOR_F ink, float alpha, uint32_t seed);
    // A small tracked caps label (label_font_), centred on `center_y`.
    void sectionLabel(const std::wstring& value, float x, float center_y, float width, D2D1_COLOR_F ink,
                  DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);
    void drawCompanionPreviews(const settings_ui::Layout& layout, const settings_ui::Row& row, int index, float scroll, bool focused);
    void drawCompanionCardGlow(D2D1_RECT_F rect, companion::Look look, float alpha = 1);
    // `corner`: the card's own rounding, where it does not follow the interface's tile shape (half its height: a circle).
    void drawCompanionCardFocus(D2D1_RECT_F rect, int surface, float alpha = 1, float corner = 0);
    Microsoft::WRL::ComPtr<ID2D1Geometry> companionCardShape(D2D1_RECT_F rect);
    struct CompanionText {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        float width = 24, height = 0;
    };
    CompanionText companionText(const std::wstring& value, const std::vector<companion::GameMention>& mentions, float width, int max_lines);
    void drawCompanionText(const CompanionText& text, const std::wstring& value, const std::vector<companion::GameMention>& mentions,
                           float x, float y, D2D1_COLOR_F ink, D2D1_RECT_F clip, companion::Look speaker);
    // `anchor`: the bubble's right edge (`left_of_anchor`) or its left edge.
    D2D1_RECT_F drawSpeechBubble(const std::wstring& value, bool typing, float anchor, float center_y, float max_width,
                                 float tip_x, float tip_y, float alpha, float min_top, bool left_of_anchor = true);
    void drawGlanceGlyph(float x, float y, float size, D2D1_COLOR_F ink);
    // Profil (src/ui/profile_renderer.cpp): the page, its cards and charts.
    void drawProfile();
    void drawNotificationCenter();
    void drawStorageCover(int slot, D2D1_RECT_F box, float radius);
    void drawProfilePage(bool docked = false);
    void drawAurelia();        // src/ui/aurelia_renderer.cpp: Tryb TV's dialog, or the desktop one below.
    void drawDesktopAurelia();
    // The cloud saves icon (Szczegoly, after the dots): a cloud, and a badge for synced or a problem.
    void drawCloudGlyph(float cx, float cy, D2D1_COLOR_F ink, std::optional<aurelia::CloudState> state);
    void drawQrCode(settings_ui::Rect r, const std::vector<uint8_t>& modules, int size); // aurelia_renderer.cpp
    bool createProfileFonts();
    void drawProfileImage(size_t index, D2D1_RECT_F box, float radius, float alpha, const std::wstring& fallback);
    void drawProfileCard(D2D1_RECT_F box, float alpha, float focus, float hover);
    void drawSettings();
    void drawFinder();       // Szukaj (finder_renderer.cpp).
    void drawRecentSearches(); // Under its empty field.
    void drawDetailsModal(); // details_modal_renderer.cpp.
    void blurKeptScene();
    bool refusedFrame(HRESULT result); // A frame Direct2D refused: start again on a clean target.
    void keepScene();        // The home as it stands now, small, for the card to lie over.
    // settings_top_renderer.cpp: the categories along the top, and a row of pictures to choose from.
    void drawSettingsTopRail(const settings_ui::Layout& layout, float solid);
    void drawSettingsPictures(const settings_ui::Layout& layout, int row, float scroll, bool focused);
    // picture_scenes_renderer.cpp: the flat shapes the pictures of layouts are made of (480 x 270).
    void sceneColours(float colour = 1, bool light = false);
    D2D1_COLOR_F sceneTone(float light, float alpha = 1) const;
    D2D1_COLOR_F sceneInk(float alpha) const;
    void sceneSlab(float x, float y, float w, float h, float radius, float lit = 0, float alpha = 1, ID2D1Geometry* clip = nullptr);
    void sceneGround(bool glow, float radius = 0);
    void scenePanel(float x, float y, float w, float h, float radius);
    void sceneDot(float x, float y, float radius, float lit, float alpha);
    void sceneText(const std::wstring& words, float x, float y, float size, IDWriteTextFormat* format, D2D1_COLOR_F ink, bool centred = false, float width = 300);
    float sceneTextWidth(const std::wstring& words, float size, IDWriteTextFormat* format); // settings_hero_renderer.cpp
    void drawPhonePicture(float x, float y, float width, float tilt);
    void drawSettingsHero(const settings_ui::Hero& hero, D2D1_RECT_F r, bool tv);
    // Settings' big tiles and their one look of a button that removes something (settings_featured_renderer.cpp).
    void drawFeaturedPicture(const settings_ui::Row& item, D2D1_RECT_F r, bool lively);
    D2D1_RECT_F drawFeaturedTile(const settings_ui::Row& item, D2D1_RECT_F r, bool selected, bool lively, float hover, bool tv);
    void drawDangerButton(D2D1_RECT_F b, const std::wstring& words, bool focused, float hover, bool enabled, bool tv);
    void sceneBox(float x, float y, float w, float h, float radius, D2D1_COLOR_F ink);
    void sceneBar(float x, float y, float w, float alpha, float h = 5);
    void sceneGlass(float x, float y, float w, float h, float radius, float alpha);
    void scenePlay(float x, float y, float w, float h);
    void sceneGlyph(wchar_t glyph, float x, float y, float size, float alpha);
    void sceneShade(D2D1_RECT_F r, D2D1_COLOR_F from, D2D1_COLOR_F to, bool across = false);
    void sceneIn(D2D1_RECT_F box, float radius, float colour, const std::function<void()>& paint);
    void sceneHome(int option, float moved);
    void drawDetailsScene(int option, D2D1_RECT_F picture, float emphasis);
    void drawMenuScene(int option, D2D1_RECT_F picture, float time, float emphasis);
    void drawPanelScene(int option, D2D1_RECT_F picture, float time, float emphasis);
    void drawFaceScene(int option, D2D1_RECT_F picture, float emphasis);
    void drawSettingsLayouts(const settings_ui::Layout& layout, int row, float scroll, bool focused);
    // Settings 2.0 (src/ui/settings_tiles_renderer.cpp): the sound source tiles and the controller
    // gallery of a tiled row, and the category icons of the rail.
    void drawSettingsTiles(const settings_ui::Layout& layout, const settings_ui::Row& row, int index, float scroll, bool focused);
    void drawSettingsIcon(int category, float cx, float cy, D2D1_COLOR_F ink);
    void drawPadTile(const settings_ui::Tile& tile, settings_ui::Rect rect, bool lit);
    void drawPadStatus(const settings_ui::Tile& tile, float x, float y, float width, bool desktop);
    void drawPadFocus(settings_ui::Rect rect);
    void drawControllerGallery(); // The Kontrolery screen (device_renderer.cpp) with pads present.
    // A controller's picture fitted into `box`: the downloaded photo, else its drawn family.
    void drawControllerPicture(devices::Picture picture, D2D1_RECT_F box);
    // The whole scene drawn so far, blurred (glass) and dimmed: the backdrop of full-screen panels.
    void drawFrostedBackdrop(float dim);
    bool drawFrostedScene(); // The background and that backdrop at full strength, together: much cheaper. false: neither was drawn.
    // Bottom-right button hints (src/ui/hints_renderer.cpp).
    void drawHints();
    // Podsumowanie (recap_renderer.cpp): the page, and its upright film at a moment laid over any rectangle.
    void drawRecap();
    bool recapFilmFrame(const std::vector<recap_ui::Scene>& scenes, float seconds, std::vector<uint8_t>& pixels);
    void drawRecapStage(const std::vector<recap_ui::Scene>& scenes, float seconds, D2D1_RECT_F place);
    void recapBody(const std::vector<recap_ui::Scene>& scenes, size_t index, float seconds);
    void recapBackdrop(Cover* image, float seconds, float light);
    void recapPicture(const recap_ui::Line& line, D2D1_RECT_F place, float radius, bool upright);
    Cover* recapImage(size_t index);
    bool createRecapFonts();
    void recapLine(const std::wstring& value, IDWriteTextFormat* format, float size, float x, float y, float align, D2D1_COLOR_F ink, float shown);
    float recapFit(const std::wstring& value, IDWriteTextFormat* format, float size, float width);
    float recapWords(const std::wstring& value, IDWriteTextFormat* format, float size, float y, float anchor, float width, float seconds, D2D1_COLOR_F ink);
    float hintsWidth(std::vector<float>* glyph_widths, std::vector<float>* label_widths); // The pill's content, glyphs and labels.
    float hintGlyphWidth(const InputHint& hint);
    float hintRowWidth(const std::vector<InputHint>& hints);
    void drawHintRow(const std::vector<InputHint>& hints, float right, float cy, float alpha);
    float hintsLeft();          // The hints pill's left edge (the screen's width without one).
    float hintsCenterY() const; // The middle of the hints' line.
    bool footerShowsPlatform() const; // The default home's footer: the platform beside the game's name.
    float drawDeviceState(const InputHint& hint, float x, float cy, float alpha);
    float drawHintGlyph(const InputHint& hint, float x, float cy, float alpha, std::optional<HintDevice> preview = {}); // Returns its width.
    // Home layout miniature (src/ui/settings_layout_renderer.cpp): option = AppSettings::HomeLayout,
    // time = seconds into its one-shot preview (0 = at rest), emphasis 1 for a focused or chosen tile.
    void drawLayoutScene(int option, D2D1_RECT_F picture, float time, float emphasis);
    void drawDesktopStyleScene(bool glass, D2D1_RECT_F picture, float emphasis);
    float glideLayoutStrip(float first); // The layout slider's leftmost slot, gliding (Settings, the walkthrough).
    // A layout tile: Settings (no description) or the walkthrough's large tiles (with one).
    void drawLayoutTile(int option, D2D1_RECT_F box, bool active, bool focus, float time, const std::wstring& description, bool card = false);
    // First-run walkthrough (src/ui/tour_renderer.cpp): dimmed screen with a spotlight, bubble and card.
    void drawTour();
    void drawTourCard(const TourView& tour);
    void drawTourStep(const TourView::Setup& step, settings_ui::Rect r, bool focused, bool hovered, float alpha);
    void drawTourBubble(const TourView& tour, D2D1_POINT_2F anchor, int side, float alpha);
    // The spotlight of a step (the opened panel as drawn this frame) and how far it has opened, 0..1.
    std::optional<D2D1_RECT_F> tourSpot(const TourView& tour, float& opened, D2D1_POINT_2F& anchor, int& side) const;
    // Wrapped text whose first line box starts at `top`; returns its height. draw = false only measures.
    float paragraph(const std::wstring& value, float x, float top, float width, IDWriteTextFormat* format,
                    D2D1_COLOR_F ink, int max_lines, bool draw = true);
    // Ustawienia "Szklany błysk": the band of light over the focused tile. Call once a frame, for that tile only.
    void drawGlassSweep(const Game& game, size_t index, ID2D1Geometry* shape, D2D1_RECT_F rect, float alpha);
    // macOS: "Natywna" at the bottom left of a cover built for Apple silicon (Game::mac_build).
    void drawNativeMark(const Game& game, settings_ui::Rect cover, IDWriteTextFormat* font, float height, float alpha);
    void drawAureliaCard(const aurelia_ui::Row& row, settings_ui::Rect r, float pad, float radius, float hover, IDWriteTextFormat* title,
                         IDWriteTextFormat* body, IDWriteTextFormat* fine);
    void drawDetails();
    // A game's mods as accent badges from x on the centre line cy, until `right`; returns where they end.
    // A game's badges as chips, in a row: dark ones `on_picture`; a lamp or a colour says what each means.
    float drawModBadges(const std::vector<GameBadge>& badges, float x, float cy, float right, IDWriteTextFormat* font, float height, bool on_picture = false);
    ui::Chip badgeChip(const GameBadge& badge, IDWriteTextFormat* font, float height, bool on_picture) const;
    void drawLibraryManager();
    void drawLaunchSets(); // Its page Wersje.
    void drawIdentify();
    void drawSpinner(float cx, float cy, float radius, D2D1_COLOR_F color); // Ten dots chasing each other; keeps frames coming.
    // After a game's name ending at `x`: a small spinner while the game is identified (ViewContext::identifying).
    // The room it took (0: not drawn), for what follows the name.
    float identifyingMark(const Game& game, float x, float cy, float radius, D2D1_COLOR_F ink);
    bool identifyingGame(const Game& game) const;
    void drawBulkCovers();
    void drawDualSenseTests();
    void drawDualSenseSetup(); // Obsługa DualSense przez Bluetooth (dualsense_setup_renderer.cpp).
    float drawRating(float x, float y, float width, float alpha = 1);
    void drawAchievements(); // src/ui/achievements_renderer.cpp
    void drawWhatsNew();
    void drawReleaseNotes(update_ui::WhatsNew& state, settings_ui::Rect area, IDWriteTextFormat* font);     // src/ui/update_renderer.cpp
    void drawAchievementCard(const achievements_ui::State& state, const achievements_ui::Layout& layout);
    void drawAchievementBlank(const D2D1_RECT_F& icon, bool earned); // Without a picture: a cup once earned, else a padlock.
    // Desktop: the same card over the Osiągnięcia page of the Szczegóły sheet.
    void drawDesktopAchievementCard(const achievements_ui::State& state);
    void drawArtworkBrowser();
    void drawKindIllustration(ArtworkKind kind, float left, float top, float right, float bottom, bool lit);
    void drawSetDot(float cx, float cy, bool set, D2D1_COLOR_F ink);
    void drawDevices();
    void drawAudioDevices();
    void drawDeviceFocus(bool editing); // Gliding focus frame of the devices screen, if any.
    void drawCropEditor();
    void drawGogInstall();
    // Recompy (recomps_renderer.cpp): the screen, its page or card, and the medium in the drive.
    void drawRecomp();
    void drawRecompPage(const recomps_ui::State& ui, const recomps_ui::Layout& layout, float alpha);
    // The installer every installation shares: its card, and the disc in its ring (also Pobierania's).
    void drawInstallCard(const recomps_ui::State& ui, const recomps_ui::Layout& layout, float enter, recomps_ui::Motion& motion, Cover* art, Cover* scan = nullptr);
    void drawRecompCard(const recomps_ui::State& ui, const recomps_ui::Layout& layout, float ease, recomps_ui::Motion& motion, Cover* art, Cover* scan);
    void drawInstallMedal(const recomps_ui::Medal& medal, float cx, float cy, float radius, recomps_ui::Motion& motion, Cover* art, float alpha, Cover* scan = nullptr);
    void drawTurningDisc(float cx, float cy, float radius, const recomps_ui::Motion& motion, Cover* art, Cover* scan);
    // Both whole, however faint: what shows them faintly draws them in a layer. lean: recomps_ui::Motion's.
    void drawRecompDisc(float cx, float cy, float radius, float turn, float printed, float lean_x, float lean_y, Cover* art);
    void drawUmd(D2D1_RECT_F r, float alpha, float lean_x, float lean_y, Cover* art, bool frozen, const std::wstring& name);
    void drawInstallMedium(float cx, float cy, float size, media_relief::Shape shape, uint32_t tone, float printed, float lean_x, float lean_y, Cover* art); // medium_renderer.cpp
    void drawRecompBox(float cx, float cy, float size, uint32_t tone, Cover* art); // A game without a medium of its own (PC, arcade).
    void bakeDiscLight(float lean_x, float lean_y); // disc_bare_ and disc_gloss_ (disc_light.hpp).
    D2D1_COLOR_F installInk(const Cover* art, float alpha = 1) const;
    void drawInstallSteps(const std::vector<recomps_ui::Step>& steps, D2D1_RECT_F area, float share, D2D1_COLOR_F ink, uint64_t key, float alpha); // In one line.
    void drawRecompButtons(const recomps_ui::State& ui, const recomps_ui::Layout& layout, float alpha);
    void drawRecompRows(const recomps_ui::State& ui, const recomps_ui::Layout& layout, float alpha);
    void drawRecompStatus(const recomps_ui::State& ui, const recomps_ui::Layout& layout, float alpha);
    void drawCustomGameEditor();
    void drawFileBrowser();
    void drawKeyboard(); // On-screen keyboard (keyboard_renderer.cpp).
    void drawFileGlyph(file_browser::Kind kind, float cx, float cy, D2D1_COLOR_F ink);
    void drawPlaceGlyph(file_browser::Icon icon, float cx, float cy, D2D1_COLOR_F ink);
    void drawInstallDisc(float cx, float cy, float radius, float opacity, bool moving);
    void drawLibraryControls();
    float libraryBarAlpha() const; // The library top bar (tabs, filters, magnifier): fades as the grid scrolls.
    void drawSearchGlyph(float cx, float cy, float radius, D2D1_COLOR_F ink, float stroke);
    void drawFilterMenu();
    void drawViewDrawer();
    // Library list view (src/ui/library_renderer.cpp): rows and the focused game's panel.
    void drawLibraryList();
    void drawLibraryPreview();
    void drawLibraryListPlus();
    void drawLibraryDescription(settings_ui::Rect rect, float alpha);
    float drawLibraryStats(float left, float top, float right, float alpha); // One line of numbers and names; returns its foot.
    void drawLibraryBanner(D2D1_RECT_F hero, settings_ui::Rect logo, float alpha, float launch); // Lista and Szczegółowy: the picture with the logo.
    void drawHeroFacts(float center, float top, float min_left, float alpha);
    void drawLibraryCinematic();
    bool drawCinematicFacts(float x, float center_y, float width, float alpha);
    void drawLibraryTabs();     // Kinowy / Przegląd: the category strip.
    void drawMainTabs(float shown = 1);   // Start, Biblioteka, Ustawienia, Więcej (ViewContext::main_tabs).
    void drawMainMore();                  // The page behind Więcej, in the quick bar's place.
    void drawHomeTabs();        // Metro / Flix: the same strip, centred (ViewContext::home_tabs).
    void drawCategoryStrip(const std::vector<ViewContext::LibraryTab>& tabs, float glide, bool home, float alpha, bool focused, float dy = 0, bool fit = false, float taken = 0);
    float drawShoulderHint(bool to_right, float edge, float cy, float alpha, std::optional<bool> forward = std::nullopt); // Beside the strip; `edge` the side facing it.
    void drawLibraryOverview(); // Przegląd: tiles, then drawOverviewPanel.
    void drawOverviewPanel();
    void drawLibraryDetailed();
    void drawLibraryStage();      // Scena: the focused game beside the titles (library_renderer.cpp).
    // A game's description cut to its first sentences, then to `lines` lines of `width` with "…" (PSfive, Scena).
    std::wstring shortSummary(const std::wstring& description, float width, IDWriteTextFormat* font, int lines);
    void drawPsfiveSummary(float lift);
    void drawLibraryWall();       // Ściana (wall_renderer.cpp): posters, the focused one unfolded.
    void drawWallCard(const GameCard& card, size_t index, float alpha, float open);
    void drawLibraryAlbumPage();  // Album: its colour and picture, under the top bar and the titles.
    void drawLibraryAlbum();      // Album: the poster on the seam, the logo, facts and buttons.
    D2D1_COLOR_F pictureTone(size_t index, float light) const; // A game's picture as a dark page colour.
    void drawGameBadges(float x, float cy, float right, float alpha); // Scena, Ściana, Album.
    std::wstring gameFactsLine(const Game& game, bool score) const;
    void drawGameFacts(const Game& game, const std::wstring& facts, float x, float center_y, float width, float alpha);
    void drawLogoOrName(const Game& game, D2D1_RECT_F rect, float alpha);
    void drawLibraryStageShade(); // Scena: its background darkened under the titles, the top bar and the badges.
    void drawListPlusPoster();
    void drawLibraryActions();
    void drawLibraryLogo(D2D1_RECT_F rect, float alpha);
    void drawLibraryAmbient(float opacity);
    void drawLibraryCoverflow();
    void drawCoverflowDisc(const GameCard& card, size_t index);
    void drawCoverflowPoster(const GameCard& card, size_t index);
    void drawCdCase(const GameCard& card, size_t index);
    // Półka (src/ui/shelf_renderer.cpp): Cover Flow in perspective around ViewContext::library_flow.
    void drawLibraryShelf();
    bool createShelfResources();
    ID2D1Bitmap* blurredArt(Cover& image); // Cover::blurred, made on first use.
    ID2D1Bitmap* artGlow(Cover& image);    // Cover::glow: high-quality GPU Gaussian halo, made on first use.
    void drawArtGlow(Cover& image, D2D1_RECT_F rect, float alpha);
    ID2D1Bitmap* desaturatedArt(Cover& image); // Cover::desaturated (Saturation effect), else the WIC grey copy.
    // Półka: a spine's print (the name; with a band, the platform's colour and logo at its top), cached.
    // `pixels`: the spine's own size, 0: a shelf's; `narrow`: letters narrower along it, for one seen from the side.
    ID2D1Bitmap* shelfSpine(const std::wstring& name, const std::wstring& platform, std::optional<D2D1_COLOR_F> band,
                            std::optional<D2D1_COLOR_F> ink = std::nullopt, std::optional<D2D1_COLOR_F> band_ink = std::nullopt, D2D1_SIZE_U pixels = {0, 0}, float narrow = 1);
    // One game package's front (src/ui/package_renderer.cpp, package_look.hpp): Półka's shelf and Big
    // Box both draw it, so a box looks the same in both. Points are face fractions
    // (s across, t down); the caller maps them (perspective, mirror image) and prints pictures onto parts.
    struct PackageFront {
        game_case::Kind kind;
        std::function<D2D1_POINT_2F(float s, float t)> at;
        // A bitmap over the part [l, r] x [t, b] of the face.
        std::function<void(float l, float t, float r, float b, ID2D1Bitmap* bitmap, D2D1_RECT_F source, float opacity)> picture;
        // The game's art over a part, cropped to `aspect` (its width : height on the package).
        std::function<void(float l, float t, float r, float b, float aspect, float opacity)> print;
        std::wstring platform;      // The Switch band's logo.
        float aspect = 2.0f / 3.0f; // The front's width : height.
        float alpha = 1;
        float gloss = 0.5f;         // Where the lamp's band crosses the front's diagonal.
        float gloss_strength = 0.075f;
        float shade = 0;            // Turned from the lamp: darkest at the far edge.
        bool shade_right = false;   // That far edge is the right one.
        bool dim = false;           // Not installed.
        bool reflection = false;    // The floor's mirror image: no gloss, no edges.
        float scale = 1;            // Device pixels per DIP (stroke widths).
        bool scan = false;          // The art is a scan of the whole insert (PS1's square cover): no band of ours over it.
    };
    void drawPackageFront(const PackageFront& front);
    // A console's cover band (its colour, its logo), cached; `ratio` its long side : short side. Down:
    // PS1's inlay stripe, the logo at its head reading downwards; square: Switch's corner tile.
    ID2D1Bitmap* packageBand(const game_case::Kind& kind, const std::wstring& platform, float ratio, package_look::Band shape);
    // A console's real case front (assets/cases), read on first use and kept with the platform badges
    // ("case:<file>"); null while it decodes or when the program has none.
    Cover* packageFrame(const package_look::Frame& frame);
    // Emulacja's system logo (assets/systems/<file>, src/library/system_logos.hpp) fitted and centred in the box;
    // false while it loads or when the program has none.
    bool drawSystemLogo(const std::wstring& file, D2D1_RECT_F box, float alpha);
    // A picture shipped in assets/<folder>, fitted and centred in the box; false while it loads or when there is none.
    bool drawAsset(const wchar_t* folder, const std::wstring& file, D2D1_RECT_F box, float alpha);
    void drawSignIn(); // "Kto gra?" (profiles_renderer.cpp).
    void drawPictureGrid(const settings_ui::Row& item, int current, float ease);
    void drawAvatar(const std::string& name, D2D1_RECT_F box, float alpha = 1); // A person's picture on its disc (res/avatars).
    // Big Box (src/ui/big_box_renderer.cpp): the focused game's box in 3D, what it came on beside it, its details.
    void drawLibraryBigBox();
    struct BoxShape { game_case::Kind kind; float aspect, depth, rest = 0; }; // depth: of its height; rest: its height at rest.
    // Gablota (showcase_renderer.cpp).
    void drawShowcase();
    void drawShowcaseLine(const showcase_layout::Layout& layout, D2D1_COLOR_F ink, float glide);
    struct ShowcaseStop { float y = 0, alpha = 0, focus = 0; bool origin = false; std::wstring date; };
    void drawShowcaseTimeline(const showcase_layout::Layout& layout, D2D1_COLOR_F ink, const std::vector<ShowcaseStop>& stops);
    void drawConsole(const console_model::Exhibit& console, D2D1_RECT_F r, const big_box::State& state, float alpha);
    void drawShowcaseOption(settings_ui::Id id, int index, D2D1_RECT_F r, D2D1_COLOR_F ink, D2D1_COLOR_F soft); // Its options' pictures in the studio.
    D2D1_COLOR_F showcasePlain() const; // The plain ground's colour.
    void drawShowcaseGround(D2D1_COLOR_F colour, D2D1_COLOR_F deep);
    bool showcaseDarkInk() const;
    IDWriteTextFormat* showcaseFont(bool thin);
    struct ShowcaseLine { Microsoft::WRL::ComPtr<IDWriteTextLayout> layout; float width = 0, height = 0; };
    ShowcaseLine showcaseLine(const std::wstring& words, bool thin);
    struct ShowcaseBlur { Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap; const void* target = nullptr; float ink = 0, pad = 0, width = 0, height = 0; };
    struct ShowcaseName { float room = 0, size = 1; uint64_t used = 0; ShowcaseLine whole; std::vector<ShowcaseLine> lines; ShowcaseBlur blurs[2]; };
    ShowcaseName& showcaseName(const std::wstring& words, bool thin, float room);
    ID2D1Bitmap* showcaseBlur(ShowcaseName& name, bool far_one, D2D1_COLOR_F ink, bool thin);
    void drawFocusedBox(const GameCard& card, float fade, bool medium, const showcase_layout::Layout* showcase = nullptr); // Where the view has it (big_box::place).
    BoxShape boxShape(const std::string& key, const game_case::Kind& kind) const;
    bool boxesIn3d() const;
    void drawBoxInRound(const GameCard& card, const BoxShape& shape, D2D1_RECT_F front, float yaw, float pitch, float alpha);
    void drawBoxMedium(const GameCard& card, const game_case::Kind& kind, D2D1_RECT_F front, const big_box::State& state, float alpha, float showcase = 0, float share = 1);
    void drawGameManual();
    void drawStreamDialog();
    bool caseFaces(const GameCard& card, const game_case::Kind& kind, float aspect, float depth_of_height, float yaw);
    Cover* manualPage(int page);
    // The renderer's Direct3D device: the swap chain's, a GPU capture's (tests), else none.
    ID3D11Device* device3d() const;
    // Big Box's printed faces (caseFaces), kept while what they show is the same.
    struct CaseFaces {
        std::string key;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> old_front, old_back, old_spine;
        std::chrono::steady_clock::time_point scan_start{};
        float old_aspect = 0, old_depth = 0;
        const void* art = nullptr;
        const void* front_art = nullptr;
        const void* back_art = nullptr;
        game_case::Style style{};
        const void* side_art = nullptr;
        const void* logo = nullptr;
        const void* hero = nullptr;
        const void* other_art = nullptr;
        const void* target = nullptr;
        bool installed = false, frozen = false, back_detailed = false;
        std::wstring description, platform, back_meta;
        float aspect = 0, depth = 0;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> front, back, spine;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> front1, back1, spine1; // Copies Direct3D samples.
        uint64_t version = 0, front_ver = 0, back_ver = 0, spine_ver = 0;
    };
    CaseFaces case_faces_;
    // A printed face on a surface of its own: the renderer's helpers draw on target_, so it is the surface meanwhile.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> paintFace(float width, float height, const std::function<void()>& draw);
    // What the game came on, in 3D (box3d.hpp, the second one): its print, relief and materials.
    struct MediumFaces {
        std::string key;                 // Of the print.
        const void* target = nullptr;
        media_relief::Shape shape{};     // Of the relief and the materials.
        Microsoft::WRL::ComPtr<ID2D1Bitmap> print, relief, material;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> print1, relief1, material1; // Copies Direct3D samples.
        uint64_t version = 0;
    };
    MediumFaces medium_faces_;
    std::pair<media_relief::Shape, std::future<box3d::Surface>> medium_made_; // Its relief, a tenth of a second's work, made on a worker.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> medium_picture_; // The Mac's: medium3d_'s on Windows.
    // How the next drawMedium stands: turned in 3D where there is any, with the sticker and shell of its own scan.
    struct MediumStand {
        float yaw = 0, pitch = 0;
        float rest = 0;                  // Its height at rest: drawn at that size, scaled to the asked one.
        float alpha = 1, floor = 0;
        std::string key;                 // Whose print it is, and what it is made from.
        Cover* scan = nullptr;
        std::optional<media_relief::Tint> shell;
    };
    std::optional<MediumStand> medium_stand_;
    bool drawMediumInRound(media_relief::Shape shape, D2D1_RECT_F r, media_relief::Tint tint, const std::function<void(D2D1_RECT_F)>& label);
    Cover case_medium_;                  // The sticker of its scan, or its disc.
    std::string case_medium_key_;
    std::optional<media_relief::Tint> case_medium_shell_;
    Cover case_front_;
    std::string case_front_key_;
    Cover case_back_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> box_picture_; // The Mac's: box3d_'s on Windows.
    std::string case_back_key_;
    Cover case_side_;
    std::string case_side_key_;
    static constexpr size_t manual_slots = 8;
    std::vector<Cover> manual_pages_;
    std::vector<int> manual_page_numbers_;
    std::vector<uint8_t> manual_page_retries_; // A page whose bitmap went (or never came) is decoded again, a few times.
    void drawFloppyDisk(D2D1_RECT_F r, float alpha, float light, Cover* art, bool frozen, const std::wstring& name,
                        media_relief::Shape shape = media_relief::Shape::floppy35);
    void drawGameCartridge(D2D1_RECT_F r, float alpha, const game_case::Kind& kind, const std::wstring& platform, Cover* art, bool frozen,
                           const std::wstring& name, float lean_x = 0, float lean_y = 0); // Or its diskette.
    struct MediumImage;
    MediumImage* mediumImage(media_relief::Shape shape, media_relief::Tint tint, float size, float lean_x, float lean_y);
    void drawMedium(media_relief::Shape shape, D2D1_RECT_F r, float alpha, float lean_x, float lean_y, media_relief::Tint tint, const std::function<void(D2D1_RECT_F)>& label);
    void penLine(const std::wstring& words, D2D1_RECT_F strip, float alpha);
    void drawGameDisc(float cx, float cy, float radius, float alpha, float spin, Cover* art, Cover* scan, bool frozen, const std::wstring& name);
    void createMediaMaterials();
    // sweep: coverflow_layout::Layout::lightSweep, the light's slide while the case glides.
    void drawSteelbook(Cover& image, D2D1_RECT_F rect, ID2D1Geometry* clip, float opacity, float sweep);
    void uploadSteelbook(Cover& image);
    void createSteelbookSurface();
    void createSteelbookStreak();
    void drawScrollLetter();
    // Flix home (src/ui/flix_renderer.cpp).
    void drawFlix();
    void drawRectangularCard(const GameCard& card, size_t index, float alpha);
    void drawFlixUnfolded(const GameCard& card, size_t index, float alpha); // Flix's wide card (flix_layout::unfold_rest).
    // Metro home (src/ui/metro_renderer.cpp): tabs over pages of tiles.
    void drawMetro();
    void drawMetroTabs();
    void drawMetroTile(const GameCard& card, size_t index);
    void drawMetroGlyph(metro_layout::Role role, float cx, float cy, float size, D2D1_COLOR_F ink);
    // PSfive home (src/ui/psfive_renderer.cpp): a row of tiles over the full-screen background,
    // the focused game's badge and name, "Graj" and "…", its logo in the corner.
    void drawPsfive();
    // PSfive's background as it always looks: the picture (closer and frosted as the details open),
    // the darker left side, the shade and Przyciemnienie tła. Also while the home is still loading,
    // so the start does not jump darker once the row appears.
    void drawPsfiveBackdrop(float opened);
    void drawSnitch();
    void drawStrips(); // strips_renderer.cpp
    void drawStrip(const GameCard& card, size_t index);
    void drawGlassy();
    void drawPsfiveTopBar();
    void drawPsfiveMoreMenu();
    void drawPsfiveLabel(const GameCard& card, const GameCard& placed); // placed: where the tile is drawn (the hub moves it).
    void drawPsfiveLogo(float lift); // Over "Graj" / "…"; the title in large type without a logo.
    void drawPsfiveButtons(bool frost = true); // frost: the grey glass blurs the picture under them.
    // The focused tile's light frame, a thin dark gap outside its edge (as on the PS5).
    void drawPsfiveFrame(float x, float y, float size, D2D1_COLOR_F tint, float alpha);
    // Frosted glass (src/ui/glass_renderer.cpp). frostCapture copies the scene drawn so far under
    // `shape` (in the current transform, plus the blur's reach) and blurs it by `blur` DIPs;
    // frostDraw puts that copy back where it came from, inside `shape`. Between them a dialog
    // may dim the screen: its panel still shows the clear scene, blurred. False without Direct2D
    // 1.1 effects, on the layered Guide overlay (nothing behind it to blur) or when the copy fails.
    bool frostCapture(ID2D1Geometry* shape, float blur);
    bool frostTargets(UINT sw, UINT sh);
    bool frostBake(UINT sw, UINT sh, float small_sigma);
    void frostDraw(ID2D1Geometry* shape, float opacity = 1);
    // The scene under a side drawer, frosted at `opacity`; false without glass.
    void drawDrawerGround(float x, float width, float progress);
    bool frostPane(D2D1_RECT_F pane, float opacity);
    // A dialog or menu panel on frosted glass: glassPanel before the dim, glassFill after it (the
    // blurred scene, then `tint`, lighter with glass). Without glass the tint is drawn as given.
    struct Glass { Microsoft::WRL::ComPtr<ID2D1Geometry> shape; bool frosted = false; };
    Glass glassPanel(D2D1_ROUNDED_RECT panel, float blur = 16);
    void glassFill(const Glass& glass, D2D1_COLOR_F tint, float opacity = 1);
    // Buttons (glass_renderer.cpp): every button is a pill (radius = half its height; a square one
    // a circle) after PSfive's "Graj": grey frosted glass, no outline; the focused one
    // solid white with dark ink. `frosted` blurs the scene under it (over a live picture);
    // false over a panel or backdrop that is frosted already (Settings, dialogs).
    static D2D1_ROUNDED_RECT pill(D2D1_RECT_F r) {
        const float radius = std::max(0.0f, std::min(r.right - r.left, r.bottom - r.top) * 0.5f);
        return corners::rect(r, radius, radius);
    }
    // Back ("a frame with a white dot"): a circle as tall as its hit rectangle, at its left edge.
    static D2D1_RECT_F backCircle(float left, float top, float right, float bottom) {
        return D2D1::RectF(left, top, left + std::min(bottom - top, right - left), bottom);
    }
    // Minimalist left-pointing back arrow centred in `r` (replaces the old back dot everywhere).
    void drawBackArrow(D2D1_RECT_F r, D2D1_COLOR_F ink, float size = 6.5f);
    // Soft multi-pass elevation shadow beneath TV modal panels.
    void tvModalShadow(D2D1_RECT_F r, float radius, float alpha = 1.0f);
    // Efekty wysokiej jakości (effects_renderer.cpp). drawSoftShadow: a real Gaussian shadow of the rounded
    // rectangle `r` grown by `spread`, blurred by `sigma` DIPs and lowered by `drop`, at `alpha` black; false
    // without the setting (or where it cannot be made): the caller draws its own layers. drawBlurredStroke:
    // `shape`'s outline `width` wide in `ink`, blurred by `sigma`, at `opacity`; false likewise.
    bool drawSoftShadow(D2D1_RECT_F r, float radius, float sigma, float drop, float alpha, float spread = 0);
    // The same shadow everywhere: the Gaussian one, else layers whose darkness falls off as its does (no edge to see).
    void softEllipse(D2D1_POINT_2F centre, float rx, float ry, float alpha, float core = 0);
    void softShadow(D2D1_RECT_F r, float radius, float sigma, float drop, float alpha, float spread = 0);
    // inner_sigma/inner_opacity: a second, tighter glow from the same outline.
    bool drawBlurredStroke(ID2D1Geometry* shape, D2D1_COLOR_F ink, float width, float sigma, float opacity,
                           float inner_sigma = 0, float inner_opacity = 0);
    // Light on a surface over an already blurred backdrop, without a second capture.
    void glassColour(ID2D1Geometry* shape, float opacity);
    void glassHighlight(ID2D1Geometry* shape, float opacity = 1);
    // The rim of a glass panel lit from above: brightest along the top (most at its left third and down the
    // left side), fading down the sides, with a faint catch-light along the bottom edge (glass_renderer.cpp).
    void glassRim(ID2D1Geometry* shape, float strength, D2D1_COLOR_F light = D2D1::ColorF(1, 1, 1, 1));
    // Gradient stops kept for reuse (each collection is a texture on the GPU): the glass panels ask for the
    // same few every frame, their fade carried by the brush's opacity instead (glass_renderer.cpp).
    // At most 4 stops; null where it cannot be made. Gone with the target.
    ID2D1GradientStopCollection* gradientStops(const D2D1_GRADIENT_STOP* stops, UINT32 count);
    // True when dark text contrasts better than light text over `c` (WCAG relative luminance).
    // Colours are named for the dark interface: in the light one the answer is about what is shown (scheme.hpp).
    bool darkInkOnColor(D2D1_COLOR_F c) const;
    // The focus: `plain` (white) while the interface accent has no colour of its own, else the accent; what stands on it.
    bool accentColoured() const { const int r = ui_accent_ >> 16 & 255, g = ui_accent_ >> 8 & 255, b = ui_accent_ & 255; return std::max({r, g, b}) - std::min({r, g, b}) > 24; }
    D2D1_COLOR_F focusFill(D2D1_COLOR_F plain) const { return accentColoured() ? uiAccent(plain.a) : plain; }
    D2D1_COLOR_F focusInk(D2D1_COLOR_F plain) const { return accentColoured() ? inkOn(uiAccent(), plain.a) : plain; }
    D2D1_COLOR_F inkOn(D2D1_COLOR_F fill, float alpha = 1) const; // The text or icon on a filled shape.
    // The glass of an unfocused button. hovered: a lighter tint under the pointer.
    void drawButtonGlass(D2D1_RECT_F r, float alpha = 1, bool frosted = true, float hovered = 0, bool enabled = true);
    // The focused button's white pill (it may glide between buttons on its own rectangle).
    void drawButtonFocus(D2D1_RECT_F r, float alpha = 1);
    // Glass, then the white pill faded in by `focus` (0..1). Returns the caption's ink.
    // A dialog's main button: at rest accent glass with an accent edge, focused as any other. White is the focus alone.
    D2D1_COLOR_F drawPrimary(D2D1_RECT_F r, float focus, float alpha = 1, bool hovered = false, bool enabled = true);
    D2D1_COLOR_F drawButton(D2D1_RECT_F r, float focus, float alpha = 1, bool frosted = true, bool hovered = false, bool enabled = true);
    // The caption's ink: light on the idle glass, dark on a light focused fill (and the other way
    // round for dark or saturated themes), greyed when disabled.
    D2D1_COLOR_F buttonInk(float focus, bool enabled = true, float alpha = 1) const;
    // The focused fill and the idle tint of the button theme (setButtonTheme).
    D2D1_COLOR_F buttonFill(float alpha = 1) const;
    D2D1_COLOR_F buttonIdleTint(float hovered, bool enabled, float alpha) const;
    // The outward offset of a focus outline `width` wide around its tile: half the stroke keeps it
    // outside, the gap (its width again) leaves an empty ring when focus_gap_ is on.
    float focusOutset(float width) const { return focus_gap_ == AppSettings::FocusGap::outside ? width * 1.5f : 0.0f; }
    // "Grafika do środka": the outline stays on the tile's edge and the picture shrinks by this much on
    // every side (the stroke's inner half and the gap, as wide as the stroke).
    float focusInset(float width) const { return focus_gap_ == AppSettings::FocusGap::inside ? width * 1.5f : 0.0f; }
    // Small glyph caps (button hints, LB/RB, key captions): a light translucent pill, no outline.
    void drawKeyCap(D2D1_RECT_F r, float alpha = 1, bool enabled = true);
    // The caption's colour on a key cap: light on the glass ones, dark on the white ones (ViewContext::hint_style).
    AppSettings::HintStyle hintStyle() const; // The style shown: its card's own in the studio.
    D2D1_COLOR_F keyCapInk(float alpha) const;
    // Black on white: the platform's logo (its alpha as the ink) or its name; returns the width.
    float drawPsfiveBadge(const std::wstring& platform, float x, float center_y, float alpha, bool draw = true); // draw = false: its width only.
    // Desktop mode (src/ui/desktop_renderer.cpp and its desktop_*_renderer.cpp siblings).
    void drawDesktop();
    void drawDesktopTitlebar(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopSidebar(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    desktop_ui::Layout desktopLayoutOf(const desktop_ui::View& view) const; // The library's geometry for this view.
    float sheetDock() const { return context_ && context_->desktop_sheet ? context_->desktop_sheet->dock : 0.0f; } // SheetView::dock.
    void drawDesktopStart(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopCompanion(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopTable(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopGrid(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopHeader(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopEmpty(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopPoster(const desktop_ui::Layout& layout, const desktop_ui::View& view, size_t index);
    void drawDesktopListRow(const desktop_ui::Layout& layout, const desktop_ui::View& view, size_t index);
    void drawDesktopContinue(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopContinueText(const desktop_ui::View& view, size_t index, desktop_ui::Rect card, float hover, float alpha);
    bool drawDesktopRecentImage(int slot, D2D1_RECT_F box, float radius, float opacity);
    void drawDesktopPane(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopBulk(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopDownloads(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopMenu(const desktop_ui::Layout& layout, const desktop_ui::Menu& menu);
    void drawDesktopMenuPanel(settings_ui::Rect panel, const std::vector<desktop_ui::MenuItem>& items, int hover, int open);
    void drawDesktopDrag(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawDesktopTooltip(const desktop_ui::Layout& layout, const desktop_ui::View& view);
    void drawWindowStrip(); // Window buttons over a TV screen inside the desktop window.
    void drawPadCursor();   // The pad cursor's mark at the pointer's bottom right (pad_cursor.cpp).
    // Desktop dialogs (src/ui/desktop_settings_renderer.cpp, desktop_sheet.hpp).
    void drawDesktopWindowBar(const desktop_ui::SheetView& view, bool background = true);
    void captureDesktopBackdrop();
    bool drawDesktopBackdrop(float dim); // The library behind a dialog or page; false before there is one.
    void drawDesktopSheetFrame(const desktop_ui::Sheet& sheet, const desktop_ui::SheetView& view, const std::wstring& title, bool back, bool show_close = true);
    void drawDesktopSettings();
    void drawDesktopDetails();
    void drawDesktopAchievements(const achievements_ui::State& list, float left, float right, float top);
    void drawDesktopArtwork();
    void drawDesktopDownloadsPage(); // src/ui/desktop_pages_renderer.cpp
    void drawDesktopGlance();
    void drawDesktopScreenshots(); // src/ui/screenshots_renderer.cpp
    void drawDesktopStore();
    void drawDesktopStorePage();
    void drawDesktopStoreChrome(const desktop_ui::Sheet& sheet, const desktop_ui::SheetView& view, const std::wstring& query, size_t caret,
                                const std::wstring& placeholder, const std::wstring& state, bool field_shown);
    void drawDesktopEmbedded(); // Urządzenia, kadrowanie, plugin pages inside a desktop sheet.
    void desktopHot(desktop_ui::SheetHit hit, settings_ui::Rect rect) { desktop_hotspots_.push_back({hit, rect}); }
    // Desktop dialogs over desktop pages (src/ui/desktop_dialogs_renderer.cpp).
    bool desktopDialogs() const;
    class DialogMotion; // Below (the dialogs' entrance and exit).
    settings_ui::Rect desktopDialogFrame(const Viewport& view, float width, float height, const std::wstring& title, bool back,
                            std::optional<DialogMotion>* motion = nullptr); // motion: started over the dim (Dodaj / Edytuj grę).
    void desktopTextField(settings_ui::Rect field, const std::wstring& value, const std::wstring& placeholder, size_t caret, bool focused,
                          bool selected, float hover);
    void drawDesktopCollectionsDialog();
    void drawDesktopCustomEditor();
    void drawDesktopIdentify();
    void drawPropsBand(D2D1_RECT_F band, float radius); // The game's picture behind its properties' heading.
    void drawPropsPicture(Cover& art, D2D1_RECT_F room, float radius, bool logo); // Grafika: whole, in its own proportions.
    void bindCustomPoster(); // ViewContext::custom_poster and props_art into Cover slots (decoded once per picture).
    void drawDesktopPrompts(); // Zasilanie and the question before closing.
    void drawDesktopBulkCovers();
    void drawDesktopDualSenseSetup();
    void drawDesktopWhatsNew();
    void desktopModalHot(desktop_ui::SheetHit hit, settings_ui::Rect rect) {
        if (const auto& clip = desktop_modal_clip_) { // A scrolled page: a click only where it shows.
            rect = {std::max(rect.left, clip->left), std::max(rect.top, clip->top), std::min(rect.right, clip->right), std::min(rect.bottom, clip->bottom)};
            if (rect.right <= rect.left || rect.bottom <= rect.top) return;
        }
        desktop_modal_hotspots_.push_back({hit, rect});
    }
    // The shared parts of every screen (components.hpp), in Tryb TV's or the window's sizes.
    void draw(const ui::Card& card);
    void draw(const ui::Bar& bar);
    void draw(const ui::Slider& slider);
    void draw(const ui::Switch& s);
    void draw(const ui::Check& check);
    float draw(const ui::Chip& chip); // Its width.
    void draw(const ui::Pick& pick);
    D2D1_COLOR_F draw(const ui::Entry& entry); // The ink on it.
    void draw(const ui::Field& field);
    void draw(const ui::Plate& plate);
    void draw(const ui::Popover& popover);
    D2D1_COLOR_F draw(const ui::Select& select); // The ink of its value.
    void draw(const ui::Tab& tab);
    void draw(const ui::IconButton& button);
    void draw(const ui::IconTile& tile);
    float chipWidth(const ui::Chip& chip);
    void draw(const ui::Scrollbar& bar);
    D2D1_COLOR_F toneInk(ui::Tone tone, float alpha = 1) const;
    D2D1_COLOR_F cardFill(float alpha = 1) const;
    // A card whose dark veil is its own: `veil` there (and `lift` more under the pointer), the white card in light.
    D2D1_COLOR_F cardLift(float veil, float alpha = 1, float hover = 0, float lift = 0) const;
    void desktopSwitch(settings_ui::Rect r, float on, bool locked, float hover, uint64_t key = 0); // key: its knob slides (rowKey).
    void desktopField(settings_ui::Rect r, const std::wstring& value, wchar_t glyph, float hover, bool open, uint32_t swatch, bool has_swatch);
    // Drawing helpers: an icon-font glyph centred on (cx, cy), filled/stroked rounded rectangles,
    // a soft drop shadow, the keyboard focus ring and a button (0 ghost, 1 outline, 2 primary).
    void desktopGlyph(wchar_t glyph, float cx, float cy, float size, D2D1_COLOR_F ink, float angle = 0);
    bool desktopBrand(std::string_view key, float cx, float cy, float size, D2D1_COLOR_F ink);
    void drawAppMark(const std::string& app, D2D1_RECT_F r, float radius); // An app's mark on its own colour (app_marks.hpp).
    // launchme's full logo (symbol and wordmark, res/launchme_logo.svg) in one colour, `height` tall (the symbol's
    // height), its left edge at `left` (or centred on it), centred on `cy`; returns its width (0 if it cannot be built).
    // `mark_only`: the portal symbol alone (the narrow desktop sidebar).
    float drawLaunchmeLogo(float left, float cy, float height, D2D1_COLOR_F ink, bool centered = false, bool mark_only = false);
    // A cached brand geometry (brand_icons_) filled under `transform`, tessellated once per device scale.
    void fillBrandGeometry(const std::string& key, ID2D1Geometry* geometry, const D2D1_MATRIX_3X2_F& transform, D2D1_COLOR_F ink);
    void drawDesktopQuick(const desktop_ui::View& view);
    void drawDesktopMeta(const desktop_ui::MetaView& meta);
    void drawMetaFind(const desktop_ui::MetaView& meta, bool tv); // Identyfikuj grę, the pane in place of its fields (src/ui/meta_find_renderer.cpp).
    void drawTvMeta(const desktop_ui::MetaView& meta); // Tryb TV's, from the game's menu (src/ui/tv_metadata_renderer.cpp).
    // Tryb TV's dialogs (Dodaj / Edytuj grę and its Opcje uruchamiania, Edytuj metadane, Identyfikuj grę): one panel, its
    // heading as Settings' pages (the game, under it what the dialog does), one white ring on the focused item.
    void tvDialogFrame(settings_ui::Rect panel, const std::wstring& heading, const std::wstring& subtitle);
    void tvFocusRing(settings_ui::Rect r, float radius, const std::optional<ViewContext::GlideBox>& glide = std::nullopt); // glide: where it is on its way to r.
    // The window's dialogs drawn by hand in desktopDialogFrame's look (dim, shadow, sheet, title, close).
    void desktopDialogSheet(settings_ui::Rect panel, const std::wstring& title, bool close_hover);
    // An image of a dialog (Edytuj metadane's poster, Identyfikuj grę's pictures) bound from its bytes; null until decoded.
    Cover* dialogImage(Cover& slot, const ImageBytes& bytes);
    // A dialog's entrance and exit (ViewContext::meta_motion, editor_motion): 0 hidden, 1 shown, set around its
    // drawing. Its scrim fades with it (dialogScrim); its panel fades in, rises and grows from 96 % (DialogMotion,
    // from its constructor to the end of the drawing).
    float dialog_motion_ = 1;
    void dialogScrim(D2D1_COLOR_F color);
    // Integracje i AI → Gdzie skończyłeś: compact heading + mission/location + optional subtitle + stats row.
    float drawSaveResume(const save_resume::Entry& entry, float left, float top, float width, float alpha, bool with_heading, bool shadow = false, bool draw = true);
    float drawDesktopSaveResume(const save_resume::Entry& entry, float left, float top, float width, bool with_heading = true);
