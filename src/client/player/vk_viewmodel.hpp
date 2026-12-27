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
// What is ported: the block's own shape (its collision boxes, one box face each), the equip
// animation (a quarter second, the old art first and the hand dipping), the three item seats
// (`data/items.json`'s pose names, whose Z term is what tells ITEM, ITEM2 and ITEM3 apart), the
// F12 pose adjuster's live values, and an arm colour a caller can set from the skin.
// An item is an extruded sprite from the item layers of the same texture array
// (`src/client/base/vk_item_art.*`); a block is still its own collision boxes.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "core/item_pose_table.hpp"
#include "core/skin_pixels.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_scene.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Context;
class TextureArray;

namespace detail {

class Viewmodel {
public:
    bool create(Context& context, VkDescriptorSetLayout block_layout, const TextureArray& array,
                const char* shader_dir, VkDescriptorSetLayout environment_layout);
    void destroy();

    // Once a frame, before the world is drawn: the held id, the body's motion and the mouse's
    // own delta. `grounded` gates the walk bob, as the game's does.
    void update(const VoxelEngine::Inventory& inventory, const Camera& camera, bool grounded,
                double dt, double mouse_dx, double mouse_dy);
    // The game's `is_breaking`: while a block is being mined and the swing clock reaches
    // rest, the hand swings again (`viewmodel.cpp`'s tick_swing). The caller hands the
    // mining state's `active` each frame.
    void set_mining_active(bool active) { mining_active_ = active; }
    // A full punch (a hit, a throw) and the weaker place stroke.
    void punch();
    void place();
    // `Viewmodel::on_item_swapped`: the next held-id change is a swap -- same item, other
    // state -- so it lands with no equip and no swap blend (`instant_swap_slot_`).
    void note_instant_swap() { instant_swap_ = true; }
    // The light the hand is drawn with: the packed word of the cell the eye stands in,
    // rgb block light and a sky light, both already the mesher's brightness curve -- the
    // game's `item_light` (`ChunkManager::get_light_at`). Eased over `kLightEaseTime`, as
    // the game's `push_world_lighting` eases it.
    void set_eye_light(uint16_t word);
    // The world's finishing, so the hand takes the same one its ground does: saturation and
    // contrast are 1 and the darkness colour 0 at their defaults, which is no change. The
    // game's item model reads these off the same uniforms (`item_lighting.gdshaderinc`).
    void set_grade(float saturation, float contrast, float darkness = 0.0f);
    // The hurt window's amount, 0..1: the hand shakes while it is up, which is the game's
    // viewmodel HUD half. Zero is a steady hand.
    void set_hurt(float amount);
    // A sheet item's draw progress, 0..1: the edit frame's answer to "is the draw button
    // held". The draw maps it onto the sheet's cells -- the bow's four frames are its
    // pull -- and a plain sprite ignores it.
    void set_item_draw(float draw) { item_draw_ = draw; }
    // The pose the held item names in `data/items.json`, upper-cased ("ITEM2"), or "" for a
    // block or an unposed item. Kept for the run's own line.
    [[nodiscard]] const char* held_pose() const { return pose_; }

    // --- The pose adjuster (F12 in the game) ---
    //
    // The game's HUD tunes the arm, the block and each item's seat live (`viewmodel_hud.cpp`):
    // F12 toggles it, B cycles ARM -> BLOCK -> ITEM -> ITEM2 -> ITEM3, and R/F A/D W/S T/G
    // I/K/J/L/U/O move the mode's seven values. V1 keeps the same values live and prints the
    // readout; the keys belong to the frame loop, so `vk_hud_input.cpp` calls these three.
    void toggle_pose_adjuster();
    void cycle_pose_mode();
    // `index` 0..6: rotation X/Y/Z, scale, then position X/Y/Z -- the game's own order.
    void pose_adjust(int32_t index, double delta);
    [[nodiscard]] bool pose_adjuster_visible() const { return adjust_visible_; }
    [[nodiscard]] const char* pose_adjust_mode() const { return adjust_mode_; }
    // The mode's seven values as one line: the HUD's own readout.
    [[nodiscard]] std::string pose_adjust_text() const;
    // The arm's colour: the game's arm wears the player's skin. The caller that reads a skin
    // hands its tone here; the default is the tone the shader used to carry.
    void set_arm_tone(float r, float g, float b);
    // The arm's sleeve: the player's own skin atlas, per pixel, the way the game's
    // `viewmodel_arm.cpp` puts the skin texture on the arm's material. Builds the hand's own
    // copy of the image (binding 1), rewrites the arm's sleeve uv for this atlas, and from
    // then on the arm is drawn from it; a run that never calls it keeps the flat tone.
    void set_skin(const farlands::skin::Image& image);
    // Re-reads the block array's view and sampler into the descriptor's first binding when a
    // reload replaced them -- see `blocks_`.
    void sync_block_array();

