#ifndef FARLANDS_ITEM_BODY_STATE_HPP
#define FARLANDS_ITEM_BODY_STATE_HPP

#include "core/base_types.hpp"

#include <cstdint>

// The rigid bodies of the dropped items, as the native physics reads and writes
// them: a table of SHAPES (a body's boxes and surface points, which never move
// while the item is in the world) and parallel arrays of STATE (where every body
// is and how it is moving, which changes every substep).
//
// Both halves of an item's substep work on exactly these -- the world step
// (engine/item_body_solver.hpp) and the pair solve (engine/item_pair_solver.hpp)
// -- so a body is gathered and read back once per substep and nothing is copied
// between the halves. The caller owns all of it; the solvers only read and write
// through the pointers.
//
// The vectors are the core's (core/base_types.hpp), whose fields are named as the
// engine names them, so this header and both solvers build with no Godot header
// at all. The engine's own vectors stop at the caller that gathers the arrays:
// godot_bindings/chunk_manager_item_physics.cpp copies the caller's
// Packed*Array data in and the results back out, which is the boundary and the
// only place either spelling appears.

namespace VoxelEngine {

// The shape of every body a pass may touch, flattened. A body names its shape by
// row; a row owns the body's boxes (the exact guard and the push-out) and its
// surface points (the impulses, the turning and the friction).
struct ItemShapeTable {
    // Box i of shape s is at [box_start[s] + i], in the body's own space.
    const farlands::Vec3* box_offsets = nullptr;  // from the body's origin
    const farlands::Vec3* box_halves = nullptr;
    const int32_t* box_start = nullptr;
    const int32_t* box_count = nullptr;
    // Point i of shape s is at [point_start[s] + i], in the body's own space.
    const farlands::Vec3* points = nullptr;
    const int32_t* point_start = nullptr;
    const int32_t* point_count = nullptr;
    int32_t shape_count = 0;
};

// The bodies of one substep, in parallel arrays. Everything is read and written
// in place; the last four are outputs:
//   * touched  -- took part in an overlapping pair this substep, so it is
//     resting against something and may come to rest;
//   * woken    -- was a sleeping body the pair solve woke;
//   * grounded -- touches the WORLD (the pair solve sets it for a pair contact
//     too, as the GDScript it replaces did);
//   * rest     -- seconds it has been slow and touching, in and out: the caller
//     keeps it between substeps, the settle reads it.
// An output array may be left null by a caller that does not want it, so a
// solver writes one only after checking it.
struct ItemBodies {
    farlands::Vec3* positions = nullptr;
    farlands::Vec4* rotations = nullptr;  // quaternion (x, y, z, w)
    farlands::Vec3* velocities = nullptr;
    farlands::Vec3* spins = nullptr;
    const farlands::Vec3* inertia = nullptr;  // diagonal tensor, body space
    const float* reach = nullptr;             // broad-phase radius, from the origin
    const int32_t* shapes = nullptr;          // row in the shape table
    uint8_t* asleep = nullptr;                // in and out
    float* rest = nullptr;                    // in and out
    uint8_t* touched = nullptr;               // out
    uint8_t* woken = nullptr;                 // out
    uint8_t* grounded = nullptr;              // out
    int32_t count = 0;
};

// The body's rotation, as the basis its own space is turned by. The quaternion
// is the same one the node carries.
inline farlands::Mat3 item_basis_of(const farlands::Vec4& rotation) {
    return farlands::Mat3::from_quat(
        farlands::Quat{rotation.x, rotation.y, rotation.z, rotation.w});
}

inline farlands::Vec4 item_rotation_of(const farlands::Quat& q) {
    return farlands::Vec4{q.x, q.y, q.z, q.w};
}

// A body's inverse inertia, applied to a world-space vector: the tensor is
// diagonal in the body's own space, so the vector is turned in, divided per
// axis, and turned back out. The same as `basis * diag(1/inertia) * basis^T * v`,
// with two transforms instead of two matrix products.
//
// A Mat3's x/y/z are its columns, so `transposed.xform` is the same pair of
// transforms as `basis^T * v`; the division is per axis in the body's space.
inline farlands::Vec3 item_inertia_xform(const farlands::Mat3& basis,
                                         const farlands::Mat3& transposed,
                                         const farlands::Vec3& inertia,
                                         const farlands::Vec3& v) {
    const farlands::Vec3 local = transposed.xform(v);
    return basis.xform(farlands::Vec3{local.x / inertia.x, local.y / inertia.y,
                                      local.z / inertia.z});
}

} // namespace VoxelEngine

#endif // FARLANDS_ITEM_BODY_STATE_HPP
