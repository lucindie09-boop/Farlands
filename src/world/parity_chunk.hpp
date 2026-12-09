#ifndef FARLANDS_PARITY_CHUNK_HPP
#define FARLANDS_PARITY_CHUNK_HPP

// A ChunkRenderData with no GPU handles in it, for a parity run's scratch world.
//
// Its default constructor runs `godot::RID`'s, which calls the gdextension table -- a
// null pointer in a process with no engine, so the construction faults before `main`
// gets anywhere. The memory is zeroed (a zeroed RID is a null RID) and only the block
// data is constructed. This is the recipe the test fixtures already use
// (`tests/chunk_map_fixture.hpp`) and it is repeated here rather than shared because a
// test fixture is not something a tool or the extension may include.
//
// Nothing in a parity map is ever uploaded: it is a scratch world for a hash.

#include "mesh/chunk_render_data.hpp"

#include <cstring>
#include <memory>
#include <new>
#include <utility>

namespace VoxelEngine {

inline std::unique_ptr<ChunkRenderData> make_rid_free_chunk(std::unique_ptr<ChunkData> data) {
    void* buffer = ::operator new(sizeof(ChunkRenderData));
    std::memset(buffer, 0, sizeof(ChunkRenderData));
    auto* render_data = reinterpret_cast<ChunkRenderData*>(buffer);
    new (&render_data->data) std::unique_ptr<ChunkData>(std::move(data));
    return std::unique_ptr<ChunkRenderData>(render_data);
}

} // namespace VoxelEngine

#endif // FARLANDS_PARITY_CHUNK_HPP
