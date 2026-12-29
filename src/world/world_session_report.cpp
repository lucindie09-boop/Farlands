// The session's reporting surface: the fill and frame numbers a run leaves behind,
// and the two on-demand lookups a scripted run cannot steer a camera to by hand
// (the highest water surface, one block's id and name).

#include "world/world_session_internal.hpp"

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/chunk_map.hpp"
#include "core/frustum_planes.hpp"
#include "fluids/fluid_sim.hpp"
#include "mesh/mesh_builder.hpp"
#include "mesh/mesh_fluid.hpp"
#include "mesh/mesh_manager.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace VoxelEngine {
namespace {

FluidKind family_of(int32_t id) {
    const auto block = static_cast<BlockID>(id);
    const BlockType& type = BlockRegistry::get_instance().get_block(block);
    return mesh_fluid::family_of(block, type);
}

// The performance timer's report under `label`, its own title line dropped because the
// label says which half of the run these numbers describe. Indented, so the timer's rows
// read as one block rather than as lines of the run's log.
void print_perf_timings(const PerformanceTimer& timer, const char* label) {
    std::printf("[v1] timings %s\n", label);
    const std::string report = timer.get_report();
    size_t at = 0;
    bool title_line = true;
    while (at < report.size()) {
        const size_t end = report.find('\n', at);
        const std::string line =
            report.substr(at, end == std::string::npos ? std::string::npos : end - at);
        // The report's first line is its own title; the label above says which half of the
        // run these numbers belong to, so it would only repeat itself.
        if (!title_line && !line.empty()) {
            std::printf("  %s\n", line.c_str());
        }
        title_line = false;
        if (end == std::string::npos) break;
        at = end + 1;
    }
    std::fflush(stdout);
}

// The mesh worker's own timer lives on MeshBuilder (its ScopedTimers are taken on
// worker threads, which never see the session's `perf_timer`). These are the four
// phases a build's shared-band hold splits into, in print order: the whole task,
// the band acquisition and neighbour probes, the mesher itself, and the tail
// (packs, hash, queue push) still inside the band. Worker-CPU ms summed across
// the pool -- the convoy question is what share of the hold each phase owns.
inline constexpr TimerID kWorkerPhaseTimers[] = {
    TimerID::MeshWorkerTask, TimerID::MeshWorkerBand,
    TimerID::BuildMesh, TimerID::MeshWorkerTail,
};
inline constexpr const char* kWorkerPhaseNames[] = {"task", "band", "mesh", "tail"};

// One `name=delta` pair per worker phase whose window delta reached the noise
// floor, appended to a `stream 1s` line; empty when the pool built nothing.
std::string worker_window_text(std::array<double, 4>& prev) {
    PerformanceTimer& timer = MeshBuilder::get_perf_timer();
    std::string out;
    for (size_t i = 0; i < 4; ++i) {
        const double total = timer.get_total_ms(kWorkerPhaseTimers[i]);
        const double delta = total - prev[i];
        prev[i] = total;
        if (delta >= 0.05) {
            char buf[48];
            std::snprintf(buf, sizeof buf, " %s=%.1f", kWorkerPhaseNames[i], delta);
            out += buf;
        }
    }
    return out;
}

// Walks the ring on a 4-block grid and prints the highest water surface in it, with the
// ring's surface range and the sea level beside it: "no water" alone reads as a bug, and
// the range is the answer (no column of this seed sits below sea level).
void print_water_ring(ChunkMap& map, int32_t reach_blocks, double sea_level) {
    // A 4-block grid: a sea is many blocks wide, and a per-block walk of the whole ring
    // would be a million hash lookups to say the same thing.
    constexpr int32_t kStep = 4;
    int32_t best_x = 0;
    int32_t best_y = -1;
    int32_t best_z = 0;
    // How much of the ring was walked, and how many columns hold a liquid anywhere (not
    // only at their surface).
    int32_t columns = 0;
    int32_t liquid_any = 0;
    int32_t lowest_top = WORLD_HEIGHT_Y;
    int32_t highest_top = -1;
    // The deepest water column as well as the highest surface cell: a run that needs the
    // eye under a liquid (`--air`, drowning) cannot use a one-cell sheet, and the surface
    // scan alone cannot say which column has depth.
    int32_t deep_x = 0;
    int32_t deep_z = 0;
    int32_t deep_top = -1;
    int32_t deep_depth = 0;
    for (int32_t z = -reach_blocks; z <= reach_blocks; z += kStep) {
        for (int32_t x = -reach_blocks; x <= reach_blocks; x += kStep) {
            ++columns;
            // The column's surface: the highest cell that is not air. If that cell is
            // water, the column is a sea and the cell is its surface.
            for (int32_t y = WORLD_HEIGHT_Y - 1; y > 0; --y) {
                const int32_t id = map.get_block_world(x, y, z);
                if (static_cast<BlockID>(id) == BlockIDs::AIR) continue;
                const FluidKind family = family_of(id);
                if (family != FluidKind::None) {
                    ++liquid_any;
                }
                if (family == FluidKind::Water) {
                    if (y > best_y) {
                        best_x = x;
                        best_y = y;
                        best_z = z;
                    }
                    int32_t depth = 0;
                    for (int32_t d = y; d > 0 &&
                                    family_of(map.get_block_world(x, d, z)) ==
                                        FluidKind::Water;
                         --d) {
                        ++depth;
                    }
                    if (depth > deep_depth) {
                        deep_depth = depth;
                        deep_x = x;
                        deep_z = z;
                        deep_top = y;
                    }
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
                    reach_blocks, columns, liquid_any, lowest_top, highest_top, sea_level);
    } else {
        std::printf("[v1] water: surface at %d,%d,%d (highest in the %d-block ring); "
                    "deepest %d deep at %d,%d (surface %d); "
                    "aim with --cam yaw,pitch,%d,%d,%d\n",
                    best_x, best_y, best_z, reach_blocks, deep_depth, deep_x, deep_z, deep_top,
                    best_x, best_z, best_y + 6);
    }
    std::fflush(stdout);
}

} // namespace

void WorldSession::print_timings(const char* label) {
    if (!impl_) return;
    // The timer is cumulative and never reset, so the block printed when the fill
    // settles describes the fill alone and the one printed at the end is a superset: the
    // same fill plus every measured frame. Both are printed because the two questions are
    // different ones -- a fill rate asks where the generation and meshing went, a frame
    // time asks what the frame still pays.
    print_perf_timings(impl_->perf_timer, label);
    // The worker pool's phases live on MeshBuilder's own timer, so they get their
    // own line: cumulative ms and build counts for the run so far.
    {
        PerformanceTimer& worker_timer = MeshBuilder::get_perf_timer();
        std::printf("[v1] mesh workers %s:", label);
        for (size_t i = 0; i < 4; ++i) {
            const TimerID id = kWorkerPhaseTimers[i];
            std::printf(" %s=%.1fms(x%llu)", kWorkerPhaseNames[i],
                        worker_timer.get_total_ms(id),
                        static_cast<unsigned long long>(worker_timer.get_count(id)));
        }
        std::printf("\n");
    }
    // The region ledger beside the timer block: how many merged draws are live,
    // how many chunk instances still draw their own mesh, and the member detail
    // split -- the numbers that say whether the far-field merge is actually
    // absorbing chunks or leaving them double-drawn.
    const WorldRenderStats rs = impl_->mesh.gather_render_stats();
    std::printf("[v1] regions %s: %d instances (%d meshes), %d member chunks "
                "(full=%d mid=%d far=%d), %d chunk instances visible "
                "(full=%d mid=%d far=%d), %d uploads\n",
                label, rs.far_region_instances, rs.far_region_mesh_rids,
                rs.active_region_member_chunks, rs.region_member_full,
                rs.region_member_mid, rs.region_member_far,
                rs.visible_chunk_instances_actual, rs.visible_chunk_full,
                rs.visible_chunk_mid, rs.visible_chunk_far,
                static_cast<int32_t>(rs.far_region_uploads));
    std::printf("[v1] far caches %s: eligible=%d cached=%d partial_missing=%d\n", label,
                rs.eligible_far_chunks, rs.cached_far_chunks,
                rs.regions_partial_missing_cache);
    std::fflush(stdout);
}

void WorldSession::print_perf_window() {
    if (!impl_) return;
    constexpr size_t kTimers = static_cast<size_t>(TimerID::Count);
    struct Row {
        double ms;
        const char* name;
    };
    std::array<Row, kTimers> rows{};
    // MeshQueueBuilds/MeshQueuePops are counts fed through add_sample, not
    // milliseconds: their "total" is a sum of counts, so they print as `name=N`.
    double counter_delta[2] = {};
    size_t count = 0;
    for (size_t i = 0; i < kTimers; ++i) {
        const TimerID id = static_cast<TimerID>(i);
        const double total = impl_->perf_timer.get_total_ms(id);
        const double delta = total - impl_->perf_window_prev[i];
        impl_->perf_window_prev[i] = total;
        if (id == TimerID::MeshQueueBuilds ||
            id == TimerID::MeshQueuePops) {
            counter_delta[id == TimerID::MeshQueueBuilds ? 0 : 1] = delta;
            continue;
        }
        if (delta >= 0.05) {
            rows[count++] = {delta, impl_->perf_timer.get_name(id)};
        }
    }
    std::sort(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(count),
              [](const Row& a, const Row& b) { return a.ms > b.ms; });
    std::printf("[v1] stream 1s:");
    if (count == 0 && counter_delta[0] <= 0.0 && counter_delta[1] <= 0.0) {
        std::printf(" idle");
        const std::string workers = worker_window_text(impl_->worker_window_prev);
        if (!workers.empty()) {
            std::printf(" worker%s", workers.c_str());
        }
        std::printf("\n");
    } else {
        for (size_t i = 0; i < count && i < 10; ++i) {
            std::printf(" %s %.2fms", rows[i].name, rows[i].ms);
        }
        if (counter_delta[0] > 0.0 || counter_delta[1] > 0.0) {
            std::printf(" builds=%d pops=%d", static_cast<int>(counter_delta[0]),
                        static_cast<int>(counter_delta[1]));
        }
        // The worker pool's own split, on the same window: `task` is every build's
        // whole shared-band hold summed over the pool, and band/mesh/tail are the
        // phases inside it -- the numbers the 23 ms convoy question is asked in.
        const std::string workers = worker_window_text(impl_->worker_window_prev);
        if (!workers.empty()) {
            std::printf(" worker%s", workers.c_str());
        }
        std::printf("\n");
    }
    std::fflush(stdout);
}

void WorldSession::print_region_cull(const float view_projection[16]) {
    if (!impl_) return;
    farlands::frustum::Planes planes;
    farlands::frustum::extract(view_projection, planes);
    const RegionCullReport report = impl_->mesh.measure_region_cull(planes);
    static const char* kTierNames[4] = {"full", "mid", "far", "far2"};
    for (int tier = 0; tier < 4; ++tier) {
        const int64_t on = report.verts_on[tier];
        const int64_t off = report.verts_off[tier];
        const int64_t total = on + off;
        const double off_pct = total > 0 ? 100.0 * static_cast<double>(off) / total : 0.0;
        std::printf("[v1] region-cull %s: %d/%d members on-frustum, verts on=%lld off=%lld "
                    "(%.1f%% off)\n",
                    kTierNames[tier], report.members_on[tier],
                    report.members_on[tier] + report.members_off[tier],
                    static_cast<long long>(on), static_cast<long long>(off), off_pct);
    }
    std::printf("[v1] region-cull: %d active regions (%d on-frustum, %d culled), "
                "%d member chunks in visible regions\n",
                report.regions, report.regions_on, report.regions_off, report.members);
    std::fflush(stdout);
}

void WorldSession::print_block(int32_t x, int32_t y, int32_t z) {
    if (impl_ == nullptr) return;
    const int32_t id = impl_->world.get_block_world(x, y, z);
    const BlockType& type =
        BlockRegistry::get_instance().get_block(static_cast<BlockID>(id));
    std::printf("[v1] block: %d,%d,%d = %d %s\n", x, y, z, id,
                type.name != nullptr ? type.name : "?");
    std::fflush(stdout);
}

void WorldSession::print_water() {
    if (!impl_) return;
    Impl& s = *impl_;
    print_water_ring(s.world.get_chunk_map(),
                     s.updater.get_render_distance() * CHUNK_WIDTH,
                     static_cast<double>(s.worldgen.terrain.sea_level));
}

void WorldSession::print_summary() {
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
    if (std::getenv("FARLANDS_GEN_PROFILE") != nullptr) {
        std::printf("[v1] gen: %s\n", s.world.get_generation_path_report().c_str());
    }
    // The simulation's own numbers: whether a table turned it on at all, and what the
    // flood it ran came to. `pending` is what is still owed at the end of the run, so a
    // pour that has not finished spreading says so instead of looking settled.
    const fluids::FluidSim& sim = impl_->updater.get_fluid_sim();
    if (!sim.enabled()) {
        std::printf("[v1] fluid: no fluid states in the block table, the simulation is off\n");
    } else {
        const fluids::FluidSim::Stats& fluid = sim.stats();
        std::printf("[v1] fluid: %llu ticks, %llu cells ticked, %d writes in the last tick, "
                    "%zu pending, %d settled, %d frozen\n",
                    static_cast<unsigned long long>(fluid.ticks),
                    static_cast<unsigned long long>(fluid.cells_ticked),
                    fluid.last_tick_writes, fluid.pending, fluid.settled, fluid.frozen);
    }
    std::fflush(stdout);
    // The whole run's numbers, fill included: the fill's own block was printed when it
    // settled, and this one is its superset.
    print_timings("for the run");
}

} // namespace VoxelEngine
