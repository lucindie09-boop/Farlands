// The headless probes over a streamed world: see vk_stream_view.hpp.

#include "src/client/render/vk_stream_view.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "mesh/mesh_fluid.hpp"
#include "world/chunk_world.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

VoxelEngine::FluidKind family_of(int32_t id) {
    const auto block = static_cast<VoxelEngine::BlockID>(id);
    const VoxelEngine::BlockType& type =
        VoxelEngine::BlockRegistry::get_instance().get_block(block);
    return VoxelEngine::mesh_fluid::family_of(block, type);
}

} // namespace

void print_water_ring(VoxelEngine::ChunkMap& map, int32_t reach_blocks, double sea_level) {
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
    int32_t lowest_top = VoxelEngine::WORLD_HEIGHT_Y;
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
            for (int32_t y = VoxelEngine::WORLD_HEIGHT_Y - 1; y > 0; --y) {
                const int32_t id = map.get_block_world(x, y, z);
                if (static_cast<VoxelEngine::BlockID>(id) == VoxelEngine::BlockIDs::AIR) continue;
                const VoxelEngine::FluidKind family = family_of(id);
                if (family != VoxelEngine::FluidKind::None) {
                    ++liquid_any;
                }
                if (family == VoxelEngine::FluidKind::Water) {
                    if (y > best_y) {
                        best_x = x;
                        best_y = y;
                        best_z = z;
                    }
                    int32_t depth = 0;
                    for (int32_t d = y; d > 0 &&
                                    family_of(map.get_block_world(x, d, z)) ==
                                        VoxelEngine::FluidKind::Water;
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

void print_perf_timings(const VoxelEngine::PerformanceTimer& timer, const char* label) {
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

void print_world_block(VoxelEngine::ChunkWorld& world, int32_t x, int32_t y, int32_t z) {
    const int32_t id = world.get_block_world(x, y, z);
    const VoxelEngine::BlockType& type =
        VoxelEngine::BlockRegistry::get_instance().get_block(static_cast<VoxelEngine::BlockID>(id));
    std::printf("[v1] block: %d,%d,%d = %d %s\n", x, y, z, id,
                type.name != nullptr ? type.name : "?");
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
