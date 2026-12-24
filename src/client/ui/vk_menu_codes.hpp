#ifndef FARLANDS_VK_MENU_CODES_HPP
#define FARLANDS_VK_MENU_CODES_HPP

// -----------------------------------------------------------------------------
// The settings page's share codes, without a screen: the crosshair's (`FC-`) and the
// block outline's (`FO-`).
//
// A code is a version byte, the area's fields packed to their ranges, and base32 in
// fives, which is the game's own layout (`src/godot_bindings/settings_menu_codec.cpp`
// and `settings_menu_codec_bits.cpp`). The layout is a stored contract: a code a
// person copied out of the game has to import here, and a code from here has to import
// in the game. So the field order, the byte offsets and the ranges are the game's, and
// nothing is rounded differently.
//
// The code reads the menu's own rows and writes them back as changes, so an import
// reaches the world through the same list the arrow keys do: the screen still owns no
// knob.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {
namespace detail {

// Which of the two codes a settings category's heading owns: 0 the crosshair, 1 the
// block outline, and -1 a category with no codec -- the game draws that heading's
// export and import dim, and pressing them does nothing.
[[nodiscard]] int32_t share_area_of_category(int32_t category);

// `--export-codes`: both codes out of the menu's own tables, each one imported back,
// and the three facts printed -- the code, its payload's size, and whether the values
// survived the round trip. Headless: no window and no world.
void run_codes_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_CODES_HPP
