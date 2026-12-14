#ifndef FARLANDS_RENDER_PLAYER_GRIP_HPP
#define FARLANDS_RENDER_PLAYER_GRIP_HPP

// -----------------------------------------------------------------------------
// The third-person held item's seat: the game's measured grip as arithmetic.
//
// The rule is `PlayerModel::seat` (`src/godot_bindings/player_model_hands.cpp`): the
// holding arm's MESH BOX is the ruler. Its lower end is the hand, its +Z face is the
// side the body looks along, and the held thing is centred on that hand point and
// pushed out along the facing by half its own turned depth. The item is scaled to
// a fraction of the arm's height (a block 0.3588 of a 0.675-block arm, an item
// 0.855712, an ITEM2 sprite 0.52), turned (a block 45 degrees about Y; a sprite
// (180, 90, 135) or ITEM2's (90, 0, 0)), and rides up from the hand by the same
// measured amounts (`HELD_BLOCK_RISE`, `HELD_SPRITE_RISE`). "Measured" is the
// point of the row: a re-scaled arm moves the hand with it, and the grip is
// taken from the TURNED box, because a cube on the diagonal reaches further out.
//
// The numbers are `PlayerModelDetail`'s (`src/godot_bindings/player_model_internal.hpp`).
// The body geometry here faces -Z while the game's model faces +Z, so the game's
// seat is taken half a turn about the vertical axis: x and z flip, and the arm's
// +Z face is `arm_min[2]` in this frame. A part's box in `render/player_model.hpp`
// is stored RELATIVE TO ITS PIVOT, so this rule adds the pivot back.
//
// No engine types: the body and a test can read the same rule without Godot.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>

