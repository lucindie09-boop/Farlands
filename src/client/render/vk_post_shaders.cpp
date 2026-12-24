// Brief 42's adapter: the three colour passes' defaults, the sheen and the section shadow, the
// world bend, and the two chat commands that drive them.
//
// The passes themselves are `src/client/render/shaders/invert.frag`, `sepia.frag` and `anime.frag`, run
// by the frame walk in `vk_post.cpp`; the arithmetic they share with the test binary is
// `render/screen_effect_passes.hpp`. The sheen and the shadow are quads the overlay pushes
// (`Overlay::add_sheen`, `Overlay::add_section_shadow`), and their rule is `ui/sheen_math.hpp`.
//
// `--brief42-demo` and its printers moved to `src/client/probes/vk_brief42_demo.cpp`: the demo is
// a probe now, and the game binary carries none of it. This file stays because
// `vk_post_shaders.hpp` still declares the run for the probes binary to link.

#include "src/client/render/vk_post_shaders.hpp"

namespace vk1 {
namespace detail {

} // namespace detail
} // namespace vk1
