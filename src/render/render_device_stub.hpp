#ifndef FARLANDS_RENDER_DEVICE_STUB_HPP
#define FARLANDS_RENDER_DEVICE_STUB_HPP
// A RenderDevice that draws nothing and remembers everything.
//
// Why a stub rather than a mock framework: the mesh manager's bugs are ordering
// bugs -- a mesh freed before its drawable is rebound, an upload that skips the
// dedup, a region published with no surface (the loading flash the region upload
// comment describes). Those are questions about the SEQUENCE of calls, so the stub
// keeps an ordered log and answers handle liveness honestly, including the
// generations a stale copy has to be rejected by. The existing release test
// already pins release_mesh_resources with a hand-written fake; this is that same
// kind of fake, one level up, so the whole manager can run with no engine.
//
// Not recorded: surface_count, which is answered from the stub's own state, and
// the timing setters, which are configuration rather than draw work.

#include "render/render_device.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace VoxelEngine {
namespace render {

enum class StubOp : uint8_t {
    kCreateMesh,
    kDestroyMesh,
    kCreateDrawable,
    kDestroyDrawable,
    kAddSurface,
    kSetSurfaceMaterial,
    kSetMeshBounds,
    kClearMesh,
    kSetDrawableMesh,
    kSetDrawableVisible,
    kSetDrawableTransform,
    kSetDrawableBounds,
    kSetDrawableCastShadows,
    kFlush,
};

struct StubCall {
    StubOp op = StubOp::kFlush;
    MeshHandle mesh;
    DrawableHandle drawable;
    uint32_t surface = 0;
    MaterialId material = kInvalidMaterial;
    Bounds bounds;
    float transform[16] = {};
    bool flag = false;
    // The surface's byte pointers are NOT copied: a test that wants the bytes
    // copies them itself while the call is on the stack, which is also the
    // backend's contract.
    uint32_t vertex_count = 0;
    uint32_t vertex_stride = 0;
    uint32_t index_count = 0;
    uint32_t attribute_count = 0;
};

class RecordingRenderDevice final : public RenderDevice, public RenderStats {
public:
    // -- the log ----------------------------------------------------------
    const std::vector<StubCall>& calls() const { return calls_; }
    std::size_t count(StubOp op) const {
        std::size_t n = 0;
        for (const StubCall& call : calls_) {
            if (call.op == op) ++n;
        }
        return n;
    }
    // The most recent call of one kind, or null. Pointers stay valid until the
    // log is cleared, and a later record may reallocate, so read it immediately.
    const StubCall* last(StubOp op) const {
        for (auto it = calls_.rbegin(); it != calls_.rend(); ++it) {
            if (it->op == op) return &*it;
        }
        return nullptr;
    }
    void clear_calls() { calls_.clear(); }

    // -- what the stub believes about the GPU -----------------------------
    bool mesh_alive(MeshHandle mesh) const {
        return mesh.is_valid() && mesh.index < mesh_generations_.size() &&
               mesh_generations_[mesh.index] == mesh.generation;
    }
    bool drawable_alive(DrawableHandle drawable) const {
        return drawable.is_valid() && drawable.index < drawable_generations_.size() &&
               drawable_generations_[drawable.index] == drawable.generation;
    }
    // Leaks. Every test that drives a device should end with these two at zero,
    // because the interface frees explicitly and nothing else will notice a
    // forgotten handle: there is no owning wrapper to free it on the way out.
    uint32_t live_meshes() const { return live_meshes_; }
    uint32_t live_drawables() const { return live_drawables_; }
    bool no_live_handles() const { return live_meshes_ == 0 && live_drawables_ == 0; }

    // -- RenderDevice -----------------------------------------------------
    MeshHandle create_mesh() override {
        const uint32_t slot = acquire(mesh_generations_, mesh_free_);
        surface_counts_.resize(mesh_generations_.size(), 0);
        const MeshHandle handle{slot, mesh_generations_[slot]};
        ++live_meshes_;
        push(StubOp::kCreateMesh).mesh = handle;
        return handle;
    }

    DrawableHandle create_drawable() override {
        const uint32_t slot = acquire(drawable_generations_, drawable_free_);
        const DrawableHandle handle{slot, drawable_generations_[slot]};
        ++live_drawables_;
        push(StubOp::kCreateDrawable).drawable = handle;
        return handle;
    }

    void destroy_mesh(MeshHandle mesh) override {
        StubCall& call = push(StubOp::kDestroyMesh);
        call.mesh = mesh;
        if (!mesh_alive(mesh)) return;  // a stale generation is dropped, not freed
        ++mesh_generations_[mesh.index];
        mesh_free_.push_back(mesh.index);
        surface_counts_[mesh.index] = 0;
        --live_meshes_;
    }

