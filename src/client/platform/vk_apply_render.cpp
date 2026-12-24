// The Render page's apply hooks. See vk_apply.hpp.
//
//   fog_mode           -> the environment's `daylight.z`, the index the fog shader branches on
//                         (Off, Edge, Linear, Exponential).
//   textures_enabled   -> the environment's `effects.w`; off draws the generator's checker.
//   msaa_3d            -> the scene target's sample count. The row's four values are the game's
//                         0..3 (Off, 2x, 4x, 8x), mapped to 1, 2, 4 and 8 and clamped by the
//                         device. A count is a scene-pass rebuild inside the Context, not a
//                         restart: the pass's generation moves and every pipeline built against
//                         it rebuilds itself (`sync_scene_pass`).
//   mipmaps_enabled    -> the block array's sampler: `maxLod` at the last level, or 0 so level 0
//                         is all that is read. The chain itself is always in the image (it is one
//                         upload at load), which is how the game does it too: it generates the
//                         mipmaps on the CPU before the array exists.
//   mipmap_bias        -> the same sampler's `mipLodBias`, the game's own -4..4 slider.
//   compression_enabled-> the block array in BC1 rather than RGBA8, which rebuilds the two
//                         images through `reload` so the set layout and the pipelines survive.
//
// All five read the live objects (`knobs.device`, `knobs.textures`) rather than a copy, so a row
// moved mid-run takes effect on the next frame.
//
// The one row V1 does honour on this page's subject -- frustum culling -- is
// V1's own key (`frustum_culling`), not the table's, and stays in vk_menu_apply.cpp.

#include "src/client/platform/vk_apply.hpp"

#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/render/vk_render_device.hpp"

#include <cstddef>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

bool apply_fog_mode(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.environment == nullptr) return false;
    // A choice row's value is `.choice`, not `.number`: the saved-file path parses
    // the stored index into `.choice` alone, so reading `.number` applied 0 -- Off --
    // on every launch no matter what the file said.
    knobs.environment->set_fog_mode(value.choice);
    std::printf("[v1] settings: fog mode %d\n", value.choice);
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

// The row's choice is the game's enum value, so the mapping is the enum: 0 is off.
uint32_t samples_for_choice(int32_t choice) {
    switch (choice) {
        case 1: return 2;
        case 2: return 4;
        case 3: return 8;
        default: return 1;
    }
}

bool apply_msaa(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.device == nullptr) return false;
    Context& context = knobs.device->context();
    // The Context prints the count it actually settled on, which is not the request when the
    // device caps it lower: the row's own line would then be the one that lies.
    context.set_sample_count(samples_for_choice(value.choice));
    std::fflush(stdout);
    return true;
}

bool apply_mipmaps(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.textures == nullptr) return false;
    // The bias in force is the other row's, kept on the array: flipping the toggle must not
    // silently reset a bias the player set.
    return knobs.textures->set_mip_filter(value.flag, knobs.textures->mipmap_bias());
}

bool apply_mipmap_bias(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.textures == nullptr) return false;
    // The slider's bias is STORED even with Mipmaps off, the way the game keeps it: nothing
    // reads it until the toggle is on, and the sampler's `maxLod` is what makes that true.
    return knobs.textures->set_mip_filter(knobs.textures->mipmaps_enabled(),
                                          static_cast<float>(value.number));
}

bool apply_compression(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.textures == nullptr) return false;
    return knobs.textures->set_compressed(value.flag);
}

const ApplyHook kHooks[] = {
    {"fog_mode", apply_fog_mode},
    {"textures_enabled", apply_textures},
    {"msaa_3d", apply_msaa},
    {"mipmaps_enabled", apply_mipmaps},
    {"mipmap_bias", apply_mipmap_bias},
    {"compression_enabled", apply_compression},
};

} // namespace

const ApplyHook* render_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
