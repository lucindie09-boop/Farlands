// The pose maths and the per-part matrices: see vk_mobs_pose.hpp and vk_mobs.hpp.

#include "src/client/mobs/vk_mobs_pose.hpp"

#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/player/vk_player_body_strike.hpp"

#include "core/mob_rig.hpp"
#include "render/player_animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace vk1 {
namespace detail {
namespace mob_pose {

namespace {

// `mob_rig::turn_about_x`'s own numbers, as a matrix: y' = jy + dy c - dz s, z' = jz + dy s + dz c.
Rigid rotation_x(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    Rigid m;
    m.r[0] = 1.0;
    m.r[4] = c;
    m.r[5] = -s;
    m.r[7] = s;
    m.r[8] = c;
    return m;
}

// `mob_head::turn_yaw`'s own numbers: x' = x c - z s, z' = x s + z c.
Rigid rotation_y_raw(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    Rigid m;
    m.r[0] = c;
    m.r[2] = -s;
    m.r[6] = s;
    m.r[8] = c;
    return m;
}

// `turn_about_z`'s own numbers: x' = x c - y s, y' = x s + y c -- the strike's roll, which
// the limb's X swing has no helper for.
Rigid rotation_z(double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    Rigid m;
    m.r[0] = c;
    m.r[1] = -s;
    m.r[3] = s;
    m.r[4] = c;
    return m;
}

// A rotation about `joint`: translate the joint to the origin, turn, translate back.
Rigid about(const Rigid& turn, const double joint[3]) {
    Rigid m = turn;
    for (int row = 0; row < 3; ++row) {
        double moved = turn.r[row * 3 + 0] * joint[0] + turn.r[row * 3 + 1] * joint[1] +
                       turn.r[row * 3 + 2] * joint[2];
        m.t[row] = joint[row] - moved;
    }
    return m;
}

Rigid rotation_z_about(double angle, double joint_x, double joint_y) {
    const double joint[3] = {joint_x, joint_y, 0.0};
    return about(rotation_z(angle), joint);
}

} // namespace

Rigid compose(const Rigid& a, const Rigid& b) {
    Rigid out;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            out.r[row * 3 + col] = a.r[row * 3 + 0] * b.r[0 * 3 + col] +
                                   a.r[row * 3 + 1] * b.r[1 * 3 + col] +
                                   a.r[row * 3 + 2] * b.r[2 * 3 + col];
        }
        out.t[row] = a.r[row * 3 + 0] * b.t[0] + a.r[row * 3 + 1] * b.t[1] +
                     a.r[row * 3 + 2] * b.t[2] + a.t[row];
    }
    return out;
}

Rigid translation(double x, double y, double z) {
    Rigid m;
    m.t[0] = x;
    m.t[1] = y;
    m.t[2] = z;
    return m;
}

Rigid rotation_y(double angle) { return rotation_y_raw(angle); }

Rigid rotation_x_about(double angle, double joint_y, double joint_z) {
    const double joint[3] = {0.0, joint_y, joint_z};
    return about(rotation_x(angle), joint);
}

Rigid rotation_y_about(double angle, double joint_x, double joint_z) {
    const double joint[3] = {joint_x, 0.0, joint_z};
    return about(rotation_y_raw(angle), joint);
}

Rigid quaternion_about(const float q[4], double pivot_x, double pivot_y, double pivot_z) {
    // The unit quaternion's own rotation matrix, the same formula the old per-vertex path used
    // (v + w t + q x t with t = 2 q x v).
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    Rigid m;
    m.r[0] = 1.0 - 2.0 * (y * y + z * z);
    m.r[1] = 2.0 * (x * y - z * w);
    m.r[2] = 2.0 * (x * z + y * w);
    m.r[3] = 2.0 * (x * y + z * w);
    m.r[4] = 1.0 - 2.0 * (x * x + z * z);
    m.r[5] = 2.0 * (y * z - x * w);
    m.r[6] = 2.0 * (x * z - y * w);
    m.r[7] = 2.0 * (y * z + x * w);
    m.r[8] = 1.0 - 2.0 * (x * x + y * y);
    const double pivot[3] = {pivot_x, pivot_y, pivot_z};
    for (int row = 0; row < 3; ++row) {
        m.t[row] = pivot[row] - (m.r[row * 3 + 0] * pivot[0] + m.r[row * 3 + 1] * pivot[1] +
                                 m.r[row * 3 + 2] * pivot[2]);
    }
    return m;
}

