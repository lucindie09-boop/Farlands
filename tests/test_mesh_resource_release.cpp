// The three geometry-dropping branches -- all-air, buried, and an empty mesh --
// share release_mesh_resources(). test_mesh_builder's last-block case pins the
// state that opens the all-air branch, but the free itself needs a
// RenderingServer there. This build has none, so the release takes injected
// callbacks and the test records what it was handed.
//
// Two callbacks, two handle types: since the render handle swap a chunk's mesh
// and its instance are different kinds of handle (render::MeshHandle,
// render::DrawableHandle), so the two local types here are distinct on purpose.
// If the signature ever goes back to one free function, these cases stop
// compiling, which is the reminder that production would too.
#include "doctest.h"

#include "mesh/mesh_resource_release.hpp"

using VoxelEngine::release_mesh_resources;

namespace {

struct MeshHandle {
    int id = 0;
    [[nodiscard]] bool is_valid() const { return id != 0; }
};

struct DrawableHandle {
    int id = 0;
    [[nodiscard]] bool is_valid() const { return id != 0; }
};

struct Frees {
    int meshes = 0;
    int drawables = 0;
};

// What a caller passes: one free per handle kind.
template <typename FreesRef>
auto free_mesh(FreesRef frees) {
    return [frees](MeshHandle handle) {
        (void)handle;
        ++frees->meshes;
    };
}

template <typename FreesRef>
auto free_drawable(FreesRef frees) {
    return [frees](DrawableHandle handle) {
        (void)handle;
        ++frees->drawables;
    };
}

} // namespace

TEST_CASE("release frees both mesh and instance and clears the handles") {
    MeshHandle mesh;
    mesh.id = 7;
    DrawableHandle instance;
    instance.id = 9;
    Frees frees;
    const int freed = release_mesh_resources(mesh, instance, free_mesh(&frees), free_drawable(&frees));
    CHECK(freed == 2);
    CHECK(frees.meshes == 1);
    CHECK(frees.drawables == 1);
    // The order is deliberately not pinned here: freeing the instance first may
    // be cheaper in Godot (the mesh would have no dependents to notify), but
    // that has not been measured. This test only requires both to be released.
    CHECK_FALSE(mesh.is_valid());
    CHECK_FALSE(instance.is_valid());
}

TEST_CASE("release of an already-empty chunk frees nothing") {
    MeshHandle mesh;
    DrawableHandle instance;
    Frees frees;
    const int freed = release_mesh_resources(mesh, instance, free_mesh(&frees), free_drawable(&frees));
    CHECK(freed == 0);
    CHECK(frees.meshes == 0);
    CHECK(frees.drawables == 0);
}

TEST_CASE("release frees only the handle that is still valid") {
    MeshHandle mesh;
    mesh.id = 3;
    DrawableHandle instance;
    Frees frees;
    const int freed = release_mesh_resources(mesh, instance, free_mesh(&frees), free_drawable(&frees));
    CHECK(freed == 1);
    CHECK(frees.meshes == 1);
    CHECK(frees.drawables == 0);
    CHECK_FALSE(mesh.is_valid());
    CHECK_FALSE(instance.is_valid());
}
