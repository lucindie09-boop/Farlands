#ifndef FARLANDS_VK_VIEWMODEL_RIG_HPP
#define FARLANDS_VK_VIEWMODEL_RIG_HPP

// The first-person hand's node tree, as matrices.
//
// The game hangs the hand off the camera as a node chain (`viewmodel_arm.cpp`,
// `viewmodel_item.cpp`): hand_bob (sway + bob rotation, equip nudge) -> arm_root ->
// arm_pivot (the vanilla arm basis with the F12 deltas) -> the glb arm, and
// swing_pivot -> item_root -> 45-degree yaw -> 0.4 scale -> item_scale_node -> the
// held mesh. V1 used to compress all of that into a hand-sized box of its own; this
// file reproduces the chain itself, in view space, so the arm, the held block and the
// held item land where the game's put them. The camera spaces agree: both are +X
// right, +Y up, -Z forward, and Godot's `set_rotation_degrees` order (X, then Y, then
// Z on the point) is the order `mat_euler` builds.
//
// The mesh sources are the game's own builders: `core/viewmodel_meshes.hpp` for the
// sprite and the shaped boxes, `assets/models/player.glb` node 3 for the arm. Each
// packs into the hand's 9-float vertex (pos, normal, uv, face) that
// `vk_viewmodel_pipeline.cpp` already declares.

#include "core/viewmodel_meshes.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace viewmodel_rig {

// Column-major 4x4, the same layout `vk_viewmodel.cpp`'s multiply/model_matrix used.
using Mat4 = float[16];

void mat_identity(Mat4 out);
// out = a * b.
void mat_multiply(Mat4 out, const Mat4 a, const Mat4 b);
void mat_translate(Mat4 out, double x, double y, double z);
void mat_scale(Mat4 out, double sx, double sy, double sz);
void mat_rot_x(Mat4 out, double radians);
void mat_rot_y(Mat4 out, double radians);
void mat_rot_z(Mat4 out, double radians);
// The rotation `set_rotation_degrees`/`set_rotation` applies: Godot's default
// EULER_ORDER_YXZ is ymat * xmat * zmat (`godot-cpp/src/variant/basis.cpp`'s
// set_euler), so the point sees Z first, then X, then Y.
void mat_euler(Mat4 out, double rx, double ry, double rz);
// A basis given by its three column vectors -- the images of the world axes, the way
// `godot::Basis(x, y, z)` and `viewmodel_internal.hpp`'s mc_arm_basis spell it.
void mat_basis(Mat4 out, const double col_x[3], const double col_y[3], const double col_z[3]);

// One node's local transform: T * R * S, rotation in radians (X,Y,Z point order).
void mat_node(Mat4 out, const double pos[3], const double rot_rad[3],
              const double scale[3]);

// --- the pose the chain is fed -------------------------------------------------

// Everything `update` already keeps, plus what the chain needs that it used to drop:
// the walk bob's rotation and the full hand_bob position, the arm's rest numbers the
// F12 adjuster moves, and the held thing's own swing transform for this frame.
struct HandPose {
    // hand_bob_: rotation = sway + bob_rotation * pi/180, position = hand_bob_pos.
    double bob_pos[3];      // (bob_offset.x, equip_offset + bob.y, bob_offset.z)
    double bob_rot[3];      // radians: sway_[i] + bob.rotation[i] * pi/180
    // swing_pivot/arm_root position: the animated arm_pos from compute_swing_pose.
    double arm_pos[3];
    // swing_pivot's own position -- the game's arm_position_* (the F12-adjustable arm
    // rest position), which the swing node keeps at rest while arm_root animates.
    double arm_shoulder[3];
    // arm_pivot basis deltas, degrees as compute_swing_pose reports them.
    double arm_rot_deg[3];
    // item_scale_node: the held thing's swing transform, degrees.
    double item_pos[3];
    double item_rot_deg[3];
    double item_scale;
    double arm_scale;  // arm_scale_ (the F12-adjustable 1.17); kModelScale is applied here
};

// The arm's model matrix in view space:
//   T(hand_bob) * R(hand_bob) * T(arm_pos) * (Rz*Ry*Rx * mc_arm_basis) *
//   T(0,-12,0)*kModelScale * S(kModelScale*arm_scale) * V_glb_units
// `Basis::rotated` pre-multiplies, so the HUD deltas lead the vanilla basis, and
// `arm_rot_deg` is negated on X exactly as `update_arm_animation` does.
void arm_model_matrix(Mat4 out, const HandPose& pose);

// The held mesh's model matrix in view space:
//   T(hand_bob) * R(hand_bob) * T(shoulder) * T(item_root_offset) * Ry(45 deg) *
//   S(0.4) * T(item_pos) * R(item_rot) * S(item_scale) * V_mesh
// The shoulder and the item-root offset are the game's constants
// (viewmodel.hpp's arm_position/hold_from), not the animated arm_pos.
void item_model_matrix(Mat4 out, const HandPose& pose);

// --- the meshes ----------------------------------------------------------------

// MeshGeometry -> the hand's packed vertices (pos, normal, uv, face), one per index.
// `face` is written into every vertex's selector slot.
std::vector<float> pack_geometry(const VoxelEngine::MeshGeometry& geometry, float face);

// The arm, from assets/models/player.glb node 3: positions in the file's own units,
// normals unit, UVs through the game's `_flip_arm_mesh_uvs` (side V inverted against
// 52/64, top and bottom swapped by matching XZ). False when the file cannot be read.
bool arm_vertices(std::vector<float>& out);

// Which half turn an item's sprite gets before its pose.
enum class SpriteTurn : uint8_t { kNone, kHandle, kUpright };

// The held item's extruded sprite for item `id` (an ItemRegistry id >=
// FIRST_ITEM_ID) and sheet `frame` (-1 or 0 for a plain sprite), built once from the
// item's own PNG alpha -- cropped to the cell for a sheet -- by
// `core/viewmodel_meshes.cpp`'s build_sprite_mesh and cached per (id, frame). Null
// when the id is not an item or its art cannot be read.
const std::vector<float>* item_vertices(int32_t id, int32_t frame, SpriteTurn turn);

// The held block's mesh for a block id: "" (full cube -> the caller's cube), or the
// packed shaped mesh for the block's `block_definitions.json` "shape" after the game's
// `stair/* -> stair/e` viewmodel remap, built from `block_shapes.json`'s
// selection_boxes by build_box_mesh and cached per remapped shape key.
const std::vector<float>* shaped_vertices(int32_t block_id);

} // namespace viewmodel_rig
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_VIEWMODEL_RIG_HPP
