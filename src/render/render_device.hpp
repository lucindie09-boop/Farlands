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
//  2. Workers build CPU bytes and nothing else -- but that move is the SECOND of
//     two commits, not the first. Stage one routes the existing calls through the
//     device with threading untouched, so a regression is attributable to the
//     indirection alone; stage two moves the creates, uploads, binds and frees to
//     the frame thread. Measured, not assumed: of the 82 calls behind this seam,
//     78 are already made on the frame thread ("mesh_manager_upload.cpp" has no
//     worker at all and carries its own comment about not stalling the frame,
//     "lod_grid_upload.cpp" uses plain `rs`, and the rest are the same shape).
//     ONE file is the exception: "mesh_manager_region_upload.cpp" runs its
//     merged-LOD region upload inside thread_pool->fire_and_forget with a
//     `worker_rs`, and makes 4 of the 82 (two add_surface, two set_material).
//     So stage two is a small change in one place, and that one place -- region
//     meshes, which are larger than chunk meshes -- is where the measurement
//     belongs. An earlier draft of this comment claimed three upload files were
//     on workers and that was wrong.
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
//
// Writing the backend settled what "opaque" has to mean, and it is NOT "the
// engine's RID in a wider box". godot-cpp exposes `get_id()` out of an RID and
// nothing back in, so carrying an RID's bytes in a uint64 and rebuilding it means
// reaching into the type's layout -- which is exactly the kind of dependency a
// seam exists to avoid. The Godot backend therefore keeps a small registry of
// materials and a MaterialId is an index into it (see `material_id()` in
// render_device_godot.hpp); a call site that has a ShaderMaterial registers it
// once. A backend with a native descriptor set uses the same index shape.
using MaterialId = uint64_t;
inline constexpr MaterialId kInvalidMaterial = 0;

// The way back in: a call site that holds the backend's own material object
// hands it over once and passes the id it gets for every surface after. The
// pointer is opaque here on purpose -- the Godot backend reads it as a
// `const godot::RID*`, a future backend as whatever it registers -- and a
// backend with no materials answers kInvalidMaterial, which is also what a null
// key answers everywhere. Registering the same material twice returns the same
// id, so a per-frame upload does no more than a hash lookup.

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
// A surface arrives as streams of bytes the caller owns for the duration of the
// call. The backend copies what it needs before returning; nothing keeps a
// pointer.
//
// SEPARATE STREAMS, not one interleaved buffer, and that is measured rather than
// preferred. The mesher already fills four separate arrays -- positions (12 B),
// light (4 B), material (4 B) and uv (4 B), 24 bytes per vertex in total -- and
// Godot's add_surface_from_arrays takes exactly that shape. An interleaved view
// would make the adapter re-pack every vertex of every uploaded surface, a copy
// on the very path whose throughput this seam exists to bound. Vulkan binds
// several vertex buffers per draw, so nothing is given up by keeping them apart,
// and a backend that wants one buffer can merge them where it already copies.
enum class AttributeFormat : uint8_t {
    kFloat32x3,  // position
    kFloat32x2,
    kFloat32x4,  // a colour as four floats, for a surface that cannot quantise it
    kUnorm8x4,   // four 8-bit normalised channels
    kHalf2,      // two half floats, exact small integers survive
};

enum class AttributeUsage : uint8_t {
    kPosition,
    kLight,     // RGBA8: light_r, light_g, light_b, sky_light
    kMaterial,  // RGBA8: texture_index, ao, encoded normal, emissive_index
    kUv,
    kColor,
    // The second texture coordinate. The chunk surface does not use one, the far
    // field does (its two layers and the water flag ride there), and it is a
    // usage of its own because the engine's arrays are: an adapter cannot infer
    // UV2 from a float pair that is shaped exactly like UV.
    kUv2,
};

// One attribute's own array. `stride` is the distance between elements in THAT
// array -- its element size today -- and is kept separate from the others so a
// backend that pads one stream is expressible without redescribing the rest.
struct VertexStream {
    const void* data = nullptr;
    uint32_t count = 0;   // elements, one per vertex
    uint32_t stride = 0;  // bytes between elements
    AttributeFormat format = AttributeFormat::kFloat32x3;
    AttributeUsage usage = AttributeUsage::kPosition;
};

enum class IndexFormat : uint8_t { kUint16, kUint32 };

