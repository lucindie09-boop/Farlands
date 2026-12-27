#ifndef FARLANDS_VK_SCENE_PASSES_HPP
#define FARLANDS_VK_SCENE_PASSES_HPP

// -----------------------------------------------------------------------------
// The passes that sit on top of the world, owned in one place.
//
// The scene driver was holding each of them as a local: the water pipeline, the
// clouds and now the HUD, each created with its own three-way error branch and each
// destroyed in its own order. They share one shape -- created after the texture set
// and the environment set exist, destroyed before them -- so they live here and the
// driver says `create` once and `destroy` once.
//
// The order in this file is the order the driver needs: the water pipeline is
// installed on the device before the streaming world builds a mesh, and the HUD is
// drawn last.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_clouds.hpp"
#include "src/client/app/vk_hud.hpp"
#include "src/client/render/vk_water.hpp"

#include <string>

namespace vk1 {

class Context;

namespace detail {

class ScenePasses {
public:
    // `block_layout` is set 0 (the texture array), `environment_layout` set 1
    // (the frame environment) and `params_layout` set 2 (the per-draw parameter
    // block, vk_indirect.hpp); `shader_dir` holds every pass's SPIR-V. False with
    // `why` set when one of them will not build.
    bool create(Context& context, VkDescriptorSetLayout block_layout,
                VkDescriptorSetLayout environment_layout,
                VkDescriptorSetLayout params_layout, const char* shader_dir,
                std::string& why);
    void destroy();

    [[nodiscard]] WaterPipeline& water() { return water_; }
    [[nodiscard]] CloudPass& clouds() { return clouds_; }
    [[nodiscard]] Hud& hud() { return hud_; }

private:
    WaterPipeline water_;
    CloudPass clouds_;
    Hud hud_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_PASSES_HPP
