#ifndef FARLANDS_REGION_UPLOAD_CHANNEL_HPP
#define FARLANDS_REGION_UPLOAD_CHANNEL_HPP

#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <queue>
#include <vector>

namespace VoxelEngine {

// A region build waiting for its turn on the frame thread: the streams the
// build produced, and the two materials to put on them. It holds no GPU
// resource, so discarding one costs nothing -- which is what makes shutdown
// safe without waiting for anything (R2: the upload used to run on a worker,
// which the frame-thread-only device cannot serve).
struct CompletedRegionUpload {
    uint64_t region_key = 0;
    uint64_t epoch = 0;
    uint64_t revision = 0;
    uint64_t content_hash = 0;
    ChunkSurfaceStreams mesh_data;
    ChunkSurfaceStreams water_mesh_data;
    render::MaterialId solid_material = render::kInvalidMaterial;
    render::MaterialId water_material = render::kInvalidMaterial;
    std::vector<uint64_t> member_chunk_keys;
    std::vector<uint64_t> previous_members;
};

struct RegionUploadChannel {
    std::mutex mutex;
    std::queue<CompletedRegionUpload> completed;
    // Set while the manager is tearing down: no new build may be queued, and
    // whatever is already queued is dropped rather than uploaded into a world
    // that is going away.
    std::atomic<bool> stopping{false};
};

} // namespace VoxelEngine

#endif // FARLANDS_REGION_UPLOAD_CHANNEL_HPP
