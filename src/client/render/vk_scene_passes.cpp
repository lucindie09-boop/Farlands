// The overlay passes, created and destroyed together. See vk_scene_passes.hpp.

#include "src/client/render/vk_scene_passes.hpp"

namespace vk1 {
namespace detail {

bool ScenePasses::create(Context& context, VkDescriptorSetLayout block_layout,
                         VkDescriptorSetLayout environment_layout,
                         VkDescriptorSetLayout params_layout, const char* shader_dir,
                         std::string& why) {
    if (!water_.create(context, block_layout, environment_layout, params_layout,
                       shader_dir)) {
        why = "the water pipeline would not build";
        return false;
    }
    if (!clouds_.create(context, shader_dir)) {
        why = "the cloud pass would not build";
        return false;
    }
    if (!hud_.create(context, block_layout, shader_dir)) {
        why = "the HUD would not build";
        return false;
    }
    return true;
}

void ScenePasses::destroy() {
    hud_.destroy();
    clouds_.destroy();
    water_.destroy();
}

} // namespace detail
} // namespace vk1
