#pragma once
#include "../ui/desktop_view.hpp"
#include "../ui/settings_view.hpp"

namespace platform_settings_ui {
// The same action has the same mark across stores, in TV and desktop settings.
inline wchar_t icon(settings_ui::Id id) {
    using settings_ui::Id;
    namespace g = desktop_ui::glyph;
    switch (id) {
    case Id::steam_sync: case Id::pc_refresh: case Id::ubi_refresh: case Id::gog_refresh:
    case Id::epic_refresh: case Id::amazon_refresh: case Id::xbox_refresh: case Id::itch_refresh:
    case Id::ea_refresh: case Id::openbnet_library: return g::library;
    case Id::pc_connect: case Id::ubi_login: return g::profile;
    case Id::store_install_folder: case Id::multimc_path: case Id::openbnet_folder:
    case Id::gacha_folder: case Id::gacha_hoyo: case Id::gacha_kuro: return g::folder;
    case Id::store_install_reset: return g::refresh;
    case Id::pc_excluded: return g::hide;
    case Id::pc_client: case Id::ubi_connect: case Id::openbnet_client: case Id::openbnet_source: return g::open;
    case Id::ubi_direct: case Id::steam_install_dialog: case Id::xbox_own_install:
    case Id::xbox_helper: case Id::amazon_helper: return g::download;
    case Id::ubi_repair: return g::game;
    case Id::ubi_logout: case Id::epic_logout: case Id::gog_logout: case Id::itch_logout:
    case Id::amazon_logout: case Id::xbox_logout: return g::power;
    case Id::gog_callback: case Id::epic_callback: case Id::amazon_callback:
    case Id::ea_callback: case Id::battlenet_callback: case Id::itch_key: return g::lock;
    case Id::ea_remove: case Id::battlenet_remove: case Id::gacha_unpin: return g::remove;
    case Id::gacha_pin: return g::add;
    case Id::steam_cef_bridge: case Id::openbnet_toggle: case Id::gog_galaxy_service: return g::link;
    case Id::steam_account_switch: return g::people;
    case Id::steam_collection_fallback: case Id::battlenet_import: return g::list;
    case Id::aurelia: return g::game;
    case Id::aurelia_default: return g::swap;
    case Id::aurelia_open: return g::settings;
    case Id::aurelia_cloud: return g::cloud;
    case Id::xbox_offline: case Id::gog_overlay: return g::monitor;
    case Id::gog_comet: return g::star;
    case Id::epic_free_games: return g::shop;
    default: return 0;
    }
}
}
