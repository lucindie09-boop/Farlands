// The streaming half of V1: the game's world, mesh and light code, driven by V1's
// camera and drawn by V1's device.
//
// The wiring below is deliberately the same list `VoxelEngineController`'s
// constructor runs, minus everything that exists only because Godot owns the
// scene: no material manager (V1's pipeline takes one id for both surfaces) and no
// LOD grid (the far field is its own object, see enable_far_field). The fluid state
// table is built here, as the controller builds it -- from the block table, after it
// is read -- and the edit listeners are pointed at the updater, which is what makes
// poured water flow instead of sitting where the bucket wrote it. The order matters
// and is copied: the map and scheduler before the mesh manager that reads them,
// the propagator before the world that runs it, the world before the updater that
// steers it, and the fluid table after the world the simulation reads.

#include "tools/vk/vk_stream.hpp"

#include "tools/vk/vk_stream_internal.hpp"

#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_far_hole_pass.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_stream_view.hpp"
#include "tools/vk/vk_stream_workers.hpp"
#include "tools/vk/vk_worldgen.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_map.hpp"
#include "core/performance_timer.hpp"
#include "core/platform.hpp"
#include "core/thread_pool.hpp"
#include "fluids/fluid_state_table.hpp"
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
    s.camera = &camera;
    s.shader_dir = shader_dir;

    // The built-in table, the same fallback bootstrap the fixed-region build uses:
    // V1 has no .pck to read data/block_definitions.json from, and the world code
    // needs a registry before it can generate anything.
    detail::load_block_table();
    // The fluid states are resolved out of whatever table just loaded -- by SCANNING it
    // for blocks that declare a "fluid" state, never from a list of ids -- so this has
    // to happen after the read and before the first tick. A table with no states leaves
    // the simulation disabled rather than broken, and every entry point a no-op.
    const int fluid_states = s.fluid_state_table.build_from(VoxelEngine::BlockRegistry::get_instance());
    std::printf("[v1] fluid: %d states in the block table%s\n", fluid_states,
                fluid_states > 0 ? "" : " -- the simulation is off");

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
    apply_game_lod(s.mesh, s.updater, render_distance);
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
    // After the world it reads and before anything ticks (see set_fluid_state_table: an
    // empty table, or no world yet, keeps the simulation disabled).
    s.updater.set_fluid_state_table(&s.fluid_state_table);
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

    // Every edit that lands in an edit map wakes the fluid simulation, exactly as
    // `VoxelEngineController`'s constructor wires it: the main-thread form for the
    // editor and a paste, and the POSTED form for a generation worker applying a saved
    // edit map (posting is what keeps that off the simulation's own queue).
    s.world.set_edit_listener([&s](int32_t x, int32_t y, int32_t z) {
        s.updater.notify_block_edit(x, y, z);
    });
    s.world.set_worker_edit_listener([&s](int32_t x, int32_t y, int32_t z) {
        s.updater.post_block_edit(x, y, z);
    });

    // The far field, when the run asks for it. One call, so `--far` and the menu's toggle
    // build the mode through the same body (set_far_field below).
    if (far_field) {
        std::string far_why;
        if (!enable_far_field(far_why)) {
            why = far_why;
            return false;
        }
    }

    s.started_at = std::chrono::steady_clock::now();
    return true;
}

bool StreamedWorld::enable_far_field(std::string& why) {
    if (!impl_ || impl_->camera == nullptr) {
        why = "no camera to raise the far plane from";
        return false;
    }
    Impl& s = *impl_;
    // The far field is the game's own class, not a V1 copy: the same tiles, the same
    // merge and the same clip. What V1 supplies is the second pipeline and the presenter,
    // which is what the seam in src/lod/lod_presenter.hpp was cut for.
    if (!s.lod_built) {
        if (!s.lod_pipeline.create(s.device->context(), s.device->texture_layout(),
                                   s.shader_dir)) {
            why = "the far field's pipeline would not build (is lod.vert.spv in the shader "
                  "directory?)";
            return false;
        }
        s.device->set_lod_pipeline(&s.lod_pipeline);
        s.lod_presenter = std::make_unique<LodPresenter>(*s.device, *s.camera);
        s.far_grid.set_thread_pool(&s.pool);
        s.far_grid.set_render_device(s.device);
        s.far_grid.set_presenter(s.lod_presenter.get());
        // The seed the world generates from, the terrain parameters it generated with and
        // its biomes: the far horizon and the ground under it must be the same numbers.
        s.far_grid.set_config(s.worldgen.terrain.seed, s.updater.get_terrain_params(),
                              s.worldgen.biomes);
        // The spacing and the reach the menu set before the mode existed, applied now.
        s.far_grid.set_base_spacing(s.far_spacing);
        if (s.far_outer_rings >= 0) s.far_grid.set_outer_rings(s.far_outer_rings);
        s.lod_built = true;
    }
    set_render_distance(
        s.render_distance > 0 ? s.render_distance : s.updater.get_render_distance());
    s.far_grid.set_enabled(true);
    // The far-hole fill stays OPT-IN (`--far-hole`, vk_options.cpp), even though its colour now
    // runs the far tier's own fog and tonemap: a shot of `--far` with it on still shows a pale
    // band across the ground the tiles are drawing, so it is not yet the tiles' own colour at
    // every distance. Turning it on here would put that band in every far-field run.
    s.far_on = true;
    return true;
}

