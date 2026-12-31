# Post-flight FPS drop — investigation record

Symptom: after `/fly 50` for a while and stopping, FPS sits at ~250. Restarting the
game and `/tp`-ing to the same coordinates gives ~550 FPS. Seen at lod distances
24/32.

Status: **RESOLVED** — duplicate `cull_order_` entries in the Vulkan render
device drew every toggled drawable twice, permanently. Fix: `DrawableSlot::listed`
(`vk_render_device_types.hpp`), applied in `refresh_hot` (revive the tombstoned
entry instead of appending) and `flush` (clear `listed` on compaction). Verified
in-game: after `/fly 50` + `/tp 536.25 333.14 -5316.28`, FPS and drawn surfaces
are identical to a fresh teleport (320 FPS / ~1,915 surfaces both ways; was
250/4,621 vs 550/2,201 before the fix).

## Root cause

`VulkanRenderDevice::refresh_hot` appended a slot's index to `cull_order_` on
every cold→hot transition (`live && visible && mesh valid`), while hot→cold only
tombstoned it — the index stayed until `flush()` compaction, which runs only
when tombstones exceed 25% of the list. A drawable toggling visibility between
compactions (region handoffs, LOD syncs, unload/reload — constant during flight)
was appended **again**. Duplicates have `hot == true`, so compaction's
`!slot.hot` removal never touches them: they walked the same live slot every
frame forever, double-counting and double-drawing its surfaces. Fresh `/tp`
produces almost no toggles → clean list → full FPS; a flight accumulates
thousands of duplicates → +2,400 phantom surfaces → ~250 FPS until restart.

## Test data

### `/genstats` output (second and third lines added during this investigation)

Fresh session, `/tp` to the coords, read ~15 s and ~5 min after arrival:

```
18881 chunks resident, 2201 surfaces, fill 2109 ms over 18270 chunks, settled; 36687 ms elapsed
queues: installs 0, lighting 0, dirty-stage 0 | mesh 0 (+0 immediate), reasons 0x20 | far regions 660 (+0 done)
far draws 189, far sources 1262, visible chunk instances 4295
```

After 5 more minutes idle: `18899 resident, 2176 surfaces, far regions 666,
far draws (not re-read), reasons 0x0` — **the far field does not keep converging**;
it is already at its steady state within seconds.

Same session, after `/fly 50` around and `/tp` back to the same coords, ~1 min idle:

```
19490 chunks resident, 4621 surfaces, fill 2004 ms over 18270 chunks, settled; 58188 ms elapsed
queues: installs 0, lighting 0, dirty-stage 0 | mesh 0 (+0 immediate), reasons 0x20 | far regions 2499 (+0 done)
far draws 161, far sources 1285, visible chunk instances 4698
```

### What the numbers rule out

| Hypothesis | Verdict |
|---|---|
| Completion-pipeline backlog (installs/lighting/dirty/mesh queues) | **Ruled out** — all zero in both states |
| Pending far-region builds/uploads | **Ruled out** — `reasons 0x20` only (`kPendingCompletedRegion`), `+0 done` |
| Resident chunk accumulation | **Ruled out** — 19,490 flown vs 18,881 fresh; fresh is *higher*. ~18k is just the render-distance disc |
| Far-region meshes drawing extra | **Ruled out** — `far draws` 161 flown vs 189 fresh (fewer, not more) |
| Far-source membership growth | **Ruled out** — 1,285 vs 1,262, flat |
| Lazy far-field convergence after `/tp` | **Ruled out** — 5 min idle changed nothing (666 regions, ~2,176 surfaces) |
| Visible chunk instance count | **Partial** — +403 (4,698 vs 4,295), far too small for +2,420 surfaces |

### The unexplained delta

`drawn_surfaces` (per-surface indirect draws passing frustum culling, counted in
`vk_render_device_walk.cpp` `plan_drawable`) is **4,621 flown vs 2,201 fresh —
+2,420 surfaces**, which at ~2× frame cost matches the 550 → 250 FPS drop. The
extra surfaces are *in frustum* at the same viewpoint, but are not explained by
chunk instances (+403) or far-region draws (-28). Candidates not yet counted:

- Drawables whose `visible` flag is set but which `instance_visible` doesn't
  track (device-side `drawable.visible` vs `ChunkRenderData::instance_visible`
  could diverge)
- Non-chunk drawables: mobs, dropped items (`vk_drops_draw.cpp`), break
  chips/particles, viewmodel
- Double-draws: same geometry submitted by two drawables (chunk instance +
  region mesh overlap the visibility sync is meant to prevent)
- Per-surface count differences: a "surface" is a material-sorted submesh;
  chunk meshes with water contribute 2 surfaces. If flown-state chunks carry
  water surfaces fresh-state ones lack (e.g. LOD-tier differences changing
  whether water is emitted), surface counts diverge without instance counts
  moving

