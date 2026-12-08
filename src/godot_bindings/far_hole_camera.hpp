#ifndef FARLANDS_GODOT_BINDINGS_FAR_HOLE_CAMERA_HPP
#define FARLANDS_GODOT_BINDINGS_FAR_HOLE_CAMERA_HPP

// The engine's camera -> the mesh layer's camera struct, in one place.
//
// `MeshManager` and the controller both want a `FarHoleCamera`, and both are handed the
// camera the engine has: a `Transform3D`, a `Projection` and a viewport size. The three
// conversions are the engine's to make (the inverse transform and the inverse projection
// are computed by it, which is what the reported numbers were measured against), so they
// live here rather than in the engine, which takes the struct.
//
// Header-only and inline: two translation units include it.

#include "godot_bindings/convert.hpp"
#include "mesh/mesh_far_holes.hpp"

#include <godot_cpp/variant/projection.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/basis.hpp>

namespace VoxelEngine {

[[nodiscard]] inline FarHoleCamera far_hole_camera_from(const godot::Transform3D& camera,
                                                       const godot::Projection& projection,
                                                       const godot::Vector2& viewport) {
    FarHoleCamera out;
    out.eye = convert::to_farlands(camera.origin);
    out.origin = convert::to_farlands(camera.origin);
    out.basis = convert::to_farlands(camera.basis);
    const godot::Transform3D view = camera.affine_inverse();
    out.view_basis = convert::to_farlands(view.basis);
    out.view_origin = convert::to_farlands(view.origin);
    const godot::Projection inverse = projection.inverse();
    for (int column = 0; column < 4; ++column) {
        out.projection.columns[column] = convert::to_farlands(projection.columns[column]);
        out.projection_inverse.columns[column] = convert::to_farlands(inverse.columns[column]);
    }
    out.orthogonal = projection.is_orthogonal();
    out.viewport = convert::to_farlands(viewport);
    return out;
}

} // namespace VoxelEngine

#endif // FARLANDS_GODOT_BINDINGS_FAR_HOLE_CAMERA_HPP
