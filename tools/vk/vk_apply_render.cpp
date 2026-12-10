// The Render page's apply hooks. See vk_apply.hpp.
//
//   fog_mode           -> the environment's `daylight.z`, the index the fog shader branches on
//                         (Off, Edge, Linear, Exponential).
//   textures_enabled   -> the environment's `effects.w`; off draws the generator's checker.
//   msaa_3d            -> the swapchain is created once, at one sample count, before the menu
//                         can open; a sample count is a restart, not a row: no hook.
//   mipmaps_enabled    -> V1's block textures are a fixed mip chain built at load: no hook.
//   mipmap_bias        -> the same chain's bias: no hook.
//   compression_enabled-> the game's mesh compression, which V1's mesher does not do: no hook.
//
// The two rows V1 does honour on this page's subject -- frustum culling and the far field --
// are V1's own keys (`frustum_culling`, `far_field`), not the table's, and stay in
// vk_menu_apply.cpp.

#include "tools/vk/vk_apply.hpp"

#include "tools/vk/vk_environment.hpp"

#include <cstddef>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

bool apply_fog_mode(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.environment == nullptr) return false;
    knobs.environment->set_fog_mode(static_cast<int32_t>(value.number));
    std::printf("[v1] settings: fog mode %d\n", static_cast<int>(value.number));
    std::fflush(stdout);
    return true;
}

bool apply_textures(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.environment == nullptr) return false;
    knobs.environment->set_textures_enabled(value.flag);
    std::printf("[v1] settings: textures %s\n", value.flag ? "on" : "off");
    std::fflush(stdout);
    return true;
}

const ApplyHook kHooks[] = {
    {"fog_mode", apply_fog_mode},
    {"textures_enabled", apply_textures},
};

} // namespace

const ApplyHook* render_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
