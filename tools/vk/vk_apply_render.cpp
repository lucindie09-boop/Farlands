// The Render page's apply hooks. See vk_apply.hpp.
//
//   fog_mode           -> V1's fog is the game's own curve at exponential density
//                         (`render/fog_math.hpp`); no mode is carried, no hook.
//   msaa_3d            -> the swapchain is created once, at one sample count, before the menu
//                         can open; a sample count is a restart, not a row: no hook.
//   mipmaps_enabled    -> V1's block textures are a fixed mip chain built at load: no hook.
//   mipmap_bias        -> the same chain's bias: no hook.
//   textures_enabled   -> the texture array is always bound: no hook.
//   compression_enabled-> the game's mesh compression, which V1's mesher does not do: no hook.
//
// The two rows V1 does honour on this page's subject -- frustum culling and the far field --
// are V1's own keys (`frustum_culling`, `far_field`), not the table's, and stay in
// vk_menu_apply.cpp.

#include "tools/vk/vk_apply.hpp"

#include <cstddef>

namespace vk1 {
namespace detail {
const ApplyHook* render_hooks(size_t& count) {
    // No row of this page has a hook yet; the comment at the top says why each one.
    count = 0;
    return nullptr;
}

} // namespace detail
} // namespace vk1
