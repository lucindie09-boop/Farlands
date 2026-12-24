#ifndef FARLANDS_BODY_YAW_HPP
#define FARLANDS_BODY_YAW_HPP

// The third-person body's yaw, as one rule both sides call.
//
// The game keeps it in `player_controller_input.cpp` and V1 used to keep an invented
// exponential lag instead. The numbers are the game's: while the body is moving it eases
// 0.3 of the remaining gap toward the travel direction per 20 Hz tick, it holds when the
// body is still, and the look may lead it by at most 35 degrees.
//
// Engine-free: only `core/base_types.hpp`, so the test binary and the fuzz harnesses
// link it without Godot. Angles are the engine's convention (yaw 0 looks down -Z and
// grows toward +X); V1's camera convention is the mirror of that, so its caller negates
// both the angles it passes in and the answer it gets back (`src/client/player/vk_player_body.cpp`).
//
// `wish_direction` is the world-space XZ movement wish, already normalised. The travel
// angle is `atan2(-x, -z)`, which is the engine's forward from that wish.

#include "core/base_types.hpp"

#include <cmath>

namespace VoxelEngine {

// Per-tick share of the remaining gap, and the head's dead zone, from
// `player_controller_internal.hpp` (`kBodyTurnPerTick`, `kBodyMaxYaw`).
inline constexpr float kBodyTurnPerTick = 0.3f;
inline constexpr float kBodyMaxYaw = 35.0f * 3.14159265358979f / 180.0f;
// The ease is written per 20 Hz tick; a frame's delta is scaled into those ticks so the
// same elapsed time turns the body the same amount at any frame rate.
inline constexpr float kBodyTurnTickRate = 20.0f;

// A turn through the +/-pi seam is a short turn, not a whole spin.
[[nodiscard]] inline float wrap_body_yaw(float radians) {
    constexpr float kTwoPi = 6.28318530718f;
    return std::remainder(radians, kTwoPi);
}

[[nodiscard]] inline float step_body_yaw(float body_yaw, float look_yaw,
                                         const farlands::Vec3& wish_direction, float dt,
                                         float turn_per_tick = kBodyTurnPerTick,
                                         float max_yaw = kBodyMaxYaw) {
    if (!(dt > 0.0f)) {
        return body_yaw;
    }
    // Moving: ease toward the direction the body is going. Standing still: hold, so the
    // head can lead the body and drag it along only through the clamp below.
    const float wish_sq =
        wish_direction.x * wish_direction.x + wish_direction.z * wish_direction.z;
    if (wish_sq > 0.01f * 0.01f) {
        const float travel_yaw = std::atan2(-wish_direction.x, -wish_direction.z);
        const float ease = 1.0f - std::pow(1.0f - turn_per_tick, dt * kBodyTurnTickRate);
        body_yaw = wrap_body_yaw(body_yaw + wrap_body_yaw(travel_yaw - body_yaw) * ease);
    }
    const float look_diff = wrap_body_yaw(look_yaw - body_yaw);
    if (look_diff > max_yaw) {
        body_yaw = wrap_body_yaw(look_yaw - max_yaw);
    } else if (look_diff < -max_yaw) {
        body_yaw = wrap_body_yaw(look_yaw + max_yaw);
    }
    return body_yaw;
}

} // namespace VoxelEngine

#endif // FARLANDS_BODY_YAW_HPP
