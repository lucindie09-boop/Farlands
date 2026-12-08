// The streaming half of V1: the game's world, mesh and light code, driven by V1's
// camera and drawn by V1's device.
//
// The wiring below is deliberately the same list `VoxelEngineController`'s
// constructor runs, minus everything that exists only because Godot owns the
// scene: no material manager (V1's pipeline takes one id for both surfaces), no
// LOD grid and no fluid state table (V1 has no fluid states loaded, so the
// simulation stays disabled and every entry point is a no-op). The order matters
// and is copied: the map and scheduler before the mesh manager that reads them,
// the propagator before the world that runs it, the world before the updater that
// steers it.

#include "tools/vk/vk_stream.hpp"

#include "tools/vk/vk_render_device.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_map.hpp"
#include "core/performance_timer.hpp"
#include "core/thread_pool.hpp"
#include "lighting/light_propagator.hpp"
#include "mesh/mesh_manager.hpp"
#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <chrono>
#include <cstdio>
#include <utility>

namespace vk1 {
namespace detail {
namespace {

using namespace VoxelEngine;

// The key V1 registers its one material with. The Vulkan device keeps the pointer
// and hands back an id, and both of a chunk's surfaces point at this one id: V1
// draws the whole world with a single pipeline, so a second material would be a
// second pipeline it does not have.
constexpr int kSingleMaterialKey = 0;

double ms_between(std::chrono::steady_clock::time_point from,
                  std::chrono::steady_clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

} // namespace

struct StreamedWorld::Impl {
    // Declared in reverse destruction order, which is the order the game uses: the
    // pool goes FIRST here so it is destroyed LAST, after the world and the mesh
    // manager that hold pointers into it and may still be finishing work when they
    // go. A pool torn down before its users is a join on threads touching freed
    // memory.
    // A V1 window does not need the game's fifteen workers to keep a small ring
    // fed, and a smaller pool makes a hitch easier to attribute to the frame rather
    // than to a burst of queued work.
    ThreadPool pool{4};
    PerformanceTimer perf_timer;
    // Then in destruction order: the updater goes first because it calls into all
    // three, the propagator and the mesh manager go before the world whose map they
    // read.
    ChunkWorld world;
    MeshManager mesh;
    LightPropagator light;
    WorldUpdater updater;

    VulkanRenderDevice* device = nullptr;
    render::MaterialId material = render::kInvalidMaterial;

