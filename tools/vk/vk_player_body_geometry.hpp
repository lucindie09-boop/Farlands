#ifndef FARLANDS_VK_PLAYER_BODY_GEOMETRY_HPP
#define FARLANDS_VK_PLAYER_BODY_GEOMETRY_HPP

// One body box, turned and culled against the eye: the shared shape between the body's draw and
// the file that emits it (`vk_player_body_geometry.cpp`, split out at the 500-line cap).

#include "core/base_types.hpp"
#include "tools/vk/vk_player_body_skin.hpp"

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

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

// How one box turns, in the game's own pieces: the limb's swing about its pivot on X (the walk),
// the strike's roll on Z and its yaw on Y about that same pivot, and then the body's yaw -- plus
// the chest's twist -- about the body's vertical axis. `lean` is last because it is the only turn
// applied to the WHOLE body about its feet.
//
// `yaw` and `turn` are V1's own angles, not the game's: a positive one turns the model's front
// (-Z) toward +X, the same rule as `vk_mobs_head.hpp`'s `turn_yaw` and `render/pose_marker.hpp`'s
// `world_pivot`, and the same one the camera's yaw follows. The game's angles grow the other way,
// so a value ported from `player_model.cpp` is negated where it is added here.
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

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_GEOMETRY_HPP
