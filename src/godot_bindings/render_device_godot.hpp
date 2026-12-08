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
// Threading: FRAME THREAD ONLY, and the device enforces it. The table is a plain
// vector the frame thread grows, so a worker reading it would race a reallocation;
// an earlier draft of this comment claimed the table was frame-thread-only while
// the interface allowed any thread, and a worker would have hit exactly that. A
// debug build aborts on a call from another thread (`check_thread`). Region upload
// keeps its direct server calls, from its worker, until it moves to the frame
// thread in its own commit.

#include "render/render_device.hpp"

#include <godot_cpp/variant/rid.hpp>

#include <cstdint>
#include <thread>
#include <unordered_map>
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

    // The engine measures render time PER VIEWPORT, so the backend needs one. A
    // debug screen that owns a viewport hands it over and gets real numbers; with
    // none set, frame_timing reports the struct it was given rather than a zero
    // that looks like a measurement.
    void set_viewport(godot::RID viewport);

    // -- materials ---------------------------------------------------------
    // A MaterialId is an index into this registry, not an RID: godot-cpp's `get_id()`
    // goes out and there is no public way back in, so rebuilding an RID from a
    // uint64 means depending on the type's layout. Registration is idempotent per
    // RID, so a call site registers its ShaderMaterial once and keeps the id.
    [[nodiscard]] render::MaterialId material_id(const godot::RID& material);
    // The seam's opaque form of the same call: `backend_material` is a
    // `const godot::RID*`, which is what a call site inside the mesh path has
    // (it holds a ShaderMaterial, not a MaterialId).
    render::MaterialId register_material(const void* backend_material) override {
        if (backend_material == nullptr) return render::kInvalidMaterial;
        return material_id(*static_cast<const godot::RID*>(backend_material));
    }

    // -- migration bridge ---------------------------------------------------
    // Call sites that have not moved yet hold the engine's RID in structures the
    // rest of the tree shares. These two let a migrated creation feed an
    // unmigrated reader without converting everything at once, and they are
    // expected to disappear as the call sites move. Nothing outside this
    // translation unit and the migration should use them.
    [[nodiscard]] godot::RID mesh_rid(render::MeshHandle mesh) const;
    [[nodiscard]] godot::RID drawable_rid(render::DrawableHandle drawable) const;

    // Points the device at a world. Every drawable it already holds is re-pointed
    // too, so no caller has to hold an RID just to move an instance to a new
    // scenario (a scene reload carries chunks over).
    void set_scenario(godot::RID scenario);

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
        // The surface count is kept here, not asked of the server twice per
        // surface: add_surface's return value is the caller's surface index, and
        // two extra engine queries on the chunk-upload path are two queries too
        // many (and can block under a threaded renderer).
        uint32_t surfaces = 0;
        bool live = false;
    };

    [[nodiscard]] const Slot* find_mesh(render::MeshHandle mesh) const;
    [[nodiscard]] const Slot* find_drawable(render::DrawableHandle drawable) const;
    void check_thread() const;
    // Tells the engine whether to measure this viewport. Called when the flag
    // changes and when a viewport is first handed over, because either order has
    // to end with the engine measuring.
    void apply_timing_measurement();

    std::vector<Slot> meshes_;
    std::vector<Slot> drawables_;
    std::vector<uint32_t> mesh_free_;
    std::vector<uint32_t> drawable_free_;
    std::vector<godot::RID> materials_;
    std::unordered_map<int64_t, render::MaterialId> material_ids_;
    godot::RID scenario_;
    godot::RID viewport_;
    std::thread::id frame_thread_;
    render::FrameTiming timing_;
};

} // namespace VoxelEngine