    uint64_t chunks_processed_total = 0;
    std::chrono::steady_clock::time_point started_at{};
    double elapsed_ms = 0.0;
    double fill_ms = 0.0;
    int32_t fill_chunks = 0;
    bool settled = false;
};

StreamedWorld::StreamedWorld() = default;

StreamedWorld::~StreamedWorld() {
    // Stop the pool BEFORE the members it fed are destroyed. `ThreadPool` joins in its
    // own destructor, and that is the LAST member to go, so a run that ends with work
    // still queued tears the world and the mesh manager down underneath their own
    // workers -- a 60-frame stream run segfaults in exactly this teardown, while a
    // 2000-frame one exits cleanly because its queues had drained. `shutdown` is
    // idempotent, so the pool still joins in its own destructor.
    if (impl_) {
        impl_->pool.shutdown();
    }
    // The installed pointer is process-wide: leaving it aimed at a device that is
    // about to be destroyed would make a later mesh call draw through freed memory.
    // It is cleared after the join, so no worker can be inside such a call.
    if (impl_ && impl_->device != nullptr && render::installed_device() == impl_->device) {
        render::install_device(nullptr);
    }
}

bool StreamedWorld::start(VulkanRenderDevice& device, int32_t render_distance, std::string& why) {
    impl_ = std::make_unique<Impl>();
    Impl& s = *impl_;
    s.device = &device;

    // The built-in table, the same fallback bootstrap the fixed-region build uses:
    // V1 has no .pck to read data/block_definitions.json from, and the world code
    // needs a registry before it can generate anything.
    BlockRegistry::get_instance().initialize_default_blocks();

    // The seam the mesh manager and the updater resolve through. Doing it here,
    // before any material is registered, is why the ids below are the device's own.
    render::install_device(&device);
    s.material = device.register_material(&kSingleMaterialKey);
    if (s.material == render::kInvalidMaterial) {
        why = "the device refused a material id; nothing would draw";
        return false;
    }

    s.world.get_chunk_map().reserve(4096);
    s.world.set_thread_pool(&s.pool);

    s.mesh.set_chunk_map(s.world.get_chunk_map_ptr());
    s.mesh.set_chunk_scheduler(&s.world.get_scheduler());
    s.mesh.set_thread_pool(&s.pool);
    s.mesh.set_performance_timer(&s.perf_timer);
    s.mesh.set_async_epoch(s.world.get_epoch_ptr());
    s.mesh.set_render_device(&device);
    s.mesh.set_mesh_render_distance(render_distance);
    // Buried-chunk culling: without this a chunk at the edge of the ring emits a
    // wall of faces into the void where the next chunk does not exist yet, which is
    // exactly the geometry a streamed world has to not draw.
    s.mesh.set_chunk_would_be_solid_fn([&s](int32_t cx, int32_t cy, int32_t cz) {
        return s.updater.chunk_would_be_solid(cx, cy, cz);
    });

    s.light.set_chunk_map(s.world.get_chunk_map_ptr());
    s.light.set_mesh_manager(&s.mesh);
    s.world.set_mesh_manager(&s.mesh);
    s.world.set_light_propagator(&s.light);

    s.updater.set_chunk_world(&s.world);
    s.updater.set_mesh_manager(&s.mesh);
    s.updater.set_thread_pool(&s.pool);
    s.updater.set_performance_timer(&s.perf_timer);
    s.updater.set_render_distance(render_distance);
    // There is no editor in V1, so the editor distance is the same one: the two are
    // separate knobs in the game and leaving the editor one at its default would
    // make one of the two code paths disagree with the other.
    s.updater.set_editor_render_distance(render_distance);
    const render::MaterialId id = s.material;
    s.updater.set_surface_materials_source([id]() {
        MeshSurfaceMaterials materials;
        materials.solid = id;
        materials.water = id;
        return materials;
    });

    s.started_at = std::chrono::steady_clock::now();
    return true;
}

void StreamedWorld::tick(const Camera& camera, double delta) {
    if (!impl_) return;
    Impl& s = *impl_;
    s.updater.set_player_position(farlands::Vec3{camera.x, camera.y, camera.z});
    // The whole per-frame pipeline, in the game's own order: generation sweep,
    // completion drains (install, light, dirty), mesh queue, upload, unload.
    s.updater.update(false, s.world.get_epoch(), s.chunks_processed_total, delta);
    s.elapsed_ms = ms_between(s.started_at, std::chrono::steady_clock::now());
    if (!s.settled && s.updater.is_fill_settled()) {
        s.settled = true;
        s.fill_ms = s.elapsed_ms;
        s.fill_chunks = static_cast<int32_t>(s.world.get_chunk_map().size());
    }
}

StreamTotals StreamedWorld::totals() {
    StreamTotals out;
    if (!impl_) return out;
    Impl& s = *impl_;
    out.resident_chunks = static_cast<int32_t>(s.world.get_chunk_map().size());
    out.surfaces = s.device != nullptr ? static_cast<int32_t>(s.device->drawn_surfaces()) : 0;
    out.fill_ms = s.fill_ms;
    out.fill_chunks = s.fill_chunks;
    out.settled = s.settled;
    out.elapsed_ms = s.elapsed_ms;
    return out;
}

void StreamedWorld::print_summary() {
    if (!impl_) return;
    Impl& s = *impl_;
    const int32_t resident = static_cast<int32_t>(s.world.get_chunk_map().size());
    if (s.settled) {
        const double rate = s.fill_ms > 0.0 ? 1000.0 * s.fill_chunks / s.fill_ms : 0.0;
        std::printf("[v1] stream: filled %d chunks in %.0f ms (%.0f chunks/s) at render "
                    "distance %d; %d resident now\n",
                    s.fill_chunks, s.fill_ms, rate, s.updater.get_render_distance(), resident);
    } else {
        std::printf("[v1] stream: never settled in %.0f ms; %d chunks resident now at render "
                    "distance %d\n",
                    s.elapsed_ms, resident, s.updater.get_render_distance());
    }
    std::printf("[v1] region: %d chunks held at once, uploads on the frame thread\n", resident);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