farlands::Vec3 apply(const Rigid& m, const farlands::Vec3& point) {
    const double x = point.x, y = point.y, z = point.z;
    return farlands::Vec3{
        static_cast<float>(m.r[0] * x + m.r[1] * y + m.r[2] * z + m.t[0]),
        static_cast<float>(m.r[3] * x + m.r[4] * y + m.r[5] * z + m.t[1]),
        static_cast<float>(m.r[6] * x + m.r[7] * y + m.r[8] * z + m.t[2])};
}

farlands::Vec3 rotate(const Rigid& m, const farlands::Vec3& vector) {
    const double x = vector.x, y = vector.y, z = vector.z;
    return farlands::Vec3{static_cast<float>(m.r[0] * x + m.r[1] * y + m.r[2] * z),
                          static_cast<float>(m.r[3] * x + m.r[4] * y + m.r[5] * z),
                          static_cast<float>(m.r[6] * x + m.r[7] * y + m.r[8] * z)};
}

void write_rows(const Rigid& m, float out[12]) {
    out[0] = static_cast<float>(m.r[0]);
    out[1] = static_cast<float>(m.r[1]);
    out[2] = static_cast<float>(m.r[2]);
    out[3] = static_cast<float>(m.t[0]);
    out[4] = static_cast<float>(m.r[3]);
    out[5] = static_cast<float>(m.r[4]);
    out[6] = static_cast<float>(m.r[5]);
    out[7] = static_cast<float>(m.t[1]);
    out[8] = static_cast<float>(m.r[6]);
    out[9] = static_cast<float>(m.r[7]);
    out[10] = static_cast<float>(m.r[8]);
    out[11] = static_cast<float>(m.t[2]);
}

} // namespace mob_pose

namespace {

constexpr double kPi = 3.14159265358979323846;
// The held arm's own lift and the inspection pose, the numbers `vk_mobs_draw.cpp` carried before
// the pose moved here (`PlayerModel::pose_held_arm`, `Goblin::kInspectArmPitch`).
constexpr double kHeldArmPitch = 18.0 * kPi / 180.0;
constexpr double kInspectArmPitch = 80.0 * kPi / 180.0;
// The zombie's stance: both arms pitched forward to shoulder height. The walk swing does
// not touch them -- arms already out should not flap.
constexpr double kArmsUpPitch = 80.0 * kPi / 180.0;
// The kick's brace: how far both arms pull back for balance through the strike, in
// radians. The hop itself is the sim's -- a real jump and a lunge, not a pose offset.
constexpr double kKickBrace = 0.55;

} // namespace

