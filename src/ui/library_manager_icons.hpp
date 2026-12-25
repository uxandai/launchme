#pragma once
#include "desktop_view.hpp"
#include "library_manager_view.hpp"

namespace library_manager_ui {
inline wchar_t rowIcon(Page page, const Row& row) {
    namespace glyph = desktop_ui::glyph;
    if (row.key == "@new") return glyph::add;
    if (row.key == "@games") return glyph::game;
    if (row.key == "@rules") return glyph::filter;
    if (row.key == "@rename") return glyph::edit;
    if (row.key == "@visible") return glyph::view;
    if (row.key == "@up") return glyph::chevron_up;
    if (row.key == "@down") return glyph::chevron_down;
    if (row.key == "@delete") return glyph::remove;
    if (row.key == "@reset") return glyph::restore;
    if (row.key == "@steam") return glyph::cloud;
    if (row.key == "@save") return glyph::check;
    if (page == Page::pick_set) return glyph::play;
    if (page == Page::collections || page == Page::membership)
        return row.key == "user-collections.favorite" ? glyph::star : glyph::folder;
    return 0;
}
}
