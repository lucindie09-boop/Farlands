#ifndef FARLANDS_RENDER_DEVICE_HPP
#define FARLANDS_RENDER_DEVICE_HPP
// The seam between the engine-free world code and whatever draws it.
//
// Only one part of this tree drives a renderer directly: the chunk and LOD path,
// measured at 82 RenderingServer call sites over 22 methods, concentrated in
// mesh_manager_upload.cpp (18), mesh_manager_region_upload.cpp (13),
// mesh_manager.cpp (11), mesh_manager_far.cpp (9) and lod_grid_upload.cpp (8),
// with the RIDs handed on from lod_grid.cpp, mesh_manager_lifecycle.cpp,
// chunk_world_edits.cpp and mesh_resource_release.hpp. Everything else in the game
// -- viewmodels, mobs, UI, the effect stack -- draws through nodes and
// ShaderMaterial and is not this interface's problem. A narrow, measured surface
// is the kind worth a seam: it is also where occlusion culling has to live.
//
// Six decisions are settled here, and each one is settled by code that already
// exists rather than by preference:
//
//  1. Handles are index + generation, POD, and freed EXPLICITLY on the frame
//     thread. `free_rid` is the largest measured method (16 sites) and the
//     handle is copied into ChunkRenderData, moved between 26-neighbour rebuilds
//     and compared against what the GPU holds; an owning RAII type would free on
//     a copy, which is the bug this tree already fixed once by making
//     release_mesh_resources take an explicit free function.
//  2. Workers build CPU bytes and nothing else. Today three upload files call
//     mesh_add_surface_from_arrays and mesh_surface_set_material from inside
//     thread_pool->fire_and_forget with their own `worker_rs`; a Vulkan backend
//     wants one submit thread, so the shape chosen here is "workers pack, the
//     frame thread creates, uploads, binds and frees".
//  3. A surface is raw bytes plus a layout, never Godot's Array. The chunk
//     surface is already 24 bytes per vertex in four attributes, and the mesher's
//     own CPU vertex carries fixed-point positions; a backend should be told the
//     layout, not handed a Variant.
//  4. The backend owns the scenario (the engine's world/instance pairing), so
//     instance_set_scenario and instance_set_base -- 6 sites each -- do not appear
//     here. A drawable is "a mesh, a transform and a visibility flag".
//  5. Viewport timing, frame setup time and the adapter name are a separate
//     interface. They are asked once by the debug screen and never by a draw.
//  6. Cast-shadows, 5 sites of instance_geometry_set_cast_shadows_setting, is one
//     bool on a drawable, default off (which is what every call site sets).
//
// Nothing here names the engine. A header that did could not be used by the
// standalone harness that is supposed to test the mesh manager with no engine at
// all, which is the second thing this seam buys.

#include <cstddef>
#include <cstdint>

namespace VoxelEngine {
namespace render {

// ---------------------------------------------------------------------------
// Handles
// ---------------------------------------------------------------------------
// Index 0 is never a live handle, so a default-constructed handle is invalid and
// an all-zero ChunkRenderData means "nothing on the GPU" without a second flag.
// The generation is what makes a stale copy harmless: a neighbour rebuild can
// hold one while the owner frees and the slot is reused, and a destroy through
// the old generation is dropped instead of freeing the new resource. That is the
// same failure Godot's RIDs prevent internally; keeping index+generation means we
// do not depend on the engine to get it.
//
// Deliberately trivial and copyable: these live inside std::unordered_map and
// std::vector in the mesh manager, are compared for "is this what the GPU holds",
// and outlive the call that made them.
struct MeshHandle {
    uint32_t index = 0;
    uint32_t generation = 0;

    bool is_valid() const { return index != 0; }
    bool operator==(const MeshHandle& other) const {
        return index == other.index && generation == other.generation;
    }
    bool operator!=(const MeshHandle& other) const { return !(*this == other); }
};

struct DrawableHandle {
    uint32_t index = 0;
    uint32_t generation = 0;