## Code findings (confirmed by reading, not yet proven causal)

1. **`far_regions` entries are never evicted.** Created unconditionally by
   `MeshManager::mark_far_region_dirty_for_chunk` (`mesh_manager_far.cpp:189`,
   `far_regions[region_key]`), destroyed only by `far_regions.clear()` on world
   reset (`mesh_manager_lifecycle.cpp:31`). The flown session's 2,499 entries vs
   660 fresh is accumulated dead entries — each holds `far_sources`
   `shared_ptr<CachedFarChunkMesh>` caches. Unloads do erase `far_sources`
   (`notify_chunk_unloaded` → `mark_far_region_dirty_for_chunk(..., {})`), and
   regions with <2 sources get `free_far_region_resources`, but the map entry
   itself persists forever. Unbounded growth over a session; memory/perf
   irrelevant at 2.5k entries but unbounded.

2. **`should_use_far_region_for_chunk` is a pure distance function** — no
   residency check (`mesh_manager_far.cpp:17`). Region visibility
   (`process_far_region_visibility_one`, `mesh_manager_visibility.cpp:171-179`)
   decides `any_visible_members` from `active_chunk_keys` alone. Stale member
   keys are cleaned only when a rebuild runs; rebuilds are budgeted
   (`far_region_budget = max_rebuilds / kFarRegionBuildDivisor` per frame).

3. **Per-frame budget table** (post-load, `frame_budgets.hpp`):
   completion drain 0.75 ms/frame; mesh queue pops 0.35 ms/frame + 4–8
   rebuilds/frame (`mesh_rebuilds_idle`/`_active`); uploads 0.5 ms/frame;
   far-region visibility walk 0.1 ms/frame. A backlog drains slowly *by
   design* — but the queues are empty in the degraded state, so budgets are
   not the cause.

4. **`pending_mesh_reasons()` iterates all `far_regions` every call**
   (`mesh_manager_lifecycle.cpp:181`) — called via `has_pending_mesh_work()`
   from `WorldSession::busy()` and budget selection each frame. O(regions)
   per frame; ~10 µs at 2.5k, not the cause but grows unboundedly with (1).

## Instrumentation added (uncommitted)

- `WorldSession::totals()` / `StreamTotals` now carry queue depths:
  `pending_installs`, `pending_lighting`, `pending_dirty_mesh`, `mesh_queue`,
  `immediate_mesh_queue`, `pending_mesh_reasons`, `far_regions`,
  `completed_far_regions`, `active_far_regions`, `far_region_sources`,
  `visible_chunk_instances`.
- New accessors: `ChunkWorld::pending_install_count()`,
  `MeshManager::{immediate_queue_size, far_region_count,
  completed_far_region_meshes_pending, active_far_region_draws,
  far_region_source_total, visible_chunk_instance_count}`.
- `/genstats` prints all of the above (three lines).

Earlier uncommitted fixes in the same tree (the LOD/unload series):
`unload_queue.clear()` vs `unload_pending` dedup removal,
bounded frustum unload deferral (`unload_defer_counts_`, 45 frames),
`lod0` far-merge threshold `max(lod0_min, lod_distance + 1)`, and
unconditional active-detail set insertion. All 1374 tests + 7 gates green.

## Post-fix verification

```
after /fly 50 + /tp:  320 FPS, 1915 surfaces, 4488 visible chunk instances, far regions 1888
after fresh /tp:      320 FPS, 1914 surfaces, 4866 visible chunk instances, far regions 668
```

Identical FPS and surfaces — the duplicate entries were the whole penalty.

## Remaining known issues (not FPS-related)

- `far_regions` entries are never evicted (see finding 1 below) — 1,888 dead
  entries after flight vs 668 fresh. Unbounded but currently harmless.
- `far_sources` coverage differed between runs (1,285 vs 1,920) — different
  far-merge state, both render correctly.

## Next steps (if revisited)

1. Capture the `[v1]` 1-second stat blocks (`print_stats` +
   `print_perf_window`, automatic every ~1 s) from both states — they split
   CPU ms vs GPU ms and name the hot phase. Not yet obtained.
2. Count device-side `drawable.visible` drawables vs `instance_visible` flags
   to test divergence; or extend `/genstats` to report per-source drawable
   counts (chunks / regions / mobs / drops) if the device exposes them.
3. Check whether `drawn_surfaces` differs because flown-state chunk meshes
   emit water (or other) surfaces that fresh-state ones don't — compare
   `uploaded_solid_vertices`/`uploaded_water_vertices` distributions, or
   `mesh.pass_surfaces` per drawable.
4. Regardless of the FPS cause: decide an eviction policy for dead
   `far_regions` entries (finding 1) — e.g. erase entries with empty
   `far_sources`, no GPU resources, and no pending work once they fall
   outside the render disc.
