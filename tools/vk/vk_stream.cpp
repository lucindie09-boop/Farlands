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

#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_stream_workers.hpp"
#include "tools/vk/vk_worldgen.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_map.hpp"
#include "core/performance_timer.hpp"
#include "core/platform.hpp"
#include "core/thread_pool.hpp"
#include "lighting/light_propagator.hpp"
#include "lod/lod_grid.hpp"
#include "mesh/mesh_fluid.hpp"
#include "mesh/mesh_manager.hpp"
#include "tools/vk/vk_lod_pipeline.hpp"
#include "tools/vk/vk_lod_presenter.hpp"
#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"
#include "world/block_editor.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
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
    //
    // Sized like the game's own pool and not smaller: see `default_worker_count()`
    // above. A four-thread V1 was a different budget policy under the same code, which
    // is a measurement of the policy rather than of the driver.
    ThreadPool pool{default_worker_count()};
    PerformanceTimer perf_timer;
    // Then in destruction order: the updater goes first because it calls into all
    // three, the propagator and the mesh manager go before the world whose map they
    // read.
    ChunkWorld world;
    // The body's collision resolver, declared right after the world because it holds
    // a pointer into that world's map. The player body is the only user.
    VoxelEngine::CollisionResolver resolver{&world.get_chunk_map()};
    MeshManager mesh;
    LightPropagator light;
    // The game's editor over all three: the selection ray, and the write path that takes
    // the 3x3x3 exclusive band, moves the light and marks the subchunk dirty. Declared
    // after them because it holds their addresses.
    VoxelEngine::BlockEditor editor{&world, &mesh, &light};
    WorldUpdater updater;
    // The game's own worldgen documents, kept here as well as handed to the updater: the far
    // field asks for the biome table and the updater does not hand its copy back out
    // (`VoxelEngineController::lod_grid_biomes` is the same arrangement). Without
    // biomes.json there is no ocean, so the world has no surface water at all.
    detail::WorldGenConfig worldgen;
    // The far field, when the run asks for it. Declared after the world so it dies
    // before it, and after the pool for the same reason everything else is: its tile
    // builds run on that pool, and a grid destroyed under its own workers would be the
    // teardown fault `~StreamedWorld` exists to prevent. The presenter is declared
    // before the grid because the grid holds a pointer to it, and the pipeline before
    // the presenter because the presenter draws with it (the device keeps a pointer to
    // the pipeline as well, and dies after all three).
    LodPipeline lod_pipeline;
    std::unique_ptr<LodPresenter> lod_presenter;
    LodGrid far_grid;
    bool far_on = false;

    VulkanRenderDevice* device = nullptr;
    render::MaterialId material = render::kInvalidMaterial;

    uint64_t chunks_processed_total = 0;
    std::chrono::steady_clock::time_point started_at{};
    double elapsed_ms = 0.0;
    double fill_ms = 0.0;
    int32_t fill_chunks = 0;
    bool settled = false;
    // True when a save was on disk at start, so the run's line can say which world it is.
    bool had_save = false;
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

