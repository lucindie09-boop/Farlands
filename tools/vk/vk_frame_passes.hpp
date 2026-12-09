#ifndef FARLANDS_VK_FRAME_PASSES_HPP
#define FARLANDS_VK_FRAME_PASSES_HPP

// -----------------------------------------------------------------------------
// One frame's passes, in the order they are drawn, in one function.
//
// The normal frame and the `--shot-alt` pass both call `draw_frame_passes`. That is the whole
// point of the file: the alt pass used to record the chunk pass alone, so its picture had no
// sky, no clouds, no marks, no mobs and no HUD, and a pixel diff against `--shot` measured
// those missing passes rather than the cull test. With one function there is nothing to drift:
// `cull` is the only difference between the two.
//
// The bundle is filled by the frame loop (which owns the objects) and copied by the alt pass,
// which changes only the command buffer, the extent, the view-projection and the cull flag.
// Nothing here updates the world: the environment, the clouds' uniforms and the streaming are
// the loop's own per-frame work, and a second draw of the same frame must not repeat them.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

#include <cstdint>

// At global scope, before `vk1`: a VoxelEngine declared inside `vk1` shadows the real one for
// every header that resolves `VoxelEngine::` after this one.
namespace VoxelEngine {
class Inventory;
}

namespace vk1 {

class EnvironmentBuffer;
class Overlay;
class SkyPass;
class TextureArray;
class VulkanRenderDevice;

namespace detail {

class CloudPass;
class Hud;
class ItemDrops;
class Mobs;
struct AimResult;
struct Camera;
struct EditInput;

} // namespace detail

namespace detail {

struct FramePasses {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkExtent2D extent{};
    const float* view_projection = nullptr;  // 16 floats, column-major
    SkyPass* sky = nullptr;
    CloudPass* clouds = nullptr;
    VulkanRenderDevice* device = nullptr;
    EnvironmentBuffer* environment = nullptr;
    TextureArray* textures = nullptr;
    Mobs* mobs = nullptr;
    Overlay* overlay = nullptr;
    Hud* hud = nullptr;
    ItemDrops* drops = nullptr;
    const VoxelEngine::Inventory* inventory = nullptr;
    const AimResult* aim = nullptr;
    const Camera* camera = nullptr;
    // The frame's editing state, for the break crack's stage. Null in a run without it.
    const EditInput* edit = nullptr;
    // The cloud sheet's drift clock, in seconds: the frame's own time, pinned or not.
    float seconds = 0.0f;
    int32_t health = 20;
    int32_t air = 300;
    int32_t max_air = 300;
};

// Draws the frame: sky, clouds, chunks, mob parts, marks, then the HUD. `cull` false turns the
// device's cull test off and changes nothing else.
void draw_frame_passes(const FramePasses& passes, bool cull);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_FRAME_PASSES_HPP
