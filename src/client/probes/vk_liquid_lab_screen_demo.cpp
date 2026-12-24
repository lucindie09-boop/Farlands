// `--liquid-lab-screen-demo`: the Liquid Texture Lab screen's facts with no window and no
// GPU -- the panel's layout, one generate, a save and the live answer, printed. The wrapper
// is `vk_liquid_screen_files.cpp`'s own, moved here so `LiquidLabScreen::demo()` stays the
// screen's and only the probe's entry point leaves the game binary.

#include "src/client/makers/vk_liquid_screen.hpp"

namespace vk1 {
namespace detail {

int run_liquid_lab_screen_demo() { return liquid_lab_screen().demo(); }

}  // namespace detail
}  // namespace vk1
