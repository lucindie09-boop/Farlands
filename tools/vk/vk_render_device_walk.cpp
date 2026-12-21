// The parallel half of the Vulkan render device's draw path: `flush()`'s
// drawable walk split into slices the CullWalkPool runs concurrently, the
// per-drawable surface plan both passes share, and the merge that folds each
// slice's counters and pending indexed draws back into the device's totals.
//
// What makes the walk safe to split: every decision is per drawable (frustum,
// facing mask, distance bucket, Hi-Z verdicts keyed by slot), the params and
// command regions are append-only with atomic cursors whose reserved slots
// each owner writes before the join, and the only truly shared lists -- the
// pending indexed draws and the counters -- live in the slice's WalkScratch
// until the serial merge. The water pass stays serial: its back-to-front sort
// is the one place order is the point.
//
// Split from vk_render_device_draw.cpp, which keeps flush() itself, and
// vk_render_device_indirect.cpp, which keeps indirect_append and the emits.

#include "tools/vk/vk_render_device.hpp"

#include "tools/vk/vk_hiz.hpp"

#ifdef _WIN32
// SetThreadPriority for the pool workers lives here, in this TU only: the
// header pool type stays platform-free, and windows.h's legacy far/near
// macros would break project headers if it leaked through a shared include.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef far
#undef near
#endif

#include <algorithm>
#include <cstdio>
#include <thread>

namespace vk1 {
namespace detail {

CullWalkPool::CullWalkPool(uint32_t workers) : workers_(workers) {
    threads_.reserve(workers);
    for (uint32_t i = 0; i < workers; ++i) {
        threads_.emplace_back([this] {
#ifdef _WIN32
            // The walk is a latency-critical slice of the frame: on a machine
            // whose streaming workers already saturate every core, an
            // above-normal priority is what gets a woken worker a core instead
            // of a place in the run queue behind them.
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
            worker();
        });
    }
}

CullWalkPool::~CullWalkPool() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        ++generation_;
        wake_cv_.notify_all();
    }
    for (std::thread& thread : threads_) {
        if (thread.joinable()) {
            thread.join();
        }
    }
}

void CullWalkPool::run(uint32_t slice_count, const std::function<void(uint32_t)>& fn) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job_ = fn;
        next_slice_.store(0, std::memory_order_relaxed);
        slices_total_.store(slice_count, std::memory_order_relaxed);
        idle_.store(0, std::memory_order_relaxed);
        ++generation_;
        // The notify must happen under the mutex: fired after the lock is
        // dropped it can land in the gap between a waiter's predicate check
        // and its block, where no one is listening and the wakeup is lost.
        wake_cv_.notify_all();
    }
    participate(fn);
    // Every participant must be past its slice loop -- not merely done with
    // its last slice -- before the next run may reset the counters. `idle_`
    // counts exactly that: it is incremented only after the fetch loop exits.
    std::unique_lock<std::mutex> lock(mutex_);
    done_cv_.wait(lock, [this] {
        return idle_.load(std::memory_order_acquire) == workers_ + 1;
    });
}

void CullWalkPool::worker() {
    uint64_t seen = 0;
    for (;;) {
        std::function<void(uint32_t)> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_cv_.wait(lock, [&] { return stop_ || generation_ != seen; });
            if (stop_) {
                return;
            }
            seen = generation_;
            job = job_;
        }
        participate(job);
    }
}

void CullWalkPool::participate(const std::function<void(uint32_t)>& fn) {
    const uint32_t total = slices_total_.load(std::memory_order_relaxed);
    for (;;) {
        const uint32_t slice = next_slice_.fetch_add(1, std::memory_order_relaxed);
        if (slice >= total) {
            break;
        }
        fn(slice);
    }
    idle_.fetch_add(1, std::memory_order_acq_rel);
    // Same rule as run()'s wake notify: under the mutex, or the signal can be
    // lost between the waiter's predicate check and its block -- the exact
    // hang this pool had, main asleep on done_cv_ with idle_ already full.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        done_cv_.notify_all();
    }
}

} // namespace detail

