// Workshop shares the wallpaper gallery's search, paging, thumbnail cache and input.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/ascii_text.hpp"

namespace {
constexpr uint32_t wallpaper_engine = 431960;
using text_encoding::wideLenient;
std::string cursorKey(const std::wstring& query, int page) {
    return std::to_string(page) + "|" + text_encoding::utf8(query);
}

bool videoItem(const json::Value& item) {
    if (aurelia::integer(item.get("app_id")).value_or(0) != wallpaper_engine ||
        ascii_text::equalIgnoreCase(aurelia::text(item, "kind"), "collection")) return false;
    const auto* tags = item.get("tags");
    if (!tags) return false;
    bool video = false, everyone = false;
    for (const auto& tag : tags->elements) {
        if (ascii_text::equalIgnoreCase(tag.text, "Mature")) return false;
        video |= ascii_text::equalIgnoreCase(tag.text, "Video");
        everyone |= ascii_text::equalIgnoreCase(tag.text, "Everyone");
    }
    return video && everyone;
}
}

void Launcher::loadWorkshopWallpapers(int page_number) {
    // A further page belongs to the gallery in view: its thumbnails go on.
    const auto generation = page_number ? artwork_jobs_->generation.load() : artwork_jobs_->generation.fetch_add(1) + 1;
    if (!page_number) {
        std::lock_guard lock(artwork_jobs_->mutex);
        artwork_jobs_->jobs.clear();
    }
    const auto& state = artwork_state_;
    aurelia::Request request{aurelia::Command::workshop_browse};
    request.app = wallpaper_engine;
    request.text = state.query;
    request.workshop_cursor = page_number ? workshop_cursors_[cursorKey(state.query, page_number)] : L"*";
    if (request.workshop_cursor.empty()) request.workshop_cursor = L"*";
    aureliaRequest(request, [generation, page_number, cursor = request.workshop_cursor](Launcher& app, aurelia::Reply reply) {
        if (!app.artworkOpen() || generation != app.artwork_jobs_->generation.load()) return;
        const auto& current = app.artwork_state_;
        auto result = std::make_unique<ArtworkBrowserMessage>();
        result->generation = generation;
        result->wallpaper = true;
        result->append = page_number > 0;
        result->page_number = page_number;
        result->kind = current.kind();
        auto& page = result->page;
        page.provider = ArtworkProvider::workshop;
        if (!reply.ok) page.error = reply.error.empty() ? tr(L"Lista jest niedostępna") : reply.error;
        else if (const auto* items = reply.data.get("items")) {
            for (const auto& item : items->elements) {
                const auto id = aurelia::integer(item.get("id")).value_or(0);
                if (!id || !videoItem(item)) continue;
                GridAsset asset;
                asset.workshop_id = id;
                asset.id = 0x70000000u | (static_cast<uint32_t>(id ^ (id >> 32)) & 0x0fffffffu);
                asset.title = wideLenient(aurelia::text(item, "title"));
                asset.author = asset.title;
                const auto url = wideLenient(aurelia::text(item, "preview_url"));
                if (url.starts_with(L"https://images.steamusercontent.com/") ||
                    url.starts_with(L"https://steamuserimages-a.akamaihd.net/") ||
                    url.starts_with(L"https://shared.fastly.steamstatic.com/")) asset.thumbnail = url;
                page.assets.push_back(std::move(asset));
            }
            const auto next = wideLenient(aurelia::text(reply.data, "next_cursor"));
            page.more = !items->elements.empty() && !next.empty() && next != cursor && next != L"*";
            if (page.more) app.workshop_cursors_[cursorKey(current.query, page_number + 1)] = next;
            if (page.assets.empty()) page.error = tr(L"Brak tapet dla tego hasła.");
        }
        app.onArtworkBrowser(std::move(result));
    });
}

void Launcher::subscribeWallpaper(const GridAsset& asset) {
    if (!asset.workshop_id || artwork_state_.applying || !aurelia_authenticated_) return;
    const auto generation = artwork_jobs_->generation.load();
    const auto account = aurelia_account_;
    openInfoSheet(asset.title, L"Steam Workshop · Wallpaper Engine",
        tr(L"Subskrybować na koncie Steam, pobrać i ustawić tę tapetę?"), tr(L"Subskrybuj"),
        [this, asset, generation, account] {
            if (!artworkOpen() || generation != artwork_jobs_->generation.load() || !aurelia_authenticated_ ||
                account != aurelia_account_ || !profileAllows(profiles::Action::install) || !profileAllows(profiles::Action::stores)) return;
            artwork_state_.applying = true;
            artwork_state_.status = tr(L"Pobieranie tapety…");
            aurelia::Request request{aurelia::Command::workshop_subscribe};
            request.app = wallpaper_engine;
            request.id = asset.workshop_id;
            aureliaRequest(request, [generation, asset](Launcher& app, aurelia::Reply reply) {
                if (!app.artworkOpen() || generation != app.artwork_jobs_->generation.load()) return;
                if (!reply.ok) {
                    app.artwork_state_.applying = false;
                    app.artwork_state_.status = reply.error.empty() ? tr(L"Nie można pobrać tapety.") : reply.error;
                    InvalidateRect(app.hwnd_, nullptr, FALSE);
                    return;
                }
                app.aureliaRequest({aurelia::Command::libraries}, [generation, asset](Launcher& owner, aurelia::Reply paths) {
                    if (!owner.artworkOpen() || generation != owner.artwork_jobs_->generation.load()) return;
                    owner.workshop_libraries_.clear();
                    if (const auto* list = paths.data.get("libraries"))
                        for (const auto& library : list->elements) {
                            std::filesystem::path root(wideLenient(aurelia::text(library, "path")));
                            if (root.is_absolute()) owner.workshop_libraries_.push_back(root);
                        }
                    std::erase_if(owner.artwork_pages_, [](const auto& entry) {
                        return entry.second.provider == ArtworkProvider::wallpaper_engine;
                    });
                    ArtworkBrowserJob job;
                    job.type = ArtworkBrowserMessage::Type::apply;
                    job.generation = generation;
                    job.wallpaper = true;
                    job.provider = ArtworkProvider::workshop;
                    job.asset = asset;
                    job.workshop_libraries = owner.workshop_libraries_;
                    {
                        std::lock_guard lock(owner.artwork_jobs_->mutex);
                        owner.artwork_jobs_->jobs.push_front(std::move(job));
                    }
                    owner.artwork_jobs_->wake.notify_one();
                });
            });
        });
}
