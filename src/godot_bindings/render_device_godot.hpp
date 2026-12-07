#pragma once

// The engine-side backend for the render seam (render/render_device.hpp).
//
// This is the only file in the tree that turns a MeshHandle or a DrawableHandle
// into a RenderingServer call, which is the point of the seam: the chunk and LOD
// code above it names handles and layout, never `RID`, `ArrayMesh` or the server.
//
// The slot table is the whole design. A handle is index + generation, and the
// table holds the engine's RID for that slot. Freeing bumps the generation and
// returns the slot to the free list, so a stale copy of a handle -- a neighbour
// rebuild holding one while its owner frees and the slot is reused -- is dropped
// instead of freeing somebody else's mesh. Godot's own RID lifetime does the same
// job internally; keeping index+generation means the seam does not depend on the
// engine to do it, which is what lets the stub obey the same contract.
//
// Threading: every method may be called from any thread today, because the
// interface says so (see its threading note) and region upload still calls the
// server from a worker. The table itself is only touched from the frame thread in
// that arrangement -- creation, binding and freeing are all frame-thread -- and
// `flush()` is empty because the engine submits when it draws.

#include "render/render_device.hpp"

#include <godot_cpp/variant/rid.hpp>

#include <cstdint>
#include <vector>

namespace VoxelEngine {

class GodotRenderDevice final : public render::RenderDevice, public render::RenderStats {
public:
    // `scenario` is the world the instances belong to (LodGrid's scenario RID).
    // It is the backend's job to set it, so no call site says "set scenario".
    explicit GodotRenderDevice(godot::RID scenario = godot::RID());
    ~GodotRenderDevice() override;

    GodotRenderDevice(const GodotRenderDevice&) = delete;
    GodotRenderDevice& operator=(const GodotRenderDevice&) = delete;

    // -- RenderDevice: lifetime -------------------------------------------
    render::MeshHandle create_mesh() override;
    render::DrawableHandle create_drawable() override;
    void destroy_mesh(render::MeshHandle mesh) override;
    void destroy_drawable(render::DrawableHandle drawable) override;

    // -- RenderDevice: mesh -----------------------------------------------
    uint32_t add_surface(render::MeshHandle mesh, const render::SurfaceView& surface) override;
    void set_surface_material(render::MeshHandle mesh, uint32_t surface,
                              render::MaterialId material) override;
    void set_mesh_bounds(render::MeshHandle mesh, const render::Bounds& bounds) override;
    [[nodiscard]] uint32_t surface_count(render::MeshHandle mesh) const override;
    void clear_mesh(render::MeshHandle mesh) override;

    // -- RenderDevice: drawable -------------------------------------------
    void set_drawable_mesh(render::DrawableHandle drawable, render::MeshHandle mesh) override;
    void set_drawable_visible(render::DrawableHandle drawable, bool visible) override;
    void set_drawable_transform(render::DrawableHandle drawable,
                               const float transform[16]) override;
    void set_drawable_bounds(render::DrawableHandle drawable, const render::Bounds& bounds) override;
    void set_drawable_cast_shadows(render::DrawableHandle drawable, bool cast) override;

    // Empty on purpose: the engine submits when it draws. A deferred backend
    // would drain its upload queue here.
    void flush() override {}

    // -- RenderStats -------------------------------------------------------
    void set_timing_enabled(bool enabled) override;
    [[nodiscard]] render::FrameTiming frame_timing() const override;
    [[nodiscard]] render::DeviceInfo device_info() const override;

    // -- migration bridge ---------------------------------------------------
    // Call sites that have not moved yet hold the engine's RID in structures the
    // rest of the tree shares. These two let a migrated creation feed an
    // unmigrated reader without converting everything at once, and they are
    // expected to disappear as the call sites move. Nothing outside this
    // translation unit and the migration should use them.
    [[nodiscard]] godot::RID mesh_rid(render::MeshHandle mesh) const;
    [[nodiscard]] godot::RID drawable_rid(render::DrawableHandle drawable) const;

    void set_scenario(godot::RID scenario) { scenario_ = scenario; }

    // -- leak check --------------------------------------------------------
    // The engine side's answer to the stub's counter: a live handle that was
    // never freed is a mesh or instance the engine still holds. Every test that
    // drives this device asserts zero, and so does the mesh manager's own
    // teardown while the seam is being wired.
    [[nodiscard]] uint32_t live_meshes() const;
    [[nodiscard]] uint32_t live_drawables() const;
    [[nodiscard]] bool no_live_handles() const { return live_meshes() == 0 && live_drawables() == 0; }

private:
    struct Slot {
        godot::RID rid;
        uint32_t generation = 0;
        bool live = false;
    };

    [[nodiscard]] const Slot* find_mesh(render::MeshHandle mesh) const;
    [[nodiscard]] const Slot* find_drawable(render::DrawableHandle drawable) const;

    std::vector<Slot> meshes_;
    std::vector<Slot> drawables_;
    std::vector<uint32_t> mesh_free_;
    std::vector<uint32_t> drawable_free_;
    godot::RID scenario_;
    render::FrameTiming timing_;
};

} // namespace VoxelEngine