// One surface to add to a mesh. `index_bytes` may be null for a non-indexed
// surface (nothing in this tree builds one, but the type has to allow it).
struct SurfaceView {
    const VertexStream* streams = nullptr;
    uint32_t stream_count = 0;
    const void* index_bytes = nullptr;
    uint32_t index_count = 0;
    IndexFormat index_format = IndexFormat::kUint32;
    // Whether the backend may store the attributes at a lower precision than
    // declared. The chunk surface says yes: its mesher already quantised every
    // attribute into the bytes it hands over, so the flag is what the direct call
    // passed and dropping it would change what the chunk path uploads. The far
    // field says no: its shade and blend weight are interpolated across a tile and
    // 8 bits of them bands a horizon, which is why it declares them as floats.
    bool compress_attributes = false;
};

// What the chunk mesher emits, written down once so the adapter and the stub
// cannot disagree about it. Four streams totalling 24 bytes per vertex -- the
// same 24 the vertex compression work bought (-40% VRAM) -- which is why the
// device test asserts the sum instead of trusting the folklore.
inline constexpr uint32_t kChunkVertexBytes = 24;
inline constexpr uint32_t kChunkStreamCount = 4;
// Element size per stream, in the order the mesher fills them: position, light,
// material, uv.
inline constexpr uint32_t kChunkStreamStrides[kChunkStreamCount] = {12, 4, 4, 4};
inline constexpr AttributeFormat kChunkStreamFormats[kChunkStreamCount] = {
    AttributeFormat::kFloat32x3, AttributeFormat::kUnorm8x4,
    AttributeFormat::kUnorm8x4, AttributeFormat::kHalf2};
inline constexpr AttributeUsage kChunkStreamUsages[kChunkStreamCount] = {
    AttributeUsage::kPosition, AttributeUsage::kLight, AttributeUsage::kMaterial,
    AttributeUsage::kUv};

// Describes the chunk's four streams and its indices in one call, so the adapter
// and anything else that builds a surface do not each restate the layout. The
// caller keeps every buffer alive for the call; this only points at them.
inline SurfaceView make_chunk_surface(VertexStream (&streams)[kChunkStreamCount],
                                      const void* positions, const void* light,
                                      const void* material, const void* uv,
                                      uint32_t vertex_count, const void* indices,
                                      uint32_t index_count, IndexFormat index_format) {
    const void* data[kChunkStreamCount] = {positions, light, material, uv};
    for (uint32_t i = 0; i < kChunkStreamCount; ++i) {
        streams[i].data = data[i];
        streams[i].count = vertex_count;
        streams[i].stride = kChunkStreamStrides[i];
        streams[i].format = kChunkStreamFormats[i];
        streams[i].usage = kChunkStreamUsages[i];
    }
    SurfaceView view{};
    view.streams = streams;
    view.stream_count = kChunkStreamCount;
    view.index_bytes = indices;
    view.index_count = index_count;
    view.index_format = index_format;
    view.compress_attributes = true;
    return view;
}

// The far field's surface, which is NOT the chunk one and cannot be squeezed into
// it: 44 bytes per vertex in four streams, no index buffer (its quads are already
// triangle soup, and the merge is one pass over tiles), and the colour is four
// floats rather than RGBA8 because `shade` is baked per face and `mix` is blended
// across a tile -- quantising either bands a horizon. Written down here for the
// same reason as the chunk layout: so the adapter and the stub cannot disagree.
inline constexpr uint32_t kLodVertexBytes = 44;
inline constexpr uint32_t kLodStreamCount = 4;
inline constexpr uint32_t kLodStreamStrides[kLodStreamCount] = {12, 16, 8, 8};
inline constexpr AttributeFormat kLodStreamFormats[kLodStreamCount] = {
    AttributeFormat::kFloat32x3, AttributeFormat::kFloat32x4,
    AttributeFormat::kFloat32x2, AttributeFormat::kFloat32x2};
inline constexpr AttributeUsage kLodStreamUsages[kLodStreamCount] = {
    AttributeUsage::kPosition, AttributeUsage::kColor, AttributeUsage::kUv,
    AttributeUsage::kUv2};

