#pragma once

// The two materials a chunk surface is drawn with, in the form the device speaks.
//
// The mesh manager used to take `godot::Ref<godot::ShaderMaterial>` everywhere it
// uploaded, which put an engine type in the middle of a path that is otherwise
// engine-free: the device it uploads through is `render::RenderDevice`, and a
// material is already a `render::MaterialId` there. Resolving the material object
// into that id is the engine's job, done once at the seam
// (mesh_manager_binding.cpp); below the seam the upload only carries the id.

#include "render/render_device.hpp"

namespace VoxelEngine {

struct MeshSurfaceMaterials {
    render::MaterialId solid = render::kInvalidMaterial;
    render::MaterialId water = render::kInvalidMaterial;
};

} // namespace VoxelEngine
