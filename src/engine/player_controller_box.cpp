#include "engine/player_controller.hpp"

#include <algorithm>

namespace VoxelEngine {

using namespace godot;

// The box a body is solved as. A player sets none of this and keeps the reference's 0.6 x 1.8
// with the 1.62 eye exactly as it was; a mob is not a player's height, so it states its own
// (`data/mobs.json` "height", applied by `MobBody::set_body_height`) and every read of the box in
// a tick -- the collision resolve, the sneak edge-guard's footprint, the two liquid samples, the
// cactus contact test -- comes through `body_size()`. One answer, so no site can miss a mob.

void PlayerSim::set_body_height(float blocks) {
    // The ends are wide enough for anything the data may legally say (a chicken to an iron
    // golem), and zero -- or a negative, which is arithmetic that puts a body through the floor
    // -- means "no height of my own", i.e. the reference's box.
    body_height_ = (blocks > 0.0f) ? std::clamp(blocks, 0.3f, 6.0f) : 0.0f;
}

Vector3 PlayerSim::body_size() const {
    Vector3 size = (state_ == MoveState::SNEAKING) ? SNEAKING_SIZE : STANDING_SIZE;
    if (body_height_ > 0.0f) {
        // A sneaking body is the standing one 0.3 shorter, the reference's own drop.
        size.y = (state_ == MoveState::SNEAKING) ? std::max(body_height_ - 0.3f, 0.2f)
                                                 : body_height_;
    }
    return size;
}

float PlayerSim::get_eye_height() const {
    if (body_height_ <= 0.0f) {
        return (state_ == MoveState::SNEAKING) ? SNEAKING_EYE : STANDING_EYE;
    }
    // The eye keeps its place below the top of the head: 0.18 standing, 0.23 sneaking.
    const float drop = (state_ == MoveState::SNEAKING) ? (SNEAKING_SIZE.y - SNEAKING_EYE)
                                                       : (STANDING_SIZE.y - STANDING_EYE);
    return std::max(body_size().y - drop, 0.1f);
}

} // namespace VoxelEngine