inline SurfaceView make_lod_surface(VertexStream (&streams)[kLodStreamCount],
                                    const void* positions, const void* colors,
                                    const void* uv, const void* uv2, uint32_t vertex_count) {
    const void* data[kLodStreamCount] = {positions, colors, uv, uv2};
    for (uint32_t i = 0; i < kLodStreamCount; ++i) {
        streams[i].data = data[i];
        streams[i].count = vertex_count;
        streams[i].stride = kLodStreamStrides[i];
        streams[i].format = kLodStreamFormats[i];
        streams[i].usage = kLodStreamUsages[i];
    }
    SurfaceView view{};
    view.streams = streams;
    view.stream_count = kLodStreamCount;
    view.index_bytes = nullptr;
    view.index_count = 0;
    view.compress_attributes = false;
    return view;
}

// ---------------------------------------------------------------------------
// The draw interface
// ---------------------------------------------------------------------------
// Threading rule, in two stages, because the two are not the same risk.
//
// THE DEVICE IS FRAME-THREAD ONLY. Every method on it, reads included. This is
// not a preference: the backend's slot table is a plain std::vector that the frame
// thread push_backs into, so a worker calling find_mesh would read a reallocating
// vector while the frame thread grows it, and a `Slot*` it resolved could dangle
// before it was used. Resolving an RID on the frame thread before dispatch is the
// other legal shape, and it is only legal because the RID then outlives the
// dispatch on its own.
//
// That makes region upload the one call site that CANNOT go through the device
// as it stands: its four calls run inside thread_pool->fire_and_forget, so until
// it moves to the frame thread -- its own commit, measured -- it keeps its direct
// `rs` calls. Every other site is already on the frame thread, which is what makes
// that split honest rather than convenient.
//
// Moving region upload IS the work then, and it is the one real behaviour change
// on the list: a region surface is larger than a chunk surface and today a worker
// pays for it, so landing it in the frame thread's budget costs -- not "a frame of
// latency", but upload throughput while the world streams, capped by whatever that
// budget is. That commit is measured against the benchmark and the frame-slice
// table with a large region before it is kept, and a backend that would rather
// keep the old shape can put its own submit thread behind flush().
//
// Handles are freed by whoever created them; in this tree that is the mesh
// manager, through release_mesh_resources. All of those frees are on the frame
// thread today, except the ones region upload does for its own temporary mesh.
class RenderDevice {
public:
    virtual ~RenderDevice() = default;

    // -- lifetime ---------------------------------------------------------
    virtual MeshHandle create_mesh() = 0;
    virtual DrawableHandle create_drawable() = 0;
    // Frees immediately, on whichever thread calls it: in stage one that is still
    // a worker for some call sites, and the frame-thread-only rule is what stage
    // two makes true. Destroying a mesh a drawable still refers to is the
    // caller's error; the Godot adapter tolerates it (the instance keeps a
    // dangling base until it is rebound) and a stricter backend may not, so
    // callers rebind before destroying.
    virtual void destroy_mesh(MeshHandle mesh) = 0;
    virtual void destroy_drawable(DrawableHandle drawable) = 0;

    // Not pure: a backend that draws with no materials (the stub) has nothing to
    // register, and only the backend that has them can interpret the key.
    virtual MaterialId register_material(const void* backend_material) {
        (void)backend_material;
        return kInvalidMaterial;
    }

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
    // Binding an INVALID mesh is the detach form, and it is what "rebind before
    // destroy" means in practice: call it with a default-constructed handle, then
    // destroy the mesh. The Godot backend implements it as instance_set_base with
    // an empty RID; a backend that cannot detach has to be given a mesh that is
    // still alive instead.
    virtual void set_drawable_mesh(DrawableHandle drawable, MeshHandle mesh) = 0;
    virtual void set_drawable_visible(DrawableHandle drawable, bool visible) = 0;
    // Deliberately one drawable at a time, and deliberately with no view/camera in
    // this interface: nothing culls through the seam yet, and a batch visibility
    // call plus a view object are what occlusion culling needs. They are added
    // when that work starts, rather than maintained unused until then.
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

// ---------------------------------------------------------------------------
// The process's device
// ---------------------------------------------------------------------------
// Set once by the node that owns the world, read by the call sites as they move
// onto the seam. Null before the world exists, so every reader checks. It lives
// here rather than being threaded as a parameter because the three headers that
// would carry it are at their size cap; see render_device_global.cpp.
void install_device(RenderDevice* device);
[[nodiscard]] RenderDevice* installed_device();

} // namespace render
} // namespace VoxelEngine

#endif // FARLANDS_RENDER_DEVICE_HPP
