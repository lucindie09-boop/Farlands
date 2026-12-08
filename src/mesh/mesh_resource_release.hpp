#ifndef FARLANDS_MESH_RESOURCE_RELEASE_HPP
#define FARLANDS_MESH_RESOURCE_RELEASE_HPP

namespace VoxelEngine {

// Release a chunk's two GPU resources through the caller's free function and
// clear both handles, so "nothing of this chunk is on the GPU any more" is one
// operation instead of four lines repeated at every branch that drops geometry
// (all-air, buried, an empty mesh).
//
// The free function is a parameter, not a RenderingServer call, for two
// reasons: the standalone test build has no RenderingServer, and the branch
// that drops the geometry is worth pinning on its own rather than only through
// the state that opens it. In production the caller passes
// `[rs](RID rid) { rs->free_rid(rid); }`.
//
// A handle must default-construct invalid and expose `is_valid()`; both of the
// render seam's handles do. Returns how many handles were freed.
//
// Two free functions, not one: since the render handle swap a chunk's mesh and
// its instance are DIFFERENT handle types (render::MeshHandle and
// render::DrawableHandle), so a single `free_one` cannot take both. In production
// the caller passes a device that destroys each kind.
//
// The order is mesh then instance, matching the branches this replaced. Godot
// may make instance-first cheaper, since the mesh would then have no dependents
// to notify, but that is unmeasured; do not change the order without an arm of
// the release measurement, and do not let a unit test pin it as an optimum.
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

} // namespace VoxelEngine

#endif // FARLANDS_MESH_RESOURCE_RELEASE_HPP
