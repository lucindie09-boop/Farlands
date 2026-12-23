#ifndef FARLANDS_PARITY_BEYOND_INTERNAL_HPP
#define FARLANDS_PARITY_BEYOND_INTERNAL_HPP

// The scaffolding the two halves of the beyond-simulation parity run share: the line
// writer, the float hashing, and the scratch region the player and the item drops stand on.
//
// Not a rule -- a rule is something the game and a client both obey, and this is not. It is
// here so `parity_beyond.cpp` (the ring and the walk) and `parity_beyond_items.cpp` (the
// drops) write a line the same way and stand on the same ground, instead of two copies of
// either that could drift apart.

#include "core/block_hash.hpp"
#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "mesh/chunk_render_data.hpp"
#include "core/chunk_map.hpp"
#include "world/parity_beyond.hpp"
#include "world/parity_chunk.hpp"
#include "worldgen/chunk_generator.hpp"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace VoxelEngine {
namespace parity_detail {

// ---------------------------------------------------------------------------
// Lines and hashes
// ---------------------------------------------------------------------------

inline void add(std::string& out, const char* format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    out += buffer;
    out += '\n';
}

// A float's own bits, so a position that differs in the ninth digit still hashes
// differently. Rounding to a printed decimal first would hide exactly the drift a parity
// hash exists to find.
inline uint64_t bits_of(float value) {
    uint32_t raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return static_cast<uint64_t>(raw);
}

inline uint64_t hash_vec(uint64_t hash, const farlands::Vec3& v) {
    hash = block_hash_detail::mix(hash, bits_of(v.x));
    hash = block_hash_detail::mix(hash, bits_of(v.y));
    hash = block_hash_detail::mix(hash, bits_of(v.z));
    return hash;
}

// ---------------------------------------------------------------------------
// The region both phases run on
// ---------------------------------------------------------------------------

inline constexpr int32_t kCentreX = 16;
inline constexpr int32_t kCentreZ = 16;
// Three columns a side, which is 96 blocks of ground: more than a 100-tick walk covers.
inline constexpr int32_t kColumnChunks = 1;
// The slices generated around the surface: the surface's own slice, one below and one
// above, so a body has ground under it and air over it.
inline constexpr int32_t kSlicesEachWay = 1;

struct Region {
    ChunkMap map;
    // Default `TerrainParams`: no file read and its own seeds, so the region is the same
    // ground in either process.
    ChunkGenerator generator;
    int32_t surface_y = 0;
    // The first air cell over the pad, once one is cut: where a body stands.
    int32_t pad_y = 0;
    int64_t chunks = 0;

    void build() {
        surface_y = generator.find_surface_y(kCentreX, kCentreZ);
        const int32_t centre_slice = surface_y / CHUNK_HEIGHT;
        for (int32_t cy = centre_slice - kSlicesEachWay; cy <= centre_slice + kSlicesEachWay;
             ++cy) {
            for (int32_t cz = -kColumnChunks; cz <= kColumnChunks; ++cz) {
                for (int32_t cx = -kColumnChunks; cx <= kColumnChunks; ++cx) {
                    auto chunk = std::make_unique<ChunkData>();
                    generator.generate_chunk(*chunk, cx, cy, cz, nullptr, false);
                    chunk->compute_section_flags();
                    chunk->compute_fully_solid();
                    chunk->propagate_sky_light(nullptr);
                    map.insert(map.get_chunk_key(cx, cy, cz),
                               make_rid_free_chunk(std::move(chunk)));
                    ++chunks;
                }
            }
        }
    }

    // One cell, in world coordinates; false when the cell's chunk is not resident.
    bool set_block(int32_t x, int32_t y, int32_t z, BlockID id) {
        int32_t cx = 0, cy = 0, cz = 0, lx = 0, ly = 0, lz = 0;
        world_to_chunk_local(x, y, z, cx, cy, cz, lx, ly, lz);
        ChunkData* chunk = map.get_chunk_data(cx, cy, cz);
        if (chunk == nullptr) return false;
        chunk->set_block(lx, ly, lz, id);
        return true;
    }

    // Levels the ground the walk and the drops stand on: a square floor cut into the
    // terrain at the centre, with air over it. A phase that stands on a slope measures the
    // slope -- the walk slides down it and a pile rolls away from its pair -- so the ground
    // under them is flat and the rest of the region is left as the generator made it. This
    // is scenery for the harness, not a rule: no game code reads it.
    int32_t build_pad(int32_t half_extent, int32_t headroom) {
        const int32_t floor_y = top_solid_y(kCentreX, kCentreZ, surface_y + 8);
        const BlockID fill = static_cast<BlockID>(map.get_block_world(kCentreX, floor_y, kCentreZ));
        for (int32_t x = kCentreX - half_extent; x <= kCentreX + half_extent; ++x) {
            for (int32_t z = kCentreZ - half_extent; z <= kCentreZ + half_extent; ++z) {
                for (int32_t depth = 0; depth < 3; ++depth) {
                    set_block(x, floor_y - depth, z, fill);
                }
                for (int32_t air = 1; air <= headroom; ++air) {
                    set_block(x, floor_y + air, z, BlockIDs::AIR);
                }
            }
        }
        pad_y = floor_y + 1;
        return floor_y;
    }

    // The highest cell of a column that stops a body, scanning down from `from_y`. The
    // same test the resolver makes (`stops_bodies`), so the cell this reports and the cell
    // a body lands on are one answer.
    int32_t top_solid_y(int32_t x, int32_t z, int32_t from_y) {
        for (int32_t y = from_y; y > from_y - 4 * CHUNK_HEIGHT; --y) {
            const BlockID id = static_cast<BlockID>(map.get_block_world(x, y, z));
            if (BlockRegistry::get_instance().get_block(id).stops_bodies()) return y;
        }
        return from_y - 1;
    }
};

// The item-drops phase, in `parity_beyond_items.cpp`: it needs its own body list and shape
// rows, which the ring and the walk do not.
int32_t item_phase(std::string& out, Region& region, BeyondParityReport& report);

// The mob-loop and walk-cycle phases, in `parity_beyond_mobs.cpp` and
// `parity_beyond_anim.cpp`: neither needs the scratch region -- the fight runs on a
// scripted player and the cycle on a scripted speed.
int32_t mob_phase(std::string& out, BeyondParityReport& report);
int32_t anim_phase(std::string& out, BeyondParityReport& report);

} // namespace parity_detail
} // namespace VoxelEngine

#endif // FARLANDS_PARITY_BEYOND_INTERNAL_HPP
