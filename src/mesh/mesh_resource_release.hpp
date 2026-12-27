#ifndef FARLANDS_MESH_RESOURCE_RELEASE_HPP
#define FARLANDS_MESH_RESOURCE_RELEASE_HPP

namespace VoxelEngine {

// Release a chunk's two GPU resources through the caller's free function and
// clear both handles, so "nothing of this chunk is on the GPU any more" is one
// operation instead of four lines repeated at every branch that drops geometry
// (all-air, buried, an empty mesh).
//
// The free function is a parameter, not a device call, for two
// reasons: the standalone test build has no render device, and the branch
// that drops the geometry is worth pinning on its own rather than only through
// the state that opens it. In production the caller passes
// `[device](render::MeshHandle h) { device->destroy_mesh(h); }` and its
// drawable twin.
//
// A handle must default-construct invalid and expose `is_valid()`; both of the
// render seam's handles do. Returns how many handles were freed.
//
// Two free functions, not one: since the render handle swap a chunk's mesh and
// its instance are DIFFERENT handle types (render::MeshHandle and
// render::DrawableHandle), so a single `free_one` cannot take both. In production
// the caller passes a device that destroys each kind.
//
// The order is mesh then instance, matching the branches this replaced.
// Instance-first might be cheaper -- the mesh would then have no dependents
// to notify -- but that is unmeasured; do not change the order without an arm of
// the release measurement, and do not let a unit test pin it as an optimum.
// The handles are taken by non-const reference, so the caller's copies really are
// cleared: freeing the GPU resource and forgetting the handle are one step, and a
// branch that runs twice cannot free the same handle twice. The chunk's accessors
// return by value, so a production caller uses the overload below, which reads
// the handles into locals, releases them, and writes the cleared ones back.
// (A `const&` parameter cannot clear anything, and a by-value one silently leaves
// the chunk thinking it still has geometry -- `test_mesh_resource_release` is
// what caught that.)
template <typename MeshHandle, typename DrawableHandle, typename FreeMesh,
          typename FreeDrawable>
inline int release_mesh_resources(MeshHandle& mesh, DrawableHandle& instance,
                                  FreeMesh&& free_mesh, FreeDrawable&& free_instance) {
    int freed = 0;
    if (mesh.is_valid()) {
        free_mesh(mesh);
        mesh = MeshHandle();
        ++freed;
    }
    if (instance.is_valid()) {
        free_instance(instance);
        instance = DrawableHandle();
        ++freed;
    }
    return freed;
}

// The form every production caller uses: `ChunkRenderData` exposes `mesh()` and
// `instance()` by value and `set_mesh()` / `set_instance()`, so releasing its
// handles means reading them out, releasing, and writing the cleared pair back.
template <typename RenderData, typename FreeMesh, typename FreeDrawable>
inline int release_mesh_resources(RenderData& data, FreeMesh&& free_mesh, FreeDrawable&& free_instance) {
    auto mesh = data.mesh();
    auto instance = data.instance();
    const int freed = release_mesh_resources(mesh, instance, free_mesh, free_instance);
    data.set_mesh(mesh);
    data.set_instance(instance);
    return freed;
}

} // namespace VoxelEngine

#endif // FARLANDS_MESH_RESOURCE_RELEASE_HPP
