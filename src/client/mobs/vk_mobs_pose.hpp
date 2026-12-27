#ifndef FARLANDS_VK_MOBS_POSE_HPP
#define FARLANDS_VK_MOBS_POSE_HPP

// -----------------------------------------------------------------------------
// One pose, as transforms rather than points.
//
// The old draw rebuilt every vertex: `turn_yaw` took a cos and a sin per corner, then the limb's
// `turn_about_x`, then the head's two turns, then the body's facing. Every part of a body shares
// those turns, so the same arithmetic is done once per part here and the result is a rigid
// transform -- a rotation and a translation -- that the vertex shader applies to the rest mesh.
// A goblin is eleven parts, so a body's frame asks for eleven transforms instead of 270 points.
//
// `Rigid::r` is row-major (row, then column) because `write_rows` hands the shader three rows;
// `apply` is what the flat CPU fallback uses, so both paths pose a body with the same code.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "engine/mobs/mob_body.hpp"

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {
namespace mob_pose {

// What a part is, decided once when the model is read. The pose used to compare `part.name`
// against "leg", "arm" and the head names for every part of every body every frame; a goblin is
// eleven parts and a crowd is hundreds of bodies, so the answer is a byte here instead.
//
// `arm_ordinal`/`leg_ordinal` are the count of their kind seen so far (the file's first `arm` is
// the game's offhand, its second `arm2`), the joint is the limb's own top, and `shoulder_x` is the
// inner edge of an arm's top -- the idle clip's pivot (`PlayerModel::part_pivot`).
struct PartInfo {
    enum class Kind : uint8_t { Body, Leg, Arm, Head };
    Kind kind = Kind::Body;
    int32_t ordinal = -1;
    float joint_y = 0.0f;
    float joint_z = 0.0f;
    // An arm's front face (the model's -Z side): with `joint_z` it gives the arm's
    // half-depth, which the arms-up stance uses to drop its pivot under the shoulder line.
    float front_z = 0.0f;
    // The part's own centre on X: with `joint_z` it is the vertical axis a torso part's
    // chest twist turns about.
    float centre_x = 0.0f;
    float shoulder_x = 0.0f;
    float tint = 0.0f;
};

// One model's fixed pose facts: a kind a part, and the neck every head feature turns about.
struct ModelPose {
    std::vector<PartInfo> parts;
    float neck[3] = {0.0f, 0.0f, 0.0f};
    // The model's own stance: both arms held out in front (the zombie's), composed under
    // whatever the walk swing and the clips do to them.
    bool arms_up = false;
    // The model's own trick: a landed blow can land as a kick, the leg taking the same
    // strike the arm would have (`MobBody::attack_kick` picks which leg, -1 the arm).
    bool kicks = false;
};

// How long a landed blow keeps the attack swing playing, seconds: the sim's own number
// (`engine/mobs/mob_body.hpp`), so the countdown and the strike cannot disagree.
inline constexpr double kAttackSwingSeconds = VoxelEngine::kAttackSwingSeconds;

struct Rigid {
    double r[9] = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
    double t[3] = {0.0, 0.0, 0.0};
};

// `a` after `b`: the caller reads `compose(base, limb)` as base * limb, applied to a point as
// base(limb(point)).
[[nodiscard]] Rigid compose(const Rigid& a, const Rigid& b);

[[nodiscard]] Rigid translation(double x, double y, double z);

// The body's own turn (`mob_head::turn_yaw`): x' = x cos - z sin, z' = x sin + z cos.
[[nodiscard]] Rigid rotation_y(double angle);

// A limb's swing about the model's right, about its own joint (`mob_rig::turn_about_x`).
[[nodiscard]] Rigid rotation_x_about(double angle, double joint_y, double joint_z);

// A head/body turn about a joint (`mob_head::turn_yaw_about`).
[[nodiscard]] Rigid rotation_y_about(double angle, double joint_x, double joint_z);

// The idle clip's delta (`player_anim::Sample` is x, y, z, w), about its shoulder pivot.
[[nodiscard]] Rigid quaternion_about(const float q[4], double pivot_x, double pivot_y,
                                     double pivot_z);

[[nodiscard]] farlands::Vec3 apply(const Rigid& m, const farlands::Vec3& point);

// Only the rotation: a normal turns with its part but is not moved by the translation.
[[nodiscard]] farlands::Vec3 rotate(const Rigid& m, const farlands::Vec3& vector);

// Three rows of (r, t) as the shader's `PartRows`: r0.xyz, tx, r1.xyz, ty, r2.xyz, tz.
void write_rows(const Rigid& m, float out[12]);

} // namespace mob_pose
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_POSE_HPP