void VulkanRenderDevice::walk_drawable_range(uint32_t begin, uint32_t end,
                                             WalkScratch& scratch, bool hiz_on) {
    const uint32_t count = static_cast<uint32_t>(drawables_.size());
    for (uint32_t i = begin; i < end && i < count; ++i) {
        const DrawableSlot& drawable = drawables_[i];
        if (!drawable.live || !drawable.visible || !drawable.mesh.is_valid()) {
            continue;
        }
        const MeshSlot* mesh = find_mesh(drawable.mesh);
        if (mesh == nullptr || mesh->surfaces.empty()) {
            continue;
        }
        // The box the cull test measures, in world space -- computed once here
        // for both consumers: the Hi-Z list gate below and the frustum answer
        // plan_drawable's `box_draws` carries. The drawable's own box when the
        // seam supplied one, else the mesh's; both are mesh-space and the
        // transform places them. Every chunk transform is a pure translation,
        // so the box moves without re-orienting.
        const bool seam_box = drawable.has_bounds;
        const bool has_box = seam_box || mesh->has_bounds;
        bool box_answer = true;
        if (has_box) {
            const render::Bounds& box = seam_box ? drawable.bounds : mesh->bounds;
            frustum::Aabb world_box{};
            for (int axis = 0; axis < 3; ++axis) {
                world_box.center[axis] =
                    box.center[axis] + drawable.transform[12 + axis];
                world_box.half_extents[axis] = box.half_extents[axis];
            }
            const bool visible = frustum::visible(cull_planes_, world_box);
            // `cull_fault_` is the sweep's canary (`--cull-fault`): the test
            // answers the wrong way, so a frame drawn with it differs.
            box_answer = cull_fault_ ? !visible : visible;
        }
        // The pyramid's input, per facing run rather than per drawable: each
        // non-empty bucket's mesh-space bound becomes one draw-list entry keyed
        // drawable_slot * kHizFacings + bucket, and the whole-mesh bound covers
        // bucket 7 -- the slot unbucketed surfaces consult. The consult side
        // (indirect_append) reads the same keys, so a listed entry and a
        // consulted verdict always name the same run. Anything not listed gets
        // a forced-visible verdict instead.
        //
        // The same frustum gate plan_drawable applies: a drawable whose box is
        // outside emits no runs, so its entries would spend pyramid invocations
        // on verdicts nothing ever consults. Its keys are still marked visible,
        // though: a stale "occluded" left behind would cull the runs for the
        // frame or two after the box re-enters view, a pop the pyramid never
        // actually proved. add_draw reserves its slot atomically and
        // note_visible writes disjoint verdict keys, so both are walk-safe.
        const bool hiz_frustum = has_box ? box_answer : true;
        if (hiz_on && !draw_tiny_) {
            const uint32_t key_base = i * kHizFacings;
            // The bucket bounds are only valid under a pure translation: a
            // rotated or scaled transform would misplace every one of them,
            // so such a drawable is untestable rather than wrongly culled.
            // Identity basis, zero perspective row, w = 1; translation free.
            bool translation =
                drawable.transform[15] == 1.0f && drawable.transform[0] == 1.0f
                && drawable.transform[5] == 1.0f && drawable.transform[10] == 1.0f
                && drawable.transform[1] == 0.0f && drawable.transform[2] == 0.0f
                && drawable.transform[3] == 0.0f && drawable.transform[4] == 0.0f
                && drawable.transform[6] == 0.0f && drawable.transform[7] == 0.0f
                && drawable.transform[8] == 0.0f && drawable.transform[9] == 0.0f
                && drawable.transform[11] == 0.0f;
            if (!hiz_frustum || !translation
                || (!mesh->has_bounds && mesh->bucket_mask == 0)) {
                for (uint32_t f = 0; f < kHizFacings; ++f) {
                    hiz_->note_visible(key_base + f);
                }
            } else {
                for (uint32_t b = 0; b < kFacingBuckets; ++b) {
                    if ((mesh->bucket_mask & (1u << b)) == 0) {
                        continue;
                    }
                    float bmin[3];
                    float bmax[3];
                    for (int axis = 0; axis < 3; ++axis) {
                        bmin[axis] =
                            mesh->bucket_bounds[b][axis] + drawable.transform[12 + axis];
                        bmax[axis] =
                            mesh->bucket_bounds[b][3 + axis]
                            + drawable.transform[12 + axis];
                    }
                    hiz_->add_draw(bmin, bmax, key_base + b);
                }
                if (mesh->has_unbucketed || mesh->bucket_mask == 0) {
                    if (drawable.has_bounds || mesh->has_bounds) {
                        const render::Bounds& box =
                            drawable.has_bounds ? drawable.bounds : mesh->bounds;
                        float bmin[3];
                        float bmax[3];
                        for (int axis = 0; axis < 3; axis++) {
                            const float center =
                                box.center[axis] + drawable.transform[12 + axis];
                            const float extent = box.half_extents[axis];
                            bmin[axis] = center - extent;
                            bmax[axis] = center + extent;
                        }
                        hiz_->add_draw(bmin, bmax, key_base + kFacingBuckets);
                    } else {
                        hiz_->note_visible(key_base + kFacingBuckets);
                    }
                }
            }
        }
        // Fail open: no camera installed yet means no culling, rather than six
        // planes extracted from the identity culling everything in the world.
        const bool cullable =
            culling_enabled_ && cull_planes_valid_ && has_box;
        const bool box_draws = cullable ? box_answer : true;
        // The facing mask and distance bucket are per drawable, so they are
        // computed once here rather than once per surface as the serial walk
        // effectively did (the mask per surface, the bucket's sqrt per run).
        const uint32_t mask = facing_mask(drawable, *mesh, seam_box);
        const uint32_t dist_bucket = distance_bucket(drawable);
        if (plan_drawable(drawable, *mesh, false, mask, dist_bucket, box_draws,
                          scratch)) {
            scratch.water.push_back({&drawable, mesh, mask, dist_bucket, box_draws});
        }
    }
}

