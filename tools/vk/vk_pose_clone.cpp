// The pose clone's body and its markers. See vk_pose_clone.hpp for why a copy is the freeze.

#include "tools/vk/vk_pose_clone.hpp"

#include "render/player_model.hpp"
#include "tools/vk/vk_pose_tools.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The tool's one clone. Function-local so the object is built on first use, and no static of a
// type that needs a device is created before there is one (the body holds plain values).
PoseClone& active() {
    static PoseClone clone;
    return clone;
}

} // namespace

bool PoseClone::spawn(const ThirdPersonBody& body, const farlands::Vec3& feet, float yaw,
                      float pitch) {
    if (body_.has_value()) {
        return false;
    }
    // The whole pose, by value: phase, swing, leg swing, strike clock, held block and palette
    // come across with the position, so the copy is the frame the player was drawn in.
    body_ = body;
    feet_ = feet;
    yaw_ = yaw;
    // Moved, not advanced. `update` with a zero delta leaves the swing and the phase exactly as
    // they were copied (`step_walk_swing` and `walk_phase` both return their input at delta 0)
    // and decays the strike by nothing, so this places the still without starting one. The speed
    // is therefore not read; zero says so.
    body_->update(0.0f, feet.x, feet.y, feet.z, yaw, pitch, 0.0f, true);
    // The player's body is only drawn in third person; the clone is drawn wherever it stands.
    body_->set_visible(true);
    return true;
}

void PoseClone::draw(Overlay& overlay, SkinPass& skins, const farlands::Vec3& eye) const {
    if (!body_.has_value()) {
        return;
    }
    body_->draw(skins, eye);
    // Last, so a cube inside the body reads through it: the overlay writes no depth.
    draw_pose_markers(overlay, feet_, yaw_);
}

bool pose_clone_toggle(const ThirdPersonBody& body, const farlands::Vec3& feet, float yaw,
                       float pitch) {
    PoseClone& clone = active();
    if (!clone.spawn(body, feet, yaw, pitch)) {
        // The game's K toggles: a press on a clone that is up takes it away.
        clone.clear();
        std::printf("[v1] pose clone: cleared\n");
        std::fflush(stdout);
        return false;
    }
    std::printf("[v1] pose clone: frozen at %.2f,%.2f,%.2f, %d joints, %d boxes\n",
                static_cast<double>(feet.x), static_cast<double>(feet.y),
                static_cast<double>(feet.z), pose_clone_joint_count(), pose_clone_box_count());
    std::fflush(stdout);
    return true;
}

void pose_clone_clear() { active().clear(); }

bool pose_clone_alive() { return active().alive(); }

farlands::Vec3 pose_clone_feet() { return active().feet(); }

double pose_clone_phase() { return active().phase(); }

double pose_clone_swing() { return active().swing(); }

void pose_clone_draw(Overlay& overlay, SkinPass& skins, const farlands::Vec3& eye) {
    active().draw(overlay, skins, eye);
}

int32_t pose_clone_box_count() { return VoxelEngine::player_model::kPartCount; }

int32_t pose_clone_joint_count() { return VoxelEngine::pose_marker::kPivotCount; }

} // namespace detail
} // namespace vk1
