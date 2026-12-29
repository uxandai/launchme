#include "launcher.hpp"
#include "../library/steam.hpp"
#include "../ui/artwork_fit.hpp"
#include "../artwork/local_artwork.hpp"
#include "../artwork/artwork_sources.hpp"
#include "../artwork/box_scans.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/esde_art.hpp"
#include "../artwork/screenscraper_art.hpp"
#include "../artwork/artwork_screen.hpp"
#include "../artwork/wallpaper_sources.hpp"
#include "../artwork/boot_video_sources.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/theme_preset.hpp"
#include "../platform/unicode_text.hpp"
#include "../platform/text_encoding.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>

namespace {
std::vector<uint8_t> cachedImage(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() < 128 || input.tellg() > 20 * 1024 * 1024) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(input.tellg()));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) || !decodableArtwork(bytes)) return {};
    return bytes;
}
void saveThumbnail(const std::filesystem::path& file, const std::vector<uint8_t>& bytes) {
    atomic_file::write(file, bytes);
}
void decodeAnimatedThumbnail(const std::vector<uint8_t>& bytes, ArtworkKind kind, ArtworkBrowserMessage& result) {
    if (bytes.empty()) return;
    const uint32_t edge = kind == ArtworkKind::hero ? 640 : kind == ArtworkKind::landscape ? 480 : 360;
    // About two to three seconds at 10 frames a second, at most 8 MB of pixels a tile.
    if (auto loop = animated_image::decodeLoop(bytes, edge, edge, 8u << 20, 30, 100))
        result.animation = std::make_shared<const animated_image::Frames>(std::move(*loop));
    else result.bytes = animatedStill(bytes);
}
// An animated SteamGridDB asset's tile: its first seconds (kept in thumbnails\<type>\<id>.webp)
// decoded as a short loop about the tile's size, or its first frame where it does not decode.
void animatedThumbnail(const GridAsset& asset, ArtworkKind kind, const std::filesystem::path& folder, ArtworkBrowserMessage& result) {
    const auto file = folder / (std::to_wstring(asset.id) + L".webp");
    auto bytes = file_io::readBytes(file, animated_preview_bytes + 1024);
    if (!animated_image::animatedWebp(bytes) || animated_image::wholeFrames(bytes).empty()) {
        bytes = downloadAnimatedPreview(asset);
        if (!bytes.empty()) saveThumbnail(file, bytes);
    }
    decodeAnimatedThumbnail(bytes, kind, result);
}
CoverMessage::Kind coverKind(ArtworkKind kind) {
    switch (kind) {
    case ArtworkKind::cover: return CoverMessage::Kind::cover;
    case ArtworkKind::hero: return CoverMessage::Kind::hero;
    case ArtworkKind::poster: return CoverMessage::Kind::poster;
    case ArtworkKind::landscape: return CoverMessage::Kind::landscape;
    case ArtworkKind::disc: return CoverMessage::Kind::disc;
    default: return CoverMessage::Kind::logo;
    }
}
uint32_t fnv(std::wstring_view text) {
    uint32_t hash = 2166136261u;
    for (const auto ch : text) { hash ^= static_cast<uint32_t>(ch); hash *= 16777619u; }
    return hash;
}
// Variant IDs of the other sources stay apart from SteamGridDB's and from disk picks (0x80000000).
constexpr uint32_t screenscraper_ids = 0x40000000u, esde_ids = 0x20000000u;

// ScreenScraper media types and ES-DE media folders per artwork slot, best first.
std::vector<std::wstring_view> screenscraperTypes(ArtworkKind kind) {
    switch (kind) {
    case ArtworkKind::cover: return {L"box-2D", L"box-3D", L"support-2D", L"mixrbv2", L"mixrbv1"};
    case ArtworkKind::poster: return {L"box-2D", L"box-3D"};
    case ArtworkKind::logo: return {L"wheel-hd", L"wheel", L"wheel-carbon", L"wheel-steel"};
    default: return {L"fanart", L"ss", L"sstitle"};
    }
}
std::vector<const wchar_t*> esdeFolders(ArtworkKind kind) {
    switch (kind) {
    case ArtworkKind::cover: return {L"covers", L"box2dfront", L"3dboxes", L"miximages", L"physicalmedia"};
    case ArtworkKind::poster: return {L"covers", L"box2dfront", L"3dboxes"};
    case ArtworkKind::logo: return {L"marquees", L"wheel"};
    default: return {L"fanart", L"screenshots", L"titlescreens", L"miximages"};
    }
}
GridPage providerPage(const Game& game, ArtworkKind kind, ArtworkProvider provider) {
    GridPage page;
    page.provider = provider;
    std::unordered_set<uint32_t> seen;
    if (provider == ArtworkProvider::local) {
        // The player's own files of this type, newest first; the picture is the variant itself.
        const auto cache = coverCacheDirectory();
        for (const auto id : localArtworkIds(game, kind, cache)) {
            GridAsset asset;
            asset.id = id;
            asset.animated = local_artwork::acceptsWebp(kind) && file_io::isFile(artworkAnimationPath(game, kind, id, cache));
            asset.url = asset.thumbnail = artworkVariantPath(game, kind, id, cache).wstring();
            asset.author = tr(L"Z dysku");
            page.assets.push_back(std::move(asset));
        }
        if (page.assets.empty()) page.error = tr(L"Brak własnych grafik tego typu. Dodaj plik przez „Z dysku…”.");
    } else if (provider == ArtworkProvider::screenscraper) {
        auto gallery = kind == ArtworkKind::disc ? screenscraperDiscGallery(game, userConfigDirectory()) :
            screenscraperGallery(game, screenscraperTypes(kind), userConfigDirectory());
        page.error = std::move(gallery.error);
        for (const auto& media : gallery.media) {
            if (kind == ArtworkKind::logo && _wcsicmp(media.format.c_str(), L"png") != 0) continue; // Drawn over art: transparency.
            GridAsset asset;
            asset.id = screenscraper_ids | (fnv(media.url) & 0x1fffffffu);
            if (!seen.insert(asset.id).second) continue;
            asset.url = asset.thumbnail = media.url;
            asset.author = L"ScreenScraper · " + media.type + (media.region.empty() ? L"" : L" (" + media.region + L")");
            page.assets.push_back(std::move(asset));
        }
    } else {
        for (const auto& file : esdeMediaFiles(game.platform, game.name, game.rom, esdeFolders(kind))) {
            GridAsset asset;
            asset.id = esde_ids | (fnv(file.wstring()) & 0x1fffffffu);
            if (!seen.insert(asset.id).second) continue;
            asset.url = asset.thumbnail = file.wstring();
            asset.author = L"ES-DE · " + file.parent_path().filename().wstring();
            page.assets.push_back(std::move(asset));
        }
        if (page.assets.empty()) page.error = tr(L"ES-DE nie ma grafik tej gry. Zescrapuj ją w ES-DE.");
    }
    return page;
}
}