bool VulkanRenderDevice::plan_drawable(const DrawableSlot& drawable,
                                       const MeshSlot& mesh, bool water_pass,
                                       uint32_t facing_mask, uint32_t dist_bucket,
                                       bool box_draws, WalkScratch& scratch) {
    const bool seam_box = drawable.has_bounds;
    const bool cullable =
        culling_enabled_ && cull_planes_valid_ && (seam_box || mesh.has_bounds);
    if (cullable && !box_draws) {
        // The box is outside, so every surface this pass would test is culled.
        // The counters still count one per surface, as they always did.
        bool has_water_surface = false;
        uint64_t tested_here = 0;
        for (const Surface& surface : mesh.surfaces) {
            const bool water = water_pipeline_ != nullptr
                               && surface.material == water_material_;
            if (water) {
                has_water_surface = true;
            }
            if (water != water_pass) {
                continue;
            }
            ++tested_here;
        }
        scratch.tested += tested_here;
        scratch.culled += tested_here;
        return has_water_surface;
    }

    bool has_water_surface = false;
    for (const Surface& surface : mesh.surfaces) {
        // Two pipelines, one per surface material. The chunk block is the origin
        // alone (16 bytes; the view-projection is the environment's); the water's
        // is the same layout with its own pipeline: same sets, same push block,
        // different blend and depth-draw state.
        const bool water = water_pipeline_ != nullptr
                        && surface.material == water_material_;
        if (water) {
            has_water_surface = true;
        }
        // One blend state a pass: the opaque pass draws everything else and the
        // water pass draws only the water, after it (`flush`). Tested here,
        // before the counters, so a surface is counted once in the pass that
        // draws it.
        if (water != water_pass) {
            continue;
        }
        // Counted, not culled: a mesh that never got a box shows whatever it
        // has, so it is drawn and is outside the tested/culled ratio.
        if (culling_enabled_ && !seam_box && !mesh.has_bounds) {
            ++scratch.unbounded;
        }
        // A culled drawable's surfaces record their test here (one per
        // surface), then skip bind and draw.
        if (cullable) {
            ++scratch.tested;
            if (!box_draws) {
                ++scratch.culled;
                continue;
            }
        }
        // Chunk and water surfaces become one entry each in the pass's
        // indirect batch: the shader pulls the streams through the device
        // addresses in the parameter block, so nothing binds per surface.
        if (indirect_append(water ? 1u : 0u, drawable, surface, facing_mask,
                            dist_bucket, scratch)) {
            ++scratch.drawn_surfaces;
        }
    }
    return has_water_surface;
}

