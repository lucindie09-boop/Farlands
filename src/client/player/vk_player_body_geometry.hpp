#ifndef FARLANDS_VK_PLAYER_BODY_GEOMETRY_HPP
#define FARLANDS_VK_PLAYER_BODY_GEOMETRY_HPP

// One body box, turned and culled against the eye: the shared shape between the body's draw and
// the file that emits it (`vk_player_body_geometry.cpp`, split out at the 500-line cap).

#include "core/base_types.hpp"
#include "src/client/player/vk_player_body_skin.hpp"

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

// Main.tscn's own transform of the rig, less its scale (the tables are already in blocks):
// `player.glb` faces +Z and its six boxes sit 0.084375 toward that face, so the scene turns the
// model 180 degrees about Y -- it then faces the player's own -Z -- and moves it +0.0844 z, which
// is what puts the body back on the axis it turns about. A port that skips either one draws the
// player backwards and about 0.08 blocks behind that axis.
inline constexpr double kModelZ = 0.0844;

// One face of the body, in world space with its shaded colour and the texture it reads.
struct BodyFace {
    farlands::Vec3 a;
    farlands::Vec3 b;
    farlands::Vec3 c;
    farlands::Vec3 d;
    float rgb[3];
    float uv[4][2];
    int32_t layer = 0;
    int32_t source = 2;  // 0 skin array, 1 block array, 2 plain colour
};

// How one box turns, in the game's own pieces: the limb's own clip quaternion about its pivot,
// then the strike's roll on Z, its yaw on Y and its swing (pitch) on X about that same pivot --
// the game's own Qx * Qy * Qz, so the roll is innermost -- and then Main.tscn's turn of the whole
// rig, the body's yaw (plus the chest's twist) about the body's vertical axis, and the hit's lean.
// `lean` is last because it is the only turn applied to the WHOLE body about its feet.
//
// `swing` and `roll` are the rig's own angles, the game's numbers as `PlayerModel` writes them on
// its part nodes. `yaw` and `turn` are V1's own instead: a positive one turns the drawn front
// (-Z) toward +X, the same rule as `vk_mobs_head.hpp`'s `turn_yaw` and `render/pose_marker.hpp`'s
// `world_pivot`, and the same one the camera's yaw follows. The game's yaw grows the other way, so
// a Y angle ported from `player_model.cpp` is negated where it is added here.
struct Turn {
    double swing = 0.0;
    double roll = 0.0;
    double yaw = 0.0;
    double turn = 0.0;
    double lean = 0.0;
    // A clip's own turn, applied about the pivot before the strike's Euler turns. The baked
    // tables carry quaternions; the strike and the chest twist are added on top.
    bool has_quat = false;
    double quat[4] = {0.0, 0.0, 0.0, 1.0};  // x, y, z, w
};

// One box, in body-local space, turned by `turn` about its own pivot, then moved to the body's
// position. Only the faces that turn toward `eye` are added; `local_rot` is the held thing's own
// X, Y, Z turn in radians about `centre`, applied before the arm carries it.
void add_box_faces(std::vector<BodyFace>& out, const farlands::Vec3& centre,
                   const farlands::Vec3& half, const PartSkin& skin,
                   const farlands::Vec3& pivot, const Turn& turn, const farlands::Vec3& origin,
                   const farlands::Vec3& eye, const double* local_rot = nullptr);

// The same turn chain `add_box_faces` applies to a box's corners, as a reusable point map: a
// held item's extruded card is a mesh, not a box, and its vertices take the identical path --
// the item's own euler about `rot_centre`, the clip quaternion about `pivot`, the strike, the
// rig's 180-degree turn and the body's yaw and lean about the feet. `body_xform` precomputes
// the sines and cosines once; `body_place` is one vertex through it.
struct BodyXform {
    double cos_lx = 1.0, sin_lx = 0.0;
    double cos_ly = 1.0, sin_ly = 0.0;
    double cos_lz = 1.0, sin_lz = 0.0;
    double cos_swing = 1.0, sin_swing = 0.0;
    double cos_roll = 1.0, sin_roll = 0.0;
    double cos_yaw = 1.0, sin_yaw = 0.0;
    double cos_turn = 1.0, sin_turn = 0.0;
    double cos_lean = 1.0, sin_lean = 0.0;
    double pivot[3] = {0.0, 0.0, 0.0};
    double centre[3] = {0.0, 0.0, 0.0};
    double origin[3] = {0.0, 0.0, 0.0};
    bool has_quat = false;
    double quat[4] = {0.0, 0.0, 0.0, 1.0};
    double lean = 0.0;
    const double* local_rot = nullptr;
};

[[nodiscard]] BodyXform body_xform(const Turn& turn, const farlands::Vec3& pivot,
                                   const farlands::Vec3& origin, const farlands::Vec3& rot_centre,
                                   const double* local_rot = nullptr);
[[nodiscard]] farlands::Vec3 body_place(const BodyXform& xf, double x, double y, double z);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_GEOMETRY_HPP
