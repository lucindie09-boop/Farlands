#ifndef FARLANDS_VK_APPLY_SHADERS_HPP
#define FARLANDS_VK_APPLY_SHADERS_HPP

// -----------------------------------------------------------------------------
// The Shaders page as knobs: the switches and the sliders, applied to the objects that honour
// them.
//
// The page's rows are `data/shaders.json`'s own (`src/ui/shaders_page.hpp`), so this file names
// no shader and no key: a row is matched to its entry at call time, and an effect the file adds
// is a row that works. Three kinds of home:
//
//   a pass of the post chain   crt, grain, invert, sepia, phosphor, blur, anime -- the chain's
//                              list decides whether it runs, its own block carries the numbers;
//   the environment buffer     world bend, the horizon curve, the block makers' grain -- vertex
//                              and texture effects, so the numbers ride in the frame's uniforms;
//   the post chain's own pair  camera jitter, which draws nothing: the frame loop reads the
//                              offset's strength and rate from the chain that lists it.
//
// The switch a world effect owns carries no number of its own, so the page's last numbers are
// kept here and replayed when the switch turns: an effect switched on comes back at the numbers
// the sliders show, not at the file's defaults.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_menu_apply.hpp"

#include <cstdint>
#include <string_view>

namespace vk1 {

class Menu;

namespace detail {

// One row of the Shaders page, applied now. `shader_page` says the row is that page's own, so a
// key two pages share (the CRT's `contrast`) goes to the right one. False when this run has
// nothing to honour it, or the key is no row of that page.
bool apply_shader_row(const Menu& menu, std::string_view key, bool shader_page, double number,
                      const MenuKnobs& knobs);

// Every row of the page as the menu holds it: called once, after the file's `[shaders]` block is
// restored, so a saved switch is on before the first frame and a saved slider is its number.
// Returns how many rows were applied.
int32_t apply_shader_state(const Menu& menu, const MenuKnobs& knobs);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_APPLY_SHADERS_HPP