void Launcher::initializeArtworkBrowser() {
    const auto queue = artwork_jobs_;
    const auto alive = alive_;
    const auto window = hwnd_;
    for (int i = 0; i < 2; ++i) work_.start([queue, alive, window] {
        const auto cache = coverCacheDirectory();
        while (alive->load()) {
            ArtworkBrowserJob job;
            {
                std::unique_lock lock(queue->mutex);
                queue->wake.wait(lock, [&] { return !alive->load() || !queue->jobs.empty(); });
                if (!alive->load()) return;
                job = std::move(queue->jobs.front());
                queue->jobs.pop_front();
            }
            if (queue->generation.load() != job.generation) continue;
            auto result = std::make_unique<ArtworkBrowserMessage>();
            result->type = job.type;
            result->generation = job.generation;
            result->asset_id = job.asset.id;
            result->kind = job.kind;
            result->wallpaper = job.wallpaper;
            result->boot_video = job.boot_video;
            result->append = job.append;
            result->page_number = job.page;
            const auto wallpapers = userConfigDirectory() / L"wallpapers";
            const auto boot_videos = userConfigDirectory() / L"boot_videos";
            if (job.type == ArtworkBrowserMessage::Type::search) {
                result->search = searchGridGames(job.query, userSecret(L"STEAMGRIDDB_API_KEY", L"steamgriddb_api_key.txt"));
            } else if (job.type == ArtworkBrowserMessage::Type::preview) {
                result->file = job.boot_video ? boot_video_sources::preview(job.asset, boot_videos)
                                              : wallpaper_sources::preview(job.asset, wallpapers);
                result->video = true;
            } else if (job.boot_video && job.type == ArtworkBrowserMessage::Type::local) {
                result->file = boot_video_sources::storeLocal(std::filesystem::path(job.query), boot_videos,
                                                              result->asset_id, result->title, result->error);
                result->video = true;
            } else if (job.boot_video && job.type == ArtworkBrowserMessage::Type::apply) {
                result->file = boot_video_sources::store(job.asset, boot_videos, result->title, result->error);
                result->video = true;
            } else if (job.wallpaper && job.type == ArtworkBrowserMessage::Type::local) {
                // A picture or video from disk becomes the wallpaper (copied into <config>\wallpapers).
                bool video = false;
                result->file = wallpaper_sources::storeLocal(std::filesystem::path(job.query), wallpapers, video, result->error);
                result->video = video;
                result->asset_id = result->file.empty() ? 0 : wallpaper_sources::localId(result->file);
                result->title = std::filesystem::path(job.query).stem().wstring();
            } else if (job.wallpaper && job.type == ArtworkBrowserMessage::Type::apply && job.asset.workshop_id) {
                auto roots = steamLibraryFolders(findSteamRoot());
                roots.insert(roots.end(), job.workshop_libraries.begin(), job.workshop_libraries.end());
                result->file = wallpaper_sources::workshopVideo(job.asset.workshop_id, roots);
                result->video = true;
                if (result->file.empty()) result->error = tr(L"Subskrypcja aktywna. Nie znaleziono obsługiwanego wideo.");
            } else if (job.wallpaper && job.type == ArtworkBrowserMessage::Type::apply) {
                result->file = wallpaper_sources::store(job.provider, job.asset, wallpapers, result->error);
                result->video = wallpaper_sources::video(job.provider);
            } else if (job.kind == ArtworkKind::scan && job.type == ArtworkBrowserMessage::Type::local) {
                auto bytes = file_io::readBytes(std::filesystem::path(job.query), 20 * 1024 * 1024);
                if (bytes.empty() || !decodableArtwork(bytes)) result->error = tr(L"Wybierz obraz PNG lub JPEG (do 20 MB).");
                else if (!box_scans::saveCustom(job.game, {bytes, {}, {}, {}}, userConfigDirectory()))
                    result->error = tr(L"Nie można zapisać grafiki w cache.");
                else { result->asset_id = 0x60000001u; result->bytes = std::move(bytes); }
            } else if (job.kind == ArtworkKind::scan && job.type == ArtworkBrowserMessage::Type::list) {
                const auto root = userConfigDirectory();
                const bool off = box_scans::none(job.game, root);
                auto box = box_scans::lookup(job.game, root);
                if (!box.any()) box = box_scans::cached(job.game, root);
                const auto dir = cache.parent_path() / L"artwork" / L"thumbnails" / L"scan";
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                const std::wstring plat = hasDisplayPlatform(job.game) ? job.game.display_platform.get() :
                                          !job.game.platform.empty() ? job.game.platform : std::wstring(L"PC");
                const auto pushPart = [&](const std::vector<uint8_t>& bytes, uint32_t tag, const wchar_t* label) {
                    if (bytes.empty()) return;
                    const uint32_t id = 0x60000000u | ((fnv(job.game.name + L"|" + plat + L"|" + label) & 0x0ffffff0u) | tag);
                    const auto file = dir / (std::to_wstring(id) + L".img");
                    saveThumbnail(file, bytes);
                    GridAsset asset;
                    asset.id = id;
                    asset.url = asset.thumbnail = file.wstring();
                    asset.author = std::wstring(tr(label)) + L" (" + plat + L")";
                    result->page.assets.push_back(std::move(asset));
                };
                {
                    GridAsset nothing;
                    nothing.id = artwork_ui::no_scan_id;
                    nothing.author = tr(L"Bez skanu");
                    result->page.assets.push_back(std::move(nothing));
                    if (off) result->applied_id = artwork_ui::no_scan_id;
                }
                pushPart(box.front, 1, L"Skan · Przód");
                pushPart(box.back, 2, L"Skan · Tył");
                pushPart(box.spine, 3, L"Skan · Grzbiet");
                pushPart(box.medium, 4, L"Skan · Nośnik");
                if (result->page.assets.size() == 1 && !off)
                    result->page.error = std::wstring(tr(L"Brak skanu dla platformy")) + L": " + plat;
            } else if (job.kind == ArtworkKind::scan && job.type == ArtworkBrowserMessage::Type::thumbnail) {
                result->bytes = cachedImage(std::filesystem::path(job.asset.thumbnail));
            } else if (job.kind == ArtworkKind::scan && job.type == ArtworkBrowserMessage::Type::apply && job.asset.id == artwork_ui::no_scan_id) {
                if (!box_scans::saveNone(job.game, userConfigDirectory())) result->error = tr(L"Nie można zapisać grafiki w cache.");
            } else if (job.kind == ArtworkKind::scan && job.type == ArtworkBrowserMessage::Type::apply) {
                const auto root = userConfigDirectory();
                auto wanted = job.game; // Another title typed (an older edition's box): its scans, for this game.
                if (!job.query.empty()) wanted.name = job.query;
                auto box = box_scans::lookup(wanted, root);
                if (!box.any()) box = box_scans::cached(job.game, root);
                if (!box.any()) result->error = tr(L"Nie można pobrać wybranej grafiki.");
                else if (!box_scans::saveCustom(job.game, box, root, true)) result->error = tr(L"Nie można zapisać grafiki w cache.");
                else result->bytes = !box.front.empty() ? std::move(box.front) : !box.back.empty() ? std::move(box.back) :
                                     !box.spine.empty() ? std::move(box.spine) : std::move(box.medium);
            } else if (job.type == ArtworkBrowserMessage::Type::local) {
                // An image from disk becomes one more variant of this game, kept like a SteamGridDB pick.
                auto imported = local_artwork::store(job.game, job.kind, job.query, cache);
                if (imported.write_failed) result->error = tr(L"Nie można zapisać grafiki w cache.");
                else if (imported.still.empty()) result->error = local_artwork::acceptsWebp(job.kind) ?
                    tr(L"Wybierz obraz PNG, JPEG lub WebP (do 20 MB).") : tr(L"Wybierz obraz PNG lub JPEG (do 20 MB).");
                else {
                    result->asset_id = imported.id;
                    result->bytes = std::move(imported.still);
                    if (job.kind == ArtworkKind::cover) {
                        const auto file = artworkVariantPath(job.game, job.kind, imported.id, cache);
                        auto focus = file; focus.replace_extension(L".focus");
                        result->focus = cachedTextCrop(file, focus, job.game.name);
                    }
                }
            } else if (job.type == ArtworkBrowserMessage::Type::list) {
                if (job.boot_video) result->page = boot_video_sources::browse(job.category, job.query, job.page, boot_videos);
                else if (job.wallpaper && job.provider == ArtworkProvider::wallpaper_engine && !job.workshop_libraries.empty()) {
                    auto roots = steamLibraryFolders(findSteamRoot());
                    roots.insert(roots.end(), job.workshop_libraries.begin(), job.workshop_libraries.end());
                    result->page = wallpaper_sources::wallpaperEngine(job.query, job.page, roots);
                }
                else if (job.wallpaper) result->page = wallpaper_sources::browse(job.provider, job.query, job.page);
                else if (artwork_sources::own(job.provider)) {
                    artwork_sources::Context context{userConfigDirectory(), job.steam_app_id, job.query.empty() ? artworkTitle(job.game) : job.query,
                                                     userSecret(L"THEGAMESDB_API_KEY", L"thegamesdb_api_key.txt")};
                    result->page = artwork_sources::browse(job.provider, job.game, job.kind, context);
                } else result->page = job.provider == ArtworkProvider::steamgriddb ?
                    browseSteamGridDBGallery(job.game, job.kind, job.page, job.source, userSecret(L"STEAMGRIDDB_API_KEY", L"steamgriddb_api_key.txt")) :
                    providerPage(job.game, job.kind, job.provider);
                // Backgrounds: those that fill the screen first, each group in the source's own order.
                if (!job.boot_video && (job.wallpaper ? !wallpaper_sources::video(job.provider) : job.kind == ArtworkKind::hero)) {
                    const auto group = [screen = artwork_screen::get()](const GridAsset& asset) {
                        return (asset.animated ? 10 : 0) + (asset.width > 0 && asset.height > 0 ? static_cast<int>(artwork_screen::fill(asset.width, asset.height, screen) * 5) : 2);
                    };
                    std::stable_sort(result->page.assets.begin(), result->page.assets.end(), [&](const auto& a, const auto& b) { return group(a) > group(b); });
                }
                if (!job.wallpaper && !job.boot_video) result->applied_id = selectedArtworkId(job.game, job.kind, cache);
            } else if (job.boot_video) {
                const auto file = cache.parent_path() / L"artwork" / L"thumbnails" / L"boot_video" / (std::to_wstring(job.asset.id) + L".img");
                result->bytes = cachedImage(file);
                if (result->bytes.empty()) {
                    result->bytes = boot_video_sources::thumbnail(job.asset);
                    if (!result->bytes.empty()) saveThumbnail(file, result->bytes);
                }
            } else if (job.wallpaper) {
                // A wallpaper's thumbnail, kept apart from the games' (thumbnails\wallpaper).
                const auto file = cache.parent_path() / L"artwork" / L"thumbnails" / L"wallpaper" / (std::to_wstring(job.asset.id) + L".img");
                result->bytes = cachedImage(file);
                if (result->bytes.empty()) { // One chosen lately has its file here; the others come from their source.
                    result->bytes = job.provider == ArtworkProvider::local ? wallpaper_sources::fileThumbnail(job.asset.url) : wallpaper_sources::thumbnail(job.asset);
                    if (!result->bytes.empty()) saveThumbnail(file, result->bytes);
                }
            } else if (job.asset.animated && job.provider == ArtworkProvider::steamgriddb && job.type == ArtworkBrowserMessage::Type::thumbnail) {
                animatedThumbnail(job.asset, job.kind, cache.parent_path() / L"artwork" / L"thumbnails" / artworkKindSlug(job.kind), *result);
            } else if (job.asset.animated && job.provider == ArtworkProvider::steamgriddb) {
                // An animated pick: the whole animation beside its still first frame, the variant every view shows.
                const auto still = artworkVariantPath(job.game, job.kind, job.asset.id, cache);
                const auto motion = artworkAnimationPath(job.game, job.kind, job.asset.id, cache);
                std::error_code missing;
                result->bytes = std::filesystem::is_regular_file(motion, missing) ? cachedImage(still) : std::vector<uint8_t>{};
                if (result->bytes.empty()) {
                    if (!downloadAnimatedGrid(job.asset, motion)) result->error = tr(L"Nie można pobrać animowanej grafiki.");
                    else if (result->bytes = animatedStill(motion); result->bytes.empty() ||
                             !cacheArtworkVariant(job.game, job.kind, job.asset.id, result->bytes, cache)) {
                        result->bytes.clear();
                        result->error = tr(L"Nie można zapisać grafiki w cache.");
                    }
                }
                if (!result->bytes.empty() && job.kind == ArtworkKind::cover) {
                    auto focus = still;
                    focus.replace_extension(L".focus");
                    result->focus = cachedTextCrop(still, focus, job.game.name);
                }
            } else {
                const bool thumbnail = job.type == ArtworkBrowserMessage::Type::thumbnail;
                // ES-DE files are on disk already: no thumbnail copies of them.
                const bool esde = job.provider == ArtworkProvider::esde;
                const bool own_file = job.provider == ArtworkProvider::local; // The player's file, already a variant: no copy, no download.
                const auto file = (thumbnail && esde) || own_file ? (own_file ? artworkVariantPath(job.game, job.kind, job.asset.id, cache) : std::filesystem::path(job.asset.url)) : thumbnail ? cache.parent_path() / L"artwork" / L"thumbnails" /
                    artworkKindSlug(job.kind) / (std::to_wstring(job.asset.id) + L".img") :
                    artworkVariantPath(job.game, job.kind, job.asset.id, cache);
                if (own_file && thumbnail && job.asset.animated) {
                    const auto motion = artworkAnimationPath(job.game, job.kind, job.asset.id, cache);
                    decodeAnimatedThumbnail(file_io::readBytes(motion, 20u << 20), job.kind, *result);
                }
                if (!result->animation && result->bytes.empty()) result->bytes = cachedImage(file);
                if (result->bytes.empty() && !own_file) {
                    result->bytes = job.provider == ArtworkProvider::screenscraper ? screenscraperImage(job.asset.url, thumbnail) :
                                    esde ? cachedImage(std::filesystem::path(job.asset.url)) :
                                    artwork_sources::own(job.provider) ? artwork_sources::download(job.provider, job.asset, thumbnail) :
                                    downloadGridImage(job.asset, thumbnail);
                    if (job.kind == ArtworkKind::disc && !thumbnail && !result->bytes.empty()) {
                        result->bytes = discCutout(result->bytes); // A square picture is cut to its circle.
                        if (result->bytes.empty()) result->error = tr(L"Wybrana grafika nie jest skanem płyty.");
                    }
                    if (!result->bytes.empty()) {
                        if (thumbnail) { if (!esde) saveThumbnail(file, result->bytes); } // Never write into ES-DE's folders.
                        else if (!cacheArtworkVariant(job.game, job.kind, job.asset.id, result->bytes, cache)) {
                            result->bytes.clear();
                            result->error = tr(L"Nie można zapisać grafiki w cache.");
                        }
                    }
                }
                if (!thumbnail && result->bytes.empty() && result->error.empty()) result->error = tr(L"Nie można pobrać wybranej grafiki.");
                if (!thumbnail && !result->bytes.empty() && job.kind == ArtworkKind::cover) {
                    auto focus = file;
                    focus.replace_extension(L".focus");
                    result->focus = cachedTextCrop(file, focus, job.game.name);
                }
            }
            if (!alive->load() || queue->generation.load() != job.generation) continue;
            if (PostMessageW(window, artwork_browser_message, 0, reinterpret_cast<LPARAM>(result.get()))) result.release();
        }
    });
}