bool StreamedWorld::set_far_field(bool on) {
    if (!impl_) {
        return false;
    }
    Impl& s = *impl_;
    if (on == s.far_on) {
        return true;
    }
    if (on) {
        std::string why;
        if (!enable_far_field(why)) {
            std::fprintf(stderr, "[v1] settings: %s\n", why.c_str());
            return false;
        }
        return true;
    }
    // Off keeps the pipeline, the presenter and the grid: the grid holds the presenter's
    // address and the device holds the pipeline's, so they live as long as the run does.
    // The presenter puts the camera's far plane back when the mode is disabled.
    s.far_grid.set_enabled(false);
    s.far_on = false;
    return true;
}

bool StreamedWorld::set_render_distance(int32_t chunks) {
    if (!impl_ || chunks <= 0) {
        return false;
    }
    Impl& s = *impl_;
    s.render_distance = chunks;
    // The game's own three knobs, moved together: the updater's streaming ring, the mesh
    // manager's draw ring and, when it is on, the far field's inner edge, which is the
    // radius the loaded world DRAWS (`world_drawn_radius_blocks`, not the streaming one).
    s.updater.set_render_distance(chunks);
    s.updater.set_editor_render_distance(chunks);
    s.mesh.set_mesh_render_distance(chunks);
    if (s.lod_built) {
        s.far_grid.set_inner_radius_blocks(world_drawn_radius_blocks(chunks));
    }
    return true;
}

int32_t StreamedWorld::render_distance() const {
    return impl_ ? impl_->render_distance : 0;
}

bool StreamedWorld::far_field_on() const { return impl_ != nullptr && impl_->far_on; }

void StreamedWorld::tick(const Camera& camera, double delta) {
    if (!impl_) return;
    Impl& s = *impl_;
    place_eye(s.updater, s.mesh, camera);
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

int64_t StreamedWorld::world_seed() const {
    return impl_ ? static_cast<int64_t>(impl_->worldgen.terrain.seed) : 0;
}

const char* StreamedWorld::biome_name_at(int32_t x, int32_t z) const {
    // The updater's own estimator -- the same one generation uses -- so the F3 row cannot
    // disagree with the terrain under the crosshair.
    if (!impl_) return "-";
    return VoxelEngine::biome_name(impl_->updater.biome_at(x, z));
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
    // The timer is cumulative and V1 never resets it, so the block printed when the fill
    // settles describes the fill alone and the one printed at the end is a superset: the
    // same fill plus every measured frame. Both are printed because the two questions are
    // different ones -- a fill rate asks where the generation and meshing went, a frame
    // time asks what the frame still pays.
    print_perf_timings(impl_->perf_timer, label);
}

bool StreamedWorld::busy() {
    if (impl_ == nullptr) return false;
    Impl& s = *impl_;
    // Lighting counts too: a chunk lit late is a chunk drawn with the light of its neighbours
    // before they arrived, which is the same geometry in a different colour.
    return !s.settled || s.mesh.has_pending_mesh_work() || s.mesh.size() != 0 ||
           s.world.pending_lighting_count() != 0;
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
    if (impl_ != nullptr) print_world_block(impl_->world, x, y, z);
}

void StreamedWorld::print_water() {
    if (!impl_) return;
    Impl& s = *impl_;
    print_water_ring(s.world.get_chunk_map(),
                     s.updater.get_render_distance() * VoxelEngine::CHUNK_WIDTH,
                     static_cast<double>(s.worldgen.terrain.sea_level));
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
    // The simulation's own numbers: whether a table turned it on at all, and what the
    // flood it ran came to. `pending` is what is still owed at the end of the run, so a
    // pour that has not finished spreading says so instead of looking settled.
    const VoxelEngine::fluids::FluidSim& sim = impl_->updater.get_fluid_sim();
    if (!sim.enabled()) {
        std::printf("[v1] fluid: no fluid states in the block table, the simulation is off\n");
    } else {
        const VoxelEngine::fluids::FluidSim::Stats& fluid = sim.stats();
        std::printf("[v1] fluid: %llu ticks, %llu cells ticked, %d writes in the last tick, "
                    "%zu pending, %d settled, %d frozen\n",
                    static_cast<unsigned long long>(fluid.ticks),
                    static_cast<unsigned long long>(fluid.cells_ticked),
                    fluid.last_tick_writes, fluid.pending, fluid.settled, fluid.frozen);
    }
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
