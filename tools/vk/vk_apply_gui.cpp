// The Gui page's apply hooks. See vk_apply.hpp.
//
// The page carries the crosshair's rows and the block outline's. V1 draws the game's own
// reticle geometry (`src/render/crosshair_shape.cpp`) and the game's own outline mesh at
// fixed colours and widths, and neither takes a value from a row yet. So all of them move
// nothing: no hooks, and the screen says so once per row.
//
// The one thing that would land here is the crosshair's own switch, the first row of the
// page: it needs the overlay to skip the reticle, which is a parameter and not a setting yet.

#include "tools/vk/vk_apply.hpp"

#include <cstddef>

namespace vk1 {
namespace detail {
const ApplyHook* gui_hooks(size_t& count) {
    // No row of this page has a hook yet; the comment at the top says why each one.
    count = 0;
    return nullptr;
}

} // namespace detail
} // namespace vk1
