#include "mesh/mesh_manager_internal.hpp"
#include "mesh/mesh_resource_release.hpp"

#include <algorithm>

namespace VoxelEngine {

// ---------------------------------------------------------------------------
// Liquid geometry invariant
// ---------------------------------------------------------------------------
// A chunk whose data holds liquid has to have liquid geometry on the GPU. A cell
// the fluid surface pass draws — a fluid state, or generated ocean water, both
// counted exactly by ChunkData::liquid_count — is otherwise a cell you can swim
// in and outline but cannot see, until some unrelated edit happens to dirty the
// chunk and the next build gets it right. That was a real, reported bug, and the
// paths that can produce it are hard to enumerate (a partial rebuild, an LOD
// transition, an upload the dedup skipped, an unloaded neighbour at first
// build). So the renderer asserts the invariant where it can see both sides of
// it — the data and what actually reached the GPU — and repairs the chunk by
// remeshing it once.
//
// `uploaded_solid_vertices > 0` is the qualifier that makes this a bug detector
// rather than a streaming-progress meter: it means the chunk has geometry on
// screen (so it is resident, built and visible) and that geometry is missing the
// liquid. A chunk that has not been built yet, or one deep inside the sea whose
// every face is culled by the water around it, has no opaque geometry either and
// stays quiet.
//
// `liquid_check_version` makes it once per mesh_version: a chunk that genuinely
// cannot produce liquid geometry would otherwise rebuild forever. The repair is
// counted so the performance report shows it.
void MeshManager::note_liquid_geometry(int32_t cx, int32_t cy, int32_t cz, ChunkRenderData& render_data) {
    const ChunkData* data = render_data.data.get();
    if (data == nullptr || data->liquid_count() == 0) return;
    if (render_data.uploaded_solid_vertices == 0) return;
    if (render_data.uploaded_water_vertices != 0) return;
    if (render_data.liquid_check_version == render_data.mesh_version) return;
    render_data.liquid_check_version = render_data.mesh_version;
    ++liquid_geometry_repairs;
    queue_dirty_chunk(cx, cy, cz);
}

void MeshManager::process_completed_meshes(uint64_t epoch, double budget_ms, int32_t max_uploads,
                                           const MeshSurfaceMaterials& materials) {
    if (!chunk_scheduler || !chunk_map) return;

    int32_t dynamic_max_uploads = max_uploads;
    int32_t uploads_this_frame = 0;
    int32_t region_upload_budget = dynamic_max_uploads / kFarRegionUploadDivisor;
    if (dynamic_max_uploads > 1) {
        region_upload_budget = std::max(1, region_upload_budget);
    }
    region_upload_budget = std::min(region_upload_budget, dynamic_max_uploads);
    const int32_t chunk_upload_budget = std::max(0, dynamic_max_uploads - region_upload_budget);

    if (chunk_scheduler->completed_mesh_count() <= 0) {
        process_completed_region_meshes(epoch, region_upload_budget, kFarRegionUploadBudgetMs, materials);
        return;
    }

    render::RenderDevice* device = render_device();
    const auto start_time = std::chrono::high_resolution_clock::now();

    auto process_one = [&](CompletedMesh& completed) {
        ChunkRenderData* render_data = completed.source_chunk;
        render_data->pending_mesh_uploads.fetch_sub(1, std::memory_order_relaxed);
        if (render_data->mesh_job_serial.load(std::memory_order_acquire) != completed.mesh_job_serial) {
            return;
        }

        // Partial-remesh bookkeeping: adopt the new quad cache + light checksums,
        // and clear only the dirty sub-chunks covered by this build's snapshot.
        // Edits that landed while the build was in flight remain marked.
        render_data->cached_quads = std::move(completed.quads);
        render_data->light_checksums = completed.light_checksums;
        render_data->last_built_greedy_mode = completed.greedy_mode;
        render_data->dirty_subchunks &= ~completed.dirty_subchunks;

        if (completed.mesh_data.empty() && completed.water_mesh_data.empty()) {
            if (device != nullptr) {
                release_mesh_resources(
                    *render_data,
                    [device](render::MeshHandle handle) { device->destroy_mesh(handle); },
                    [device](render::DrawableHandle handle) { device->destroy_drawable(handle); });
            }
            const bool had_far_cache = static_cast<bool>(render_data->far_mesh_cache);
            render_data->far_mesh_cache.reset();
            if (had_far_cache) {
                mark_far_region_dirty_for_chunk(completed.chunk_x, completed.chunk_y, completed.chunk_z,
                                                render_data->far_mesh_cache);
            }
            // Nothing is on the GPU any more, so the mirror of it must go too — a
            // stale count here would hide a chunk that produced no geometry at
            // all from note_liquid_geometry.
            render_data->uploaded_solid_vertices = 0;
            render_data->uploaded_water_vertices = 0;
            render_data->uploaded_detail_level = 0.0f;
            render_data->instance_visible = false;
            note_liquid_geometry(completed.chunk_x, completed.chunk_y, completed.chunk_z, *render_data);
            uploads_this_frame++;
            return;
        }

        // 3.1 Upload deduplication: skip GPU upload if content hash unchanged (first upload always goes through)
        const bool content_unchanged = render_data->mesh_content_hash != 0 &&
                                       render_data->mesh_content_hash == completed.mesh_content_hash;

        if (content_unchanged) {
            ++mesh_upload_dedup_skips;
            // With the hash covering both surfaces this must never happen (see
            // mesh/mesh_content_hash.hpp). Counted rather than assumed, because
            // it is exactly the failure the hash fix was for: a skipped upload
            // that carried a different water mesh, i.e. water the player cannot
            // see. Vertex count is enough — the question is only whether the
            // liquid surface changed at all.
            if (render_data->uploaded_water_vertices !=
                completed.water_mesh_data.vertex_count()) {
                ++mesh_upload_swallowed_water_changes;
            }
        }

        if (!content_unchanged && device != nullptr) {
            ++mesh_uploads;
            // Reuse the device's mesh instead of creating a new one every frame
            if (!render_data->mesh().is_valid()) {
                render_data->set_mesh(device->create_mesh());
                render_data->material_set = false;
                device->set_mesh_bounds(render_data->mesh(), device_bounds(chunk_local_aabb()));
            } else {
                device->clear_mesh(render_data->mesh());
                render_data->material_set = false;
            }

            render::VertexStream streams[render::kChunkStreamCount];

            // Surface 0: opaque
            if (!completed.mesh_data.empty()) {
                const render::SurfaceView view = completed.mesh_data.surface(streams);
                uint32_t solid_surface = 0;
                if (perf_timer) {
                    ScopedTimer t(*perf_timer, TimerID::MeshUploadGpu);
                    solid_surface = device->add_surface(render_data->mesh(), view);
                } else {
                    solid_surface = device->add_surface(render_data->mesh(), view);
                }
                if (materials.solid != render::kInvalidMaterial) {
                    device->set_surface_material(render_data->mesh(), solid_surface, materials.solid);
                }
            }

            // Surface 1: water (if present)
            if (!completed.water_mesh_data.empty()) {
                const render::SurfaceView view = completed.water_mesh_data.surface(streams);
                uint32_t water_surface = 0;
                if (perf_timer) {
                    ScopedTimer t(*perf_timer, TimerID::MeshUploadGpu);
                    water_surface = device->add_surface(render_data->mesh(), view);
                } else {
                    water_surface = device->add_surface(render_data->mesh(), view);
                }
                if (materials.water != render::kInvalidMaterial) {
                    device->set_surface_material(render_data->mesh(), water_surface, materials.water);
                }
            }

            render_data->material_set = true;
            render_data->mesh_content_hash = completed.mesh_content_hash;
            render_data->uploaded_detail_level = completed.detail_level;
            // The GPU now holds exactly these two surfaces. (A deduplicated
            // upload leaves both alone, because the handle did not change either.)
            render_data->uploaded_solid_vertices = completed.mesh_data.vertex_count();
            render_data->uploaded_water_vertices = completed.water_mesh_data.vertex_count();
        }

        // 4.4 Instance budget cap: don't create instances for chunks beyond render distance.
        // Horizontal-only check (no vertical render distance). Full-detail chunks
        // past kLod0RegionMinDistance cache too: the region concatenates the same
        // streams, so the merged draw is identical geometry in one call.
        const bool cache_for_far_region =
            completed.detail_level < 1.0f ||
            should_use_far_region_for_chunk(completed.chunk_x, completed.chunk_y, completed.chunk_z);
        if (cache_for_far_region) {
            auto far_cache = std::make_shared<CachedFarChunkMesh>();
            // Moved, not copied: the surface above was already handed to the GPU
            // and this is the only owner the completion still needs to hand the
            // streams to. A copy here duplicated every chunk's whole mesh on the
            // frame thread, which is the cost this caching exists to avoid paying
            // a second time.
            far_cache->mesh_data = std::move(completed.mesh_data);
            far_cache->water_mesh_data = std::move(completed.water_mesh_data);
            far_cache->content_hash = completed.mesh_content_hash;
            render_data->far_mesh_cache = std::move(far_cache);
            mark_far_region_dirty_for_chunk(completed.chunk_x, completed.chunk_y, completed.chunk_z,
                                            render_data->far_mesh_cache);
        } else if (render_data->far_mesh_cache) {
            render_data->far_mesh_cache.reset();
            mark_far_region_dirty_for_chunk(completed.chunk_x, completed.chunk_y, completed.chunk_z,
                                            render_data->far_mesh_cache);
        }

        const bool show_instance =
            is_chunk_within_render_distance(completed.chunk_x, completed.chunk_y, completed.chunk_z) &&
            !is_far_region_active_for_chunk(completed.chunk_x, completed.chunk_y, completed.chunk_z);
        render_data->instance_visible = show_instance;
        if (device != nullptr) {
            if (render_data->instance().is_valid()) {
                device->set_drawable_cast_shadows(render_data->instance(), false);
                device->set_drawable_visible(render_data->instance(), show_instance);
            } else if (show_instance) {
                render_data->set_instance(device->create_drawable());
                device->set_drawable_mesh(render_data->instance(), render_data->mesh());
                device->set_drawable_cast_shadows(render_data->instance(), false);
                const farlands::Vec3 chunk_origin(static_cast<float>(completed.chunk_x * CHUNK_WIDTH),
                                                  static_cast<float>(completed.chunk_y * CHUNK_HEIGHT),
                                                  static_cast<float>(completed.chunk_z * CHUNK_DEPTH));
                // The world effects grow the box (see MeshManager::update_world_cull): a chunk
                // that arrives while one of them is on has to be culled against
                // where the shader will put it, not against where the mesher put it.
                cull_apply_drawable(render_data->instance(), render_data->cull_growth,
                                    chunk_local_aabb(), chunk_origin);
                // The device owns the scenario the instance was created in, so
                // there is none to set here (RenderServices::ensure keeps it
                // current); the transform is the chunk's origin.
                float transform[16];
                drawable_transform(transform, chunk_origin);
                device->set_drawable_transform(render_data->instance(), transform);
                device->set_drawable_visible(render_data->instance(), true);
            }
        }

        if (completed.chunk_y > 0) {
            // Re-dirty the chunk below only when this completion is new
            // information for it: its recorded +Y neighbor version (index 3
            // in the {x-,x+,y-,y+,z-,z+} order the pop check uses) no longer
            // matches. ~85% of these marks used to pop clean at the version
            // gate -- the insert and pop were pure churn. A missing below
            // chunk or a never-built one (recorded versions all zero vs a
            // live mesh_version >= 1) still queues, as does a below chunk
            // with a build in flight, whose recorded snapshot predates this
            // completion.
            ChunkRenderData* below_rd =
                chunk_map->get_chunk_render_data(completed.chunk_x, completed.chunk_y - 1,
                                                 completed.chunk_z);
            if (below_rd == nullptr ||
                below_rd->last_built_neighbor_versions[3] != render_data->mesh_version) {
                queue_dirty_chunk(completed.chunk_x, completed.chunk_y - 1, completed.chunk_z);
            }
        }

        note_liquid_geometry(completed.chunk_x, completed.chunk_y, completed.chunk_z, *render_data);
        uploads_this_frame++;
    };

    // Nearest-first: spend the frame's few uploads on the most visible
    // chunks. The scheduler's batch poll scans the backlog once per fetch
    // instead of once per upload -- the per-upload scan was O(backlog) each
    // and this phase averaged ~3 ms with 157 ms spikes while the fill kept
    // the queue saturated. Entries the time budget cuts off go back on the
    // queue; the outer loop re-fetches so completions workers push mid-frame
    // are still picked up, and each fetch strictly shrinks what is left.
    std::vector<std::pair<CompletedMesh, bool>> batch;
    while (uploads_this_frame < chunk_upload_budget) {
        // Strict frame budget: stop once the allowed wall time is exceeded so a
        // large completion backlog cannot stall the main thread.
        const auto current_time = std::chrono::high_resolution_clock::now();
        const double elapsed_ms = std::chrono::duration<double, std::milli>(current_time - start_time).count();
        if (elapsed_ms >= budget_ms) break;

        batch.clear();
        chunk_scheduler->poll_completed_meshes_batch(
            last_player_chunk_x, last_player_chunk_y, last_player_chunk_z, epoch,
            static_cast<size_t>(chunk_upload_budget - uploads_this_frame),
            last_player_chunk_x != INT32_MIN, batch);
        if (batch.empty()) break;

        size_t batch_pos = 0;
        while (batch_pos < batch.size()) {
            const auto entry_time = std::chrono::high_resolution_clock::now();
            const double entry_elapsed_ms =
                std::chrono::duration<double, std::milli>(entry_time - start_time).count();
            if (entry_elapsed_ms >= budget_ms) break;

            CompletedMesh& completed = batch[batch_pos].first;
            ++batch_pos;

            if (completed.epoch != epoch || !completed.source_chunk) {
                uploads_this_frame++;
                continue;
            }
            process_one(completed);
        }

        // Whatever the frame's time budget cut off goes back on the queue.
        // Order inside the deque does not matter -- the next fetch's
        // nearest-first scan re-ranks everything anyway.
        for (; batch_pos < batch.size(); ++batch_pos) {
            chunk_scheduler->push_completed_mesh(std::move(batch[batch_pos].first),
                                                 batch[batch_pos].second);
        }
    }

    process_completed_region_meshes(epoch, region_upload_budget, kFarRegionUploadBudgetMs, materials);
}

void MeshManager::process_completed_region_meshes(uint64_t epoch, int32_t max_uploads, double budget_ms,
                                                  const MeshSurfaceMaterials& materials) {
    // Finished uploads first: this is the only point at which a region mesh is
    // allowed to replace the one on screen.
    process_completed_region_uploads(epoch, max_uploads > 0 ? max_uploads : 1, budget_ms);
    if (max_uploads <= 0) {
        return;
    }

    int32_t uploads = 0;
    const auto start_time = std::chrono::high_resolution_clock::now();

    while (uploads < max_uploads) {
        const double elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::high_resolution_clock::now() - start_time).count();
        if (elapsed_ms >= budget_ms) break;
        CompletedRegionMesh completed;
        {
            std::lock_guard<std::mutex> lock(completed_far_region_meshes_mutex);
            if (completed_far_region_meshes.empty()) {
                break;
            }
            completed = std::move(completed_far_region_meshes.front());
            completed_far_region_meshes.pop();
            completed_far_region_mesh_count.fetch_sub(1, std::memory_order_relaxed);
        }

        auto it = far_regions.find(completed.region_key);
        if (it == far_regions.end()) {
            continue;
        }

        FarRegionRenderData& region = it->second;
        region.pending_builds.fetch_sub(1, std::memory_order_relaxed);
        if (completed.epoch != epoch || completed.revision != region.revision) {
            continue;
        }

        std::vector<uint64_t> previous_members = region.active_chunk_keys;

        if (completed.member_chunk_keys.size() < 2 ||
            (completed.mesh_data.empty() && completed.water_mesh_data.empty())) {
            ensure_far_region_instance(region, completed.region_key, false);
            region.active_chunk_keys.clear();
            region.visibility_extra_keys.insert(region.visibility_extra_keys.end(),
                                               previous_members.begin(), previous_members.end());
            request_far_region_visibility_for(completed.region_key);
            free_far_region_resources(region);
            continue;
        }

        // A child cache was replaced but produced the same merged geometry
        // (the common case after a crossing: the far cache is re-created for
        // every chunk completion, even when the content hash did not change).
        // The region mesh on the GPU is already correct; do not upload it again.
        if (completed.content_hash != 0 &&
            completed.content_hash == region.uploaded_content_hash &&
            region.mesh().is_valid()) {
            region.active_chunk_keys = completed.member_chunk_keys;
            ensure_far_region_instance(region, completed.region_key, true);
            request_far_region_visibility_for(completed.region_key);
            continue;
        }

        // Do NOT clear or publish the region's RID here. The new surface is
        // built on a fresh mesh and swapped in only after the worker reports
        // it complete (queue_far_region_upload / process_completed_region_uploads).
        // Publishing now is what made chunks flash: the instance pointed at an
        // empty mesh while the members were already hidden.
        if (!queue_far_region_upload(region, completed, completed.region_key,
                                     std::move(previous_members), materials)) {
            continue;
        }
        ++uploads;
    }
}

} // namespace VoxelEngine
