#ifndef FARLANDS_VK_VIEWMODEL_HPP
#define FARLANDS_VK_VIEWMODEL_HPP

// -----------------------------------------------------------------------------
// The first-person hand: the held block and the arm, in view space, with the game's own
// swing, walk bob and mouse sway.
//
// The curves are not written here: `core/viewmodel_math.hpp` is the game's own arithmetic,
// the same functions the Godot node calls, so a swing looks the same in both renderers. This
// file is the glue the game's `viewmodel.cpp` is: it reads the hotbar, builds the two boxes,
// and draws them after the world with the light the eye is in.
//
// What is not ported: the shaped-block meshes (a slab is drawn as a cube), the extruded item
// sprite (an item is drawn as its block's cube), and the skin texture on the arm (a skin
// tone). The pose, the swing and the light are the game's.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "core/item_pose_table.hpp"
#include "tools/vk/vk_allocator.hpp"
#include "tools/vk/vk_scene.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {

class Context;

namespace detail {

class Viewmodel {
public:
    bool create(Context& context, VkDescriptorSetLayout block_layout, VkImageView array_view,
                VkSampler array_sampler, const char* shader_dir);
    void destroy();

    // Once a frame, before the world is drawn: the held id, the body's motion and the mouse's
    // own delta. `grounded` gates the walk bob, as the game's does.
    void update(const VoxelEngine::Inventory& inventory, const Camera& camera, bool grounded,
                double dt, double mouse_dx, double mouse_dy);
    // A full punch (a hit, a throw) and the weaker place stroke.
    void punch();
    void place();
    // The light the hand is drawn with: the frame's sky light, and the held block's own
    // emission when it has one (a torch in hand is not a dark torch).
    void set_eye_light(float r, float g, float b);
    // The world's finishing, so the hand takes the same one its ground does: saturation and
    // contrast are 1 and the darkness colour 0 at their defaults, which is no change. The
    // game's item model reads these off the same uniforms (`item_lighting.gdshaderinc`).
    void set_grade(float saturation, float contrast, float darkness = 0.0f);
    // The hurt window's amount, 0..1: the hand shakes while it is up, which is the game's
    // viewmodel HUD half. Zero is a steady hand.
    void set_hurt(float amount);
    // The pose the held item names in `data/items.json`, upper-cased ("ITEM2"), or "" for a
    // block or an unposed item. Kept for the run's own line.
    [[nodiscard]] const char* held_pose() const { return pose_; }

    // After the world's marks, inside the scene pass: the hand is never occluded by terrain.
    void draw(VkCommandBuffer cmd, VkExtent2D extent, const Camera& camera, VkRenderPass pass);

    [[nodiscard]] int32_t held_id() const { return held_id_; }
    [[nodiscard]] bool visible() const { return held_id_ > 0; }
    // The pose the last update produced, for the run's own line.
    [[nodiscard]] double swing() const { return swing_; }
    [[nodiscard]] double swing_place() const { return swing_place_; }

private:
    struct Push {
        float mvp[16];
        float light[4];
        float flags[4];  // top layer, side layer, bottom layer, use texture
        float finish[4];  // saturation, contrast, darkness, unused
    };

    void step_swing(double dt);

    Context* context_ = nullptr;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    // The pipeline layout holds this one, and Vulkan does not keep it alive for the layout: a
    // destroyed set layout leaves the layout pointing at freed memory, and the driver faults
    // when it builds the pipeline. Every other pass keeps its own; so does this one.
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // The scene pass `pipeline_` was built against. A resize rebuilds the pass, and a pipeline
    // built against the old one is not valid for the new one, so the hand rebuilds with it.
    VkRenderPass built_pass_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    const char* shader_dir_ = nullptr;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;

    int32_t held_id_ = -2;
    int32_t layers_[3] = {0, 0, 0};
    // The game's `pose` field, read once and matched by name: an item that names ITEM2 rests
    // differently, and a block is never posed.
    VoxelEngine::ItemPoseTable poses_;
    const char* pose_ = "";
    float hurt_ = 0.0f;
    bool hurt_reported_ = false;
    float eye_light_[3] = {1.0f, 1.0f, 1.0f};
    // The finishing the hand is drawn with: identity until a caller sets it.
    float grade_[3] = {1.0f, 1.0f, 0.0f};
    bool grade_reported_ = false;
    // The held block's own emission, 0..1: a torch raises the hand's light.
    float glow_ = 0.0f;
    bool swing_reported_ = false;

    // The game's own per-frame state: the swing clocks, the walk bob and the sway.
    double swing_ = 0.0;
    double swing_place_ = 0.0;
    double walk_dist_ = 0.0;
    double bob_ = 0.0;
    double last_pos_[3] = {0.0, 0.0, 0.0};
    bool has_last_pos_ = false;
    double sway_[3] = {0.0, 0.0, 0.0};
    double bob_offset_[3] = {0.0, 0.0, 0.0};
    double arm_rot_[3] = {10.0, -16.0, 0.0};
    double arm_pos_[3] = {1.41, -0.1, -1.59};
    double block_pos_[3] = {0.15, -0.36, 0.23};
    double block_rot_[3] = {0.0, -7.0, 0.0};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_VIEWMODEL_HPP
