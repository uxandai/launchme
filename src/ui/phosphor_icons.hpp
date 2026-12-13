#pragma once

// The launcher's line icons from Phosphor Icons (MIT): SVG path data in a 256 x 256 box, filled, found by the
// Segoe MDL2 code point (desktop_ui::glyph) they replace. Renderer::desktopGlyph draws them; a code point
// without one (the window's caption buttons) still comes from the icon font.
namespace phosphor_icons {

const char* find(wchar_t code); // nullptr: none.
inline constexpr float box = 256;

} // namespace phosphor_icons