    // After the world's marks, inside the scene pass: the hand is never occluded by terrain.
    // `environment` is the frame's environment set (the chunk pass's own), which the hand's
    // shader reads for the sky terms, the darkness floor, the grade and the moving lights.
    void draw(VkCommandBuffer cmd, VkExtent2D extent, const Camera& camera, VkRenderPass pass,
              VkDescriptorSet environment);

    [[nodiscard]] int32_t held_id() const { return held_id_; }
    [[nodiscard]] bool visible() const { return held_id_ > 0; }
    // The pose the last update produced, for the run's own line.
    [[nodiscard]] double swing() const { return swing_; }
    [[nodiscard]] double swing_place() const { return swing_place_; }

private:
    // mvp, then the draw's own flags: xyz the block's three layer indices (or the arm's
    // tone), w the draw mode -- 0 the arm's flat tone, 1 an item sprite (alpha-scissored),
    // 2 the arm's skin atlas, 3 a block's layers. The cell light, the camera basis and the
    // world uniforms are not here: the light rides the frame UBO (set 0 binding 2) and the
    // uniforms the environment set (set 1), which is the game's own split.
    struct Push {
        float mvp[16];
        float flags[4];
    };

    void step_swing(double dt);
    // The equip clock: 0 at the swap, 1 at rest, the game's `dt / 0.25` ease (`viewmodel.cpp`).
    void step_equip(double dt);
    // The equip animation's start: the id being left, the art it wore, the clock at zero.
    void note_swap();
    // The held thing's swing this frame, from the pose's own `s` and angle: a block by the
    // block's rest and peak, an item by its seat.
    void held_transform(double s, double angle);
    // The per-slot half of `draw`, run inside the frame window before anything binds the
    // slot's set: frees the skins `set_skin` retired for it and rewrites `set_[slot]`'s
    // bindings 0/1 where the latest block array or skin image differs from what the set
    // was last written with. `update` runs before `begin_frame` -- outside the window --
    // so `sync_block_array` and `set_skin` only move the latest values and never touch a
    // set the other slot's in-flight frame may still be reading.
    void prepare_frame_slot(uint32_t slot);
    // The 64 frame uniforms into `frame_buffer_[slot]`: the eased cell light and the
    // camera basis the fragment stage turns the hand's view-space position into world
    // space with, so the player glow and the entity lights land where they should.
    // Written once a draw, into the slot's own buffer -- the fence `begin_frame` waited
    // is what makes rewriting it safe.
    void write_frame_uniforms(uint32_t slot, const Camera& camera);
    // The held item's seat: the game's ITEM table, whose Z term is what ITEM2 and ITEM3 lower
    // by 90 and 40 degrees (`viewmodel.cpp:131-152`). V1 has no extruded sprite, so the Z tilt
    // is the part of the seat it can carry -- and the part that tells the three apart.
    [[nodiscard]] double item_seat_z() const;

