#ifndef FARLANDS_CORE_LOOK_HPP
#define FARLANDS_CORE_LOOK_HPP

// Mouse look: one rule, written where both hosts can call it.
//
// **Two conventions, and they are not the same.** V1's is its own camera's
// (`src/client/render/vk_camera.cpp`, `camera_axes`): forward is
// `(sin yaw * cos pitch, sin pitch, -cos yaw * cos pitch)`, so **yaw grows turning right and
// pitch grows looking up**. A mouse moved right must turn right and one moved down must look
// down, which is
//
//     yaw   += dx * sensitivity
//     pitch -= dy * sensitivity
//
// The game's is Godot's, in `player_controller_input.cpp`: `rotate_y(-dx * sensitivity)` and
// `pitch_ -= dy * sensitivity`. `rotate_y` there is about Godot's +Y, whose positive rotation
// turns left, so the minus sign lands the same way round the world; the pitch term is the same
// subtraction as V1's. The two agree on what the player sees and disagree on what `dx` means to
// the yaw number, which is why this header writes both out instead of naming one.
//
// **Pitch.** The game clamps at +/-90 degrees (`kMaxLookPitch`, `player_controller_internal.hpp`),
// and this rule does too. The camera's right vector used to be normalised from the forward one,
// which is degenerate at the pole and forced a tighter 89.9; `camera_axes_raw` now takes it from
// the yaw, so the pole is safe and the limit is the game's own number. Arrow-key look keeps its
// own 89 degree clamp, untouched: it is a different input at a different speed.
//
// Yaw is not wrapped here. V1's camera keeps any yaw (sin and cos do not care), and wrapping
// would make a printed yaw differ from the sum of the inputs for no gain.

#include <algorithm>

namespace farlands::look {

// The game's own numbers: the default is `PlayerController::sensitivity_`, the range and step
// are the ones its `ADD_PROPERTY` range gives the settings screen (`player_controller.cpp`).
inline constexpr float kDefaultSensitivity = 0.003f;
inline constexpr float kMinSensitivity = 0.001f;
inline constexpr float kMaxSensitivity = 0.01f;
inline constexpr float kSensitivityStep = 0.001f;

namespace detail {
inline constexpr float kPi = 3.14159265358979323846f;
} // namespace detail

inline constexpr float kDegreesToRadians = detail::kPi / 180.0f;
// The game's limit, and now this camera's: 90 degrees, straight up or straight down.
inline constexpr float kMaxPitchDegrees = 90.0f;
inline constexpr float kMaxPitch = kMaxPitchDegrees * kDegreesToRadians;

// One mouse movement, applied. `dx` and `dy` are pixels, as the platform reports them; a
// positive `dx` turns right and a positive `dy` looks down, which is the sign a screen's
// y axis has. A zero delta leaves both angles untouched.
inline void apply_look(float& yaw, float& pitch, double dx, double dy,
                       float sensitivity = kDefaultSensitivity, float max_pitch = kMaxPitch) {
    yaw += static_cast<float>(dx) * sensitivity;
    pitch -= static_cast<float>(dy) * sensitivity;
    pitch = std::clamp(pitch, -max_pitch, max_pitch);
}

} // namespace farlands::look

#endif // FARLANDS_CORE_LOOK_HPP
