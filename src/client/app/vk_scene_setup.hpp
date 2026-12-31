#ifndef FARLANDS_VK_SCENE_SETUP_HPP
#define FARLANDS_VK_SCENE_SETUP_HPP

// -----------------------------------------------------------------------------
// The Vulkan render resources owned by a V1 run, split out of `vk_scene.cpp`
// so the frame driver stays under the 500-line cap.
// -----------------------------------------------------------------------------

#include "src/client/app/vk_break_chips.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_heightfield.hpp"
#include "src/client/render/vk_hiz.hpp"
#include "src/client/render/vk_indirect.hpp"
#include "src/client/base/vk_options.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/player/vk_player_body.hpp"
#include "src/client/player/vk_viewmodel.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/render/vk_post.hpp"
#include "src/client/app/vk_scene_passes.hpp"
#include "src/client/makers/vk_skin_pass.hpp"
#include "src/client/render/vk_sky.hpp"

#include <cstdint>

namespace vk1 {

class Context;
class VulkanRenderDevice;
class Window;

namespace detail {

struct SceneResources {
    TextureArray textures;
    EnvironmentBuffer environment;
    // The chunk and water draws' per-draw parameter block and indirect command
    // regions; its set layout is set 2 of both pipelines.
    IndirectParams indirect;
    // The Hi-Z occlusion pass (vk_hiz.hpp): depth pyramid + visibility test,
    // the draw walk's skip list. Optional -- a create failure leaves the run
    // drawing everything rather than failing it.
    HizOcclusion hiz;
    ChunkPipeline pipeline;
    ScenePasses passes;
    Overlay overlay;
    // The textured bodies: the player's skin, the goblins' skins and the things they hold.
    SkinPass skins;
    SkyPass sky;
    // The post chain: every pass between the world and the swapchain image.
    PostChain post;
    // The god rays' world-space heightfield and sun horizon (vk_heightfield.hpp).
    // Optional like hiz: a create failure leaves the pass skipped, not the run failed.
    Heightfield heightfield;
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

// Before `Context::create`: the swapchain's present mode, the validation layer and the
// pipeline cache path are all read while the instance and device are being made, so they
// have to be set first. Vsync off is the default, so the mailbox ask is the
// default path; `--vsync` leaves the driver's FIFO.
void configure_context(Context& context, const Options& options);

// Before anything uploads: the run's measurement and A/B switches -- tiny draws,
// the occlusion probe, hardware-indexed draws and the Hi-Z pass -- all have to
// be set while the device still holds no surfaces. `hiz` is the verdict source
// the pass's dispatches write into (vk_hiz.hpp); it may be null when the pass
// failed to build, which the device treats as off.
void configure_device(VulkanRenderDevice& device, const Options& options,
                      HizOcclusion* hiz, bool hiz_occlusion);

// Before `Context::create`: both validation requests are instance-level choices, so they have to
// be made before the instance exists. `--novalidation` turns the layer off; `--validate-strict`
// turns on its synchronization feature and arms the exit code below.
void configure_validation(Context& context, bool enabled, bool strict);

// After `Context::destroy`: a strict run the layer faulted fails, so a script or a CI leg can check
// the exit code instead of grepping the log. Returns `code` unchanged unless the run would have
// succeeded: then 7 for errors the layer printed, 8 for a layer that never loaded (a strict run
// that checked nothing is not a pass). Read after teardown, because that is where a fence or
// swapchain mistake usually surfaces.
[[nodiscard]] int validation_exit_code(int code, bool strict,
                                       uint64_t integrity_drops = 0);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_SETUP_HPP
