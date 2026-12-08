#ifndef FARLANDS_MESH_MATERIALS_GODOT_HPP
#define FARLANDS_MESH_MATERIALS_GODOT_HPP

// The engine side of the mesh material seam.
//
// `mesh_surface_materials.hpp` says what a chunk is drawn with: two
// `render::MaterialId`s. Turning the ShaderMaterials the game holds into those
// ids needs both the engine's material type and the device that registered them,
// so it lives here and is defined in `mesh_manager_binding.cpp` -- the one file a
// build with no Godot in it simply does not compile.

#include "mesh/mesh_surface_materials.hpp"

#include <godot_cpp/classes/shader_material.hpp>

namespace VoxelEngine {

namespace render {
class RenderDevice;
}

// Resolve the solid and water materials into the device's ids. A null device, or
// an invalid material, yields `render::kInvalidMaterial` for that surface rather
// than registering anything.
[[nodiscard]] MeshSurfaceMaterials resolve_surface_materials(
    render::RenderDevice* device,
    const godot::Ref<godot::ShaderMaterial>& solid,
    const godot::Ref<godot::ShaderMaterial>& water);

} // namespace VoxelEngine

#endif // FARLANDS_MESH_MATERIALS_GODOT_HPP