    void destroy_drawable(DrawableHandle drawable) override {
        StubCall& call = push(StubOp::kDestroyDrawable);
        call.drawable = drawable;
        if (!drawable_alive(drawable)) return;
        ++drawable_generations_[drawable.index];
        drawable_free_.push_back(drawable.index);
        --live_drawables_;
    }

    uint32_t add_surface(MeshHandle mesh, const SurfaceView& surface) override {
        StubCall& call = push(StubOp::kAddSurface);
        call.mesh = mesh;
        const bool has_stream = surface.streams != nullptr && surface.stream_count > 0;
        call.vertex_count = has_stream ? surface.streams[0].count : 0;
        call.vertex_stride = has_stream ? surface.streams[0].stride : 0;
        call.index_count = surface.index_count;
        call.attribute_count = surface.stream_count;
        if (!mesh_alive(mesh)) return UINT32_MAX;
        return surface_counts_[mesh.index]++;
    }

    void set_surface_material(MeshHandle mesh, uint32_t surface, MaterialId material) override {
        StubCall& call = push(StubOp::kSetSurfaceMaterial);
        call.mesh = mesh;
        call.surface = surface;
        call.material = material;
    }

    void set_mesh_bounds(MeshHandle mesh, const Bounds& bounds) override {
        StubCall& call = push(StubOp::kSetMeshBounds);
        call.mesh = mesh;
        call.bounds = bounds;
    }

    uint32_t surface_count(MeshHandle mesh) const override {
        if (!mesh_alive(mesh)) return 0;
        return surface_counts_[mesh.index];
    }

    void clear_mesh(MeshHandle mesh) override {
        StubCall& call = push(StubOp::kClearMesh);
        call.mesh = mesh;
        if (mesh_alive(mesh)) surface_counts_[mesh.index] = 0;
    }

    void set_drawable_mesh(DrawableHandle drawable, MeshHandle mesh) override {
        StubCall& call = push(StubOp::kSetDrawableMesh);
        call.drawable = drawable;
        call.mesh = mesh;
    }

    void set_drawable_visible(DrawableHandle drawable, bool visible) override {
        StubCall& call = push(StubOp::kSetDrawableVisible);
        call.drawable = drawable;
        call.flag = visible;
    }

    void set_drawable_transform(DrawableHandle drawable, const float transform[16]) override {
        StubCall& call = push(StubOp::kSetDrawableTransform);
        call.drawable = drawable;
        for (int i = 0; i < 16; ++i) call.transform[i] = transform[i];
    }

    void set_drawable_bounds(DrawableHandle drawable, const Bounds& bounds) override {
        StubCall& call = push(StubOp::kSetDrawableBounds);
        call.drawable = drawable;
        call.bounds = bounds;
    }

    void set_drawable_cast_shadows(DrawableHandle drawable, bool cast) override {
        StubCall& call = push(StubOp::kSetDrawableCastShadows);
        call.drawable = drawable;
        call.flag = cast;
    }

    void flush() override { push(StubOp::kFlush); }

    // -- RenderStats ------------------------------------------------------
    void set_timing_enabled(bool enabled) override { timing_.enabled = enabled; }
    FrameTiming frame_timing() const override { return timing_; }
    DeviceInfo device_info() const override { return info_; }

    void set_expected_timing(const FrameTiming& timing) { timing_ = timing; }
    void set_expected_device_info(const DeviceInfo& info) { info_ = info; }

private:
    static uint32_t acquire(std::vector<uint32_t>& generations, std::vector<uint32_t>& freed) {
        if (!freed.empty()) {
            const uint32_t slot = freed.back();
            freed.pop_back();
            return slot;
        }
        // Slot 0 is the invalid handle, so the first real slot is 1 and its
        // generation starts at 1: an all-zero handle never matches a live one.
        generations.push_back(1);
        return static_cast<uint32_t>(generations.size() - 1);
    }

    StubCall& push(StubOp op) {
        calls_.push_back(StubCall{});
        calls_.back().op = op;
        return calls_.back();
    }

    std::vector<StubCall> calls_;
    std::vector<uint32_t> mesh_generations_{0};
    std::vector<uint32_t> mesh_free_;
    std::vector<uint32_t> surface_counts_{0};
    std::vector<uint32_t> drawable_generations_{0};
    std::vector<uint32_t> drawable_free_;
    // Live handle counts, so a test can prove nothing was forgotten. Explicit
    // free means nothing else would notice: there is no owner to run a destructor.
    uint32_t live_meshes_ = 0;
    uint32_t live_drawables_ = 0;
    FrameTiming timing_;
    DeviceInfo info_;
};

} // namespace render
} // namespace VoxelEngine

#endif // FARLANDS_RENDER_DEVICE_STUB_HPP
