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
class ChunkMap;
class Inventory;
}

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {

class Context;
struct FrameTarget;

class EnvironmentBuffer;
class Overlay;
class SkinPass;
class SkyPass;
class SunShadow;
class TextureArray;
class VulkanRenderDevice;

namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


class BreakChips;
class CloudPass;
class Hud;
class ThirdPersonBody;
class Viewmodel;
class MobDraw;
class PostChain;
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
    MobSim* mobs = nullptr;
    // The bodies' drawing half: the sim's bodies posed and shaded (`vk_mob_draw.hpp`).
    MobDraw* mob_draw = nullptr;
    Overlay* overlay = nullptr;
    // The textured bodies' pass: the player's skin, the goblins and their held things.
    SkinPass* skins = nullptr;
    Hud* hud = nullptr;
    ItemDrops* drops = nullptr;
    // The streamed map, for the light an item drop takes from the cell it lies in.
    const VoxelEngine::ChunkMap* world = nullptr;
    const VoxelEngine::Inventory* inventory = nullptr;
    const AimResult* aim = nullptr;
    const Camera* camera = nullptr;
    // The frame's editing state, for the break crack's stage. Null in a run without it.
    const EditInput* edit = nullptr;
    // The cloud sheet's drift clock, in seconds: the frame's own time, pinned or not.
    float seconds = 0.0f;
    // The sun's direction, xyz from the frame environment: the god rays' source.
    const float* sun_direction = nullptr;
    int32_t health = 20;
    int32_t air = 300;
    int32_t max_air = 300;
    // The post chain, when the run has one: the driver fills it in and every frame walks it.
    PostChain* post = nullptr;
    // The god rays' sun shadow map (`vk_sun_shadow.hpp`): drawn only on frames whose post
    // chain runs the god-rays pass.
    SunShadow* sun_shadow = nullptr;
    // The hand, the chips and the body. The hand draws last, in the scene pass, so terrain
    // never hides it; the chips and the body are world-space marks.
    Viewmodel* viewmodel = nullptr;
    BreakChips* chips = nullptr;
    ThirdPersonBody* third_person = nullptr;

};

// The world's half of the frame: sky, clouds, chunks, mob parts and marks. It draws into the
// scene target, so a post pass can read the picture before the HUD goes over it.
void draw_world_passes(const FramePasses& passes, Context& context, bool cull);

// The HUD's half: the bars, the icons, the screens. Drawn after the chain's composite, into
// the swapchain image, which is what keeps a blurred world crisp under a sharp HUD.
void draw_hud_passes(const FramePasses& passes);

// One whole frame: the world, the chain, the composite, and the HUD. Shared by the run loop
// and every capture, so a shot cannot be a frame the loop would not have presented.
void draw_full_frame(Context& context, const FramePasses& passes, const FrameTarget& frame,
                     bool cull);

// The sun's screen position and how much of it shows, for the god rays: the projection of a
// direction at infinity. `visibility` is the world-space march's gate -- the sun's height
// alone, because the march needs neither the sun on screen nor in front. `smear_visibility`
// is the screen-space smear's own gate on top of that: behind the camera, below the horizon
// and off-frame all fade it (`ui/godrays_math.hpp`'s own numbers), because a smear marches
// toward the sun's screen position and a source it cannot see smears from nowhere.
void sun_screen_source(const FramePasses& passes, float uv[2], float* visibility,
                       float* smear_visibility);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_FRAME_PASSES_HPP
