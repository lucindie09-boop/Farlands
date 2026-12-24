// The pond. See vk_pond.hpp for why a run needs one.

#include "src/client/render/vk_pond.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "mesh/mesh_fluid.hpp"
#include "world/block_editor.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// The highest cell in the column that is not air, or 0 for a column that has no ground
// at all (a chunk that has not arrived reads as air).
int32_t column_surface(const VoxelEngine::ChunkMap& map, int32_t x, int32_t z, int32_t& id) {
    for (int32_t y = VoxelEngine::WORLD_HEIGHT_Y - 1; y > 0; --y) {
        const auto found =
            static_cast<VoxelEngine::BlockID>(map.get_block_world(x, y, z));
        if (found == VoxelEngine::BlockIDs::AIR) continue;
        id = static_cast<int32_t>(found);
        return y;
    }
    id = 0;
    return 0;
}

} // namespace

int32_t fill_pond(VoxelEngine::BlockEditor& editor, const VoxelEngine::ChunkMap& map,
                  int32_t centre_x, int32_t centre_z, int32_t radius, int32_t& surface_y) {
    int32_t centre_id = 0;
    surface_y = column_surface(map, centre_x, centre_z, centre_id);
    if (surface_y <= 0) {
        return 0;
    }
    // Only a solid can be turned into water: pouring a lake onto trees or on top of a
    // block of ice would be a different picture from the one this flag promises.
    const auto& centre_type = VoxelEngine::BlockRegistry::get_instance().get_block(
        static_cast<VoxelEngine::BlockID>(centre_id));
    if (VoxelEngine::mesh_fluid::family_of(static_cast<VoxelEngine::BlockID>(centre_id),
                                          centre_type) != VoxelEngine::FluidKind::None) {
        return 0;
    }

    // A lake is one flat top, so every column that reaches within `kDepth` of the centre's
    // surface gets water from its own surface UP to that height. A shallower column keeps
    // its ground and the air above it becomes water; a deeper one is left alone, which
    // makes the shoreline. Filling only the top cell of each column instead would leave a
    // staircase of one-cell ponds, which is what this looked like first.
    constexpr int32_t kDepth = 6;
    int32_t written = 0;
    for (int32_t dz = -radius; dz <= radius; ++dz) {
        for (int32_t dx = -radius; dx <= radius; ++dx) {
            int32_t id = 0;
            const int32_t y = column_surface(map, centre_x + dx, centre_z + dz, id);
            if (y <= 0 || y < surface_y - kDepth || y > surface_y) continue;
            const auto& type =
                VoxelEngine::BlockRegistry::get_instance().get_block(
                    static_cast<VoxelEngine::BlockID>(id));
            if (VoxelEngine::mesh_fluid::family_of(static_cast<VoxelEngine::BlockID>(id), type) !=
                VoxelEngine::FluidKind::None) {
                continue;  // already liquid: leave it as it is
            }
            for (int32_t fill = y + 1; fill <= surface_y; ++fill) {
                // The LIVE source, not the still `surface_water` worldgen emits: V1 ticks
                // the fluid simulation now, so the sheet is water the sim owns and its rim
                // spreads outward as runoff instead of ending at a square's edge.
                editor.place_block(centre_x + dx, fill, centre_z + dz,
                                   VoxelEngine::BlockIDs::WATER);
                ++written;
            }
        }
    }
    return written;
}

bool pour_once(VoxelEngine::BlockEditor& editor, const VoxelEngine::ChunkMap& map, Camera& camera,
               int32_t radius, bool keep_camera, bool& done) {
    if (radius <= 0 || done) {
        return false;
    }
    done = true;
    int32_t surface_y = 0;
    const int32_t written = fill_pond(editor, map, static_cast<int32_t>(std::floor(camera.x)),
                                      static_cast<int32_t>(std::floor(camera.z)), radius, surface_y);
    std::printf("[v1] pond: %d cells of live water at y=%d in a %d-block square\n", written,
                surface_y, radius * 2 + 1);
    std::fflush(stdout);
    if (written > 0 && !keep_camera) {
        // Above the sheet, looking down at it: the shot's own camera.
        camera.y = static_cast<float>(surface_y) + 6.0f;
        camera.pitch = -30.0f * kDegreesToRadians;
    }
    return written > 0;
}

} // namespace detail
} // namespace vk1
