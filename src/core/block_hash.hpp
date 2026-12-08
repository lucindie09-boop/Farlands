#ifndef FARLANDS_BLOCK_HASH_HPP
#define FARLANDS_BLOCK_HASH_HPP

// A hash of which block is in every cell of a box of the world.
//
// Two runs that hash alike hold the same blocks in the same places, which is the
// question a parity check asks: does the same code, stepped the same way, produce
// the same world in a process with no renderer as it does inside the extension.
// It is a hash and not a full dump because a dump of a million cells is a file
// nobody diffs by hand.
//
// The coordinate is mixed in with the id, so a world shifted by one block hashes
// differently. FNV-1a, the same function the schematic decode cache uses: this
// answers "same or not", not "how different", and a cryptographic hash would buy
// nothing but time.

#include "core/chunk_coords.hpp"
#include "core/chunk_map.hpp"

#include <cstdint>
#include <vector>

namespace VoxelEngine {

struct BlockHashBox {
    // Inclusive world coordinates. `z1` is flushed before `z0` in the walk and
    // every axis is walked low to high, so the order is fixed by this struct and
    // not by the caller's argument order.
    int32_t x0 = 0, y0 = 0, z0 = 0;
    int32_t x1 = -1, y1 = -1, z1 = -1;

    [[nodiscard]] int64_t cell_count() const {
        if (x1 < x0 || y1 < y0 || z1 < z0) return 0;
        return static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(y1 - y0 + 1) *
               static_cast<int64_t>(z1 - z0 + 1);
    }
};

namespace block_hash_detail {
constexpr uint64_t kOffsetBasis = 1469598103934665603ull;
constexpr uint64_t kPrime = 1099511628211ull;

[[nodiscard]] inline uint64_t mix(uint64_t hash, uint64_t value) noexcept {
    hash ^= value;
    hash *= kPrime;
    return hash;
}
} // namespace block_hash_detail

// One shared lock per chunk read: the hash walks chunks, not cells, so a region
// costs one acquisition per chunk rather than one per block.
[[nodiscard]] inline uint64_t block_box_hash(const ChunkMap& map, const BlockHashBox& box) {
    uint64_t hash = block_hash_detail::kOffsetBasis;
    const int64_t cells = box.cell_count();
    hash = block_hash_detail::mix(hash, static_cast<uint64_t>(cells));

    for (int32_t cz = box.z0; cz <= box.z1; cz += CHUNK_DEPTH) {
        for (int32_t cx = box.x0; cx <= box.x1; cx += CHUNK_WIDTH) {
            for (int32_t cy = box.y0; cy <= box.y1; cy += CHUNK_HEIGHT) {
                int32_t chunk_x, chunk_y, chunk_z, local_x, local_y, local_z;
                world_to_chunk_local(cx, cy, cz, chunk_x, chunk_y, chunk_z, local_x, local_y,
                                     local_z);
                auto lock = map.lock_chunk(chunk_x, chunk_y, chunk_z);
                const ChunkData* chunk = map.get_chunk_data_fast(chunk_x, chunk_y, chunk_z);
                // A hole hashes as a marker of its own, so a region that is
                // missing a chunk cannot hash the same as one holding air there.
                if (chunk == nullptr) {
                    hash = block_hash_detail::mix(hash, 0xFFFFu);
                    continue;
                }
                const int32_t last_y = std::min<int32_t>(CHUNK_HEIGHT, box.y1 - cy + 1);
                for (int32_t y = 0; y < last_y; ++y) {
                    for (int32_t z = 0; z < CHUNK_DEPTH; ++z) {
                        for (int32_t x = 0; x < CHUNK_WIDTH; ++x) {
                            const uint64_t id =
                                static_cast<uint64_t>(chunk->get_block(x, y, z));
                            hash = block_hash_detail::mix(hash, id);
                        }
                    }
                }
            }
        }
    }
    return hash;
}

// The same walk, hashing each cell's block NAME (through a precomputed id -> name
// hash table) instead of its numeric id.
//
// This is the form a comparison across two processes wants. A block id is not a
// property of the simulation: it is whatever position a block happened to land in
// in the registry that process happened to build (the built-in defaults in one, a
// loaded block_definitions.json in the other). Two runs that write the same blocks
// in the same cells are the same world even when the ids differ, and a parity hash
// that says otherwise is measuring the registry, not the simulation.
[[nodiscard]] inline uint64_t block_name_box_hash(const ChunkMap& map, const BlockHashBox& box,
                                                 const std::vector<uint64_t>& name_hash_by_id) {
    uint64_t hash = block_hash_detail::kOffsetBasis;
    const int64_t cells = box.cell_count();
    hash = block_hash_detail::mix(hash, static_cast<uint64_t>(cells));

    for (int32_t cz = box.z0; cz <= box.z1; cz += CHUNK_DEPTH) {
        for (int32_t cx = box.x0; cx <= box.x1; cx += CHUNK_WIDTH) {
            for (int32_t cy = box.y0; cy <= box.y1; cy += CHUNK_HEIGHT) {
                int32_t chunk_x, chunk_y, chunk_z, local_x, local_y, local_z;
                world_to_chunk_local(cx, cy, cz, chunk_x, chunk_y, chunk_z, local_x, local_y,
                                     local_z);
                auto lock = map.lock_chunk(chunk_x, chunk_y, chunk_z);
                const ChunkData* chunk = map.get_chunk_data_fast(chunk_x, chunk_y, chunk_z);
                if (chunk == nullptr) {
                    hash = block_hash_detail::mix(hash, 0xFFFFu);
                    continue;
                }
                const int32_t last_y = std::min<int32_t>(CHUNK_HEIGHT, box.y1 - cy + 1);
                for (int32_t y = 0; y < last_y; ++y) {
                    for (int32_t z = 0; z < CHUNK_DEPTH; ++z) {
                        for (int32_t x = 0; x < CHUNK_WIDTH; ++x) {
                            const auto id = static_cast<uint64_t>(chunk->get_block(x, y, z));
                            const uint64_t named =
                                id < name_hash_by_id.size() ? name_hash_by_id[id] : 0xDEADu;
                            hash = block_hash_detail::mix(hash, named);
                        }
                    }
                }
            }
        }
    }
    return hash;
}

} // namespace VoxelEngine

#endif // FARLANDS_BLOCK_HASH_HPP
