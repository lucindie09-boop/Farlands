// See sim_parity.hpp for what this proves and what it deliberately does not.
//
// The one thing worth knowing before reading it: the region is built by hand, not
// by `ChunkWorld`. `ChunkWorld` streams chunks from a worker pool and schedules
// them by distance from a moving player, so its output depends on frame timing --
// which is exactly what a parity run must not depend on. What the two legs share
// is the generator, the block table, the fluid simulation and the hash, and those
// are the parts whose engine-freedom is in question.

#include "world/sim_parity.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_map.hpp"
#include "fluids/chunk_fluid.hpp"
#include "fluids/fluid_sim.hpp"
#include "fluids/fluid_state_table.hpp"
#include "mesh/chunk_render_data.hpp"
#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <utility>

namespace VoxelEngine {
namespace {

// A ChunkRenderData with no GPU handles in it.
//
// Its default constructor runs `godot::RID`'s, which calls the gdextension table --
// a null pointer in a process with no engine, so the construction faults before
// `main` gets anywhere. The memory is zeroed (a zeroed RID is a null RID) and only
// the block data is constructed. This is the recipe the test fixtures already use
// (tests/chunk_map_fixture.hpp) and it is repeated here rather than shared because
// a test fixture is not something a tool or the extension may include.
//
// Nothing in this map is ever uploaded: it is a scratch world for a hash.
std::unique_ptr<ChunkRenderData> make_rid_free_chunk(std::unique_ptr<ChunkData> data) {
    void* buffer = ::operator new(sizeof(ChunkRenderData));
    std::memset(buffer, 0, sizeof(ChunkRenderData));
    auto* render_data = reinterpret_cast<ChunkRenderData*>(buffer);
    new (&render_data->data) std::unique_ptr<ChunkData>(std::move(data));
    return std::unique_ptr<ChunkRenderData>(render_data);
}

struct Region {
    int32_t first_chunk_x = 0, first_chunk_z = 0;
    int32_t last_chunk_x = 0, last_chunk_z = 0;
    int32_t first_chunk_y = 0, last_chunk_y = 0;