bool StreamedWorld::start(VulkanRenderDevice& device, int32_t render_distance, bool far_field,
                          Camera& camera, const char* shader_dir, std::string& why) {
    impl_ = std::make_unique<Impl>();
    Impl& s = *impl_;
    s.device = &device;

    // The built-in table, the same fallback bootstrap the fixed-region build uses:
    // V1 has no .pck to read data/block_definitions.json from, and the world code
    // needs a registry before it can generate anything.
    detail::load_block_table();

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

    // The worldgen documents first: everything below generates from them, and the far
    // field's own config is taken from this copy a few lines down.
    load_worldgen(s.worldgen);
    // Then the save, exactly as the game loads it: the seed and the persisted terrain
    // parameters live in world.meta, so a world the game (or an earlier V1 run) wrote
    // generates the same ground here. A world with no save gets one written now, which is
    // chunk_manager.cpp's own rule, so the seed is stable from the first run.
    s.had_save = s.world.world_metadata_exists();
    if (s.had_save) {
        int32_t version = 0;
        if (!s.world.load_world_metadata(s.worldgen.terrain, version)) {
            std::fprintf(stderr, "[v1] save: world.meta did not load, the data files decide\n");
        } else {
            std::printf("[v1] save: opened world.meta version %d\n", version);
        }
    } else {
        s.world.save_world_metadata(s.worldgen.terrain);
    }
    s.updater.set_terrain_params(s.worldgen.terrain);
    s.updater.set_biome_config(s.worldgen.biomes);
    s.updater.set_vegetation_config(s.worldgen.vegetation);
    s.updater.set_chunk_world(&s.world);
    s.updater.set_mesh_manager(&s.mesh);
    s.updater.set_thread_pool(&s.pool);
    s.updater.set_performance_timer(&s.perf_timer);
    s.updater.set_render_distance(render_distance);
    // There is no editor in V1, so the editor distance is the same one: the two are
    // separate knobs in the game and leaving the editor one at its default would
    // make one of the two code paths disagree with the other.
    s.updater.set_editor_render_distance(render_distance);
    // Two materials, because the game has two: a liquid face wears the water pipeline
    // (blended, with the flow and the glint) and every other face the chunk one. The
    // water id comes from the device, which registered it when the scene installed the
    // pipeline -- before this call, so a mesh built here already has it.
    const render::MaterialId solid_id = s.material;
    const render::MaterialId water_id = device.water_material();
    s.updater.set_surface_materials_source([solid_id, water_id]() {
        MeshSurfaceMaterials materials;
        materials.solid = solid_id;
        materials.water = water_id != render::kInvalidMaterial ? water_id : solid_id;
        return materials;
    });

    if (far_field) {
        // The far field is the game's own class, not a V1 copy: the same tiles, the
        // same merge and the same clip. What V1 supplies is the second pipeline and the
        // presenter, which is exactly what the seam in src/lod/lod_presenter.hpp was
        // cut for. Its shader lives beside the chunk one, so `shader_dir` is the driver's.
        if (!s.lod_pipeline.create(device.context(), device.texture_layout(), shader_dir)) {
            why = "the far field's pipeline would not build (is lod.vert.spv in the shader "
                   "directory?)";
            return false;
        }
        device.set_lod_pipeline(&s.lod_pipeline);
        s.lod_presenter = std::make_unique<LodPresenter>(device, camera);
        s.far_grid.set_thread_pool(&s.pool);
        s.far_grid.set_render_device(&device);
        s.far_grid.set_presenter(s.lod_presenter.get());
        // The inner edge is the radius the loaded world actually DRAWS, not its
        // streaming one. `world_drawn_radius_blocks` is render distance plus the
        // retention rings plus one, in chunks -- 1,120 blocks at render distance 32,
        // where the streaming radius is 1,024. Those extra rings are kept loaded and
        // still drawn, so a disc cut at 1,024 leaves 96 blocks of overlap in which the
        // far field's ground and the real terrain both draw and cut through each
        // other, right at the world's edge where a player looks. The game starts the
        // mode here for exactly this reason, and the clip disc is a fragment test
        // against this radius, so this is a call to that rule rather than the same
        // arithmetic written out a second time.
        s.far_grid.set_inner_radius_blocks(world_drawn_radius_blocks(render_distance));
        // The seed the world itself generates from -- the save's, when it has one -- so the
        // far horizon and the ground under it are the same numbers (the seed used to be the
        // literal 12345 here, which stopped being the truth the moment a save could change it).
        s.far_grid.set_config(s.worldgen.terrain.seed, s.updater.get_terrain_params(),
                              s.worldgen.biomes);
        s.far_grid.set_enabled(true);
        s.far_on = true;
    }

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
    if (s.far_on) {
        // The mode's own per-frame work: schedule the tiles the reach wants, drain the
        // builds that finished, merge the levels that changed. It runs on the pool like
        // the world's work -- the grid was handed the same one -- and its main-thread
        // share is the merge (see LodGrid::Stats::merge_ms_per_frame).
        s.far_grid.set_player_position(farlands::Vec3{camera.x, camera.y, camera.z});
        s.far_grid.update(delta);
    }
    s.elapsed_ms = ms_between(s.started_at, std::chrono::steady_clock::now());
    if (!s.settled && s.updater.is_fill_settled()) {
        s.settled = true;
        s.fill_ms = s.elapsed_ms;
        s.fill_chunks = static_cast<int32_t>(s.world.get_chunk_map().size());
        // Nothing but the fill has run at this point, so the timer's cumulative
        // averages ARE the fill's: generation, meshing, the light pass and the upload.
        print_timings("after the fill");
    }
}