// Which types of this game have an artwork in use (a filled dot; an empty one when none): the one the player
// picked, or the one found by itself (Steam's, SteamGridDB's by the game's ID, the store's own).
void Launcher::refreshArtworkSet() {
    auto& state = artwork_state_;
    if (state.picker()) return;
    if (!state.tile_key.empty()) {
        state.custom[0] = (state.kind() == ArtworkKind::logo ? settings_.tile_logos : settings_.tile_backgrounds).contains(tileScope(state.tile_key));
        return;
    }
    const auto cache = coverCacheDirectory();
    const auto config_root = userConfigDirectory();
    for (size_t i = 0; i < artwork_ui::kinds.size(); ++i)
        state.custom[i] = artwork_ui::kinds[i] == ArtworkKind::scan
            ? box_scans::cached(state.game, config_root).any()
            : (selectedArtworkId(state.game, artwork_ui::kinds[i], cache) != 0 || cachedArtworkAvailable(state.game, artwork_ui::kinds[i], cache, false));
}

void Launcher::openArtworkBrowser(const Game& game, std::optional<ArtworkKind> initial, std::string tile_key) {
    if (!profileMay(profiles::Action::game_properties)) return;
    if (!isGame(game) || gameKey(game).empty() || pending_launch_) return;
    desktopLeaveLibrary(); rememberPlace();
    artwork_return_ = screen_;
    artwork_return_selected_ = selected_;
    artwork_return_scroll_ = grid_scroll_;
    // Open on the explicitly requested slot (from Właściwości gry → Grafika), else the artwork displayed by the current layout.
    const auto opened_from = initial ? *initial :
        desktop_mode_ || library_view::posterArt(libraryPresentation()) ? ArtworkKind::poster :
        libraryLandscape() ? ArtworkKind::landscape : flixActive() && selected_ < flix_card_rows_.size() ?
        (flix_card_rows_[selected_] == 0 ? ArtworkKind::landscape : ArtworkKind::poster) :
        metroActive() && selected_ < metro_tiles_.size() ?
        (metro_layout::wideTile(metro_tiles_[selected_].role, metro_tiles_[selected_].rect) ? ArtworkKind::landscape : ArtworkKind::poster) :
        shelfWideCard(selected_) || (xmbActive() && settings_.xmb_landscape) ? ArtworkKind::landscape :
        (xmbActive() && settings_.xmb_posters) || shelfPosters() ? ArtworkKind::poster : ArtworkKind::cover;
    artwork_state_ = {};
    artwork_pages_.clear(); artwork_page_key_.clear();
    artwork_state_.game = game;
    // The properties dialog can still hold the game from before a platform change.
    if (const auto it = library_state_.display_platform.find(gameKey(game)); it != library_state_.display_platform.end())
        artwork_state_.game.display_platform = it->second;
    // Nothing to crop where backgrounds are shown whole; the desktop's banner still crops them.
    const auto view = renderer_.viewport();
    artwork_state_.whole_backgrounds = !desktop_mode_ && (settings_.artwork_fit == AppSettings::ArtworkFit::whole ||
        (settings_.artwork_fit == AppSettings::ArtworkFit::automatic && !artwork_fit::fills(artwork_fit::store_picture, view.width / std::max(1.0f, view.height))));
    artwork_state_.source = artwork_state_.override_source = selectedArtworkSource(game, coverCacheDirectory());
    artwork_state_.query = game.name;
    artwork_state_.tile_key = std::move(tile_key);
    artwork_state_.tile_kind = opened_from;
    artwork_state_.category = artwork_state_.tile_key.empty() ? artwork_ui::category(opened_from) : 0;
    artwork_state_.choices = artworkChoices(artwork_state_);
    artwork_state_.provider = artwork_state_.choices.front();
    refreshArtworkSet();
    dismissMenu();
    menu_progress_ = 0;
    closeFriends();
    closeCategoryMenu();
    suspendDetails();
    screen_ = ScreenMode::artwork;
    rebuildCards(false);
    loadArtworkPage();
}

// Interfejs → Tapeta: "Zmień grafikę" with Zdjęcia (Wallhaven, Danbooru) and Animowane (MotionBGs,
// Steam's animated profile backgrounds); the focused video plays inside its tile.
void Launcher::openWallpaperBrowser() {
    if (pending_launch_ || desktop_mode_) return;
    artwork_return_ = screen_;
    artwork_return_selected_ = selected_;
    artwork_return_scroll_ = grid_scroll_;
    artwork_state_ = {};
    artwork_pages_.clear(); artwork_page_key_.clear();
    workshop_cursors_.clear();
    artwork_state_.wallpaper = true;
    artwork_state_.game.name = tr(L"Tapeta");
    artwork_state_.category = settings_.wallpaper == AppSettings::WallpaperKind::video ? 1 : 0;
    artwork_state_.choices = artworkChoices(artwork_state_);
    artwork_state_.provider = artwork_state_.choices.front();
    wallpaper_preview_id_ = 0;
    dismissMenu();
    screen_ = ScreenMode::artwork;
    loadArtworkPage();
    audio_.context();
}

// Another rail entry: its gallery; in the wallpaper picker also its sources (the typed query kept).
void Launcher::showArtworkCategory(int category) {
    auto& state = artwork_state_;
    state.category = category; state.page = 0; state.source = state.override_source;
    if (state.picker()) {
        state.choices = artworkChoices(state);
        state.provider = state.choices.front();
        stopWallpaperPreview();
    }
    loadArtworkPage();
}

// The "Źródło" list: the sources switched on (Media i dane → Źródła grafik) that can have this
// game's art, or in the wallpaper picker the sources of the type in view; never empty.
std::vector<ArtworkProvider> Launcher::artworkChoices(const artwork_ui::State& state) const {
    std::vector<ArtworkProvider> choices;
    const auto on = [&](ArtworkProvider provider) { return !settings_.artwork_sources_off.contains(artwork_sources::slug(provider)); };
    if (state.boot_video) return {state.category == 3 ? ArtworkProvider::local : ArtworkProvider::steamdeckrepo};
    if (state.wallpaper) {
        if (state.recentWallpapers()) return {ArtworkProvider::local};
        if (state.videoWallpapers()) choices = {ArtworkProvider::motionbgs, ArtworkProvider::steam_backgrounds, ArtworkProvider::wallpaper_engine};
        else choices = {ArtworkProvider::wallhaven, ArtworkProvider::danbooru};
        if (state.videoWallpapers() && aurelia_active_ && aurelia_authenticated_ && aurelia_transport_ &&
            profileAllows(profiles::Action::stores) && profileAllows(profiles::Action::install))
            choices.push_back(ArtworkProvider::workshop);
        return choices;
    }
    // ScreenScraper and ES-DE right after SteamGridDB for emulated games, as before.
    for (const auto provider : {ArtworkProvider::steamgriddb, ArtworkProvider::screenscraper, ArtworkProvider::esde, ArtworkProvider::steam,
                                ArtworkProvider::gog, ArtworkProvider::xbox, ArtworkProvider::nintendo, ArtworkProvider::gametdb,
                                ArtworkProvider::titledb, ArtworkProvider::thegamesdb, ArtworkProvider::wikimedia})
        if (on(provider) && artwork_sources::applicable(provider, state.game)) choices.push_back(provider);
    if (choices.empty()) choices.push_back(ArtworkProvider::steamgriddb);
    if (hasLocalArtwork(state.game, coverCacheDirectory())) choices.push_back(ArtworkProvider::local); // What was added from disk.
    return choices;
}

// The art in use for the type in view, as the screens show it (from memory, else the cache on disk): the
// gallery's first picture at once, before the source answers. Not in the wallpaper pickers or on later pages.
bool Launcher::artworkInUse(GridAsset& asset, std::vector<uint8_t>& bytes) {
    const auto& state = artwork_state_;
    if (state.picker() || state.page != 0 || state.results_mode || (!state.tile_key.empty() && !state.custom[0])) return false;
    const auto kind = state.kind();
    if (kind == ArtworkKind::scan) return false;
    ImageBytes shown;
    if (const auto* art = art_.find(gameKey(state.game)); state.tile_key.empty() && art) {
        switch (kind) {
        case ArtworkKind::cover: shown = art->cover; break;
        case ArtworkKind::poster: shown = art->poster; break;
        case ArtworkKind::landscape: shown = art->landscape; break;
        case ArtworkKind::logo: shown = art->logo; break;
        case ArtworkKind::disc: shown = art->disc; break;
        default: shown = art->hero; break;
        }
    }
    const auto cache = coverCacheDirectory();
    bytes = shown && !shown->empty() ? *shown : cachedArtwork(state.game, kind, cache, false);
    if (bytes.empty()) return false;
    asset = {};
    asset.id = selectedArtworkId(state.game, kind, cache);
    asset.current = true;
    return true;
}

