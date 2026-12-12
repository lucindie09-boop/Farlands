#ifndef FARLANDS_VK_LAUNCHER_INTERNAL_HPP
#define FARLANDS_VK_LAUNCHER_INTERNAL_HPP

// What the title's two drawing files share: the wordmark, the rule under it, and one row.
// Split out of `vk_launcher.cpp` for the 500-line cap, along the one responsibility that
// separates them: the screen's behaviour is there, its three pieces of art are here.
//
// Every number is the game's (`title_screen_internal.hpp` and `title_screen_layout.cpp`), and
// the sizes are the GUI units `src/ui/launcher_state.hpp` lays the screen out in.

#include "tools/vk/vk_ui.hpp"

#include "ui/widgets.hpp"

namespace vk1 {
namespace detail {

// The wordmark, fitted to the column: the game draws the word in black eight times at 1.5
// units and the white word over it, so it has a border rather than a shadow.
void draw_wordmark(UiRenderer& ui, float x, float y, float scale);

// The rule under the wordmark's baseline: four one-unit steel bands, both ends tapering to a
// point 8 units in, over a one-unit rim.
void draw_title_rule(UiRenderer& ui, float x, float y, float width, float scale);

// One title row: the game's 200 x 40 `test_menu_button.png` stretched to the row, its label on
// the 6-unit content margin, and a white wash while the pointer is on it.
void draw_title_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                    const char* label, bool hovered);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LAUNCHER_INTERNAL_HPP
