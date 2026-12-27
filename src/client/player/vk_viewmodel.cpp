#include "src/client/player/vk_viewmodel.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/viewmodel_math.hpp"
#include "src/client/base/vk_item_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// The first-person hand. See the header for what is and is not shared with the data path.
//
// The pose is the shared arithmetic (`core/viewmodel_math.hpp`); this file is the
// per-frame state: it reads the held slot, advances the clocks and computes the pose
// `vk_viewmodel_draw.cpp` submits.

namespace vk1 {
namespace detail {

namespace {

constexpr double kSwingSeconds = 0.225;

} // namespace

void Viewmodel::update(const VoxelEngine::Inventory& inventory, const Camera& camera,
                       bool grounded, double dt, double mouse_dx, double mouse_dy) {
    sync_block_array();
    const int32_t id = static_cast<int32_t>(inventory.get_selected_block());
    // The instant-swap flag is consumed here, whatever the id does, so a swap marked
    // while the hand was hidden cannot land on a later change.
    const bool instant_swap = instant_swap_;
    instant_swap_ = false;
    if (id != held_id_) {
        // A swap is the same item in its other state: it sets `equip_` to rest outright --
        // no equip, and no blend even if one was still running.
        if (instant_swap) {
            equip_ = 1.0;
            is_swapping_ = false;
        } else {
            note_swap();
        }
        held_id_ = id;
        const auto block = static_cast<VoxelEngine::BlockID>(id);
        held_is_item_ = VoxelEngine::ItemRegistry::get_instance().is_item(block);
        pose_ = VoxelEngine::pose_name(poses_.pose_for_id(block));
        glow_ = 0.0f;
        if (held_is_item_) {
            // An item has one picture, not six faces: all three slots are its sprite layer.
            const int32_t layer = item_art::layer_for_item_id(id);
            layers_[0] = layers_[1] = layers_[2] = layer > 0 ? layer : 0;
            std::printf("[v1] viewmodel: holding item %d, sprite layer %d, pose %s\n", id,
                        layers_[0], pose_[0] != '\0' ? pose_ : "none");
        } else {
            const auto& definition =
                VoxelEngine::BlockRegistry::get_instance().get_block(block);
            // The hand draws the held block with ONE texture -- the side's
            // (`BlockTextures::get_side_texture_name`, `texture_names[0]`) -- on every
            // face of the cube and every slice of a shaped mesh, so all three layer
            // slots carry it.
            const int32_t side = definition.texture_indices[0];
            layers_[0] = layers_[1] = layers_[2] = side;
            std::printf("[v1] viewmodel: holding %d, side layer %d (the held block's one "
                        "texture)\n",
                        id, side);
            std::printf("[v1] viewmodel: pose %s\n", pose_[0] != '\0' ? pose_ : "none");
            // The held block's own light: a torch in the hand is not a dark torch.
            glow_ = definition.light_level > 0
                        ? static_cast<float>(definition.light_level) / 15.0f
                        : 0.0f;
            if (glow_ > 0.0f) {
                std::printf("[v1] viewmodel: the held block gives light %d/15\n",
                            static_cast<int>(definition.light_level));
            }
        }
        std::fflush(stdout);
    }

    swing_ = std::max(0.0, swing_ - dt / kSwingSeconds);
    swing_place_ = std::max(0.0, swing_place_ - dt / kSwingSeconds);
    // `tick_swing`: a block being mined re-swings the hand each time the clock rests,
    // so the crack and the stroke stay in step.
    if (mining_active_ && swing_ <= 0.0) {
        swing_ = 1.0;
    }
    step_equip(dt);

    // The cell's light eases toward the eye's own over 0.15 s: a step into a torch's
    // pool takes the same time to play out at any frame rate. The first frame lands on
    // the value instead of fading in from a black never on screen.
    if (!eye_light_ready_) {
        for (int channel = 0; channel < 4; ++channel) eye_light_[channel] = eye_light_target_[channel];
        eye_light_ready_ = true;
    } else {
        const float ease = static_cast<float>(1.0 - std::exp(-dt / 0.15));
        for (int channel = 0; channel < 4; ++channel) {
            eye_light_[channel] += (eye_light_target_[channel] - eye_light_[channel]) * ease;
        }
    }

    const double eye[3] = {camera.x, camera.y, camera.z};
    const VoxelEngine::BobResult bob = VoxelEngine::step_walk_bob(
        dt, eye, last_pos_, has_last_pos_, grounded, walk_dist_, bob_);
    walk_dist_ = bob.walk_dist;
    bob_ = bob.bob;
    std::memcpy(last_pos_, bob.last_pos, sizeof(last_pos_));
    has_last_pos_ = bob.has_last_pos;
    for (int i = 0; i < 3; ++i) {
        bob_offset_[i] = bob.offset[i];
        bob_rot_[i] = bob.rotation[i];
    }

    VoxelEngine::step_sway(dt, mouse_dx, mouse_dy, sway_, sway_);

    // The active swing is whichever timer is further along; the place stroke reaches a
    // weaker endpoint than a full punch.
    const double swing_strength = swing_place_ > swing_
                                      ? VoxelEngine::kSwingPlaceStrength
                                      : VoxelEngine::kSwingPunchStrength;
    VoxelEngine::SwingPose pose;
    const double peak_rot[3] = {10.0, 30.0, -5.0};
    const double peak_pos[3] = {0.1, 0.19, -1.59};
    VoxelEngine::compute_swing_pose(swing_, swing_place_, swing_strength, equip_, is_swapping_,
                                    arm_rest_rot_[0], arm_rest_rot_[1], arm_rest_rot_[2],
                                    arm_rest_pos_[0], arm_rest_pos_[1], arm_rest_pos_[2],
                                    bob_offset_, peak_rot, peak_pos, pose);
    for (int i = 0; i < 3; ++i) {
        arm_rot_[i] = pose.arm_rot[i];
        arm_pos_[i] = pose.arm_pos[i];
    }
    equip_offset_ = pose.hand_bob_pos[1];

    held_transform(pose.swing_s, pose.swing_angle);
}

void Viewmodel::punch() {
    swing_ = 1.0;
    // The HUD half's numbers: the arm's pose at the stroke's start, as the panel shows them.
    std::printf("[v1] viewmodel: swing 1.00, arm %.1f,%.1f,%.1f, hand %.2f,%.2f,%.2f\n",
                arm_rot_[0], arm_rot_[1], arm_rot_[2], arm_pos_[0], arm_pos_[1], arm_pos_[2]);
    std::fflush(stdout);
}

void Viewmodel::place() { swing_place_ = 1.0; }

void Viewmodel::set_hurt(float amount) {
    hurt_ = std::clamp(amount, 0.0f, 1.0f);
    if (hurt_ <= 0.0f) {
        hurt_reported_ = false;
    }
}

} // namespace detail
} // namespace vk1