    Context* context_ = nullptr;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    // The pipeline layout holds this one, and Vulkan does not keep it alive for the layout: a
    // destroyed set layout leaves the layout pointing at freed memory, and the driver faults
    // when it builds the pipeline. Every other pass keeps its own; so does this one.
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // The held thing's pipeline: the game's item shader depth-tests (a wall occludes the
    // held block), while the arm's shader has depth testing off. Two pipelines off the one
    // layout; `pipeline_` stays the arm's.
    VkPipeline pipeline_held_ = VK_NULL_HANDLE;
    VkRenderPass held_pass_ = VK_NULL_HANDLE;
    // The scene pass `pipeline_` was built against. A resize keeps the pass, an MSAA change
    // rebuilds it, and a pipeline built against the old one is not valid for the new one -- so
    // the hand rebuilds with it, which is what stopped the CONTINUE crash in the first place.
    VkRenderPass built_pass_ = VK_NULL_HANDLE;
    // One descriptor set a frame slot (`Context::kFrameSlots`): the pool and the
    // allocation are per-slot because a set's contents are per-frame state -- the
    // frame UBO binding names that slot's own buffer. Bindings 0 and 1 (the block
    // array and the skin atlas) are repaired inside `draw`, where `frame_slot()`
    // names the set this frame binds; `bound_*` is what each slot's set was last
    // written with, so the repair fires only on a difference.
    VkDescriptorSet set_[Context::kFrameSlots] = {};
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    const char* shader_dir_ = nullptr;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    // The frame's own uniforms, set 0 binding 2: the eased cell light and the camera
    // basis the fragment stage turns the hand's view-space position into world space
    // with, so the player glow and the entity lights land where they should. One
    // buffer a slot, written once a draw into the slot's own copy.
    VkBuffer frame_buffer_[Context::kFrameSlots] = {};
    VmaAllocation frame_allocation_[Context::kFrameSlots] = {};
    // The environment set layout the pipeline layout names at index 1. Not owned: the
    // EnvironmentBuffer's, which outlives this object.
    VkDescriptorSetLayout env_layout_ = VK_NULL_HANDLE;
    // The held mesh's own vertex buffer: the item sprite and the shaped-block geometry are
    // per-id and far larger than the cube and the arm, so they live here and are rewritten
    // only when the drawn id changes. One buffer a slot -- the slot's previous use is two
    // frames back and its fence was waited in `begin_frame`, so rewriting it in `draw` is
    // safe. `mesh_capacity_` is in bytes; the buffer grows if a sprite ever needs more,
    // and each slot uploads the mesh on its own first draw after the held id changes.
    VkBuffer mesh_buffer_[Context::kFrameSlots] = {};
    VmaAllocation mesh_allocation_[Context::kFrameSlots] = {};
    VkDeviceSize mesh_capacity_[Context::kFrameSlots] = {};
    int32_t mesh_held_id_[Context::kFrameSlots] = {-2, -2};  // the id last uploaded (-2: nothing yet)
    bool mesh_held_is_item_[Context::kFrameSlots] = {false, false};
    // The sheet cell the uploaded mesh was built from: a draw's frame change is a new mesh.
    int32_t mesh_held_frame_[Context::kFrameSlots] = {-1, -1};
    int32_t mesh_draw_count_[Context::kFrameSlots] = {0, 0};  // vertices in the buffer now
    // The arm's vertex count: the glb arm is 36, the cube fallback is too, but the
    // count is kept so a different mesh never draws past its own end.
    int32_t arm_vertex_count_ = 36;