void Launcher::closeArtworkBrowser() {
    {
        std::lock_guard lock(artwork_jobs_->mutex);
        artwork_jobs_->generation.fetch_add(1);
        artwork_jobs_->jobs.clear();
    }
    const bool picker = artwork_state_.picker();
    artwork_state_.assets.clear();
    artwork_state_.applying = false;
    artwork_state_.wallpaper = false;
    artwork_state_.boot_video = false;
    artwork_pages_.clear(); artwork_page_key_.clear(); // The visit's pages and thumbnails go with it.
    renderer_.resetArtworkThumbnails(0);
    screen_ = artwork_return_;
    grid_scroll_ = artwork_return_scroll_;
    if (picker) { // Back to Ustawienia / Theme Studio, the wallpaper behind it again.
        stopWallpaperPreview();
        buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    rebuildCards(false);
    if (!artwork_state_.tile_key.empty() && libraryBandShown()) {
        const auto tiles = libraryBandTiles();
        for (size_t i = 0; i < tiles.size(); ++i)
            if ("collection:" + tiles[i].id == artwork_state_.tile_key) { libraryBandFocus(static_cast<int>(i)); break; }
    } else if (screen_ == ScreenMode::details) requestDetails();
    else if (!cards_.empty()) navigate(static_cast<int>(std::min(artwork_return_selected_, cards_.size() - 1)) - static_cast<int>(selected_), false);
    propsReturnIfPending();
}

void Launcher::closeEditorsFor(const std::function<bool(const Game&)>& gone) {
    if (props_return_game_ && gone(*props_return_game_)) props_return_game_.reset();
    if (artworkOpen() && !artwork_state_.picker() && gone(artwork_state_.game)) closeArtworkBrowser();
    if (cropOpen() && !crop_games_.empty() && gone(crop_games_[0])) closeCropEditor();
}

std::string Launcher::artworkPageKey() const {
    const auto& state = artwork_state_;
    const auto provider = state.activeProvider();
    auto key = std::string(state.boot_video ? "b|" : state.wallpaper ? "w|" : "") + std::to_string(state.category) + '|' + std::to_string(state.page) + '|' +
               std::to_string(static_cast<int>(provider)) + '|' + std::to_string(state.source.id) + (state.source.steam ? "s" : "g");
    // Płyta, Skan, the sources beside SteamGridDB and the wallpapers / boot videos follow the field.
    if (state.picker() || state.kind() == ArtworkKind::disc || state.kind() == ArtworkKind::scan || provider != ArtworkProvider::steamgriddb) key += '|' + text_encoding::utf8(state.query);
    return key;
}

// What asks the source in view for a page of its list.
launcher_queues::ArtworkBrowserJob Launcher::artworkListJob() const {
    const auto& state = artwork_state_;
    ArtworkBrowserJob job{ArtworkBrowserMessage::Type::list, 0, state.game, state.kind(), state.page, state.category, state.source};
    job.provider = state.provider;
    job.wallpaper = state.wallpaper;
    job.boot_video = state.boot_video;
    if (job.provider == ArtworkProvider::wallpaper_engine && aurelia_active_ && aurelia_authenticated_) job.workshop_libraries = workshop_libraries_;
    if ((state.kind() == ArtworkKind::disc || state.kind() == ArtworkKind::scan) && !state.query.empty() && !state.picker()) job.game.name = state.query;
    // The other sources look the field's text up (the game's name until it is edited).
    if (state.picker() || artwork_sources::own(job.provider)) job.query = state.query;
    job.steam_app_id = steamArtwork(state.game) ? state.game.app_id : state.source.steam ? state.source.id : 0;
    if (!job.steam_app_id) if (const auto found = rawg_metadata_.find(gameKey(state.game)); found != rawg_metadata_.end()) job.steam_app_id = found->second.steam_app_id;
    if (state.query != state.game.name) job.steam_app_id = 0; // A typed name (or AppID) is looked up instead.
    return job;
}

// The next page, added under the pictures. Asked for by moving (requestArtworkThumbnails), so a source that failed is
// asked again with the next move.
void Launcher::moreArtwork() {
    auto& state = artwork_state_;
    if (!artworkOpen() || state.loading || state.loading_more || !state.more || state.results_mode) return;
    state.loading_more = true;
    if (state.wallpaper && state.provider == ArtworkProvider::workshop) loadWorkshopWallpapers(state.last_page + 1);
    else {
        auto job = artworkListJob();
        job.generation = artwork_jobs_->generation.load();
        job.page = state.last_page + 1;
        job.append = true;
        { std::lock_guard lock(artwork_jobs_->mutex); artwork_jobs_->jobs.push_front(std::move(job)); }
        artwork_jobs_->wake.notify_one();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::addArtworkPage(ArtworkBrowserMessage& message) {
    auto& state = artwork_state_;
    if (!state.loading_more) return;
    state.loading_more = false;
    std::unordered_set<uint32_t> known;
    for (const auto& asset : state.assets) known.insert(asset.id);
    const auto before = state.assets.size();
    for (auto& asset : message.page.assets) if (known.insert(asset.id).second) state.assets.push_back(std::move(asset));
    state.more = message.page.more;
    if (message.page.error.empty() || !message.page.assets.empty()) state.last_page = message.page_number;
    else state.status = message.page.error; // No connection, or the list ended.
    renderer_.growArtworkThumbnails(state.assets.size());
    if (const auto page = artwork_pages_.find(artwork_page_key_); page != artwork_pages_.end()) {
        page->second.assets = state.assets; page->second.more = state.more; page->second.last_page = state.last_page;
    }
    if (state.assets.size() > before) requestArtworkThumbnails();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Tapeta → Ostatnie: the last ones chosen, from this computer; the field looks among their names.
void Launcher::loadRecentWallpapers() {
    auto& state = artwork_state_;
    artwork_page_key_.clear();
    { std::lock_guard lock(artwork_jobs_->mutex); artwork_jobs_->generation.fetch_add(1); artwork_jobs_->jobs.clear(); }
    state.loading = false;
    const auto wanted = unicode_text::lower(state.query);
    for (const auto& used : settings_.recent_wallpapers) {
        if (!file_io::isFile(used.file) || (!wanted.empty() && unicode_text::lower(used.title).find(wanted) == std::wstring::npos)) continue;
        GridAsset asset;
        asset.id = used.id;
        asset.url = used.file.wstring();
        if (used.video) asset.preview = asset.url;
        asset.author = used.title.empty() ? used.file.stem().wstring() : used.title;
        state.assets.push_back(std::move(asset));
    }
    state.applied_id = settings_.wallpaper_id;
    state.status = !state.assets.empty() ? L"" : wanted.empty() ? tr(L"Tu pojawi się 10 ostatnio wybranych tapet.") : tr(L"Brak tapet dla tego hasła.");
    renderer_.resetArtworkThumbnails(state.assets.size());
    requestArtworkThumbnails();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A wallpaper chosen in the gallery: it is on, and first among the lately chosen ones. The one before it stays there too,
// also when it was set before that list was kept.
void Launcher::useWallpaper(bool video, const std::filesystem::path& file, uint32_t id, const std::wstring& title) {
    auto& recent = settings_.recent_wallpapers;
    const auto keep = [&](AppSettings::RecentWallpaper used) {
        if (used.file.empty()) return;
        if (const auto old = std::find_if(recent.begin(), recent.end(), [&](const auto& one) { return one.file == used.file; }); old != recent.end()) {
            if (used.title.empty()) used.title = old->title;
            recent.erase(old);
        }
        std::replace_if(used.title.begin(), used.title.end(), [](wchar_t ch) { return ch < L' ' || ch == L'|'; }, L' ');
        recent.insert(recent.begin(), std::move(used));
    };
    if (settings_.wallpaper != AppSettings::WallpaperKind::none)
        keep({settings_.wallpaper == AppSettings::WallpaperKind::video, settings_.wallpaper_id ? settings_.wallpaper_id : wallpaper_sources::localId(settings_.wallpaper_file), settings_.wallpaper_file, {}});
    keep({video, id, file, title});
    if (recent.size() > AppSettings::recent_wallpapers_kept) recent.resize(AppSettings::recent_wallpapers_kept);
    settings_.wallpaper = video ? AppSettings::WallpaperKind::video : AppSettings::WallpaperKind::picture;
    settings_.wallpaper_file = file;
    settings_.wallpaper_id = id;
    pruneWallpapers();
    settingsChanged();
    stopWallpaperPreview();
    applyWallpaper();
}

void Launcher::pruneWallpapers() {
    std::vector<std::filesystem::path> keep;
    const auto uses = [&](const AppSettings& settings) {
        if (!settings.wallpaper_file.empty()) keep.push_back(settings.wallpaper_file);
        for (const auto& used : settings.recent_wallpapers) keep.push_back(used.file);
    };
    uses(settings_);
    for (const auto& name : theme_preset::list()) {
        AppSettings look;
        if (theme_preset::load(name, look)) uses(look);
    }
    const auto root = userConfigDirectory();
    for (const auto& person : profiles_.store.people) {
        if (person.id == profiles_.current) continue;
        const auto theirs = person.id == profiles_.store.owner().id ? loadAppSettings(root / L"settings.ini")
                                                                  : loadPersonSettings(root / L"settings.ini", profiles::folder(root, person.id) / L"settings.ini");
        if (theirs.load_failed) return; // Theirs cannot be read now: nothing goes.
        uses(theirs);
    }
    wallpaper_sources::prune(root / L"wallpapers", keep);
}

void Launcher::loadArtworkPage() {
    auto& state = artwork_state_;
    state.search_focus = state.results_mode = false;
    state.assets.clear();
    state.requested.clear(); state.missing.clear();
    state.selected = 0;
    state.scroll = 0;
    state.loading_more = false; state.last_page = 0;
    state.loading = true;
    state.more = state.applying = false;
    state.status = tr(L"Wczytywanie…");
    state.provider = state.activeProvider();
    renderer_.resetArtworkThumbnails(0);
    if (state.recentWallpapers()) { loadRecentWallpapers(); return; }
    artwork_page_key_ = artworkPageKey();
    if (const auto cached = artwork_pages_.find(artwork_page_key_); cached != artwork_pages_.end()) {
        // Seen while the browser is open: shown at once, its thumbnails from memory.
        { std::lock_guard lock(artwork_jobs_->mutex); artwork_jobs_->generation.fetch_add(1); artwork_jobs_->jobs.clear(); }
        const auto& page = cached->second;
        state.loading = false;
        state.assets = page.assets; state.provider = page.provider; state.more = page.more; state.status = page.status; state.last_page = page.last_page;
        if (page.provider == ArtworkProvider::steamgriddb) state.source = page.source;
        state.applied_id = state.boot_video ? settings_.boot_video_id : state.wallpaper ? settings_.wallpaper_id :
                           state.kind() == ArtworkKind::scan ? (box_scans::none(state.game, userConfigDirectory()) ? artwork_ui::no_scan_id : 0) :
                           selectedArtworkId(state.game, state.kind(), coverCacheDirectory()); // A pick made since.
        if (!state.tile_key.empty() && !state.custom[0]) state.applied_id = 0;
        state.selectScan();
        renderer_.resetArtworkThumbnails(state.assets.size());
        requestArtworkThumbnails(); // From memory, else those that had not arrived yet.
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state.wallpaper && state.provider == ArtworkProvider::workshop) { loadWorkshopWallpapers(); return; }
    {
        std::lock_guard lock(artwork_jobs_->mutex);
        const auto generation = artwork_jobs_->generation.fetch_add(1) + 1;
        artwork_jobs_->jobs.clear();
        auto job = artworkListJob();
        job.generation = generation;
        artwork_jobs_->jobs.push_back(std::move(job));
    }
    artwork_jobs_->wake.notify_one();
    // The art in use at once, first; the cells after it pulse until the page comes (Renderer::drawArtworkBrowser).
    GridAsset current;
    std::vector<uint8_t> bytes;
    if (artworkInUse(current, bytes)) {
        state.assets.push_back(std::move(current));
        state.applied_id = state.assets.front().id;
        state.requested.insert(state.assets.front().id);
        renderer_.resetArtworkThumbnails(1);
        renderer_.setArtworkThumbnail(0, std::move(bytes), state.kind() == ArtworkKind::logo);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::editArtworkQuery() {
    auto& state = artwork_state_;
    if (state.applying) return;
    state.search_focus = true; state.gallery = false; state.loading = false;
    if (state.picker()) stopWallpaperPreview();
    state.results_mode = true; state.games.clear(); state.assets.clear(); state.status.clear();
    { std::lock_guard lock(artwork_jobs_->mutex); ++artwork_jobs_->generation; artwork_jobs_->jobs.clear(); }
    renderer_.resetArtworkThumbnails(0);
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::leaveArtworkSearch() {
    auto& state = artwork_state_;
    state.search_focus = state.query_selected = false;
    // An edit that was never searched left an empty results page: show the gallery again.
    if (state.results_mode && state.games.empty() && !state.loading) { state.source = state.override_source; loadArtworkPage(); }
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void Launcher::clearArtworkQuery() {
    if (!artworkOpen() || artwork_state_.applying) return;
    auto& state = artwork_state_;
    state.query.clear(); state.query_selected = false;
    editArtworkQuery();
    audio_.context();
}
void Launcher::searchArtwork() {
    if (artwork_state_.applying) return;
    // Płyta, Skan, wallpapers and the sources beside SteamGridDB: the gallery of the typed text at once.
    if (artwork_state_.kind() == ArtworkKind::disc || artwork_state_.kind() == ArtworkKind::scan || artwork_state_.picker() || artwork_state_.activeProvider() != ArtworkProvider::steamgriddb) {
        artwork_state_.page = 0;
        loadArtworkPage();
        artwork_state_.gallery = false;
        return;
    }
    editArtworkQuery();
    auto& state = artwork_state_; state.loading = true; state.status = tr(L"Szukanie gry…"); state.selected = 0; state.scroll = 0;
    ArtworkBrowserJob job; job.type = ArtworkBrowserMessage::Type::search; job.query = state.query;
    { std::lock_guard lock(artwork_jobs_->mutex); job.generation = artwork_jobs_->generation; artwork_jobs_->jobs.push_back(std::move(job)); }
    artwork_jobs_->wake.notify_one();
}

size_t Launcher::artworkMotionIndex() const {
    const auto& state = artwork_state_;
    if (!artworkOpen() || state.results_mode || state.local_open || state.provider_open) return SIZE_MAX;
    if (desktopSheet() && !desktop_sheet_keyboard_)
        return desktop_sheet_hover_.kind == desktop_ui::SheetHit::Kind::tile ? static_cast<size_t>(desktop_sheet_hover_.sub) : SIZE_MAX;
    if (!desktopSheet() && art_pointer_card_) return static_cast<size_t>(artwork_hover_cell_);
    return state.gallery ? state.selected : SIZE_MAX;
}

void Launcher::syncArtworkPreview() {
    const auto& state = artwork_state_;
    if (!state.videoWallpapers()) return;
    const auto focus = artworkMotionIndex();
    const auto id = focus < state.assets.size() && !state.assets[focus].preview.empty() ? state.assets[focus].id : 0;
    if (id == wallpaper_preview_id_) return;
    stopWallpaperPreview();
    std::lock_guard lock(artwork_jobs_->mutex);
    std::erase_if(artwork_jobs_->jobs, [](const auto& job) { return job.type == ArtworkBrowserMessage::Type::preview; });
    if (!id) return;
    wallpaper_preview_id_ = id;
    if (state.recentWallpapers()) { showWallpaperPreview(state.assets[focus].preview, 0.0, id); return; } // Its file is here.
    ArtworkBrowserJob job{ArtworkBrowserMessage::Type::preview, artwork_jobs_->generation.load(), state.game,
                          state.kind(), state.page, state.category, state.source, state.assets[focus]};
    job.provider = state.provider;
    job.wallpaper = state.wallpaper;
    job.boot_video = state.boot_video;
    artwork_jobs_->jobs.push_front(std::move(job));
    artwork_jobs_->wake.notify_all();
}

void Launcher::requestArtworkThumbnails() {
    if (!artworkOpen() || artwork_state_.assets.empty()) return;
    const auto view = renderer_.viewport();
    auto& state = artwork_state_;
    if (desktopSheet()) {
        // The desktop dialog's gallery scrolls on its own: the page's thumbnails, the selected first.
        std::lock_guard lock(artwork_jobs_->mutex);
        for (size_t i = 0; i < state.assets.size(); ++i) {
            const size_t index = i == 0 ? std::min(state.selected, state.assets.size() - 1) : (i <= state.selected ? i - 1 : i);
            const auto& asset = state.assets[index];
            if (asset.current || asset.id == artwork_ui::no_scan_id || !state.requested.insert(asset.id).second) continue;
            ArtworkBrowserJob job{ArtworkBrowserMessage::Type::thumbnail, artwork_jobs_->generation.load(), state.game,
                                  state.kind(), state.page, state.category, state.source, asset};
            job.provider = state.provider;
            job.wallpaper = state.wallpaper;
            job.boot_video = state.boot_video;
            artwork_jobs_->jobs.push_back(std::move(job));
        }
        artwork_jobs_->wake.notify_all();
        return;
    }
    const artwork_ui::Layout layout{view.width, view.height, state.kind()};
    state.scroll = layout.ensureVisible(state.selected, state.assets.size(), state.scroll);
    const auto kept = artwork_pages_.find(artwork_page_key_);
    const float screens = (layout.bottom() - layout.top) * 3;
    {
        std::lock_guard lock(artwork_jobs_->mutex);
        const auto request = [&](size_t index) {
            const auto& asset = state.assets[index];
            if (asset.current || asset.id == artwork_ui::no_scan_id || !state.requested.insert(asset.id).second) return; // The art in use came with it.
            if (kept != artwork_pages_.end()) { // Seen before: from memory.
                const auto& seen = *kept->second.thumbnails;
                if (const auto moving = seen.animations.find(asset.id); moving != seen.animations.end()) { renderer_.setArtworkThumbnailAnimation(index, moving->second); return; }
                if (const auto bytes = seen.pictures.find(asset.id); bytes != seen.pictures.end()) { renderer_.setArtworkThumbnail(index, bytes->second, state.kind() == ArtworkKind::logo); return; }
            }
            ArtworkBrowserJob job{ArtworkBrowserMessage::Type::thumbnail, artwork_jobs_->generation.load(), state.game,
                                  state.kind(), state.page, state.category, state.source, asset};
            job.provider = state.provider;
            job.wallpaper = state.wallpaper;
            job.boot_video = state.boot_video;
            if (index == state.selected) artwork_jobs_->jobs.push_front(std::move(job));
            else artwork_jobs_->jobs.push_back(std::move(job));
        };
        request(state.selected);
        for (size_t i = 0; i < state.assets.size(); ++i) {
            const auto r = layout.cell(i, state.scroll);
            if (r.bottom >= layout.top && r.top < layout.bottom()) request(i);
            // A long gallery keeps only what is near: a far picture gives its texture back.
            else if ((r.bottom < layout.top - screens || r.top > layout.bottom() + screens) && kept != artwork_pages_.end() && !state.assets[i].current &&
                     (kept->second.thumbnails->pictures.contains(state.assets[i].id) || kept->second.thumbnails->animations.contains(state.assets[i].id)) &&
                     state.requested.erase(state.assets[i].id)) renderer_.releaseArtworkThumbnail(i);
        }
    }
    artwork_jobs_->wake.notify_all();
    if (layout.nearEnd(state.selected, state.assets.size(), state.scroll)) moreArtwork();
}

void Launcher::onArtworkBrowser(std::unique_ptr<ArtworkBrowserMessage> message) {
    bool local_added = false;
    if (!artworkOpen() || message->generation != artwork_jobs_->generation.load()) return;
    auto& state = artwork_state_;
    if (message->type == ArtworkBrowserMessage::Type::preview) {
        // Still the focused animated wallpaper / boot video: its preview plays.
        const auto focus = artworkMotionIndex();
        if (state.videoWallpapers() && !message->file.empty() && wallpaper_preview_id_ == message->asset_id &&
            focus < state.assets.size() && state.assets[focus].id == message->asset_id) {
            showWallpaperPreview(message->file, state.boot_video ? bootVideoVolume() : 0.0, message->asset_id);
        }
        return;
    }
    if (message->boot_video && (message->type == ArtworkBrowserMessage::Type::apply || message->type == ArtworkBrowserMessage::Type::local)) {
        if (!state.applying) return;
        state.applying = false;
        if (message->file.empty()) {
            state.status = message->error.empty() ? std::wstring(tr(L"Nie można pobrać wideo startowego.")) : message->error;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        settings_.boot_video_file = message->file;
        settings_.boot_logo = false; // The video is what starts now.
        settings_.boot_video_id = message->asset_id;
        settings_.boot_video_title = message->title;
        state.applied_id = message->asset_id;
        state.status = tr(L"Wideo startowe ustawione.");
        artwork_pages_.erase("b|3|0|" + std::to_string(static_cast<int>(ArtworkProvider::local)) + "|0g|"); // Pobrane reloads next time.
        settingsChanged();
        audio_.context();
        if (message->type == ArtworkBrowserMessage::Type::local) {
            const auto done = state.status;
            artwork_pages_.clear();
            state.category = 3; // Pobrane shows the newly imported video checked.
            loadArtworkPage();
            state.status = done;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (message->wallpaper && (message->type == ArtworkBrowserMessage::Type::apply || message->type == ArtworkBrowserMessage::Type::local)) {
        if (!state.applying) return;
        state.applying = false;
        if (message->file.empty()) { state.status = message->error.empty() ? std::wstring(tr(L"Nie można pobrać tapety.")) : message->error; InvalidateRect(hwnd_, nullptr, FALSE); return; }
        const auto chosen = std::find_if(state.assets.begin(), state.assets.end(), [&](const GridAsset& asset) { return asset.id == message->asset_id; });
        useWallpaper(message->video, message->file, message->asset_id, !message->title.empty() || chosen == state.assets.end() ? message->title : chosen->author);
        state.applied_id = message->asset_id;
        state.status = tr(L"Tapeta ustawiona.");
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (message->type == ArtworkBrowserMessage::Type::search) {
        state.loading = false; state.games = std::move(message->search.games); state.status = std::move(message->search.error);
        // Equal titles: the release year known for this game (RAWG, DRM-free folder) comes first.
        int year = 0;
        if (const auto found = rawg_metadata_.find(gameKey(state.game)); found != rawg_metadata_.end() && found->second.details.release_date.size() >= 4)
            year = _wtoi(found->second.details.release_date.substr(0, 4).c_str());
        if (!year && state.game.source == GameSource::drmfree)
            for (const auto& entry : drm_catalog_.games) if (entry.id == state.game.source_id) year = entry.year;
        if (year) {
            const auto title = state.query;
            std::stable_sort(state.games.begin(), state.games.end(), [&](const GridGame& a, const GridGame& b) {
                const int left = gridTitleScore(title, a.name), right = gridTitleScore(title, b.name);
                if (left != right) return left > right;
                const auto distance = [&](const GridGame& game) { return game.year ? std::abs(game.year - year) : 10000; };
                return distance(a) < distance(b);
            });
        }
        state.search_focus = state.games.empty(); state.gallery = !state.games.empty(); state.selected = 0;
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (message->type == ArtworkBrowserMessage::Type::list && message->append) { addArtworkPage(*message); return; }
    if (message->type == ArtworkBrowserMessage::Type::list) {
        state.loading = false;
        state.assets = std::move(message->page.assets);
        state.requested.clear();
        state.provider = message->page.provider;
        if (message->page.provider == ArtworkProvider::steamgriddb) state.source = message->page.source;
        state.more = message->page.more;
        state.applied_id = state.boot_video ? settings_.boot_video_id : state.wallpaper ? settings_.wallpaper_id : message->applied_id;
        if (!state.tile_key.empty() && !state.custom[0]) state.applied_id = 0;
        state.status = message->page.error;
        // The art in use stays first: the page's own picture moved there, else the one the screens show.
        GridAsset current;
        std::vector<uint8_t> current_bytes;
        const bool in_use = artworkInUse(current, current_bytes);
        if (in_use) {
            const auto found = std::find_if(state.assets.begin(), state.assets.end(),
                                            [&](const GridAsset& asset) { return asset.id && asset.id == state.applied_id; });
            if (found != state.assets.end()) std::rotate(state.assets.begin(), found, found + 1);
            else state.assets.insert(state.assets.begin(), std::move(current));
        }
        if (state.status.empty() && state.assets.empty()) state.status = tr(L"Brak grafik.");
        // Kept for the rest of this visit; a failed answer (no connection, a rate limit) is asked again.
        // Under the key it was asked by and, the answer naming the SteamGridDB game, the key it has now.
        const ImageBytes current_image = in_use && !current_bytes.empty() ? shareImage(std::move(current_bytes)) : ImageBytes{};
        if (message->page.error.empty() && !artwork_page_key_.empty()) {
            ArtworkPageCache page{state.assets, state.provider, state.source, state.more, state.status};
            if (current_image) page.thumbnails->pictures[state.assets.front().id] = current_image;
            const auto asked = artwork_page_key_;
            artwork_page_key_ = artworkPageKey();
            if (asked != artwork_page_key_) artwork_pages_[asked] = page; // The same thumbnails (shared).
            artwork_pages_[artwork_page_key_] = std::move(page);
        }
        state.selectScan();
        renderer_.resetArtworkThumbnails(state.assets.size());
        if (in_use) {
            state.requested.insert(state.assets.front().id);
            renderer_.setArtworkThumbnail(0, current_image, state.kind() == ArtworkKind::logo);
        }
        requestArtworkThumbnails();
        // SteamGridDB has no game under this exact title: the games its search finds are listed at
        // once (as "Szukaj" would), instead of an empty gallery. Once per visit.
        const bool unmatched = !message->page.source.id && (message->page.error.empty() || message->page.error == tr(L"Nie znaleziono tej gry w SteamGridDB."));
        const bool nothing = std::all_of(state.assets.begin(), state.assets.end(), [](const GridAsset& asset) { return asset.current; }); // The art in use aside.
        if (unmatched && nothing && !state.auto_searched && !state.picker() && state.page == 0 &&
            state.provider == ArtworkProvider::steamgriddb && state.kind() != ArtworkKind::disc && state.kind() != ArtworkKind::scan && !state.query.empty()) {
            state.auto_searched = true;
            searchArtwork();
        }
    } else if (message->type == ArtworkBrowserMessage::Type::thumbnail) {
        // One buffer for the page's memory and the renderer (and every tile showing that asset).
        const ImageBytes bytes = message->bytes.empty() ? ImageBytes{} : shareImage(std::move(message->bytes));
        if (const auto page = artwork_pages_.find(artwork_page_key_); page != artwork_pages_.end()) {
            if (bytes) page->second.thumbnails->pictures[message->asset_id] = bytes;
            if (message->animation) page->second.thumbnails->animations[message->asset_id] = message->animation;
        }
        if (!bytes && !message->animation) state.missing.insert(message->asset_id);
        for (size_t i = 0; i < state.assets.size(); ++i)
            if (state.assets[i].id == message->asset_id) {
                if (message->animation) renderer_.setArtworkThumbnailAnimation(i, message->animation);
                else renderer_.setArtworkThumbnail(i, bytes, state.kind() == ArtworkKind::logo);
            }
    } else {
        const bool local = message->type == ArtworkBrowserMessage::Type::local;
        if (!state.applying || (!local && (state.assets.empty() || state.assets[state.selected].id != message->asset_id))) return;
        state.applying = false;
        state.status = message->error;
        const auto kind = local ? message->kind : state.kind();
        if (kind == ArtworkKind::scan) {
            const bool off = !local && message->asset_id == artwork_ui::no_scan_id;
            if (state.status.empty() && message->bytes.empty() && !off) state.status = tr(L"Nie można zastosować grafiki.");
            if (state.status.empty()) {
                state.applied_id = message->asset_id;
                refreshArtworkSet();
                state.status = local ? tr(L"Zastosowano grafikę z dysku.") : off ? tr(L"Ta gra nie używa skanu.") : tr(L"Zastosowano skan pudełka.");
                const auto key = gameKey(state.game);
                if (case_extras_key_ == key) case_extras_key_.clear();
                fetchGameBoxScan(state.game, false);
                audio_.context();
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (state.status.empty() && (message->bytes.empty() ||
            !selectArtworkVariant(state.game, kind, message->asset_id, coverCacheDirectory())))
            state.status = tr(L"Nie można zastosować grafiki.");
        if (state.status.empty()) {
            state.applied_id = message->asset_id;
            if (!state.tile_key.empty()) setTileArtwork(state.tile_key, kind == ArtworkKind::logo, message->bytes);
            refreshArtworkSet();
            if (local) { state.status = tr(L"Zastosowano grafikę z dysku."); local_added = true; }
            const auto key = gameKey(state.game);
            forgetAnimatedArt(key); // A pick that moves (or no longer does).
            invalidateArtwork(state.game, coverKind(kind));
            auto& cached = art_.at(key);
            switch (kind) {
            case ArtworkKind::cover: cached.cover = shareImage(std::move(message->bytes)); cached.focus = message->focus; break;
            case ArtworkKind::logo: cached.logo = shareImage(std::move(message->bytes)); break;
            case ArtworkKind::poster: cached.poster = shareImage(std::move(message->bytes)); desktop_poster_missing_.erase(key); break;
            case ArtworkKind::landscape: cached.landscape = shareImage(std::move(message->bytes)); break;
            case ArtworkKind::disc: cached.disc = shareImage(std::move(message->bytes)); break;
            default: cached.hero = shareImage(std::move(message->bytes)); cached.hero_tone = HeroTone::full; cached.hero_focus = {}; break; // A new picture: centred.
            }
            art_.resize(key);
            trimArt();
            audio_.context();
        }
    }
    if (local_added) { // The added picture in the "Lokalne" gallery of its type, checked as the one in use.
        const auto done = state.status;
        artwork_pages_.clear();
        state.provider = ArtworkProvider::local;
        loadArtworkPage();
        state.status = done;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openLocalArtwork() {
    auto& state = artwork_state_;
    if (!artworkOpen() || state.applying) return;
    if (state.boot_video) { pickLocalBootVideo(); return; }
    if (state.wallpaper) { pickLocalWallpaper(); return; } // One kind of file: the picker at once.
    state.local_open = true; state.local_focus = true; state.gallery = state.search_focus = false;
    if (!state.tile_key.empty()) {
        state.local_kind = artwork_ui::category(state.kind());
        pickLocalArtwork();
        state.local_open = false;
        return;
    }
    state.local_kind = state.local_row = state.category; // The type in view is the likely one.
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Z dysku…" in the wallpaper picker: a picture or a video file becomes the wallpaper.
void Launcher::pickLocalWallpaper() {
    auto& state = artwork_state_;
    state.local_focus = true; state.gallery = state.search_focus = false;
    const auto apply = [this](const std::filesystem::path& picked) {
        auto& browser = artwork_state_;
        if (!artworkOpen() || !browser.wallpaper || browser.applying || picked.empty()) return;
        browser.applying = true;
        browser.status = tr(L"Wczytywanie tapety…");
        ArtworkBrowserJob job;
        job.type = ArtworkBrowserMessage::Type::local; job.wallpaper = true; job.query = picked.wstring();
        {
            std::lock_guard lock(artwork_jobs_->mutex);
            job.generation = artwork_jobs_->generation.load();
            artwork_jobs_->jobs.push_front(std::move(job));
        }
        artwork_jobs_->wake.notify_one();
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    if (pick_image_) { // Tests: an injected picker answers at once.
        const auto picked = pick_image_(hwnd_);
        mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
        apply(picked);
        return;
    }
    file_browser::Request request;
    request.title = tr(L"Wybierz tapetę");
    request.extensions = {L".png", L".jpg", L".jpeg", L".mp4", L".m4v", L".webm", L".mkv", L".mov", L".wmv"};
    request.images = true;
    openFileBrowser(std::move(request), apply);
}

void Launcher::cycleArtworkProvider() {
    auto& state = artwork_state_;
    const auto offered = state.shown();
    if (!artworkOpen() || !state.providerChoice() || state.applying || offered.empty()) return;
    const auto at = std::find(offered.begin(), offered.end(), state.activeProvider()) - offered.begin();
    state.provider = offered[static_cast<size_t>(at + 1) % offered.size()];
    state.page = 0;
    state.source = state.override_source;
    loadArtworkPage();
    audio_.context();
}

void Launcher::chooseArtworkProvider(int index) {
    auto& state = artwork_state_;
    state.provider_open = false;
    const auto offered = state.shown();
    if (!artworkOpen() || !state.providerChoice() || state.applying || index < 0 || index >= static_cast<int>(offered.size())) return;
    const auto chosen = offered[static_cast<size_t>(index)];
    audio_.context();
    if (chosen != state.activeProvider()) {
        state.provider = chosen;
        state.page = 0;
        state.source = state.override_source;
        stopWallpaperPreview();
        loadArtworkPage();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openArtworkProviders() {
    auto& state = artwork_state_;
    if (!artworkOpen() || !state.providerChoice() || state.applying) return;
    state.local_focus = state.crop_focus = state.back_focus = state.gallery = state.search_focus = false;
    state.provider_focus = state.provider_open = true;
    const auto offered = state.shown();
    state.provider_row = std::max(0, static_cast<int>(std::find(offered.begin(), offered.end(), state.activeProvider()) - offered.begin()));
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Kadruj" (covers and backgrounds): the crop editor of the same game; Back there returns to "Zmień grafikę".
void Launcher::openArtworkCrop() {
    auto& state = artwork_state_;
    if (!artworkOpen() || state.applying || !state.croppable()) return; // Covers and backgrounds only.
    state.local_focus = state.provider_focus = state.back_focus = false;
    state.crop_focus = true; state.gallery = state.search_focus = false;
    audio_.context();
    openCropEditor(state.game, state.kind() == ArtworkKind::hero); // On Tło: the part of the background a screen shows.
}

void Launcher::closeLocalArtwork() {
    artwork_state_.local_open = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::pickLocalArtwork() {
    auto& state = artwork_state_;
    if (!artworkOpen() || !state.local_open || state.applying) return;
    if (!pick_image_) {
        file_browser::Request request;
        request.title = tr(L"Wybierz grafikę");
        request.extensions = {L".png", L".jpg", L".jpeg"};
        request.images = true;
        const int index = std::clamp(state.local_kind, 0, static_cast<int>(artwork_ui::kinds.size()) - 1);
        const bool webp = local_artwork::acceptsWebp(artwork_ui::kinds[index]);
        if (webp) request.extensions.push_back(L".webp");
        request.native = [this, webp] { return pickArtworkImage(hwnd_, webp); };
        openFileBrowser(std::move(request), [this](const std::filesystem::path& picked) { applyLocalArtwork(picked); });
        return;
    }
    // Tests: an injected picker answers at once.
    const auto picked = pick_image_(hwnd_);
    mouse_transition_until_ = GetTickCount64() + GetDoubleClickTime();
    if (picked.empty()) { InvalidateRect(hwnd_, nullptr, FALSE); return; }
    applyLocalArtwork(picked);
}

void Launcher::applyLocalArtwork(const std::filesystem::path& picked) {
    auto& state = artwork_state_;
    if (!artworkOpen() || (!state.local_open && state.tile_key.empty()) || state.applying) return;
    const int kind = std::clamp(state.local_kind, 0, static_cast<int>(artwork_ui::kinds.size()) - 1);
    state.local_open = false;
    // The chosen type's gallery behind it; the file is read and applied on a worker.
    const int rail = state.tile_key.empty() ? kind : 0;
    if (state.category != rail || state.results_mode) { state.category = rail; state.page = 0; state.source = state.override_source; loadArtworkPage(); }
    // The file becomes one of the game's "Lokalne" pictures: that source is offered from now on.
    if (!state.hasLocal()) state.choices.push_back(ArtworkProvider::local);
    state.applying = true;
    state.status = tr(L"Wczytywanie grafiki…");
    ArtworkBrowserJob job;
    job.type = ArtworkBrowserMessage::Type::local; job.game = state.game; job.kind = artwork_ui::kinds[kind]; job.query = picked.wstring();
    {
        std::lock_guard lock(artwork_jobs_->mutex);
        job.generation = artwork_jobs_->generation.load();
        artwork_jobs_->jobs.push_front(std::move(job));
    }
    artwork_jobs_->wake.notify_one();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::artworkMove(int horizontal, int vertical) {
    art_pointer_card_.reset();
    artwork_hover_cell_ = -1;
    if (!artworkOpen() || artwork_state_.applying) return;
    auto& state = artwork_state_;
    const auto view = renderer_.viewport();
    const auto layout = state.layout(view.width, view.height);
    if (state.local_open) {
        // Panel: the board of types (3 x 2), then "Wskaż plik…" under it.
        constexpr int columns = artwork_ui::Layout::board_columns, pick = artwork_ui::State::local_pick_row;
        int next = state.local_row;
        if (horizontal && next != pick) next = std::clamp(next + (horizontal > 0 ? 1 : -1), 0, pick - 1);
        if (vertical) {
            const int rows = (pick + columns - 1) / columns; // The tile rows; the button is one more.
            const int column = next == pick ? std::clamp(state.local_kind, 0, pick - 1) % columns : next % columns;
            const int row = std::clamp((next == pick ? rows : next / columns) + vertical, 0, rows);
            next = row >= rows ? pick : std::min(pick - 1, row * columns + column);
        }
        if (next == state.local_row) { if (horizontal || vertical) navigationBoundary(); }
        else audio_.navigate();
        state.local_row = next;
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    // "Źródło"'s open list: Up/Down between the providers (A picks, Back closes).
    if (state.provider_open) {
        if (vertical) {
            const int next = std::clamp(state.provider_row + vertical, 0, std::max(0, static_cast<int>(state.shown().size()) - 1));
            if (next == state.provider_row) navigationBoundary(); else audio_.navigate();
            state.provider_row = next;
        }
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    // "Kadruj" (right of "Szukaj"): Left back to the field, Right to "Źródło", Down into the gallery.
    if (state.crop_focus) {
        if (!state.croppable()) state.crop_focus = false;
        else if (horizontal < 0) { state.crop_focus = false; state.search_focus = state.query_selected = true; audio_.navigate(); }
        else if (horizontal > 0 && state.providerChoice()) { state.crop_focus = false; state.provider_focus = true; audio_.navigate(); }
        else if (vertical > 0) {
            state.crop_focus = false;
            if ((state.results_mode && !state.games.empty()) || (!state.results_mode && !state.assets.empty())) state.gallery = true;
            audio_.navigate();
        } else navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    // "Źródło" (right end of the search row): Left back to "Kadruj" or the field, Down into the gallery.
    if (state.provider_focus) {
        if (!state.providerChoice()) state.provider_focus = false;
        else if (horizontal < 0) {
            state.provider_focus = false;
            if (state.croppable()) state.crop_focus = true; else state.search_focus = state.query_selected = true;
            audio_.navigate();
        }
        else if (vertical > 0) {
            state.provider_focus = false;
            if ((state.results_mode && !state.games.empty()) || (!state.results_mode && !state.assets.empty())) state.gallery = true;
            audio_.navigate();
        } else navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    // Right from any rail entry reaches the search field (or in boot_video mode enters the tile grid directly).
    if (horizontal > 0 && !state.gallery && !state.search_focus) {
        if (state.boot_video && !state.railButton() && !state.assets.empty()) {
            state.gallery = true;
            syncArtworkPreview();
        } else {
            state.search_focus = state.query_selected = true;
        }
        audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    // Back sits at the top left, above the types; "Z dysku…" under the last type.
    if (state.back_focus && !state.gallery && !state.search_focus) {
        if (vertical > 0) { state.back_focus = false; audio_.navigate(); } // The selected type.
        else { navigationBoundary(); return; }
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (state.local_focus && !state.gallery && !state.search_focus) {
        if (vertical < 0) { state.local_focus = false; audio_.navigate(); } // Back to the last type.
        else { navigationBoundary(); return; }
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (state.search_focus) {
        if (horizontal < 0) { leaveArtworkSearch(); audio_.navigate(); }
        else if (horizontal > 0 && state.croppable()) { state.search_focus = state.query_selected = false; state.crop_focus = true; audio_.navigate(); }
        else if (horizontal > 0 && state.providerChoice()) { state.search_focus = state.query_selected = false; state.provider_focus = true; audio_.navigate(); }
        else if (horizontal > 0) navigationBoundary();
        else if (vertical > 0) {
            if ((state.results_mode && !state.games.empty()) || (!state.results_mode && !state.assets.empty())) {
                state.search_focus = state.query_selected = false; state.gallery = true;
                syncArtworkPreview();
            }
            else leaveArtworkSearch();
            audio_.navigate();
        } else if (vertical < 0) navigationBoundary();
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (state.results_mode && state.gallery) {
        if (horizontal < 0) state.gallery = false;
        else if (vertical < 0 && state.selected == 0) { state.search_focus = true; state.gallery = false; }
        else if (!state.games.empty()) {
            const auto before = state.selected;
            state.selected = static_cast<size_t>(std::clamp(static_cast<int>(state.selected) + vertical, 0, static_cast<int>(state.games.size()) - 1));
            if (vertical && before == state.selected) navigationBoundary();
            const auto row = layout.gameRow(state.selected, state.scroll);
            if (row.bottom > layout.bottom()) state.scroll += row.bottom - layout.bottom();
            if (row.top < layout.top) state.scroll = std::max(0.0f, state.scroll - layout.top + row.top);
        }
        InvalidateRect(hwnd_, nullptr, FALSE); return;
    }
    if (!state.gallery) {
        if (vertical) {
            const int next = std::clamp(state.category + vertical, 0, state.railCount() - 1);
            if (vertical < 0 && state.category == 0) state.back_focus = true; // Up from the first type: Back, above it.
            else if (next != state.category) showArtworkCategory(next);
            else if (vertical > 0) state.local_focus = true; // Below the last type: "Z dysku…".
            else navigationBoundary();
        }
    } else if (horizontal < 0 && state.selected % layout.columns() == 0) { state.gallery = false; syncArtworkPreview(); }
    else if (vertical < 0 && static_cast<int>(state.selected) < layout.columns()) {
        state.gallery = false; state.search_focus = true; state.query_selected = true; // Top row → the search field.
        syncArtworkPreview();
    } else if (!state.assets.empty()) {
        const int next = std::clamp(static_cast<int>(state.selected) + horizontal + vertical * layout.columns(),
                                    0, static_cast<int>(state.assets.size()) - 1);
        if (next == static_cast<int>(state.selected)) navigationBoundary();
        state.selected = static_cast<size_t>(next);
        requestArtworkThumbnails();
        syncArtworkPreview();
    }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::artworkAccept() {
    if (editingArtworkSearch()) { if (!artwork_state_.loading) searchArtwork(); return; }
    if (!artworkOpen() || artwork_state_.applying) return;
    auto& state = artwork_state_;
    if (state.local_open) {
        // A type is a choice, like a radio button; then focus moves to "Wskaż plik…".
        if (state.local_row == artwork_ui::State::local_pick_row) pickLocalArtwork();
        else { state.local_kind = state.local_row; state.local_row = artwork_ui::State::local_pick_row; audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    if (state.local_focus && !state.gallery && !state.search_focus) { openLocalArtwork(); return; }
    if (state.provider_open) { chooseArtworkProvider(state.provider_row); return; }
    if (state.provider_focus && !state.gallery && !state.search_focus) { openArtworkProviders(); return; }
    if (state.crop_focus && state.croppable() && !state.gallery && !state.search_focus) { openArtworkCrop(); return; }
    if (state.back_focus && !state.gallery && !state.search_focus) { closeArtworkBrowser(); return; }
    if (artwork_state_.loading) return;
    if (state.results_mode) {
        if (!state.games.empty()) {
            if (!state.gallery) { state.gallery = true; return; }
            state.source = state.override_source = state.games[state.selected].source; state.page = 0;
            state.provider = ArtworkProvider::steamgriddb; // A SteamGridDB search result shows its gallery.
            loadArtworkPage(); state.gallery = true;
        }
        return;
    }
    if (!state.gallery) {
        state.gallery = !state.assets.empty();
        syncArtworkPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state.assets.empty() || state.assets[state.selected].id == state.applied_id || state.assets[state.selected].current) return;
    if (state.recentWallpapers()) {
        const auto asset = state.assets[state.selected];
        useWallpaper(!asset.preview.empty(), asset.url, asset.id, asset.author);
        state.applied_id = asset.id;
        state.status = tr(L"Tapeta ustawiona.");
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state.wallpaper && state.provider == ArtworkProvider::workshop) {
        subscribeWallpaper(state.assets[state.selected]);
        return;
    }
    state.applying = true;
    state.status = state.boot_video ? tr(L"Pobieranie wideo startowego…") : state.wallpaper ? tr(L"Pobieranie tapety…") : tr(L"Pobieranie grafiki…");
    {
        std::lock_guard lock(artwork_jobs_->mutex);
        ArtworkBrowserJob job{ArtworkBrowserMessage::Type::apply, artwork_jobs_->generation.load(),
            state.game, state.kind(), state.page, state.category, state.source, state.assets[state.selected]};
        job.provider = state.provider;
        job.wallpaper = state.wallpaper;
        job.boot_video = state.boot_video;
        if (state.kind() == ArtworkKind::scan && !state.picker()) job.query = state.query; // As loadArtworkPage looked it up.
        artwork_jobs_->jobs.push_front(std::move(job));
    }
    artwork_jobs_->wake.notify_one();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// A page key (LB/RB, Page Up/Down): the gallery by a screen, from the rail into it.
void Launcher::artworkPage(int amount) {
    auto& state = artwork_state_;
    if (!artworkOpen() || state.applying || state.search_focus || state.local_open || state.provider_open || !amount) return;
    const auto view = renderer_.viewport();
    const auto layout = state.layout(view.width, view.height);
    const int count = static_cast<int>(state.results_mode ? state.games.size() : state.assets.size());
    if (!count) return;
    const int per = state.results_mode ? 1 : layout.columns(), rows = state.results_mode ? 8 : layout.pageRows();
    const int last_row = (count - 1) / per, row = static_cast<int>(state.selected) / per, column = static_cast<int>(state.selected) % per;
    const int next = std::min(count - 1, std::clamp(row + (amount > 0 ? rows : -rows), 0, last_row) * per + column);
    if (state.gallery && next == static_cast<int>(state.selected)) { navigationBoundary(); if (!state.results_mode) requestArtworkThumbnails(); return; }
    state.local_focus = state.provider_focus = state.crop_focus = state.back_focus = false;
    state.gallery = true;
    state.selected = static_cast<size_t>(next);
    if (state.results_mode) state.scroll = std::max(0.0f, layout.gameRow(state.selected, 0).bottom - layout.bottom());
    else { requestArtworkThumbnails(); syncArtworkPreview(); }
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::artworkWheel(float mouse_x, int amount) {
    const auto view = renderer_.viewport();
    if (!artworkOpen() || artwork_state_.applying) return;
    artwork_state_.gallery = mouse_x / view.scale > settings_ui::Layout{view.width, view.height}.railRight() &&
        (artwork_state_.results_mode ? !artwork_state_.games.empty() : !artwork_state_.assets.empty());
    if (artwork_state_.gallery) artwork_state_.search_focus = false;
    artworkMove(0, amount);
}

void Launcher::artworkClick(float x, float y, bool double_click) {
    const auto view = renderer_.viewport();
    auto& state = artwork_state_;
    const auto layout = state.layout(view.width, view.height);
    if (state.local_open) {
        const int row = layout.hitLocal(x, y);
        if (row == artwork_ui::State::local_pick_row) { state.local_row = row; pickLocalArtwork(); return; }
        if (row >= 0) { state.local_kind = state.local_row = row; audio_.context(); }
        else if (!layout.localPanel().contains(x, y)) closeLocalArtwork();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state.provider_open) { // The open list takes the click; outside it closes.
        const int row = layout.hitProvider(x, y);
        if (row >= 0) chooseArtworkProvider(row);
        else { state.provider_open = false; InvalidateRect(hwnd_, nullptr, FALSE); }
        return;
    }
    if (layout.backButton().contains(x, y)) { closeArtworkBrowser(); return; }
    if (state.applying) return;
    if (layout.localButton().contains(x, y)) { openLocalArtwork(); return; }
    if (state.providerChoice() && layout.providerButton().contains(x, y)) { openArtworkProviders(); return; }
    if (state.croppable() && layout.cropButton().contains(x, y)) { openArtworkCrop(); return; }
    state.local_focus = state.provider_focus = state.crop_focus = state.back_focus = false;
    if (!state.query.empty() && layout.clearButton().contains(x, y)) { clearArtworkQuery(); return; }
    if (layout.searchBox().contains(x, y)) { state.search_focus = true; state.gallery = false; state.query_selected = true; syncArtworkPreview(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (layout.searchButton().contains(x, y)) { searchArtwork(); return; }
    for (int i = 0; i < state.railCount(); ++i) if (layout.base().rail(i).contains(x, y)) {
        state.gallery = false;
        syncArtworkPreview();
        if (i != state.category || state.results_mode) showArtworkCategory(i);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (state.results_mode) {
        for (size_t i = 0; i < state.games.size(); ++i) if (y >= layout.top && y < layout.bottom() && layout.gameRow(i, state.scroll).contains(x, y)) {
            state.selected = i; state.search_focus = false; state.gallery = true; artworkAccept(); return;
        }
        return;
    }
    const int index = layout.hit(x, y, state.assets.size(), state.scroll);
    if (index >= 0) {
        state.selected = static_cast<size_t>(index);
        state.gallery = true;
        if (double_click) artworkAccept();
        requestArtworkThumbnails();
        syncArtworkPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
