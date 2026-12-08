#include "mesh/mesh_manager.hpp"

#include "godot_bindings/convert.hpp"
#include "mesh/mesh_materials_godot.hpp"

#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/projection.hpp>
#include <godot_cpp/variant/rid.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace VoxelEngine {

// ---------------------------------------------------------------------------
// The engine seam of the mesh manager.
//
// Everything below the seam -- the dirty queue, the worker dispatch, the rebuild
// decision, the upload to the device -- is engine-free: no `godot_cpp` include,
// no `godot::` name, and it links into a build with no Godot in it. What was left
// naming an engine type was one thing only: resolving the two ShaderMaterials a
// chunk is drawn with into the device's material ids, which is what this file
// does, once per frame rather than once per surface.
//
// It is a file of its own rather than a static helper in mesh_manager_upload.cpp
// so that the coupling is one translation unit that a second renderer can simply
// not compile, rather than an include buried in the upload path.
// ---------------------------------------------------------------------------
MeshSurfaceMaterials resolve_surface_materials(
    render::RenderDevice* device, const godot::Ref<godot::ShaderMaterial>& solid,
    const godot::Ref<godot::ShaderMaterial>& water) {
    MeshSurfaceMaterials out;
    if (device == nullptr) return out;
    if (solid.is_valid()) {
        // A local copy of the RID: register_material takes a pointer to the
        // backend's material object and the device keeps the id, not the pointer.
        const godot::RID rid = solid->get_rid();
        out.solid = device->register_material(&rid);
    }
    if (water.is_valid()) {
        const godot::RID rid = water->get_rid();
        out.water = device->register_material(&rid);
    }
    return out;
}

void MeshManager::process_completed_meshes(uint64_t epoch, double budget_ms, int32_t max_uploads,
                                           const godot::Ref<godot::ShaderMaterial>& material,
                                           const godot::Ref<godot::ShaderMaterial>& water_material) {
    process_completed_meshes(epoch, budget_ms, max_uploads,
                             resolve_surface_materials(render_device(), material, water_material));
}

// ---------------------------------------------------------------------------
// The far-hole diagnostic and the region spike's report: engine values in, a
// core camera and a plain struct through the seam, engine values out again.
// ---------------------------------------------------------------------------

VisibleFarHoles MeshManager::visible_far_holes(const godot::Vector3& eye) const {
    // The eye-only form: no projection, so the screen pass is off (a zero
    // viewport fails the >= 1 test) and only the ray occlusion runs.
    FarHoleCamera camera;
    camera.eye = convert::to_farlands(eye);
    // Identity projection and view, and the view's translation undone, so this is
    // the same camera the old `Transform3D` with an origin and nothing else was.
    camera.view_origin = farlands::Vec3{-camera.eye.x, -camera.eye.y, -camera.eye.z};
    camera.projection.columns[0] = farlands::Vec4{1.0f, 0.0f, 0.0f, 0.0f};
    camera.projection.columns[1] = farlands::Vec4{0.0f, 1.0f, 0.0f, 0.0f};
    camera.projection.columns[2] = farlands::Vec4{0.0f, 0.0f, 1.0f, 0.0f};
    camera.projection.columns[3] = farlands::Vec4{0.0f, 0.0f, 0.0f, 1.0f};
    camera.projection_inverse = camera.projection;
    return visible_far_holes(camera);
}

VisibleFarHoles MeshManager::visible_far_holes(const godot::Transform3D& camera,
                                               const godot::Projection& projection,
                                               const godot::Vector2& viewport) const {
    FarHoleCamera out;
    out.eye = convert::to_farlands(camera.origin);
    out.origin = convert::to_farlands(camera.origin);
    out.basis = convert::to_farlands(camera.basis);
    // The inverse is the engine's: it is what the reported numbers were measured
    // against, and `Mat4` deliberately holds the result rather than computing it.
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
    return visible_far_holes(out);
}

godot::Dictionary MeshManager::get_region_spike_stats() const {
    const RegionSpikeStats stats = region_spike_stats();
    // The key list is the interface GDScript reads (probe_start_fill.gd), so the
    // names, the integer/float split and the millisecond units are all unchanged.
    godot::Dictionary out;
    out["regions"] = static_cast<int64_t>(stats.regions);
    out["regions_seen"] = static_cast<int64_t>(stats.regions_seen);
    out["max_members"] = static_cast<int64_t>(stats.max_members);
    out["chunks"] = static_cast<int64_t>(stats.chunks);
    out["bytes"] = static_cast<int64_t>(stats.bytes);
    out["vertices"] = static_cast<int64_t>(stats.vertices);
    out["snapshot_ms"] = stats.snapshot_ms;
    out["wait_total_ms"] = stats.wait_total_ms;
    out["wait_max_ms"] = stats.wait_max_ms;
    out["hold_total_ms"] = stats.hold_total_ms;
    out["hold_max_ms"] = stats.hold_max_ms;
    out["mesh_ms"] = stats.mesh_ms;
    out["mesh_max_ms"] = stats.mesh_max_ms;
    return out;
}

} // namespace VoxelEngine