void MobDraw::build_part_matrices(const MobBody& body, const mob_pose::ModelPose& pose,
                               const farlands::Vec3& feet, mob_pose::Rigid* out,
                               int32_t& count) const {
    count = static_cast<int32_t>(
        std::min<size_t>(pose.parts.size(), static_cast<size_t>(kMobMaxParts)));
    const double leg = VoxelEngine::mob_rig::leg_angle(body.swing);
    const double arm = VoxelEngine::mob_rig::arm_angle(body.swing);
    const double idle_phase =
        body.idle_time / static_cast<double>(VoxelEngine::player_anim::kIdleLength);
    // A landed blow plays the third-person body's own stroke on the mob that threw it: the
    // striking arm takes the arm's turn about its shoulder, the other arm answers, and the
    // torso twists. The arms-up stance keeps its own pump instead. The stroke is authored
    // for a
    // rig that faces the other way, so its X and Z turns enter negated here and its Y turn
    // as it is; the blow is made at the head's own look, the same elevation the player's
    // strike reads off its aim.
    stroke::Angles blow;
    float strike_q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const bool attacking = !pose.arms_up && body.attack_anim_left > 0.0;
    // A kicking model's blow can land as a kick instead of the arm stroke: the rolled leg
    // takes the same curve about its hip. `attack_kick` is -1 for the arm's answer.
    const bool kicking = attacking && pose.kicks && body.attack_kick >= 0;
    const bool striking = attacking && !kicking;
    const double attack_progress =
        attacking ? 1.0 - body.attack_anim_left / mob_pose::kAttackSwingSeconds : 0.0;
    // The kick's brace, one hump over the strike: both arms pull back as the leg extends.
    // The hump is the sine squared -- flat at both ends, so the brace eases in and out
    // instead of snapping. The hop itself is the sim's jump, not something the pose draws.
    const double kick_wave = std::sin(attack_progress * kPi);
    const double kick_hump = kicking ? kick_wave * kick_wave : 0.0;
    if (attacking) {
        blow = stroke::strike(attack_progress, 1.0, -static_cast<double>(body.head.pitch));
        const stroke::Quat turn = stroke::euler_turn(-blow.pitch, blow.yaw, -blow.roll);
        strike_q[0] = static_cast<float>(turn.x);
        strike_q[1] = static_cast<float>(turn.y);
        strike_q[2] = static_cast<float>(turn.z);
        strike_q[3] = static_cast<float>(turn.w);
    }
    // The body's own turn, applied to every part last: the sim's yaw with the feet under it.
    const mob_pose::Rigid base =
        mob_pose::compose(mob_pose::translation(feet.x, feet.y, feet.z),
                          mob_pose::rotation_y(body.facing));
    for (int32_t part_index = 0; part_index < count; ++part_index) {
        const mob_pose::PartInfo& info = pose.parts[static_cast<size_t>(part_index)];
        const bool is_leg = info.kind == mob_pose::PartInfo::Kind::Leg;
        const bool is_arm = info.kind == mob_pose::PartInfo::Kind::Arm;
        double angle = 0.0;
        if (is_leg) {
            angle = info.ordinal == 0 ? leg : -leg;
        } else if (is_arm) {
            // The main-hand arm (the second `arm`, the game's `arm2`) wears the held pose; a
            // torch in the offhand lifts the same way. The inspection pose turns the main-hand
            // arm to 80 degrees over 0.2 s and back over 0.28 s.
            const bool held_arm = (info.ordinal == 0 ? body.offhand : body.main_hand) > 0;
            const double swing_angle =
                arm * (held_arm ? VoxelEngine::player_anim::kHeldArmSwing
                                : pose.arms_up ? 0.0
                                               : 1.0);
            angle = info.ordinal == 0 ? -swing_angle : swing_angle;
            if (held_arm) angle += kHeldArmPitch;
            if (info.ordinal == 1) {
                const double share = body.inspect_share;
                const double lift = held_arm ? kHeldArmPitch * (1.0 - share) : 0.0;
                angle += lift - (held_arm ? kHeldArmPitch : 0.0);
                angle += kInspectArmPitch * share;
            }
            if (pose.arms_up) {
                angle += kArmsUpPitch;
                if (body.attack_anim_left > 0.0) {
                    // The blow's pump: through the strike the arms chop down through the
                    // hit and settle back, the two-humped curve the stance's own attack
                    // tell uses -- f rises and f1 trails it, so the chop peaks mid-swing.
                    const double s = 1.0 - body.attack_anim_left /
                                                 mob_pose::kAttackSwingSeconds;
                    const double f = std::sin(s * kPi);
                    const double f1 =
                        std::sin((1.0 - (1.0 - s) * (1.0 - s)) * kPi);
                    angle -= f * 1.2 - f1 * 0.4;
                }
            } else if (striking && info.ordinal == 1 - body.attack_arm) {
                // The stroke's answer: the arm that isn't throwing takes its own small
                // pitch while the strike plays, negated into this rig's frame like the
                // arm's.
                angle += -blow.other;
            }
            if (striking && info.ordinal == body.attack_arm) {
                // The blow's pitch sums into the swing's own X turn -- the player's
                // additive split -- so the walk swing and the idle clip keep playing
                // under the punch; the yaw and roll are separate turns about the
                // shoulder below, instead of one rigid quaternion swallowing them.
                angle += -blow.pitch;
            }
            if (kicking) {
                // Both arms pull back through the kick -- the counterweight that keeps
                // the lunge from reading as a leg swinging from standing height.
                angle -= kKickBrace * kick_hump;
            }
        }
        mob_pose::Rigid m = base;
        if (info.kind == mob_pose::PartInfo::Kind::Head) {
            // The head's yaw first, then its nod, about the neck -- the order `draw_parts` used.
            m = mob_pose::compose(
                m, mob_pose::rotation_x_about(body.head.pitch, pose.neck[1], pose.neck[2]));
            m = mob_pose::compose(
                m, mob_pose::rotation_y_about(body.head.yaw, pose.neck[0], pose.neck[2]));
        }
        // The swing turns about the limb's joint, and the idle clip turns under it at the
        // shoulder: `base * swing * idle`, so a point takes the idle first, exactly the order the
        // per-vertex path used. Only the two arms the game's clips name carry an idle track.
        if (angle != 0.0) {
            double pivot_y = info.joint_y;
            if (is_arm && pose.arms_up) {
                // The raise turns about a pivot dropped below the arm's top edge by the
                // front-top corner's own rise (half the arm's depth over tan(pitch/2)):
                // at the top edge that corner would arc above the shoulder line, and at
                // the front face the whole arm swung out past the torso.
                pivot_y -= (info.joint_z - info.front_z) / std::tan(kArmsUpPitch * 0.5);
            }
            m = mob_pose::compose(m, mob_pose::rotation_x_about(angle, pivot_y,
                                                                info.joint_z));
        }
        if (striking && is_arm && info.ordinal == body.attack_arm) {
            // The stroke's yaw then roll about the shoulder -- roll innermost, the game's
            // own Qx * Qy * Qz order -- the pitch already inside the swing's turn above.
            // `rotation_y` grows the other way from the stroke's yaw, so it enters negated.
            m = mob_pose::compose(
                m, mob_pose::rotation_y_about(-blow.yaw,
                                              static_cast<double>(info.shoulder_x),
                                              static_cast<double>(info.joint_z)));
            m = mob_pose::compose(m, mob_pose::rotation_z_about(
                                             -blow.roll,
                                             static_cast<double>(info.shoulder_x),
                                             static_cast<double>(info.joint_y)));
        }
        if (kicking && info.kind == mob_pose::PartInfo::Kind::Leg &&
            info.ordinal == body.attack_kick) {
            // The kick: the same stroke about the hip, so the leg snaps through the hit
            // the way the arm's blow would have.
            m = mob_pose::compose(
                m, mob_pose::quaternion_about(strike_q,
                                              static_cast<double>(info.centre_x),
                                              static_cast<double>(info.joint_y),
                                              static_cast<double>(info.joint_z)));
        }
        if (striking && info.kind == mob_pose::PartInfo::Kind::Body) {
            // The chest's twist, about the torso part's own centre line -- the player's
            // stroke subtracts it from the body's turn, so it enters negated here.
            m = mob_pose::compose(m, mob_pose::rotation_y_about(
                                             -blow.chest,
                                             static_cast<double>(info.centre_x),
                                             static_cast<double>(info.joint_z)));
        }
        if (is_arm && (info.ordinal == 0 || info.ordinal == 1)) {
            const int idle_part = info.ordinal == 0 ? 3 : 4;
            const VoxelEngine::player_anim::Sample idle_q =
                VoxelEngine::player_anim::table_sample(&VoxelEngine::player_anim::kIdleDelta[0][0],
                                                       idle_part, idle_phase);
            const float idle_qv[4] = {idle_q.x, idle_q.y, idle_q.z, idle_q.w};
            m = mob_pose::compose(m, mob_pose::quaternion_about(
                                         idle_qv, static_cast<double>(info.shoulder_x),
                                         static_cast<double>(info.joint_y),
                                         static_cast<double>(info.joint_z)));
        }
        out[part_index] = m;
    }
}

} // namespace detail
} // namespace vk1
