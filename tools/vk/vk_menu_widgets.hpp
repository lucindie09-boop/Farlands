#ifndef FARLANDS_VK_MENU_WIDGETS_HPP
#define FARLANDS_VK_MENU_WIDGETS_HPP

// -----------------------------------------------------------------------------
// The settings page's own art: a nine-slice panel and the number row's spin box.
//
// `tools/vk/vk_widgets.*` draws the controls a row shares with every other screen (the
// switch, the slider's track, a button). The two pieces here are the page's: the panel
// behind it, which is the game's `effect_background.png` nine-slice rule with flat
// rectangles instead of an image (`ui/ui_art.hpp`), and the spin box the game uses for a
// whole number -- the value in a framed box with a minus and a plus beside it.
//
// Flat rectangles are what V1's HUD has: no texture, no StyleBox. The rule is the part
// that survived the port, so the panel's frame is the same thickness in atlas units it
// is in the game.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_ui.hpp"

#include "ui/widgets.hpp"

namespace vk1 {
namespace detail {

// The panel, as nine cells: the four corners and the four edges in the frame colour,
// the centre filled. `scale` multiplies the card's cap, so the frame keeps its width in
// atlas units at every window size.
void draw_slice_panel(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                      UiColour frame, UiColour fill);

// The section band inside the panel: `title` on the left, a rule under it.
void draw_section_band(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                       const char* title, UiColour band, UiColour text, float text_scale);

// A whole number with a minus and a plus: the value in a framed box, the two buttons
// either side. The pointer has no spin-box hit test yet (`vk_menu_pointer.cpp` maps a
// number row by position across the whole row, which is the slider), so no page draws
// this one until that file is changed; it is the art and the row's look, ready for it.
void draw_spin_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                   const farlands::ui::Slider& slider, bool selected, bool hovered);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_WIDGETS_HPP