    int32_t held_id_ = -2;
    // True when the held id is an item (>= ItemRegistry::FIRST_ITEM_ID): the hand then draws
    // the item's sprite mesh, and all three layers are its one sprite layer.
    bool held_is_item_ = false;
    bool prev_held_is_item_ = false;
    int32_t layers_[3] = {0, 0, 0};
    // The game's `pose` field, read once and matched by name: an item that names ITEM2 rests
    // differently, and a block is never posed.
    VoxelEngine::ItemPoseTable poses_;
    const char* pose_ = "";
    float hurt_ = 0.0f;
    bool hurt_reported_ = false;
    // The light the eye's cell gives the hand, eased toward `eye_light_target_` at the
    // game's `kLightEaseTime` (0.15 s) inside `update`. rgb the block light, a the sky.
    float eye_light_[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float eye_light_target_[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    bool eye_light_ready_ = false;
    // The finishing the hand is drawn with: identity until a caller sets it.
    float grade_[3] = {1.0f, 1.0f, 0.0f};
    bool grade_reported_ = false;
    // The held block's own emission, 0..1: a torch raises the hand's light.
    float glow_ = 0.0f;
    bool swing_reported_ = false;
    // `instant_swap_slot_`'s flag: the next id change is a swap and skips the equip.
    bool instant_swap_ = false;
    // The held sheet item's draw progress, 0..1 (`set_item_draw`): which cell the hand
    // shows this frame.
    float item_draw_ = 0.0f;

    // The game's own per-frame state: the swing clocks, the walk bob and the sway.
    double swing_ = 0.0;
    double swing_place_ = 0.0;
    double walk_dist_ = 0.0;
    double bob_ = 0.0;
    double last_pos_[3] = {0.0, 0.0, 0.0};
    bool has_last_pos_ = false;
    double sway_[3] = {0.0, 0.0, 0.0};
    double bob_offset_[3] = {0.0, 0.0, 0.0};
    // The walk bob's own rotation, in degrees as `step_walk_bob` reports it; the hand_bob
    // node's rotation is sway + this * pi/180.
    double bob_rot_[3] = {0.0, 0.0, 0.0};
    // `is_breaking`'s answer for this frame: the swing restarts at rest while set.
    bool mining_active_ = false;
    // The pose the swing produced this frame: the arm's rotation and shoulder, the block's
    // position and rotation. The rest values under them are the game's own, live so the
    // adjuster can move them.
    double arm_rot_[3] = {10.0, -16.0, 0.0};
    double arm_pos_[3] = {1.41, -0.1, -1.59};
    double block_pos_[3] = {0.15, -0.36, 0.23};
    double block_rot_[3] = {0.0, -7.0, 0.0};
    double arm_rest_rot_[3] = {10.0, -16.0, 0.0};
    double arm_rest_pos_[3] = {1.41, -0.1, -1.59};
    double arm_scale_ = 1.17;
    double block_rest_rot_[3] = {0.0, -7.0, 0.0};
    double block_rest_pos_[3] = {0.15, -0.36, 0.23};
    double block_scale_ = 0.83;
    // The game's ITEM table: rot (0, -692, 422), pos (0, 0.09, 0.46), scale 1.17, peak rot
    // (-20, -660, 372), peak pos (-0.66, -0.03, -0.16). ITEM2 and ITEM3 lower the Z term of
    // both the rest and the peak by 90 and 40 degrees (`kItem2ZDelta`, `kItem3ZDelta`).
    double item_rest_pos_[3] = {0.0, 0.09, 0.46};
    double item_scale_ = 1.17;
    // The adjuster's own tilt, added to the mode's (0, -90, -40).
    double item_tilt_[3] = {0.0, 0.0, 0.0};
    double item_peak_z_ = 372.0;
    double item_peak_pos_[3] = {-0.66, -0.03, -0.16};
    // The equip clock and the id it is leaving, so the swap draws the old art first and the
    // hand dips the way the game's does.
    double equip_ = 1.0;
    bool is_swapping_ = false;
    int32_t prev_held_id_ = 0;
    int32_t prev_layers_[3] = {0, 0, 0};
    // The pose name the outgoing id wore, so a swap's first half swings with ITS seat.
    const char* prev_pose_ = "";
    // The hand's Y from the game's equip offset, in game units.
    double equip_offset_ = -0.25;
    bool adjust_visible_ = false;
    const char* adjust_mode_ = "ARM";
    // The arm's tone, as the screen colours the shader decodes (the game's skin texture).
    float arm_tone_[3] = {0.85f, 0.65f, 0.5f};
    // The arm's skin: the hand's own copy of the player's atlas (`set_skin`), its sampler and
    // the descriptor set's second binding. `skin_ready_` is false until a skin has arrived, so
    // a run with none draws the tone as it always did.
    VkImage skin_image_ = VK_NULL_HANDLE;
    VmaAllocation skin_allocation_ = VK_NULL_HANDLE;
    VkImageView skin_view_ = VK_NULL_HANDLE;
    VkSampler skin_sampler_ = VK_NULL_HANDLE;
    // The world's block array, kept so `update` can re-read its view and sampler: a
    // texture reload replaces the image behind the same set layout, and the descriptor's
    // first binding would keep naming the destroyed one. `block_view_`/`block_sampler_`
    // are the LATEST values `sync_block_array` sets; `bound_*` is what each slot's set
    // was last written with, repaired in `draw`.
    const TextureArray* blocks_ = nullptr;
    VkImageView block_view_ = VK_NULL_HANDLE;
    VkSampler block_sampler_ = VK_NULL_HANDLE;
    VkImageView bound_block_view_[Context::kFrameSlots] = {};
    VkSampler bound_block_sampler_[Context::kFrameSlots] = {};
    VkImageView bound_skin_view_[Context::kFrameSlots] = {};
    // A skin `set_skin` replaced, kept alive until the slot it was last bound for has
    // drawn again: that slot's fence was waited in `begin_frame`, so the free at the
    // top of `draw` cannot race a frame still sampling the image through its own set.
    struct RetiredSkin {
        VkImage image = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    std::vector<RetiredSkin> retired_skins_[Context::kFrameSlots];
    bool skin_ready_ = false;
    bool arm_skin_reported_ = false;
    int32_t skin_width_ = 0;
    int32_t skin_height_ = 0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_VIEWMODEL_HPP