    [[nodiscard]] BlockHashBox box() const {
        BlockHashBox out;
        out.x0 = first_chunk_x * CHUNK_WIDTH;
        out.y0 = first_chunk_y * CHUNK_HEIGHT;
        out.z0 = first_chunk_z * CHUNK_DEPTH;
        out.x1 = (last_chunk_x + 1) * CHUNK_WIDTH - 1;
        out.y1 = (last_chunk_y + 1) * CHUNK_HEIGHT - 1;
        out.z1 = (last_chunk_z + 1) * CHUNK_DEPTH - 1;
        return out;
    }
};

double ms_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

// How many cells in the box hold a fluid state. Walked, not counted by the sim,
// because the question is what is in the world and not what the queue believes.
int64_t count_fluid(const ChunkMap& map, const BlockHashBox& box,
                    const fluids::FluidStateTable& table) {
    int64_t count = 0;
    for (int32_t y = box.y0; y <= box.y1; ++y) {
        for (int32_t z = box.z0; z <= box.z1; ++z) {
            for (int32_t x = box.x0; x <= box.x1; ++x) {
                if (table.is_fluid(static_cast<BlockID>(map.get_block_world(x, y, z)))) ++count;
            }
        }
    }
    return count;
}

} // namespace

SimParityReport run_sim_parity(const SimParityConfig& config) {
    SimParityReport report;
    const auto started = std::chrono::steady_clock::now();

    // The built-in table, so neither leg reads data/block_definitions.json. If one
    // did and the other did not, they would be comparing two different block sets.
    BlockRegistry& registry = BlockRegistry::get_instance();
    registry.initialize_default_blocks();

    // The registry's content, as a hash of name per id, so a world is compared by
    // which blocks stand where and not by the numbers a particular process happened
    // to give them (the built-in table here, `data/block_definitions.json` inside the
    // extension, which its controller loads before any of this runs).
    std::vector<uint64_t> name_hash_by_id(BlockRegistry::MAX_BLOCK_TYPES, 0);
    for (size_t id = 0; id < BlockRegistry::MAX_BLOCK_TYPES; ++id) {
        const BlockType& type = registry.get_block(static_cast<BlockID>(id));
        uint64_t name_hash = block_hash_detail::kOffsetBasis;
        if (type.name != nullptr) {
            for (const char* c = type.name; *c != '\0'; ++c) {
                name_hash = block_hash_detail::mix(name_hash, static_cast<uint64_t>(*c));
            }
            ++report.registry_blocks;
        }
        name_hash_by_id[id] = name_hash;
        report.registry_fingerprint =
            block_hash_detail::mix(report.registry_fingerprint, name_hash);
    }
    fluids::FluidStateTable table;
    table.build_from(registry);

    Region region;
    region.first_chunk_x = -1;
    region.first_chunk_z = -1;
    region.last_chunk_x = config.columns;
    region.last_chunk_z = config.columns;
    region.first_chunk_y = config.chunk_y_first;
    region.last_chunk_y = config.chunk_y_last;
    const BlockHashBox box = region.box();

    ChunkMap map;
    ChunkGenerator generator;  // default TerrainParams: no file read, own seeds
    const auto hash_world = [&]() { return block_name_box_hash(map, box, name_hash_by_id); };

    const auto generate_start = std::chrono::steady_clock::now();
    for (int32_t cy = region.first_chunk_y; cy <= region.last_chunk_y; ++cy) {
        for (int32_t cz = region.first_chunk_z; cz <= region.last_chunk_z; ++cz) {
            for (int32_t cx = region.first_chunk_x; cx <= region.last_chunk_x; ++cx) {
                auto chunk = std::make_unique<ChunkData>();
                generator.generate_chunk(*chunk, cx, cy, cz, nullptr, false);
                chunk->compute_section_flags();
                chunk->compute_fully_solid();
                // The install pass's light, which the fluid rules read: a fluid
                // cell's shape and its own light decision both come from the
                // chunk, so a region with no sky light is a different world.
                chunk->propagate_sky_light(nullptr);
                map.insert(map.get_chunk_key(cx, cy, cz),
                           make_rid_free_chunk(std::move(chunk)));
                ++report.chunks;
            }
        }
    }
    report.generate_ms = ms_since(generate_start);

    // One poured bucket, into a shaft dug for it.
    //
    // Dug rather than found: the region's middle column is solid rock all the way
    // to the top of the box (the default terrain's surface is well above it), and a
    // pour that lands inside rock floods nothing -- a parity run that compares two
    // unchanged worlds proves nothing. The shaft is cut by this function in both
    // legs, so it is part of the deterministic input, and what the flood does in it
    // is what gets compared.
    const int32_t centre_x = CHUNK_WIDTH / 2;
    const int32_t centre_z = CHUNK_DEPTH / 2;
    constexpr int32_t kShaftDepth = 6;
    constexpr int32_t kPocketRadius = 2;
    const int32_t pour_y = box.y1 - 1;
    int32_t carved = 0;
    for (int32_t dy = 0; dy < kShaftDepth; ++dy) {
        const int32_t y = pour_y - dy;
        const int32_t radius = dy == 0 ? kPocketRadius : 0;
        for (int32_t dz = -radius; dz <= radius; ++dz) {
            for (int32_t dx = -radius; dx <= radius; ++dx) {
                const int32_t x = centre_x + dx;
                const int32_t z = centre_z + dz;
                ChunkData* host = map.get_chunk_data(x / CHUNK_WIDTH, y / CHUNK_HEIGHT,
                                                     z / CHUNK_DEPTH);
                if (host == nullptr) continue;
                host->set_block(x % CHUNK_WIDTH, y % CHUNK_HEIGHT, z % CHUNK_DEPTH,
                                BlockIDs::AIR);
                ++carved;
            }
        }
    }
    (void)carved;

    fluids::FluidSim sim;
    fluids::FluidSim::Config sim_config;
    // One cell per tick is the wrong shape for a parity run: the point is a
    // settled flood, not a frame budget. 4096 cells a tick and no catch-up cap.
    sim_config.cells_per_tick = 4096;
    sim_config.max_ticks_per_frame = 1;
    sim.configure(sim_config);
    sim.set_context(map, registry, table, nullptr);

    if (pour_y > box.y0 && pour_y <= box.y1) {
        const BlockID source = table.block_for(fluids::FluidCell{FluidKind::Water, 0, false});
        ChunkData* host = map.get_chunk_data(centre_x / CHUNK_WIDTH, pour_y / CHUNK_HEIGHT,
                                             centre_z / CHUNK_DEPTH);
        if (host != nullptr) {
            host->set_block(centre_x % CHUNK_WIDTH, pour_y % CHUNK_HEIGHT,
                            centre_z % CHUNK_DEPTH, source);
            sim.notify_block_changed(centre_x, pour_y, centre_z);
        }
    }

    const auto tick_start = std::chrono::steady_clock::now();
    report.samples.push_back(SimParitySample{
        0, hash_world(), static_cast<int64_t>(sim.pending_count()), count_fluid(map, box, table)});
    for (int32_t tick = 1; tick <= config.ticks; ++tick) {
        report.ticks_run += sim.run_ticks(1);
        if (config.report_every > 0 && tick % config.report_every == 0) {
            report.samples.push_back(SimParitySample{tick, hash_world(),
                                                     static_cast<int64_t>(sim.pending_count()),
                                                     count_fluid(map, box, table)});
        }
    }
    report.tick_ms = ms_since(tick_start);

    report.final_hash = hash_world();
    report.fluid_cells = count_fluid(map, box, table);
    report.region_cells = box.cell_count();

    // The depth histogram and the y range of the flood. Reported, not asserted:
    // their job is to say WHERE a disagreement is, when one happens.
    bool any_fluid = false;
    for (int32_t y = box.y0; y <= box.y1; ++y) {
        for (int32_t z = box.z0; z <= box.z1; ++z) {
            for (int32_t x = box.x0; x <= box.x1; ++x) {
                const BlockID id = static_cast<BlockID>(map.get_block_world(x, y, z));
                const fluids::FluidCell cell = table.state_of(id);
                if (!cell.present()) continue;
                report.fluid_position_hash = block_hash_detail::mix(
                    report.fluid_position_hash,
                    (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 42) ^
                        (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 21) ^
                        static_cast<uint64_t>(static_cast<uint32_t>(z)));
                report.fluid_id_hash =
                    block_hash_detail::mix(report.fluid_id_hash, static_cast<uint64_t>(id));
                if (cell.depth < 8) ++report.fluid_depth_counts[cell.depth];
                if (!any_fluid) {
                    report.fluid_min_y = y;
                    report.fluid_max_y = y;
                    any_fluid = true;
                } else {
                    report.fluid_min_y = std::min<int64_t>(report.fluid_min_y, y);
                    report.fluid_max_y = std::max<int64_t>(report.fluid_max_y, y);
                }
            }
        }
    }
    (void)started;
    return report;
}

std::string format_sim_parity(const SimParityReport& report) {
    std::string out;
    char line[256];
    // Every line carries the same prefix so one `grep '^\[parity\]'` finds them
    // and nothing else, in either process.
    for (const SimParitySample& sample : report.samples) {
        std::snprintf(line, sizeof(line), "[parity] tick=%d hash=%016llx pending=%lld fluid=%lld\n",
                      sample.tick, static_cast<unsigned long long>(sample.hash),
                      static_cast<long long>(sample.fluid_pending),
                      static_cast<long long>(sample.fluid_cells));
        out += line;
    }
    std::snprintf(line, sizeof(line),
                  "[parity] final hash=%016llx chunks=%lld cells=%lld fluid=%lld ticks=%lld "
                  "depth=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld y=%lld..%lld "
                  "pos=%016llx\n",
                  static_cast<unsigned long long>(report.final_hash),
                  static_cast<long long>(report.chunks),
                  static_cast<long long>(report.region_cells),
                  static_cast<long long>(report.fluid_cells),
                  static_cast<long long>(report.ticks_run),
                  static_cast<long long>(report.fluid_depth_counts[0]),
                  static_cast<long long>(report.fluid_depth_counts[1]),
                  static_cast<long long>(report.fluid_depth_counts[2]),
                  static_cast<long long>(report.fluid_depth_counts[3]),
                  static_cast<long long>(report.fluid_depth_counts[4]),
                  static_cast<long long>(report.fluid_depth_counts[5]),
                  static_cast<long long>(report.fluid_depth_counts[6]),
                  static_cast<long long>(report.fluid_depth_counts[7]),
                  static_cast<long long>(report.fluid_min_y),
                  static_cast<long long>(report.fluid_max_y),
                  static_cast<unsigned long long>(report.fluid_position_hash));
    out += line;
    // Not part of the comparison: how THIS process numbers its blocks. The two legs
    // are expected to differ here (the extension's controller has loaded
    // data/block_definitions.json), and a reader who sees the hashes agree while this
    // line does not is reading exactly the case the name-based hash exists for.
    std::snprintf(line, sizeof(line), "[parity-registry] blocks=%lld fingerprint=%016llx ids=%016llx\n",
                  static_cast<long long>(report.registry_blocks),
                  static_cast<unsigned long long>(report.registry_fingerprint),
                  static_cast<unsigned long long>(report.fluid_id_hash));
    out += line;
    return out;
}

} // namespace VoxelEngine
