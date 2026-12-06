#ifndef FARLANDS_CHUNK_COORDS_HPP
#define FARLANDS_CHUNK_COORDS_HPP
#include <cstdint>

namespace VoxelEngine {

// -----------------------------------------------------------------------------
// Chunk Dimensions
// -----------------------------------------------------------------------------
// The chunk's three dims are one number, because the block index and the sub-chunk index
// both assume a cube and the palette sections are 16³ of it. 32 is what every world, save
// and measurement in the tree is built at, and another size is a BUILD of the engine rather
// than a setting: the storage, the mesh loops and the save layout are all sized from these
// constants. `scons CHUNK=16` (or defining FARLANDS_CHUNK_SIZE) makes that build; see
// docs/debugging.md §2c.
#ifndef FARLANDS_CHUNK_SIZE
#define FARLANDS_CHUNK_SIZE 32
#endif
constexpr int32_t CHUNK_WIDTH  = FARLANDS_CHUNK_SIZE;
constexpr int32_t CHUNK_HEIGHT = FARLANDS_CHUNK_SIZE;
constexpr int32_t CHUNK_DEPTH  = FARLANDS_CHUNK_SIZE;
constexpr int32_t CHUNK_VOLUME = CHUNK_WIDTH * CHUNK_HEIGHT * CHUNK_DEPTH;

constexpr int32_t WORLD_HEIGHT_Y = 1024;
constexpr int32_t SECTION_HEIGHT = 16;
constexpr int32_t CHUNK_SECTIONS = CHUNK_HEIGHT / SECTION_HEIGHT; // 2 at the default build

constexpr int32_t SUBCHUNK_SIZE = 16;
constexpr int32_t SUBCHUNK_DIM = CHUNK_WIDTH / SUBCHUNK_SIZE; // 2
constexpr int32_t NUM_SUBCHUNKS = SUBCHUNK_DIM * SUBCHUNK_DIM * SUBCHUNK_DIM; // 8

// The four shapes the rest of the engine is written against, checked here rather than
// discovered as a crash (world_to_chunk_local's literal 5-bit shift was the last one).
static_assert(CHUNK_WIDTH == CHUNK_HEIGHT && CHUNK_WIDTH == CHUNK_DEPTH,
              "the chunk is a cube: to_index and subchunk_index assume it");
static_assert(CHUNK_WIDTH % SUBCHUNK_SIZE == 0,
              "a chunk is a whole number of 16-cube palette sections");
static_assert(WORLD_HEIGHT_Y % CHUNK_HEIGHT == 0,
              "the world's height must be a whole number of chunk slices");
static_assert(CHUNK_WIDTH <= 32,
              "a saved edit packs a local coord in 5 bits per axis (core/edit_map.hpp), "
              "so a chunk cannot be larger than 32");

// -----------------------------------------------------------------------------
// Position Types
// -----------------------------------------------------------------------------
struct ChunkPos {
    int32_t x;
    int32_t y;
    int32_t z;

    [[nodiscard]] constexpr bool operator==(const ChunkPos& other) const noexcept {
        return x == other.x && y == other.y && z == other.z;
    }
};

struct BlockPos {
    int32_t x;
    int32_t y;
    int32_t z;

    [[nodiscard]] constexpr int32_t to_index() const noexcept {
        return x + y * CHUNK_WIDTH + z * CHUNK_WIDTH * CHUNK_HEIGHT;
    }

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return x >= 0 && x < CHUNK_WIDTH &&
               y >= 0 && y < CHUNK_HEIGHT &&
               z >= 0 && z < CHUNK_DEPTH;
    }
};

// -----------------------------------------------------------------------------
// Sub-chunk Helpers
// -----------------------------------------------------------------------------
[[nodiscard]] inline constexpr int32_t subchunk_index(int32_t lx, int32_t ly, int32_t lz) noexcept {
    return (lx / SUBCHUNK_SIZE) + (ly / SUBCHUNK_SIZE) * SUBCHUNK_DIM + (lz / SUBCHUNK_SIZE) * SUBCHUNK_DIM * SUBCHUNK_DIM;
}

// -----------------------------------------------------------------------------
// World-to-Chunk Coordinate Conversion
// -----------------------------------------------------------------------------
inline constexpr void world_to_chunk_local(int32_t world_x, int32_t world_y, int32_t world_z,
                                           int32_t& chunk_x, int32_t& chunk_y, int32_t& chunk_z,
                                           int32_t& local_x, int32_t& local_y, int32_t& local_z) noexcept {
    // Divided and masked by the chunk's own dims, not by 32: at the default build these
    // are the same shifts (/16 and %16 compile to the same code for a power of two), but
    // a test build at 16 was splitting y=273 into chunk 8, local 17 -- a coordinate a
    // 16-block chunk does not have, and the light lookup read past its section for it.
    if (world_x >= 0) {
        chunk_x = world_x / CHUNK_WIDTH;
        local_x = world_x % CHUNK_WIDTH;
    } else {
        chunk_x = -((-world_x + CHUNK_WIDTH - 1) / CHUNK_WIDTH);
        local_x = world_x - chunk_x * CHUNK_WIDTH;
    }
    if (world_y >= 0) {
        chunk_y = world_y / CHUNK_HEIGHT;
        local_y = world_y % CHUNK_HEIGHT;
    } else {
        chunk_y = -((-world_y + CHUNK_HEIGHT - 1) / CHUNK_HEIGHT);
        local_y = world_y - chunk_y * CHUNK_HEIGHT;
    }
    if (world_z >= 0) {
        chunk_z = world_z / CHUNK_DEPTH;
        local_z = world_z % CHUNK_DEPTH;
    } else {
        chunk_z = -((-world_z + CHUNK_DEPTH - 1) / CHUNK_DEPTH);
        local_z = world_z - chunk_z * CHUNK_DEPTH;
    }
}

} // namespace VoxelEngine

#endif // FARLANDS_CHUNK_COORDS_HPP