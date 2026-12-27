// `--seam-probe`: see vk_seam_probe.hpp. One chunk, three builds, three hashes.

#include "src/client/probes/vk_seam_probe.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_coords.hpp"
#include "mesh/mesh_builder.hpp"
#include "mesh/mesh_content_hash.hpp"
#include "core/block_table.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// One chunk with something in it: a floor, a step, a pillar and a hole, so the mesher has faces
// to merge, faces to leave alone and an inside to cull. The pattern is fixed, so two runs of the
// probe are the same probe.
void fill_chunk(VoxelEngine::ChunkData& chunk) {
    const VoxelEngine::BlockID stone = VoxelEngine::BlockIDs::STONE;
    const VoxelEngine::BlockID grass = VoxelEngine::BlockIDs::GRASS;
    for (int32_t z = 0; z < VoxelEngine::CHUNK_DEPTH; ++z) {
        for (int32_t x = 0; x < VoxelEngine::CHUNK_WIDTH; ++x) {
            chunk.set_block(x, 0, z, stone);
            chunk.set_block(x, 1, z, stone);
            chunk.set_block(x, 2, z, grass);
        }
    }
    // A step: one row of cells a block higher.
    for (int32_t x = 0; x < VoxelEngine::CHUNK_WIDTH; ++x) {
        chunk.set_block(x, 3, 4, stone);
    }
    // A pillar, and a hole beside it.
    for (int32_t y = 3; y < 8; ++y) {
        chunk.set_block(10, y, 10, stone);
    }
    chunk.set_block(20, 2, 20, VoxelEngine::BlockIDs::AIR);
    chunk.set_block(20, 1, 20, VoxelEngine::BlockIDs::AIR);
}

struct Built {
    size_t vertices = 0;
    size_t indices = 0;
    uint64_t hash = 0;
};

Built build_once(const VoxelEngine::ChunkData& chunk, bool greedy) {
    VoxelEngine::MeshBuilder builder;
    builder.set_greedy_enabled(greedy);
    builder.build_mesh(chunk);
    Built out;
    out.vertices = builder.get_vertex_count();
    out.indices = builder.get_index_count();
    out.hash = VoxelEngine::mesh_content_hash(builder.get_vertices(), builder.get_indices(),
                                              builder.get_water_vertices(),
                                              builder.get_water_indices());
    return out;
}

} // namespace

int run_seam_probe() {
    if (!VoxelEngine::load_block_table()) {
        std::printf("[v1] seam: data/block_definitions.json not read, nothing to build\n");
        std::fflush(stdout);
        return 2;
    }
    VoxelEngine::ChunkData chunk;
    fill_chunk(chunk);

    // The same path twice: the build has to be a function of the chunk, or a rebuild that
    // changes nothing would still upload.
    const Built first = build_once(chunk, true);
    const Built second = build_once(chunk, true);
    // The other path: the per-face fallback the mesher keeps for the cases greedy cannot merge.
    const Built fallback = build_once(chunk, false);

    const bool identical = first.vertices == second.vertices && first.indices == second.indices &&
                           first.hash == second.hash;
    std::printf("[v1] seam: %zu vertices, %zu indices, hash %016llx, second build hash %016llx, "
                "%s\n",
                first.vertices, first.indices, static_cast<unsigned long long>(first.hash),
                static_cast<unsigned long long>(second.hash),
                identical ? "identical" : "differs");
    std::printf("[v1] seam: per-face fallback %zu vertices, %zu indices, hash %016llx, %s the "
                "greedy build\n",
                fallback.vertices, fallback.indices,
                static_cast<unsigned long long>(fallback.hash),
                fallback.hash == first.hash ? "same as" : "differs from");
    std::printf("[v1] seam: compared the mesher's CPU output for one %dx%dx%d chunk; the GPU's "
                "buffers are not read back\n",
                VoxelEngine::CHUNK_WIDTH, VoxelEngine::CHUNK_HEIGHT, VoxelEngine::CHUNK_DEPTH);
    std::fflush(stdout);
    return identical ? 0 : 1;
}

} // namespace detail
} // namespace vk1
