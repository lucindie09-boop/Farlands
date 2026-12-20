#include "mesh/mesh_manager_internal.hpp"

#include <algorithm>

namespace VoxelEngine {

// ---------------------------------------------------------------------------
// Region uploads, on the frame thread.
//
// The build is still on a worker (it is meshing, not drawing), but since R2 the
// surface reaches the GPU through the render device the way a chunk's does: the
// worker hands back four streams and the two materials, and the upload -- create
// the mesh, add the surfaces, swap it in -- happens here, on the frame thread,
// where GodotRenderDevice is legal to call.
//
// That replaced a worker that called RenderingServer itself and then waited for
// the server to apply the command before publishing (the `publish_retries` this
// file used to carry, with a thirty-frame ceiling on it): a mesh created and
// filled on the frame thread has its surfaces the moment add_surface returns, so
// the swap below happens on the same frame as the upload and nothing waits.
//
// The cost that moved is the stream-to-surface upload itself, and it is now frame
// time: a merged region surface is many times a chunk's, so this loop is bounded
// the same way the chunk loop is -- by a count AND by a wall-clock deadline
// (kFarRegionUploadBudgetMs, handed in by the caller) -- and whatever is left
// stays queued for the next frame rather than landing in one frame's critical
// path. The count alone was not enough once the work stopped being someone else's
// thread.
// ---------------------------------------------------------------------------

bool MeshManager::queue_far_region_upload(FarRegionRenderData& region, CompletedRegionMesh& completed,
                                          uint64_t region_key, std::vector<uint64_t> previous_members,
                                          const MeshSurfaceMaterials& materials) {
    const auto channel = region_upload_channel;
    if (channel == nullptr || channel->stopping.load(std::memory_order_acquire)) {
        return false;
    }
    if (completed.mesh_data.empty() && completed.water_mesh_data.empty()) {
        return false;
    }

    CompletedRegionUpload pending;
    pending.region_key = region_key;
    pending.epoch = completed.epoch;
    pending.revision = completed.revision;
    pending.content_hash = completed.content_hash;
    pending.mesh_data = std::move(completed.mesh_data);
    pending.water_mesh_data = std::move(completed.water_mesh_data);
    pending.solid_material = materials.solid;
    pending.water_material = materials.water;
    pending.member_chunk_keys = std::move(completed.member_chunk_keys);
    pending.previous_members = std::move(previous_members);

    ++far_region_uploads_total;
    far_region_upload_vertices_total += pending.mesh_data.vertex_count() +
                                        pending.water_mesh_data.vertex_count();
    // Counted from the queue: the region must not be rebuilt on top of an upload
    // that has not been taken off it yet.
    ++region.pending_uploads;
    {
        std::lock_guard<std::mutex> lock(channel->mutex);
        channel->completed.push(std::move(pending));
    }
    return true;
}

bool MeshManager::pop_completed_region_upload(CompletedRegionUpload& out) {
    const auto channel = region_upload_channel;
    if (!channel) {
        return false;
    }
    std::lock_guard<std::mutex> lock(channel->mutex);
    if (channel->completed.empty()) {
        return false;
    }
    out = std::move(channel->completed.front());
    channel->completed.pop();
    return true;
}

void MeshManager::process_completed_region_uploads(uint64_t epoch, int32_t max_uploads,
                                                   double budget_ms) {
    if (max_uploads <= 0) {
        return;
    }
    const auto channel = region_upload_channel;
    if (!channel) {
        return;
    }
    render::RenderDevice* device = render_device();
    std::vector<uint64_t> published_keys;
    const auto start_time = std::chrono::high_resolution_clock::now();

    for (int32_t processed = 0; processed < max_uploads; ++processed) {
        // The deadline is checked before taking the next completion, exactly as the
        // chunk loop checks its own: the frame is allowed to overshoot by one
        // region, never by the backlog. A completion left on the queue keeps its
        // `pending_uploads` count, so the region is not rebuilt on top of it.
        const double elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::high_resolution_clock::now() - start_time).count();
        if (elapsed_ms >= budget_ms) {
            break;
        }
        CompletedRegionUpload done;
        if (!pop_completed_region_upload(done)) {
            break;
        }

        auto it = far_regions.find(done.region_key);
        if (it == far_regions.end()) {
            // The region went away between the build and now; the streams die
            // with this struct and nothing was ever put on the GPU.
            continue;
        }

        FarRegionRenderData& region = it->second;
        const bool usable = device != nullptr && done.epoch == epoch && done.revision == region.revision;
        if (!usable) {
            if (region.pending_uploads > 0) {
                --region.pending_uploads;
            }
            continue;
        }

        // Built beside the mesh that is on screen and swapped in only once it is
        // whole, so the region never points at a mesh with no surfaces -- which
        // is the loading flash this path exists to avoid.
        render::MeshHandle fresh = device->create_mesh();
        if (!fresh.is_valid()) {
            if (region.pending_uploads > 0) {
                --region.pending_uploads;
            }
            continue;
        }
        const farlands::Aabb region_aabb{{0.0f, 0.0f, 0.0f},
                                         {static_cast<float>(region.region_size_xz * CHUNK_WIDTH),
                                          static_cast<float>(CHUNK_HEIGHT),
                                          static_cast<float>(region.region_size_xz * CHUNK_DEPTH)}};
        device->set_mesh_bounds(fresh, device_bounds(region_aabb));

        render::VertexStream streams[render::kChunkStreamCount];
        const auto add_surface = [&](ChunkSurfaceStreams& data, render::MaterialId material) {
            if (data.empty()) {
                return false;
            }
            const render::SurfaceView view = data.surface(streams);
            const uint32_t surface = device->add_surface(fresh, view);
            if (material != render::kInvalidMaterial) {
                device->set_surface_material(fresh, surface, material);
            }
            return true;
        };
        const bool solid_added = add_surface(done.mesh_data, done.solid_material);
        add_surface(done.water_mesh_data, done.water_material);
        if (!solid_added && done.water_mesh_data.empty()) {
            device->destroy_mesh(fresh);
            if (region.pending_uploads > 0) {
                --region.pending_uploads;
            }
            continue;
        }
        if (region.pending_uploads > 0) {
            --region.pending_uploads;
        }

        // Swap only now: the old mesh keeps the region drawn until this point,
        // so there is never a frame where the instance points at an empty mesh.
        const render::MeshHandle old_mesh = region.mesh();
        region.set_mesh(fresh);
        region.uploaded_content_hash = done.content_hash;
        region.active_chunk_keys = std::move(done.member_chunk_keys);
        ensure_far_region_instance(region, done.region_key, true);
        if (region.instance().is_valid()) {
            device->set_drawable_mesh(region.instance(), region.mesh());
        }
        if (old_mesh.is_valid() && old_mesh != region.mesh()) {
            device->destroy_mesh(old_mesh);
        }

        for (uint64_t old_key : done.previous_members) {
            if (std::find(region.active_chunk_keys.begin(), region.active_chunk_keys.end(), old_key) !=
                region.active_chunk_keys.end()) {
                continue;
            }
            region.visibility_extra_keys.push_back(old_key);
        }
        published_keys.push_back(done.region_key);
    }

    // Each publish re-syncs only its own region's members; the full walk is for
    // player-chunk crossings, where every region's eligibility can flip.
    for (uint64_t key : published_keys) {
        request_far_region_visibility_for(key);
    }
}

void MeshManager::discard_region_upload_completions() {
    // A queued completion holds streams and a material handle and nothing on the
    // GPU, so there is nothing to free: the queue is dropped and the regions it
    // was for keep whatever they already draw.
    const auto channel = region_upload_channel;
    if (!channel) {
        return;
    }
    CompletedRegionUpload done;
    while (pop_completed_region_upload(done)) {
    }
}

void MeshManager::shutdown_region_uploads() {
    const auto channel = region_upload_channel;
    if (!channel) {
        return;
    }
    // Nothing is in flight on another thread any more, so there is no server
    // command to wait out: refuse new builds, drop the queued ones, and let a
    // world reset start again.
    channel->stopping.store(true, std::memory_order_release);
    discard_region_upload_completions();
    channel->stopping.store(false, std::memory_order_release);
}

} // namespace VoxelEngine
