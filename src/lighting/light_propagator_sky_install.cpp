// Sky light, second unit: the chunk-install pass.
//
// scatter_sky_light_region (and its _locked form, which the install worker calls
// inside a band it already holds) is the additive half of the sky channel: when a
// chunk arrives, its own column scan has already written the open columns, so the
// pass walks only the cells that can beat a neighbour -- the arriving chunk's
// shade plus its six border planes -- and lets the ordinary add walk relax what
// it found. The walks themselves and the recompute-column entries are in
// light_propagator_sky.cpp; the shared helpers are in
// light_propagator_sky_internal.hpp. See that file's header comment for why the
// pass is affordable and why liquid cells are shade but never walked.

#include "lighting/light_propagator.hpp"
#include "lighting/light_propagator_sky_internal.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"

#include <cstddef>
#include <cstdint>

namespace VoxelEngine {

// ---------------------------------------------------------------------------
// The install pass.
// ---------------------------------------------------------------------------

namespace {

// The 3x3x3 the caller has locked, addressable by cell coordinates that may step
// one chunk out of the centre.
struct SkyRegionGrid {
    ChunkData* chunks[3][3][3] = {};
    int32_t cx = 0;
    int32_t cy = 0;
    int32_t cz = 0;

    [[nodiscard]] ChunkData* chunk_at(int32_t dcx, int32_t dcy, int32_t dcz) const noexcept {
        if (!sky_in_band(dcx, dcy, dcz)) return nullptr;
        return chunks[dcx + 1][dcy + 1][dcz + 1];
    }
};

// Wraps a cell coordinate that may sit one chunk out, the same arithmetic the
// walks perform on every step, and reports which chunk the cell ended up in.
inline void sky_unwrap(int32_t& x, int32_t& y, int32_t& z,
                       int32_t& dcx, int32_t& dcy, int32_t& dcz) noexcept {
    if (x < 0) { x += CHUNK_WIDTH; --dcx; }
    else if (x >= CHUNK_WIDTH) { x -= CHUNK_WIDTH; ++dcx; }
    if (y < 0) { y += CHUNK_HEIGHT; --dcy; }
    else if (y >= CHUNK_HEIGHT) { y -= CHUNK_HEIGHT; ++dcy; }
    if (z < 0) { z += CHUNK_DEPTH; --dcz; }
    else if (z >= CHUNK_DEPTH) { z -= CHUNK_DEPTH; ++dcz; }
}

// Reads one cell by centre-chunk-local coordinates, following the coordinate out
// into the neighbouring chunk when it falls outside. The coordinate is rewritten
// in place so the caller can use it for a node. False means "not resident", which
// is not the same answer as "dark".
[[nodiscard]] bool sky_read_level(const SkyRegionGrid& grid, int32_t& x, int32_t& y, int32_t& z,
                                  int32_t& dcx, int32_t& dcy, int32_t& dcz, uint8_t& level) {
    dcx = 0; dcy = 0; dcz = 0;
    sky_unwrap(x, y, z, dcx, dcy, dcz);
    ChunkData* c = grid.chunk_at(dcx, dcy, dcz);
    if (!c) return false;
    level = c->get_sky_light_unsafe(x, y, z);
    return true;
}

[[nodiscard]] bool sky_read_block(const SkyRegionGrid& grid, int32_t x, int32_t y, int32_t z,
                                  BlockID& id) {
    int32_t dcx = 0, dcy = 0, dcz = 0;
    sky_unwrap(x, y, z, dcx, dcy, dcz);
    ChunkData* c = grid.chunk_at(dcx, dcy, dcz);
    if (!c) return false;
    id = c->get_block_unsafe(x, y, z);
    return true;
}

}  // namespace

uint32_t LightPropagator::scatter_sky_light_region(int32_t cx, int32_t cy, int32_t cz) {
    uint32_t modified = 0;
    {
        uint64_t keys[27];
        int idx = 0;
        for (int32_t dz = -1; dz <= 1; ++dz)
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx)
                    keys[idx++] = chunk_map->get_chunk_key(cx + dx, cy + dy, cz + dz);
        auto lock = chunk_map->lock_keys_exclusive(keys);
        ChunkData* region[3][3][3] = {};
        for (int32_t dz = -1; dz <= 1; ++dz)
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx)
                    region[dx + 1][dy + 1][dz + 1] = chunk_map->get_chunk_data_fast(cx + dx, cy + dy, cz + dz);
        modified = scatter_sky_light_region_locked(cx, cy, cz, region);
    }
    if (remesh_target != nullptr && modified != 0) {
        for (int32_t dz = -1; dz <= 1; ++dz)
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx)
                    if ((modified & sky_slot_bit(dx, dy, dz)) != 0)
                        remesh_target->mark_chunk_dirty_for_light(cx + dx, cy + dy, cz + dz);
    }
    return modified;
}