int32_t StreamedWorld::worker_count() const {
    return impl_ ? static_cast<int32_t>(impl_->pool.get_worker_count()) : 0;
}

VoxelEngine::BlockEditor& StreamedWorld::block_editor() {
    return impl_->editor;
}

VoxelEngine::ChunkMap& StreamedWorld::chunk_map() {
    // The same fallback reasoning as `collision_resolver`: only a started run is asked.
    static VoxelEngine::ChunkMap empty;
    return impl_ ? impl_->world.get_chunk_map() : empty;
}

VoxelEngine::CollisionResolver& StreamedWorld::collision_resolver() {
    // A run that failed to start has no world, and a body that is not being drawn
    // is not asked to collide: the caller only reaches here after a successful
    // `start`. The fallback answers every query "nothing is solid", which is the
    // right answer for a world that was never built rather than a crash.
    if (!impl_) {
        static VoxelEngine::CollisionResolver empty{nullptr};
        return empty;
    }
    return impl_->resolver;
}

void StreamedWorld::print_timings(const char* label) {
    if (!impl_) return;
    // The performance timer is cumulative and V1 never resets it, so the block printed
    // when the fill settles describes the fill alone and the one printed at the end is a
    // superset of it: the same fill plus every measured frame. Both are printed because
    // the two questions are different ones -- a fill rate asks where the generation and
    // meshing went, a frame time asks what the frame still pays -- and because the timer
    // already formats the labelled avg/min/max a reader needs, so nothing here invents a
    // second format for the same numbers.
    std::printf("[v1] timings %s\n", label);
    const std::string report = impl_->perf_timer.get_report();
    size_t at = 0;
    bool title_line = true;
    while (at < report.size()) {
        const size_t end = report.find('\n', at);
        const std::string line =
            report.substr(at, end == std::string::npos ? std::string::npos : end - at);
        // The report's first line is its own title; the label above says which half of
        // the run these numbers belong to, so it would only repeat itself.
        if (!title_line && !line.empty()) {
            std::printf("  %s\n", line.c_str());
        }
        title_line = false;
        if (end == std::string::npos) break;
        at = end + 1;
    }
    std::fflush(stdout);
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

bool StreamedWorld::load_inventory(VoxelEngine::Inventory& inventory) {
    if (impl_ == nullptr) {
        return false;
    }
    return impl_->world.load_inventory(inventory);
}

bool StreamedWorld::opened_save() const { return impl_ != nullptr && impl_->had_save; }

void StreamedWorld::save_state(const VoxelEngine::Inventory& inventory) {
    if (impl_ == nullptr) {
        return;
    }
    Impl& s = *impl_;
    // The game's own quit path (chunk_manager.cpp): wait for the writes that are already in
    // flight, then the metadata and the inventory. The chunks themselves are sparse edit maps,
    // so this is the only place a run's edits reach the disk at all.
    const size_t edit_maps = s.world.get_chunk_edit_maps().size();
    s.world.flush_dirty_chunks(true, 5.0);
    s.world.save_world_metadata(s.worldgen.terrain);
    s.world.save_inventory(inventory);
    // Counted, not assumed: a flush that wrote nothing and one that wrote a chunk both look
    // like a quiet exit otherwise, and the difference is the whole point of the step.
    size_t files = 0;
    if (const detail::VkPlatform* platform = detail::VkPlatform::installed(); platform != nullptr) {
        std::vector<std::string> listed;
        if (farlands::active_platform().list_directory("user://chunks", listed)) {
            files = listed.size();
        }
    }
    std::printf("[v1] save: %zu edit maps, %zu files in user://chunks\n", edit_maps, files);
    const detail::VkPlatform* platform = detail::VkPlatform::installed();
    std::printf("[v1] save: flushed to %s\n",
                platform != nullptr ? platform->resolve("user://chunks").c_str() : "(no host)");
    std::fflush(stdout);
}

void StreamedWorld::print_block(int32_t x, int32_t y, int32_t z) {
    if (impl_ == nullptr) {
        return;
    }
    const int32_t id = impl_->world.get_block_world(x, y, z);
    const VoxelEngine::BlockType& type =
        VoxelEngine::BlockRegistry::get_instance().get_block(static_cast<VoxelEngine::BlockID>(id));
    std::printf("[v1] block: %d,%d,%d = %d %s\n", x, y, z, id,
                type.name != nullptr ? type.name : "?");
}

void StreamedWorld::print_water() {
    if (!impl_) return;
    Impl& s = *impl_;
    // The ring, walked on a 4-block grid: a lake is many blocks wide, and a per-block
    // walk of the whole ring would be a million hash lookups to say the same thing.
    const int32_t reach = s.updater.get_render_distance() * VoxelEngine::CHUNK_WIDTH;
    constexpr int32_t kStep = 4;
    int32_t best_x = 0;
    int32_t best_y = -1;
    int32_t best_z = 0;
    // Counted for the diagnostic line: how much of the ring was walked, and how many
    // columns hold a liquid anywhere (not only at their surface).
    int32_t columns = 0;
    int32_t liquid_any = 0;
    // The ring's surface height range. "No water" on its own reads as a bug; with the range and
    // the sea level beside it, it reads as the answer it is -- no column of this seed sits below
    // sea level, and water exists only in a column whose surface does (there is no lake
    // generator: `src/worldgen` writes `SURFACE_WATER` at the sea level of an ocean column).
    int32_t lowest_top = VoxelEngine::WORLD_HEIGHT_Y;
    int32_t highest_top = -1;
    for (int32_t z = -reach; z <= reach; z += kStep) {
        for (int32_t x = -reach; x <= reach; x += kStep) {
            ++columns;
            // The column's surface: the highest cell that is not air. If that cell is
            // water, the column is a lake or a sea and the cell is its surface.
            for (int32_t y = VoxelEngine::WORLD_HEIGHT_Y - 1; y > 0; --y) {
                const auto id =
                    static_cast<VoxelEngine::BlockID>(s.world.get_chunk_map().get_block_world(x, y, z));
                if (id == VoxelEngine::BlockIDs::AIR) continue;
                const auto& type = VoxelEngine::BlockRegistry::get_instance().get_block(id);
                if (VoxelEngine::mesh_fluid::family_of(id, type) != VoxelEngine::FluidKind::None) {
                    ++liquid_any;
                }
                if (VoxelEngine::mesh_fluid::family_of(id, type) == VoxelEngine::FluidKind::Water &&
                    y > best_y) {
                    best_x = x;
                    best_y = y;
                    best_z = z;
                }
                if (y < lowest_top) lowest_top = y;
                if (y > highest_top) highest_top = y;
                break;
            }
        }
    }
    if (best_y < 0) {
        std::printf("[v1] water: none at the surface of the %d-block ring (%d columns, %d with "
                    "a liquid on top; surface %d..%d, sea level %.0f)\n",
                    reach, columns, liquid_any, lowest_top, highest_top,
                    static_cast<double>(s.worldgen.terrain.sea_level));
    } else {
        std::printf("[v1] water: surface at %d,%d,%d (highest in the %d-block ring); "
                    "aim with --cam yaw,pitch,%d,%d,%d\n",
                    best_x, best_y, best_z, reach, best_x, best_z, best_y + 6);
    }
    std::fflush(stdout);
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
    if (impl_->far_on) {
        // What the horizon costs, in the mode's own units: one draw call per spacing
        // level (four levels), not one per tile, and the merge as the frame's only
        // main-thread share of it. `reach` is the mode's distance, not a quality knob.
        const LodGrid::Stats far = impl_->far_grid.gather_stats();
        std::printf("[v1] far: %d tiles, %d quads, %d draw calls, %d vertices; reach %d blocks "
                    "at %d blocks a sample (outer %d), %d straddling the world edge "
                    "(clipped at %d), merge %.2f ms a frame\n",
                    far.tiles_live, far.quads, far.draw_calls, far.vertices,
                    far.outer_radius_blocks, far.spacing_blocks, far.outer_spacing_blocks,
                    far.straddling_tiles, far.clip_radius_blocks, far.merge_ms_per_frame);
    }
    std::fflush(stdout);
    // The whole run's numbers, fill included: the fill's own block was printed when it
    // settled, and this one is its superset.
    print_timings("for the run");
}

} // namespace detail
} // namespace vk1
