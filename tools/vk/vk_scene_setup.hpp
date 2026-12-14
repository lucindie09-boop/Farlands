#ifndef FARLANDS_VK_SCENE_SETUP_HPP
#define FARLANDS_VK_SCENE_SETUP_HPP

// -----------------------------------------------------------------------------
// The Vulkan render resources owned by a V1 run, split out of `vk_scene.cpp`
// so the frame driver stays under the 500-line cap.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_break_chips.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_player_body.hpp"
#include "tools/vk/vk_viewmodel.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_post.hpp"
#include "tools/vk/vk_scene_passes.hpp"
#include "tools/vk/vk_skin_pass.hpp"
#include "tools/vk/vk_sky.hpp"

#include <cstdint>

namespace vk1 {

class Context;
class Window;

namespace detail {

struct SceneResources {
    TextureArray textures;
    EnvironmentBuffer environment;
    ChunkPipeline pipeline;
    ScenePasses passes;
    Overlay overlay;
    // The textured bodies: the player's skin, the goblins' skins and the things they hold.
    SkinPass skins;
    SkyPass sky;
    // The post chain: every pass between the world and the swapchain image.
    PostChain post;
    // The first-person hand, the break chips and the third-person body.
    Viewmodel viewmodel;
    BreakChips chips;
    ThirdPersonBody third_person;

    // Creates all GPU resources in order; returns 0 on success or the exit code (3, 4, 5).
    int create(Context& context, const char* shader_dir);
    void destroy();
};

// Paces the frame loop to `fps_cap` frames per second when `fps_cap > 0`. The cap a menu open
// asks for is `Menu::frame_cap`, which raises a low one to the menu's floor.
void pace_frame(double frame_start_s, int32_t fps_cap, const Window& window);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_SETUP_HPP