void VulkanRenderDevice::merge_walk_scratch(WalkScratch& scratch) {
    tested_surfaces_ += static_cast<uint32_t>(scratch.tested);
    culled_surfaces_ += static_cast<uint32_t>(scratch.culled);
    unbounded_surfaces_ += static_cast<uint32_t>(scratch.unbounded);
    drawn_surfaces_ += static_cast<uint32_t>(scratch.drawn_surfaces);
    drawn_vertices_ += static_cast<uint32_t>(scratch.drawn_vertices);
    drawn_triangles_ += static_cast<uint32_t>(scratch.drawn_triangles);
    hiz_culled_runs_ += static_cast<uint32_t>(scratch.hiz_culled_runs);
    integrity_frame_[0] += scratch.integrity_frame[0];
    integrity_frame_[1] += scratch.integrity_frame[1];
    integrity_events_ += scratch.integrity_events;
    for (uint32_t b = 0; b < kDistBuckets; ++b) {
        dist_tris_[b] += scratch.dist_tris[b];
    }
    for (uint32_t b = 0; b < kFacingBuckets + 2; ++b) {
        facing_frame_[b] += scratch.facing_frame[b];
    }
    // The pending indexed draws merge in slice order; the emit's stable sort
    // regroups them by (slab, index type) anyway, so only the capacity ceiling
    // matters here. A slice cannot know the running total while it appends --
    // that is the one check the serial walk did per surface and the merge does
    // once per slice, dropping the tail past the region exactly as before.
    for (uint32_t pass = 0; pass < IndirectParams::kPassCount; ++pass) {
        std::vector<PendingIndexedDraw>& pending = indirect_indexed_[pass];
        const uint64_t used =
            indirect_indexed_written_[pass] + pending.size();
        const uint64_t room =
            used < IndirectParams::kIndexedCapacity
                ? IndirectParams::kIndexedCapacity - used
                : 0;
        const size_t take = std::min<size_t>(
            scratch.indexed[pass].size(), static_cast<size_t>(room));
        if (take < scratch.indexed[pass].size()) {
            const uint64_t dropped =
                static_cast<uint64_t>(scratch.indexed[pass].size() - take);
            integrity_frame_[1] += dropped;
            integrity_events_ += dropped;
        }
        pending.insert(pending.end(), scratch.indexed[pass].begin(),
                       scratch.indexed[pass].begin() + take);
        // The command cursor's fetch_add may overshoot the region: clamp it
        // back. Every slot under the cap was written by the thread that
        // reserved it, so the clamped count names a fully written region.
        const uint32_t next =
            indirect_cmd_next_[pass].load(std::memory_order_relaxed);
        if (next > IndirectParams::kCommandCapacity) {
            indirect_cmd_next_[pass].store(IndirectParams::kCommandCapacity,
                                           std::memory_order_relaxed);
        }
    }
}

} // namespace vk1
