#ifndef FARLANDS_VK_MENU_WIDGETS_HPP
#define FARLANDS_VK_MENU_WIDGETS_HPP

// -----------------------------------------------------------------------------
// The settings page's own art: a nine-slice panel and the number row's spin box.
//
// `src/client/ui/vk_widgets.*` draws the controls a row shares with every other screen (the
// switch, the slider's track, a button). The two pieces here are the page's: the panel
// behind it, which is the game's `effect_background.png` stretched by the nine-slice rule
// of `ui/ui_art.hpp`, and the spin box the game uses for a whole number -- the value in a
// framed box with a minus and a plus beside it.
//
// The panel's image comes from the gui atlas (`vk_ui_atlas.hpp`), so its frame is the same
// thickness in atlas units it is in the game. A run with no image falls back to rectangles.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_ui.hpp"

#include "ui/widgets.hpp"

#include <string_view>

namespace vk1 {
namespace detail {

// The panel, as nine cells of the game's own image: the four corners and the four edges keep
// their texels, the centre fills. `scale` multiplies the image's cap, so the frame keeps its
// width in atlas units at every window size.
void draw_slice_panel(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                      UiColour frame, UiColour fill);

// The soft plate the game puts behind a section of rows (`section_shadow.gdshader`,
// `build_section_shadows`): `section` and `clip` are pixel rects, `unit` the screen's
// pixels-per-interface-unit. The settings menu draws one per category; a page with a single
// button column -- the Tools page -- draws the same plate behind its grid.
void draw_section_plate(UiRenderer& ui, const farlands::ui::Rect& section,
                        const farlands::ui::Rect& clip, float unit);

// The section band inside the panel: `title` on the left, a rule under it.
void draw_section_band(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                       const char* title, UiColour band, UiColour text, float text_scale);

// A whole number with a minus and a plus: the value in a framed box, the two buttons
// either side. The pointer has no spin-box hit test yet (`vk_menu_pointer.cpp` maps a
// number row by position across the whole row, which is the slider), so no page draws
// this one until that file is changed; it is the art and the row's look, ready for it.
void draw_spin_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                   const farlands::ui::Slider& slider, bool selected, bool hovered);

// A section heading: its title, then the game's three icon buttons beside the text in its
// order -- export, import, reset (`settings_menu_frame.cpp`) -- each 10 units with a 2-unit
// gap. They are live: V1 has the codec (`vk_menu_codes.cpp`), so none is dim. The rect and the
// painter share one place per icon, so a click and the icon that shows it cannot drift.
void draw_heading_icons(UiRenderer& ui, const farlands::ui::Rect& band, float scale,
                        std::string_view title);
// The same heading without its icons: the label on the band's left edge, which is where the
// game's heading label starts. A page whose headings carry no codec draws this one.
void draw_heading_label(UiRenderer& ui, const farlands::ui::Rect& band, float scale,
                        std::string_view title);
// The same icon's rect, for the pointer's hit test, which has no renderer of its own: it
// passes the title's width in pixels (`heading_title_width`) rather than measuring twice.
// `which` is the id `Menu::press_share` already uses -- 0 reset, 1 export, 2 import -- and the
// slot follows the game's left-to-right order (export, import, reset), so one id both hits and
// paints the right icon.
[[nodiscard]] farlands::ui::Rect heading_icon_rect(const farlands::ui::Rect& band, float scale,
                                                   float title_w, int32_t which);
// A heading's title as the page draws it, in pixels: the number the icons start after.
[[nodiscard]] float heading_title_width(UiRenderer& ui, float scale, std::string_view title);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_WIDGETS_HPP