namespace VoxelEngine {
namespace player_grip {

inline constexpr double kHeldItemArmLengths = 0.855712 / 0.675;
inline constexpr double kHeldBlockArmLengths = 0.3588 / 0.675;
inline constexpr double kHeldItem2ArmLengths = 0.52 / 0.675;
inline constexpr double kHeldBlockRise = 1.0 / 6.0;
inline constexpr double kHeldBlockBack = 0.05 / 0.675;
inline constexpr double kHeldSpriteForward = 0.48;
inline constexpr double kHeldSpriteRise = 0.05 / 0.675;
inline constexpr double kHeldItem2Forward = 0.22;
inline constexpr double kHeldMirrorYaw = 180.0;
// The extruded sprite's thickness: `kExtrusionDepth` in `src/core/viewmodel_meshes.cpp`,
// which is the `mesh->get_aabb().size.z` the game measures a sprite's reach from.
inline constexpr double kSpriteDepth = 0.05;

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct MeshBox {
    double min[3];
    double max[3];
};

struct Grip {
    // The hand point: the held mesh's origin in body-local space, in blocks.
    double grip[3];
    // The item's own turn, in degrees: X, then Y, then Z, the order the game's
    // `set_rotation_degrees` (YXZ) and the body's geometry both apply.
    double turn[3];
    // The held mesh's scale (arm height times the fraction) and its turned depth.
    double size;
    double reach;
    double forward;
};

// The item's own turn: a block 45 degrees about Y; a sprite the flat (180, 90, 135)
// or ITEM2's (90, 0, 0) preset; the offhand mirrors the yaw.
inline void turn_degrees(bool is_sprite, bool item2, bool mirror, double out[3]) {
    if (is_sprite) {
        out[0] = item2 ? 90.0 : 180.0;
        out[1] = item2 ? 0.0 : 90.0;
        out[2] = item2 ? 0.0 : 135.0;
    } else {
        out[0] = 0.0;
        out[1] = 45.0;
        out[2] = 0.0;
    }
    if (mirror) out[1] += kHeldMirrorYaw;
}

// One point turned by the item's own turn, in the order X, then Y, then Z, exactly as
// `add_box_faces` in `vk_player_body_geometry.cpp` turns a held box's corners.
[[nodiscard]] inline Vec3 turn_point(double x, double y, double z, const double turn_deg[3]) {
    constexpr double kPi = 3.14159265358979323846;
    const double rx = turn_deg[0] * kPi / 180.0;
    const double ry = turn_deg[1] * kPi / 180.0;
    const double rz = turn_deg[2] * kPi / 180.0;
    const double ay = y * std::cos(rx) - z * std::sin(rx);
    const double az = y * std::sin(rx) + z * std::cos(rx);
    const double bx = x * std::cos(ry) + az * std::sin(ry);
    const double bz = -x * std::sin(ry) + az * std::cos(ry);
    return Vec3{bx * std::cos(rz) - ay * std::sin(rz), bx * std::sin(rz) + ay * std::cos(rz), bz};
}

// The box around a mesh box after the item's own turn: the game's
// `placed = turned.xform(mesh->get_aabb())`. Eight corners, six axes apart.
[[nodiscard]] inline MeshBox turned_box(const MeshBox& box, const double turn_deg[3]) {
    MeshBox out{{1e9, 1e9, 1e9}, {-1e9, -1e9, -1e9}};
    for (int i = 0; i < 8; ++i) {
        const double x = (i & 1) != 0 ? box.max[0] : box.min[0];
        const double y = (i & 2) != 0 ? box.max[1] : box.min[1];
        const double z = (i & 4) != 0 ? box.max[2] : box.min[2];
        const Vec3 p = turn_point(x, y, z, turn_deg);
        const double c[3] = {p.x, p.y, p.z};
        for (int a = 0; a < 3; ++a) {
            out.min[a] = std::min(out.min[a], c[a]);
            out.max[a] = std::max(out.max[a], c[a]);
        }
    }
    return out;
}

// The seat: `pivot` and the arm box (`arm_min`/`arm_max`, relative to the pivot) are
// the arm part's own numbers; `mesh` is the held mesh's box in its own units (a block
// shape in the cell centred on the origin, an item card 1 x 1 x `kSpriteDepth`).
[[nodiscard]] inline Grip seat_of(const double pivot[3], const double arm_min[3],
                                  const double arm_max[3], const MeshBox& mesh, bool is_sprite,
                                  bool item2, bool mirror) {
    Grip g{};
    const double arm_h = arm_max[1] - arm_min[1];
    double fraction = kHeldBlockArmLengths;
    if (is_sprite) fraction = item2 ? kHeldItem2ArmLengths : kHeldItemArmLengths;
    g.size = arm_h * fraction;
    turn_degrees(is_sprite, item2, mirror, g.turn);
    const MeshBox placed = turned_box(mesh, g.turn);
    // A sprite's reach is its own thickness (unrotated); a block's is the TURNED box's
    // depth, so a corner-first cube reaches by its diagonal.
    g.reach = is_sprite ? (mesh.max[2] - mesh.min[2]) : (placed.max[2] - placed.min[2]);
    g.forward = g.reach * g.size * 0.5;
    if (is_sprite) {
        g.forward += arm_h * (item2 ? kHeldItem2Forward : kHeldSpriteForward);
    } else {
        g.forward -= arm_h * kHeldBlockBack;
    }
    const double rise = is_sprite ? arm_h * kHeldSpriteRise
                                  : (mesh.max[1] - mesh.min[1]) * g.size * kHeldBlockRise;
    const double arm_centre_x = 0.5 * (arm_min[0] + arm_max[0]);
    const double box_centre_x = 0.5 * (placed.min[0] + placed.max[0]);
    // The game's seat, half a turn about Y: x = -(arm_centre.x - centre.x * size),
    // z = -(arm_max.z + forward), y unchanged and from the arm's bottom.
    g.grip[0] = pivot[0] - (arm_centre_x - box_centre_x * g.size);
    g.grip[1] = pivot[1] + arm_min[1] + rise;
    g.grip[2] = pivot[2] - (arm_max[2] + g.forward);
    return g;
}

} // namespace player_grip
} // namespace VoxelEngine

#endif // FARLANDS_RENDER_PLAYER_GRIP_HPP
