#include "launcher.hpp"
#include "launcher_internal.hpp"
#include "../artwork/cover_cache.hpp"
#include "../platform/text_encoding.hpp"

// A separate cache identity keeps tile artwork independent of the game's own selected variants.
Game Launcher::tileArtworkGame(const std::string& key) const {
    Game game;
    game.kind = GameKind::store;
    game.source = GameSource::custom;
    game.source_id = "tile:" + tileScope(key);
    game.name = tileTitle(key);
    return game;
}

void Launcher::setTileArtwork(const std::string& key, bool logo, std::vector<uint8_t> bytes) {
    const auto scope = tileScope(key);
    auto& active = logo ? settings_.tile_logos : settings_.tile_backgrounds;
    if (bytes.empty()) active.erase(scope); else active.insert(scope);
    if (logo) {
        ++tile_logo_generations_[key];
        if (bytes.empty()) loaded_tile_logos_.erase(scope); else loaded_tile_logos_.insert(scope);
        renderer_.setPlatformBadge(text_encoding::wide(key), std::move(bytes));
    } else {
        ++tile_art_generation_;
        tile_backdrop_.clear();
        renderer_.setTileBackdrop({});
    }
    settings_dirty_ = true;
    settings_edited_ = std::chrono::steady_clock::now();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// File reads stay off the frame path. Only the focused backdrop has a renderer slot.
void Launcher::loadTileArtwork(const std::string& key, bool logo) {
    const auto scope = tileScope(key);
    if (!logo) {
        if (tile_backdrop_ == scope) return;
        tile_backdrop_ = scope;
        renderer_.setTileBackdrop({});
        if (scope.empty()) return;
    }
    const auto generation = logo ? ++tile_logo_generations_[key] : ++tile_art_generation_;
    work_.start([post = uiPost(), game = tileArtworkGame(key), cache = coverCacheDirectory(), key, scope, generation, logo] {
        auto bytes = cachedArtwork(game, logo ? ArtworkKind::logo : ArtworkKind::hero, cache, false);
        post([key, scope, generation, logo, bytes = std::move(bytes)](Launcher& app) mutable {
            if (logo) {
                if (app.tile_logo_generations_[key] != generation || app.tileScope(key) != scope) return;
                app.renderer_.setPlatformBadge(text_encoding::wide(key), std::move(bytes));
            } else {
                if (app.tile_art_generation_ != generation || app.tile_backdrop_ != scope) return;
                app.renderer_.setTileBackdrop(shareImage(std::move(bytes)));
            }
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
    });
}

void Launcher::bindTileArtwork(ViewContext& context) {
    for (const auto& card : cards_) if (card.game.kind == GameKind::category)
        if (const auto icon = pluginCollectionGlyph(card.game.source_id)) context.collection_icons.emplace(card.game.source_id, icon);
    if (!settings_.tile_logos.empty()) {
        for (const auto& c : settings_collections_) {
            const auto scope = collectionKey(account_, c);
            if (!settings_.tile_logos.contains(scope)) continue;
            const auto key = "collection:" + c.id;
            if (loaded_tile_logos_.insert(scope).second) loadTileArtwork(key, true);
        }
        for (size_t i = 0; i < categories_.size(); ++i) {
            const auto& id = categories_[i].id;
            const auto scope = id.starts_with("local:") ? id : std::to_string(account_) + ":" + id;
            if (!settings_.tile_logos.contains(scope)) continue;
            const auto badge = text_encoding::wide("collection:" + id);
            context.collection_logos.emplace(i, badge);
            if (i == category_) context.collection_logo = badge;
        }
    }
    // The grid binds its own artwork while it has the collection tiles at hand.
    if (context.band_hover >= 0 || context.band_focus >= 0) return;
    if (settings_.tile_backgrounds.empty() && tile_backdrop_.empty()) return;
    auto key = desktopActive() ? desktop_section_ : focusedTileKey();
    if (desktopActive() && key == "favorites") key = "collection:" + desktopFavorites().id;
    if (key.empty() && screen_ == ScreenMode::shelves && category_ < categories_.size()) {
        const auto& id = categories_[category_].id;
        if (id.starts_with("glassy-pc-")) key = "source:" + id.substr(10);
        else if (id.starts_with("glassy-emu-")) key = "console:" + text_encoding::utf8(categories_[category_].title);
        else if (homeRowCollection(id)) key = "collection:" + id;
    }
    loadTileArtwork(settings_.tile_backgrounds.contains(tileScope(key)) ? key : std::string{}, false);
}

void Launcher::useMemberLogo(const std::string& key, const Game& game) {
    auto target = tileArtworkGame(key);
    target.name = game.name;
    const auto* art = art_.find(gameKey(game));
    const auto cached = art ? art->logo : ImageBytes{};
    const auto generation = ++tile_logo_generations_[key];
    work_.start([post = uiPost(), target, game, key, generation, cached, cache = coverCacheDirectory()] {
        auto bytes = cached ? *cached : cachedArtwork(game, ArtworkKind::logo, cache);
        post([key, generation, target, cache, bytes = std::move(bytes)](Launcher& app) mutable {
            if (generation != app.tile_logo_generations_[key] || !app.settings_state_.at(settings_ui::Page::tile_members) ||
                !app.settingsOpen() || app.settings_state_.top()->key != key || app.tileArtworkGame(key).source_id != target.source_id) return;
            if (bytes.empty()) {
                app.openArtworkBrowser(target, ArtworkKind::logo, key);
                return;
            }
            uint32_t hash = 2166136261u;
            for (auto byte : bytes) hash = (hash ^ byte) * 16777619u;
            const uint32_t id = hash | 0x80000000u;
            if (!cacheArtworkVariant(target, ArtworkKind::logo, id, bytes, cache) || !selectArtworkVariant(target, ArtworkKind::logo, id, cache)) {
                app.showNotification(NotificationKind::error, tr(L"Nie można zastosować grafiki."), target.name);
                return;
            }
            app.setTileArtwork(key, true, std::move(bytes));
            app.back();
            app.showNotification(NotificationKind::launch, tr(L"Zmieniono logo kolekcji"), target.name);
        });
    });
}
