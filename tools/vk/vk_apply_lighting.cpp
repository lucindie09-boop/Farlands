// The Lighting page's apply hooks. See vk_apply.hpp.
//
// The page carries the six sky and cloud colours and the two cloud numbers. V1's environment
// computes the sky from the game's own `DayNightCycle` and fog curve and takes no colour until
// an hour is picked, and the cloud layer is drawn by `vk_clouds.cpp`, which has no knob for
// either the layer count or the spacing. So all eight move nothing today: no hooks, and the
// screen says so. A hook lands here the day one of those two takes a setter.

#include "tools/vk/vk_apply.hpp"

#include <cstddef>

namespace vk1 {
namespace detail {
const ApplyHook* lighting_hooks(size_t& count) {
    // No row of this page has a hook yet; the comment at the top says why each one.
    count = 0;
    return nullptr;
}

} // namespace detail
} // namespace vk1
