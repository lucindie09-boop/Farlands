#include "mesh/mesh_manager.hpp"

#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/rid.hpp>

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
namespace {

[[nodiscard]] MeshSurfaceMaterials resolve_materials(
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

} // namespace

void MeshManager::process_completed_meshes(uint64_t epoch, double budget_ms, int32_t max_uploads,
                                           const godot::Ref<godot::ShaderMaterial>& material,
                                           const godot::Ref<godot::ShaderMaterial>& water_material) {
    process_completed_meshes(epoch, budget_ms, max_uploads,
                             resolve_materials(render_device(), material, water_material));
}

} // namespace VoxelEngine