    bool is_valid() const { return index != 0; }
    bool operator==(const DrawableHandle& other) const {
        return index == other.index && generation == other.generation;
    }
    bool operator!=(const DrawableHandle& other) const { return !(*this == other); }
};

// A material is opaque to this header: the Godot backend passes the
// ShaderMaterial's RID straight through, and a future backend can pass an index
// into its own descriptor set. 0 means "no material", which is what a surface with
// no ShaderMaterial gets today.
using MaterialId = uint64_t;
inline constexpr MaterialId kInvalidMaterial = 0;

// Culling box, in the drawable's or the mesh's own space. Center plus half
// extents because that is the form the frustum test and the vertex-shader
// compensation both work in; the adapter converts to the engine's
// position+size AABB in one line.
struct Bounds {
    float center[3] = {0.0f, 0.0f, 0.0f};
    float half_extents[3] = {0.0f, 0.0f, 0.0f};
};

// ---------------------------------------------------------------------------
// Surface format
// ---------------------------------------------------------------------------
// A surface arrives as bytes the caller owns for the duration of the call. The
// backend copies what it needs before returning; nothing keeps the pointer.
//
// The chunk surface is 24 bytes per vertex, and has to stay 24: the vertex
// compression work took it there (-40% VRAM) and the mesher's own Vertex struct
// is built on it. What reaches the GPU today is four separate engine arrays whose
// sizes sum to the same 24 bytes; interleaved is the natural form for a backend
// and the adapter is a strided copy.
enum class AttributeFormat : uint8_t {
    kFloat32x3,  // position
    kFloat32x2,
    kUnorm8x4,   // four 8-bit normalised channels
    kHalf2,      // two half floats, exact small integers survive
};

enum class AttributeUsage : uint8_t {
    kPosition,
    kLight,     // RGBA8: light_r, light_g, light_b, sky_light
    kMaterial,  // RGBA8: texture_index, ao, encoded normal, emissive_index
    kUv,
    kColor,
};

struct VertexAttribute {
    uint32_t offset = 0;
    AttributeFormat format = AttributeFormat::kFloat32x3;
    AttributeUsage usage = AttributeUsage::kPosition;
};

enum class IndexFormat : uint8_t { kUint16, kUint32 };

// One surface to add to a mesh. `index_bytes` may be null for a non-indexed
// surface (nothing in this tree builds one, but the type has to allow it).
struct SurfaceView {
    const void* vertex_bytes = nullptr;
    uint32_t vertex_count = 0;
    uint32_t vertex_stride = 0;
    const VertexAttribute* attributes = nullptr;
    uint32_t attribute_count = 0;
    const void* index_bytes = nullptr;
    uint32_t index_count = 0;
    IndexFormat index_format = IndexFormat::kUint32;
};

// What the chunk mesher emits, written down once so the adapter and the stub
// cannot disagree about it. The four attributes are the four engine arrays the
// upload builds today (ARRAY_VERTEX, CUSTOM0, CUSTOM1, CUSTOM2) in one stride.
inline constexpr uint32_t kChunkVertexStride = 24;
inline constexpr VertexAttribute kChunkSurfaceAttributes[] = {
    {0, AttributeFormat::kFloat32x3, AttributeUsage::kPosition},
    {12, AttributeFormat::kUnorm8x4, AttributeUsage::kLight},
    {16, AttributeFormat::kUnorm8x4, AttributeUsage::kMaterial},
    {20, AttributeFormat::kHalf2, AttributeUsage::kUv},
};
inline constexpr uint32_t kChunkSurfaceAttributeCount =
    sizeof(kChunkSurfaceAttributes) / sizeof(kChunkSurfaceAttributes[0]);

// ---------------------------------------------------------------------------
// The draw interface
// ---------------------------------------------------------------------------
// Threading rule, and it is a rule rather than a note: every method below is
// called on the frame thread. The three upload files that call the engine from
// workers are the exception this header is built to remove -- they already build
// their bytes on the worker, and only the surface call goes to the server from
// there. Moving that call to the frame thread costs one frame of latency on an
// upload and buys a single submit point, which is the shape a Vulkan backend
// needs and the reason to choose it before one exists.
//
// Handles are freed by whoever created them; in this tree that is the mesh
// manager, on the frame thread, through release_mesh_resources.
class RenderDevice {
public:
    virtual ~RenderDevice() = default;

