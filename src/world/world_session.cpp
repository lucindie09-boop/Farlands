// The world half of a session: the world, mesh and light code behind one
// object, driven by a caller's eye and drawn through the render-device seam.
//
// The wiring in `start` keeps a fixed order and no material manager (a driver takes
// the ids it needs). The fluid state
// table is built here from the block table, after it
// is read, and the edit listeners are pointed at the updater, which is what makes
// poured water flow instead of sitting where the bucket wrote it. The order matters:
// the map and scheduler before the mesh manager that reads them,
// the propagator before the world that runs it, the world before the updater that
// steers it, and the fluid table after the world the simulation reads.

#include "world/world_session.hpp"

#include "world/world_session_internal.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_map.hpp"
#include "core/platform.hpp"
#include "mesh/far2_lod.hpp"
#include "mesh/mesh_fluid.hpp"
#include "mesh/mesh_manager.hpp"
#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"
#include "world/block_editor.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"
#include "worldgen/biome_config.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace VoxelEngine {
namespace {

// The key a session registers its one solid material with. The device keeps the
// pointer and hands back an id, and both of a chunk's surfaces point at material ids
// the driver chose: a single-material driver gives both surfaces the same id.
constexpr int kSingleMaterialKey = 0;

double ms_between(std::chrono::steady_clock::time_point from,
                  std::chrono::steady_clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

// Runs the world's per-frame update and, when the update alone is slow, names
// the phases that spent it. Takes the members rather than Impl: the struct is
// private to WorldSession.
void tick_world_update(WorldUpdater& updater, ChunkWorld& world,
                       PerformanceTimer& perf_timer,
                       uint64_t& chunks_processed_total, double delta) {
    constexpr size_t kT = static_cast<size_t>(TimerID::Count);
    std::array<double, kT> before{};
    for (size_t i = 0; i < kT; ++i) {
        before[i] = perf_timer.get_total_ms(static_cast<TimerID>(i));
    }
    const auto t0 = std::chrono::steady_clock::now();
    // The whole per-frame pipeline, in order: generation sweep,
    // completion drains (install, light, dirty), mesh queue, upload, unload.
    updater.update(false, world.get_epoch(), chunks_processed_total, delta);
    const double update_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
    if (update_ms <= 12.0) return;
    struct Row { double ms; const char* name; };
    std::array<Row, kT> rows{};
    size_t n = 0;
    for (size_t i = 0; i < kT; ++i) {
        const TimerID id = static_cast<TimerID>(i);
        const double d = perf_timer.get_total_ms(id) - before[i];
        if (d >= 0.05) rows[n++] = {d, perf_timer.get_name(id)};
    }
    std::sort(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(n),
              [](const Row& a, const Row& b) { return a.ms > b.ms; });
    std::printf("[slow-world] %.2f ms:", update_ms);
    for (size_t i = 0; i < n && i < 8; ++i) {
        std::printf(" %s %.2f", rows[i].name, rows[i].ms);
    }
    std::printf("\n");
    std::fflush(stdout);
}

} // namespace

WorldSession::WorldSession() = default;

WorldSession::~WorldSession() {
    // Stop the pool BEFORE the members it fed are destroyed. `ThreadPool` joins in its
    // own destructor, and that is the LAST member to go, so a run that ends with work
    // still queued tears the world and the mesh manager down underneath their own
    // workers. `shutdown` is idempotent, so the pool still joins in its own destructor.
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

bool WorldSession::start(render::RenderDevice& device, render::MaterialId water_material,
                         int32_t render_distance, std::string& why,
                         int32_t region_size_xz, int32_t lod0_min_distance,
                         int32_t far2_dist, float far2_lvl) {
    impl_ = std::make_unique<Impl>();
    Impl& s = *impl_;
    s.device = &device;

    // The fluid states are resolved out of whatever table the host loaded -- by SCANNING
    // it for blocks that declare a "fluid" state, never from a list of ids -- so this
    // has to happen after the read and before the first tick. A table with no states
    // leaves the simulation disabled rather than broken, and every entry point a no-op.
    const int fluid_states = s.fluid_state_table.build_from(BlockRegistry::get_instance());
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
    // The far-merge tuning lands before any region exists: the key grid is
    // baked from the region size, so it cannot move mid-run.
    if (region_size_xz > 0) {
        s.mesh.set_far_merge_tuning(region_size_xz, s.mesh.lod0_region_min_distance());
    }
    if (lod0_min_distance > 0) {
        s.mesh.set_far_merge_tuning(s.mesh.far_region_size_xz(), lod0_min_distance);
    }
    apply_game_lod(s.mesh, s.updater, render_distance);
    apply_far2_lod(s.mesh, far2_dist, far2_lvl);
    s.far2_distance = far2_dist;
    s.far2_detail = far2_lvl;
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
    (void)load_worldgen(s.worldgen);
    // Then the save, exactly as the game loads it: the seed and the persisted terrain
    // parameters live in world.meta, so a world the game (or an earlier run) wrote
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
    }
    // load_world_metadata ends in set_biome_size(params.biome_size): the save's value wins
    // over the world's default 0.25 and the scales derive from it. Re-derive under the current one.
    set_biome_size(s.worldgen.terrain, s.worldgen.terrain.biome_size);
    if (!s.had_save && !s.world.save_world_metadata(s.worldgen.terrain)) std::fprintf(stderr, "[v1] save: world.meta write failed\n");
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
    // There is no editor distance of its own in a bare session, so the two are the
    // same one: the two are separate knobs in the game and leaving the editor one at
    // its default would make one of the two code paths disagree with the other.
    s.updater.set_editor_render_distance(render_distance);
    // Two materials, because the game has two: a liquid face wears the water pipeline
    // (blended, with the flow and the glint) and every other face the chunk one. The
    // water id comes from the caller's device; a driver with no water material gets
    // the solid one back, which is what an invalid id already means here.
    const render::MaterialId solid_id = s.material;
    const render::MaterialId water_id = water_material;
    s.updater.set_surface_materials_source([solid_id, water_id]() {
        MeshSurfaceMaterials materials;
        materials.solid = solid_id;
        materials.water = water_id != render::kInvalidMaterial ? water_id : solid_id;
        return materials;
    });

    // Every edit that lands in an edit map wakes the fluid simulation:
    // the main-thread form for the
    // editor and a paste, and the POSTED form for a generation worker applying a saved
    // edit map (posting is what keeps that off the simulation's own queue).
    s.world.set_edit_listener([&s](int32_t x, int32_t y, int32_t z) {
        s.updater.notify_block_edit(x, y, z);
    });
    s.world.set_worker_edit_listener([&s](int32_t x, int32_t y, int32_t z) {
        s.updater.post_block_edit(x, y, z);
    });

    s.started_at = std::chrono::steady_clock::now();
    return true;
}

void WorldSession::tick(const farlands::Vec3& eye, double delta) {
    if (!impl_) return;
    Impl& s = *impl_;
    // The eye's two per-frame destinations: the updater's idea of the player, and the
    // cull boxes the world's vertex shaders move out from under it. Both of the
    // Shaders menu's geometry effects are vertex shaders, so the boxes that describe
    // where the world is BEFORE the shader moved it are too small at the edge of the
    // ring. `MeshManager::update_world_cull` compensates for that; with the
    // bend off it returns after one distance check, so a run that never squishes pays
    // nothing for the call. Once per block of camera movement, not once per frame.
    s.updater.set_player_position(eye);
    s.mesh.update_world_cull(eye);
    tick_world_update(s.updater, s.world, s.perf_timer, s.chunks_processed_total, delta);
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

bool WorldSession::busy() {
    if (impl_ == nullptr) return false;
    Impl& s = *impl_;
    // Lighting counts too: a chunk lit late is a chunk drawn with the light of its
    // neighbours before they arrived, which is the same geometry in a different colour.
    return !s.settled || s.mesh.has_pending_mesh_work() || s.mesh.size() != 0 ||
           s.world.pending_lighting_count() != 0;
}

StreamTotals WorldSession::totals() {
    StreamTotals out;
    if (!impl_) return out;
    Impl& s = *impl_;
    out.resident_chunks = static_cast<int32_t>(s.world.get_chunk_map().size());
    out.surfaces = 0; // the driver fills this from its own device stats
    out.fill_ms = s.fill_ms;
    out.fill_chunks = s.fill_chunks;
    out.settled = s.settled;
    out.elapsed_ms = s.elapsed_ms;
    return out;
}

StreamBacklog WorldSession::backlog() {
    StreamBacklog out;
    if (!impl_) return out;
    Impl& s = *impl_;
    out.pending_installs = static_cast<int32_t>(s.world.pending_install_count());
    out.pending_lighting = static_cast<int32_t>(s.world.pending_lighting_count());
    out.pending_dirty_mesh = static_cast<int32_t>(s.world.pending_dirty_stage_count());
    out.mesh_queue = static_cast<int32_t>(s.mesh.size());
    out.immediate_mesh_queue = static_cast<int32_t>(s.mesh.immediate_queue_size());
    out.pending_mesh_reasons = static_cast<int32_t>(s.mesh.pending_mesh_reasons());
    out.far_regions = static_cast<int32_t>(s.mesh.far_region_count());
    out.completed_far_regions = s.mesh.completed_far_region_meshes_pending();
    out.active_far_regions = s.mesh.active_far_region_draws();
    out.far_region_sources = s.mesh.far_region_source_total();
    out.visible_chunk_instances = s.mesh.visible_chunk_instance_count();
    return out;
}

bool WorldSession::set_render_distance(int32_t chunks) {
    if (!impl_ || chunks <= 0) {
        return false;
    }
    Impl& s = *impl_;
    s.render_distance = chunks;
    // Three knobs, moved together: the updater's streaming ring and the
    // mesh manager's draw ring.
    s.updater.set_render_distance(chunks);
    s.updater.set_editor_render_distance(chunks);
    s.mesh.set_mesh_render_distance(chunks);
    return true;
}

int32_t WorldSession::render_distance() const {
    return impl_ ? impl_->render_distance : 0;
}

int32_t WorldSession::worker_count() const {
    return impl_ ? static_cast<int32_t>(impl_->pool.get_worker_count()) : 0;
}

int32_t WorldSession::far_region_size_xz() const {
    return impl_ ? impl_->mesh.far_region_size_xz() : 0;
}

int32_t WorldSession::lod0_region_min_distance() const {
    return impl_ ? impl_->mesh.lod0_region_min_distance() : 0;
}

int64_t WorldSession::world_seed() const {
    return impl_ ? static_cast<int64_t>(impl_->worldgen.terrain.seed) : 0;
}

const char* WorldSession::biome_name_at(int32_t x, int32_t z) const {
    // The updater's own estimator -- the same one generation uses -- so a status row
    // cannot disagree with the terrain under the crosshair.
    if (!impl_) return "-";
    return biome_name(impl_->updater.biome_at(x, z));
}

render::RenderDevice* WorldSession::render_device() const {
    return impl_ ? impl_->device : nullptr;
}

BlockEditor& WorldSession::block_editor() {
    return impl_->editor;
}

ChunkMap& WorldSession::chunk_map() {
    // A run that failed to start has no world; the fallback answers every query
    // "nothing is here" rather than crashing, which is the right answer for a world
    // that was never built.
    static ChunkMap empty;
    return impl_ ? impl_->world.get_chunk_map() : empty;
}

ChunkWorld& WorldSession::chunk_world() {
    static ChunkWorld empty;
    return impl_ ? impl_->world : empty;
}

CollisionResolver& WorldSession::collision_resolver() {
    // A body that is not being driven is not asked to collide: the caller only
    // reaches here after a successful `start`. The fallback answers every query
    // "nothing is solid".
    if (!impl_) {
        static CollisionResolver empty{nullptr};
        return empty;
    }
    return impl_->resolver;
}

ThreadPool* WorldSession::thread_pool() {
    // The pool `start` built, handed out per call the way `PathService::submit` takes
    // it: the pointer is only ever dereferenced while this session is being driven.
    return impl_ ? &impl_->pool : nullptr;
}

WorldUpdater& WorldSession::world_updater() {
    return impl_->updater;
}

PerformanceTimer& WorldSession::perf_timer() {
    return impl_->perf_timer;
}

bool WorldSession::load_inventory(Inventory& inventory) {
    if (impl_ == nullptr) {
        return false;
    }
    return impl_->world.load_inventory(inventory);
}

bool WorldSession::opened_save() const { return impl_ != nullptr && impl_->had_save; }

void WorldSession::save_state(const Inventory& inventory, const char* dir_label) {
    if (impl_ == nullptr) {
        return;
    }
    Impl& s = *impl_;
    // The quit path (chunk_manager.cpp): wait for the writes that are already
    // in flight, then the metadata and the inventory. The chunks themselves are sparse
    // edit maps, so this is the only place a run's edits reach the disk at all.
    const size_t edit_maps = s.world.get_chunk_edit_maps().size();
    s.world.flush_dirty_chunks(true, 5.0);
    if (!s.world.save_world_metadata(s.worldgen.terrain)) std::fprintf(stderr, "[v1] save: world.meta write failed\n");
    if (!s.world.save_inventory(inventory)) std::fprintf(stderr, "[v1] save: inventory write failed\n");
    // Counted, not assumed: a flush that wrote nothing and one that wrote a chunk both
    // look like a quiet exit otherwise, and the difference is the whole point of the step.
    size_t files = 0;
    std::vector<std::string> listed;
    if (farlands::active_platform().list_directory("user://chunks", listed)) {
        files = listed.size();
    }
    std::printf("[v1] save: %zu edit maps, %zu files in user://chunks\n", edit_maps, files);
    std::printf("[v1] save: flushed to %s\n", dir_label != nullptr ? dir_label : "(no host)");
    std::fflush(stdout);
}

} // namespace VoxelEngine