uint32_t LightPropagator::scatter_sky_light_region_locked(int32_t cx, int32_t cy, int32_t cz,
                                                          ChunkData* const region[3][3][3]) {
    ChunkData* centre = region[1][1][1];
    if (!centre) return 0;

    SkyRegionGrid grid;
    grid.cx = cx;
    grid.cy = cy;
    grid.cz = cz;
    for (int32_t dz = -1; dz <= 1; ++dz) {
        for (int32_t dy = -1; dy <= 1; ++dy) {
            for (int32_t dx = -1; dx <= 1; ++dx) {
                grid.chunks[dx + 1][dy + 1][dz + 1] = region[dx + 1][dy + 1][dz + 1];
            }
        }
    }

    const BlockRegistry& registry = BlockRegistry::get_instance();
    sky_add_buffer.clear();

    // (1) The arriving chunk's own shade. Only a source that can BEAT a cell is
    // pushed, and only cells the scan recorded shade in are looked at -- so an open
    // chunk, an ocean and a solid chunk all cost one flag test.
    if (centre->has_sky_shade()) {
        for (int32_t y = 0; y < CHUNK_HEIGHT; ++y) {
            for (int32_t z = 0; z < CHUNK_DEPTH; ++z) {
                for (int32_t x = 0; x < CHUNK_WIDTH; ++x) {
                    const uint8_t level = centre->get_sky_light_unsafe(x, y, z);
                    if (level == 15) continue;
                    const BlockID id = centre->get_block_unsafe(x, y, z);
                    const BlockType& type = registry.get_block(id);
                    if (!sky_is_shade_type(type)) continue;

                    const int needed = static_cast<int>(level) + 1 + type.light_opacity;
                    for (int i = 0; i < 6; ++i) {
                        int32_t nx = x + kDiamondOffsets[i][0];
                        int32_t ny = y + kDiamondOffsets[i][1];
                        int32_t nz = z + kDiamondOffsets[i][2];
                        int32_t dcx = 0, dcy = 0, dcz = 0;
                        uint8_t neighbour_level = 0;
                        if (!sky_read_level(grid, nx, ny, nz, dcx, dcy, dcz, neighbour_level)) continue;
                        if (neighbour_level <= needed) continue;
                        sky_add_buffer.push_back({cx + dcx, cy + dcy, cz + dcz,
                                                  static_cast<int16_t>(nx), static_cast<int16_t>(ny),
                                                  static_cast<int16_t>(nz), neighbour_level});
                    }
                }
            }
        }
    }

    // (2) The arriving chunk's own border cells that can improve a cell across the
    // border. (1) already covers the other direction -- a shaded border cell of the
    // arriving chunk reads its neighbour as a source -- but a bright cell of this
    // chunk lighting a neighbour's shade is a source nothing else would push, and
    // it is what a cliff face or a wall standing on a chunk line needs.
    for (int dir = 0; dir < 6; ++dir) {
        // A neighbour with no shade of its own has no non-opaque, non-liquid
        // cell below full sky, so no cell on this face can be improved by the
        // arriving chunk. Skipping the face avoids walking its 32x32 plane for
        // nothing; on a plain or an ocean that is every face.
        const int32_t ndx = kDiamondOffsets[dir][0];
        const int32_t ndy = kDiamondOffsets[dir][1];
        const int32_t ndz = kDiamondOffsets[dir][2];
        const ChunkData* target_chunk = region[1 + ndx][1 + ndy][1 + ndz];
        if (target_chunk == nullptr || !target_chunk->has_sky_shade()) continue;

        const int32_t axis = kDiamondOffsets[dir][0] != 0 ? 0 : (kDiamondOffsets[dir][1] != 0 ? 1 : 2);
        const int32_t step = kDiamondOffsets[dir][axis];  // +1 or -1
        const int32_t extent = axis == 0 ? CHUNK_WIDTH : (axis == 1 ? CHUNK_HEIGHT : CHUNK_DEPTH);
        const int32_t fixed = step > 0 ? extent - 1 : 0;
        const int32_t a_max = axis == 0 ? CHUNK_HEIGHT : CHUNK_WIDTH;
        const int32_t b_max = axis == 2 ? CHUNK_HEIGHT : CHUNK_DEPTH;

        for (int32_t a = 0; a < a_max; ++a) {
            for (int32_t b = 0; b < b_max; ++b) {
                int32_t x = 0, y = 0, z = 0;
                if (axis == 0) { x = fixed; y = a; z = b; }
                else if (axis == 1) { x = a; y = fixed; z = b; }
                else { x = a; y = b; z = fixed; }

                const uint8_t level = centre->get_sky_light_unsafe(x, y, z);
                if (level <= 1) continue;

                int32_t tx = x + kDiamondOffsets[dir][0];
                int32_t ty = y + kDiamondOffsets[dir][1];
                int32_t tz = z + kDiamondOffsets[dir][2];
                int32_t dcx = 0, dcy = 0, dcz = 0;
                uint8_t target_level = 0;
                if (!sky_read_level(grid, tx, ty, tz, dcx, dcy, dcz, target_level)) continue;
                // Cheap necessary condition before the block lookup: a step costs at
                // least one level, so a source only a level above the target cannot
                // improve it whatever the target's opacity is.
                if (level <= static_cast<uint8_t>(target_level + 1)) continue;

                BlockID target_id = BlockIDs::AIR;
                if (!sky_read_block(grid, tx, ty, tz, target_id)) continue;
                const BlockType& target_type = registry.get_block(target_id);
                if (!sky_is_shade_type(target_type)) continue;
                const int needed = static_cast<int>(target_level) + 1 + target_type.light_opacity;
                if (static_cast<int>(level) <= needed) continue;

                // Push this chunk's own cell as the source. The walk recomputes the
                // exact amount that crosses into the target.
                sky_add_buffer.push_back({cx, cy, cz, static_cast<int16_t>(x), static_cast<int16_t>(y),
                                          static_cast<int16_t>(z), level});
            }
        }
    }

    if (sky_add_buffer.empty()) return 0;

    uint32_t modified = 0;
    sky_propagate_add_locked(sky_add_buffer, cx, cy, cz, &modified);
    return modified;
}

}  // namespace VoxelEngine