    // -- lifetime ---------------------------------------------------------
    virtual MeshHandle create_mesh() = 0;
    virtual DrawableHandle create_drawable() = 0;
    // Frees immediately on the frame thread. Destroying a mesh a drawable still
    // refers to is the caller's error; the Godot backend tolerates it (the
    // instance keeps a dangling base until it is rebound) and a stricter backend
    // may not, so callers rebind before destroying.
    virtual void destroy_mesh(MeshHandle mesh) = 0;
    virtual void destroy_drawable(DrawableHandle drawable) = 0;

    // -- mesh -------------------------------------------------------------
    // Adds a surface and returns its index, so a caller with two surfaces (the
    // chunk's solid and water) can set each one's material. Returns UINT32_MAX
    // when the mesh is not valid.
    virtual uint32_t add_surface(MeshHandle mesh, const SurfaceView& surface) = 0;
    virtual void set_surface_material(MeshHandle mesh, uint32_t surface, MaterialId material) = 0;
    // The box the renderer culls the mesh by, for a mesh drawn from many
    // instances: the far region's mesh is one RID covering a whole region, and a
    // per-instance box would be the wrong one.
    virtual void set_mesh_bounds(MeshHandle mesh, const Bounds& bounds) = 0;
    virtual uint32_t surface_count(MeshHandle mesh) const = 0;
    virtual void clear_mesh(MeshHandle mesh) = 0;

    // -- drawable ---------------------------------------------------------
    virtual void set_drawable_mesh(DrawableHandle drawable, MeshHandle mesh) = 0;
    virtual void set_drawable_visible(DrawableHandle drawable, bool visible) = 0;
    // Column-major 4x4, so a backend takes it without a transpose and the
    // adapter does one copy out of the engine's Transform3D.
    virtual void set_drawable_transform(DrawableHandle drawable, const float transform[16]) = 0;
    // Per-drawable cull box for the world bend and horizon effects, which move
    // geometry the engine cannot see: the box has to be grown by how far the
    // shader can move it or the chunk is culled while it is on screen.
    virtual void set_drawable_bounds(DrawableHandle drawable, const Bounds& bounds) = 0;
    // One bool, not an engine enum: every call site in this tree turns shadow
    // casting OFF, and the terrain shaders are unshaded.
    virtual void set_drawable_cast_shadows(DrawableHandle drawable, bool cast) = 0;

    // The frame thread's single submission point, once per frame after the
    // frame's uploads. The Godot backend implements it as nothing, because the
    // server submits when it draws; a deferred backend flushes its upload queue
    // here. It exists so that "one thread submits" is expressible at all.
    virtual void flush() = 0;
};

// ---------------------------------------------------------------------------
// Device info and timing, deliberately not on RenderDevice
// ---------------------------------------------------------------------------
// Asked by the debug screen and the performance report, never by a draw, and a
// backend that cannot answer returns zeroes rather than pretending. Keeping them
// off the draw interface is what lets a null backend implement one and not the
// other.
struct DeviceInfo {
    char adapter_name[128] = {};
    char adapter_vendor[64] = {};
};

struct FrameTiming {
    bool enabled = false;
    double frame_setup_cpu_ms = 0.0;
    double render_cpu_ms = 0.0;
    double render_gpu_ms = 0.0;
};

class RenderStats {
public:
    virtual ~RenderStats() = default;
    // Measurement costs the engine a per-frame query, so it is off until the
    // debug screen asks: that is how the engine's own toggle behaves.
    virtual void set_timing_enabled(bool enabled) = 0;
    virtual FrameTiming frame_timing() const = 0;
    virtual DeviceInfo device_info() const = 0;
};

} // namespace render
} // namespace VoxelEngine

#endif // FARLANDS_RENDER_DEVICE_HPP
