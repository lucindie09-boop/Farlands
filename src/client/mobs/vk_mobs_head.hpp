#ifndef FARLANDS_VK_MOBS_HEAD_HPP
#define FARLANDS_VK_MOBS_HEAD_HPP

// -----------------------------------------------------------------------------
// A mob's body turn and its head look.
//
// The game's mob model is the player's model with two overrides (`goblin_model.cpp`): the body
// follows what it walks at and the head `track_head_look`s toward what it is looking at, on top of
// it. Both are a turn with a LIMIT, and both limits are the game's own numbers
// (`goblin_model_internal.hpp`): the neck turns 1.309 rad (75 degrees) off the body and 0.698 rad
// (40 degrees) up or down, and takes at most 0.1745 rad (10 degrees, HEAD_TURN_PER_TICK) a 20 Hz
// tick. The body's own turn reuses that step: the game's torso lag is the neck catching up with
// the body's facing, and one step is what this port spends on both.
//
// V1 draws the parts itself (`vk_mobs.cpp`), so the turn is arithmetic on the part's local point:
// a yaw about the body's own vertical axis, and -- for the head and everything it carries -- a yaw
// and a pitch about the neck. The limb swing stays where it was, a pitch about the limb's own hip
// or shoulder, and it comes FIRST: a leg swings in the body's own frame, whichever way the body
// faces.
//
// The model's front is -Z (`core/mob_rig.hpp`: a positive limb angle is forward, toward -Z), so a
// yaw of 0 faces -Z and `yaw_to` is measured from there.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <string>

namespace vk1 {
namespace detail {
namespace mob_head {

// The game's own three numbers (goblin_model_internal.hpp's kHeadYawLimit, kHeadPitchLimit and
// kHeadTurnPerTick). They are copied rather than reached for because that header is the Godot
// binding's, and a mob in V1 must not depend on the engine the binding is being retired with.
inline constexpr double kYawLimit = 1.309;
inline constexpr double kPitchLimit = 0.698;
inline constexpr double kTurnPerTick = 0.1745;

// The game's body-turn ease (`goblin_config.hpp`'s kTurnEase, 0.3 a tick): the drawn yaw moves
// this share of the way to its target per TICK, blended by the frame's own share of a tick, so a
// 144 Hz display turns smoothly instead of stepping at the 20 Hz decisions.
inline constexpr double kTurnEase = 0.3;
// `goblin_config.hpp`'s kTurnSettled: how close the drawn yaw must be to its target before a
// parked body stops paying for the ease (`_process`'s render_frames(false) gate).
inline constexpr double kTurnSettled = 0.001;

// `goblin_config.hpp`'s idle-look numbers, copied the same way: the glance's chance and hold,
// the watch's chance, range and hold, the walk look's distance and droop, the sway, and the
// most the body turns after what the head is on.
inline constexpr double kLookChance = 1.0 / 120.0;
inline constexpr double kLookRange = 6.0;
inline constexpr double kBodyMaxYaw = 0.6109;
inline constexpr double kLookDownLo = -1.4;
inline constexpr double kLookUpHi = 0.6;
inline constexpr int32_t kLookHoldMin = 20;
inline constexpr int32_t kLookHoldMax = 40;
inline constexpr double kLookAtChance = 0.0025;
inline constexpr double kLookAtRange = 4.0;
inline constexpr int32_t kLookAtMinTicks = 20;
inline constexpr int32_t kLookAtMaxTicks = 40;
inline constexpr double kWalkLookPitch = 0.3927;
inline constexpr double kWalkSwayYaw = 0.14;
inline constexpr double kWalkSwayTicks = 44.0;
inline constexpr double kWalkLookDistance = 2.0;
inline constexpr double kWalkLookHeight = 1.0;

// The game's two head eases (`goblin_model_internal.hpp`'s kHeadDrawEase and kHeadRestEase):
// the drawn turn chases the tick-stepped one fast while a look is held and slowly when the
// head is coming back to rest.
inline constexpr double kHeadDrawEase = 0.02;
inline constexpr double kHeadRestEase = 0.12;
// The step clock (`kHeadStepSeconds`): the limited step turns once every 0.05 s of frame time,
// not once a 20 Hz tick. `GoblinModel::turn_head` and the crowd pass both count it per frame.
inline constexpr double kHeadStepSeconds = 0.05;

// The head's turn, relative to the body: yaw positive turns the head to its own left, pitch
// positive lifts it. `yaw`/`pitch` are what is DRAWN; `step_yaw`/`step_pitch` are the game's
// `step_q_` -- what the step clock turns (`GoblinModel::turn_head`), and what the frame ease
// chases. `limit_yaw`/`limit_pitch` are the tick's clamped target the step turns toward.
struct Look {
    double yaw = 0.0;
    double pitch = 0.0;
    double step_yaw = 0.0;
    double step_pitch = 0.0;
    double limit_yaw = 0.0;
    double limit_pitch = 0.0;
    double accum = 0.0;
};

// The yaw that makes the model's front (-Z) point from `from` toward `look`, in radians. A point
// straight above or below has no yaw to give and keeps 0.
[[nodiscard]] double yaw_to(const farlands::Vec3& from, const farlands::Vec3& look) noexcept;

// The pitch that points from `from` at `look`, positive up.
[[nodiscard]] double pitch_to(const farlands::Vec3& from, const farlands::Vec3& look) noexcept;

// `to` wrapped into (-pi, pi] relative to `from`, in radians: the shortest way round.
[[nodiscard]] double shortest_arc(double from, double to) noexcept;

// One step of `per_tick` toward `want` along the shortest arc, landing exactly on it when the rest
// is shorter than a step.
[[nodiscard]] double step_toward(double current, double want, double per_tick) noexcept;

// Whether this part is the head or something the head carries (the goblin's ears, chin and nose
// are separate parts of the same file, and they must not be left behind when the head turns).
[[nodiscard]] bool is_head_part(const std::string& name) noexcept;

// A point turned about the vertical axis through the model's own centre: the body's turn.
[[nodiscard]] farlands::Vec3 turn_yaw(const farlands::Vec3& point, double yaw) noexcept;

// A point turned about the vertical axis through `joint`: the head's turn on top of the body's.
[[nodiscard]] farlands::Vec3 turn_yaw_about(const farlands::Vec3& point, double yaw,
                                            const farlands::Vec3& joint) noexcept;

// A point turned about the model's right (X) axis through `joint`: the head's nod, and the same
// arithmetic the limb swing uses for a hip or a shoulder (`core/mob_rig.hpp`'s turn_about_x).
[[nodiscard]] farlands::Vec3 turn_pitch_about(const farlands::Vec3& point, double pitch,
                                              const farlands::Vec3& joint) noexcept;

} // namespace mob_head
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_HEAD_HPP
