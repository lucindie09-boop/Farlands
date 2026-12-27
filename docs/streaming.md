# Chunk streaming

What gets generated, meshed and kept, in what order, and what bounds each stage. The
frustum decides the ORDER of work and never whether the work happens: a chunk behind
the player is still generated, just after everything in front of it.

This page is the mechanism as it runs today. Every number behind a choice — the A/Bs,
the reverted experiments, the per-stage costs — is the record in
[streaming-notes.md](streaming-notes.md); the shard-lock rules the streaming path obeys
are in [AGENTS.md](../AGENTS.md) and the record's locking sections.

## What outranks what

- **Caller-required chunks outrank all of it.** `ChunkWorld::request_urgent_chunk()`
  is a queue the updater drains BEFORE either generation source (a paste is waiting on
  those chunks, and the sweep would mostly refuse them — the sky above a build sits
  outside its per-column band), at most 8 per frame and exempt from the in-flight cap
  though not from the completed-queue guard. `pin_chunk()` keeps the unload pass off
  one until the caller releases it; `unpin_all_chunks()` on `clear()`.
- **Generation is frustum-free; meshing is view-first.** The generation chain and the
  distance walk never consult the frustum. The MESH queue does: rebuilds are routed
  into a visible heap and a distance-ordered backlog heap at enqueue, and a quarter of
  each frame's rebuild budget (`MeshQueue::kBacklogReserveDivisor`) is spent on the
  backlog so an off-screen chunk cannot starve behind a saturated view. Removing the
  view-first term was tried and reverted — it is what concentrates the mesh budget on
  the part of the world on screen.
- **Priority inside the queues** is `urgent > in_frustum > dist_sq` for mesh rebuilds;
  generation order is chain-then-walk, never distance-sorted globally.
- **The initial fill is a mode, not a chunk count.** `LoadingLatch` starts the loading
  budgets only once the fill settles (sweep list spent, generation and completed
  queues empty), keeps them until the mesh/far tail has been quiet for a second, and
  caps at 30 s for a world that cannot settle. `InitialMeshHold` is the one-shot mesh
  hold: on pools of 12+ workers it lets 2 nearest-chunk rebuilds and uploads through
  per frame (`FARLANDS_HOLD_MESH_*` overrides; `FARLANDS_HOLD_MESH_UNTIL_LOADED=0`
  restores full overlap). All constants live in `src/core/frame_budgets.hpp`.

## Generation: the chain, then the sweep

`WorldUpdater::update_generation` runs two sources per frame, both behind the same
admission gate (in-flight cap AND completed-queue backlog):

1. **Urgent requests** — see above.
2. **The generation chain.** `ChunkWorld` calls an install listener per installed
   chunk; `on_chunk_installed` queues the four horizontal neighbours of every chunk
   whose data holds a non-air block (peeking `is_all_air()` BEFORE the data moves into
   the map). A dedupe set keeps a popular chunk from being offered repeatedly, and a
   refused offer is DROPPED, not re-queued — the queue refills faster than any budget
   drains it. `drain_chain_queue` runs before the walk through the same filters and
   takes 3/4 of the frame's generation budget, bounded by
   `generation_chain_budget_ms` (1.5 ms). The walk keeps a quarter for the disc beyond
   what has been built.
3. **The ring walk.** `advance_sweep` offers candidates from `sweep_columns` — one
   `SweepColumn` per column in the render distance carrying its absolute slice range —
   in ring order, and within a column outward from the player's own slice. The list is
   exact: `reject_above`/`reject_below`/`reject_oob` are structurally zero because the
   band filter (`src/world/sweep_band.hpp`, `chunk_in_band`/`band_for_column`) only
   lists slices the column's content bounds can fill.

The walk's per-candidate filters, in order:

- `ChunkScheduler::may_be_generating` — a 3-probe relaxed-atomic bitmap consulted
  BEFORE any lock; a skip costs no check and is bounded by the same per-frame check
  allowance, past which the candidate falls through to the old locked path.
- `chunk_map.contains` — already resident.
- The column's surface bounds (`get_column_surface_bounds`, cached per column): a
  chunk wholly above `top_h + pad` or (for non-fill columns) below `land_h - pad` is
  refused. `pad` is 32 blocks, or 0 when the squish test toggle is on.
- World bounds `0 <= cy < WORLD_HEIGHT_Y / CHUNK_HEIGHT`.

Two column shapes: within `underground_fill_radius` (8) of the player a column
 generates its FULL column — band plus solid fill to the world floor — so the ground
under the player is real rock; beyond it only the near-surface band generates. During
the initial fill only (`initial_fill_band_`, disarmed at first settle) a column's
whole band is generated as ONE task.

### The sweep list's lifecycle

- **Rebuilt** when the render distance changes, the player crosses a chunk boundary in
  x/z, or the terrain config invalidates the bands (`sweep_bands_dirty`). A crossing
  carries every band's answer it already had (`carry_bands`) — a band is a property of
  an absolute column — so only the entering rim is re-read.
- **Band frontier.** `service_sweep_bands` reads the content bounds of not-yet-known
  columns nearest the player, up to `sweep_band_budget_ms` (2 ms; the smaller budget on
  a crossing rebuild). `pump_column_prefetch` hands the same bounds to
  `ColumnPrefetch` workers ahead of the frontier; the main thread claims a ready answer
  or computes the ~181 µs range itself — a lagging producer is slower, never wrong.
  Answers are keyed by an epoch republished on every terrain-config change, so stale
  work is refused rather than cached.
- **`built_columns`.** A column whose whole band is resident is marked; the walk skips
  it with one lookup instead of `count(band)`. Invalidated narrowly: unloading any of
  its chunks erases it, a rebuild clears the set.
- **Single pass.** The walk ends at the end of the list and STAYS there
  (`generation_pass_complete`): the bands are exact and fixed until a rebuild, so a
  second pass could only re-confirm resident chunks. Chain generations do not wake it.
- **Radius resume.** On a rebuild the cursor resumes at the first column at or beyond
  `r_walked - |move|` — every column closer is provably already offered — but only for
  moves of at most 2 chunks; a teleport carries no bands and restarts near the player.

### The admission controller

`dynamic_max_generations` is feed-forward: `workers × last_frame_ms /
work_per_chunk_ms × 0.9`, clamped to `[1, 2 × chunk_generations]`. The per-chunk price
is `generation_work_per_chunk_ms_loading` (0.9) while the fill runs and otherwise
derived from pool size by `generation_work_per_chunk_ms_for` (1.1 ms at ≤5 workers
ramping to 2.46 ms at ≥15). The hard gate is the in-flight set:
`generation_in_flight_cap` = `max(floor, workers × per_worker)` with floor 128 up to 12
workers else 64; per-worker is 24 during the fill and 6 after. Both also require the
completed queue under `completed_queue_backlog` (512). Urgent requests bypass the
in-flight cap only. The walk also stops on `generation_budget_ms` (1.0 ms wall) and on
`max(dynamic × 2, 512)` checks per frame.

## Install and the drain

`ChunkWorld` completes generations onto a bounded completed queue
(`completed_queue_backlog` = 512; `can_enqueue` is the scheduler-side refusal the
admission gate reads). `process_completed_chunks` drains it under
`processing_budget_ms` — 0.75 ms in play, `processing_budget_loading_ms` (6.0 ms)
through the fill and the post-settle latch — installing chunks, draining completed
light results, running lighting bands and queueing dirty stages in one clock. The
per-frame install cap is `min(active_max + 16, render_distance + 16)`; the last ~150
installs of a fill get a 2 ms budget once generation is empty
(`chunk_world_install_budget.hpp`).

Per install: the 3×3×3 neighbourhood's resident set is recorded once, the light stage
locks exactly those chunks (never the whole 27-key band), `mark_light_modified_chunks`
queues dirty marks from the `ChunkRenderData*` already in hand, and the dirty-stage
fan-out is a 6-key band reusing the install's own pointer. `chunk_would_be_solid`
answers the mesh cull's "is this ungenerated neighbour opaque" question from the same
column bounds cache — one hash lookup, no worldgen sample.

## Meshing and the tail

`MeshManager` rebuilds on pool workers from `MeshQueue` (above) under
`mesh_queue_budget_ms` — 0.35 ms in play, `mesh_queue_loading_budget_ms` (8.0 ms)
while the latch is up — with rebuild caps `mesh_rebuilds_active` (8) /
`mesh_rebuilds_loading` (512) and upload caps `mesh_uploads_active` (32) /
`mesh_uploads_loading` (512). An entry whose `priority_revision` is stale is
recomputed and re-routed into whichever heap now matches, so entries migrate between
view and backlog as the player turns. The buried-solid test behind a rebuild is
memoised per column (`chunk_would_be_solid`), which is what the dirty queue's cost
turned out to be.

Behind the chunk meshes sit the **far regions** (`src/mesh/mesh_far_region.hpp`):
2×2-chunk regions coalesced into one mesh for the far LOD tier, with per-member
visibility synced incrementally (`process_far_region_visibility`, 0.1 ms per frame,
8.0 ms under the latch) and uploads that keep the last complete mesh on screen until
the replacement lands. The seed-grid far mode was removed — [lod-modes.md](lod-modes.md)
is the tombstone; the voxel-tier LOD (`lod_distance`/`far_lod_distance` and their
detail levels) is what remains.

## Unload

Unloading is horizontal only — no vertical render distance. A resumable scan
(`for_each_limited_resumable`, 512 checks per pass, re-run every chunk crossing or
every 15 frames) queues chunks beyond `render_distance + kChunkRetentionChunks`.
The drain takes at most `unloads_per_frame` (200) under `unload_budget_ms` (4.0 ms),
skips pinned chunks, and defers frustum-visible stragglers to later frames so the
player never watches geometry pop. A successful unload erases the column from
`built_columns` so the sweep walks it again.

## Locks

The chunk map is 64 shards (`key % 64`), each a `shared_mutex`; `key_to_shard` masks
the y field so a column's chunks share one shard — a 3×3×3 band is 9 acquisitions,
not 27. `ShardLock` is shared, `ExclusiveShardLock` exclusive; `_locked`/`_fast`
suffixes mark the caller-already-holds-lock paths. The generation workers, the light
bands and the mesh builders all take these locks; the convoy history and the deadlock
rules are in [AGENTS.md](../AGENTS.md#locking) and
[engineering-record.md](engineering-record.md#locking--concurrency-fixes).

## Measuring it

- `/genstats` in game prints the sweep's counters (checks, generations, stop
  reasons, cursor resumes, band reads, prefetch taken).
- `bin/vulkan_v1 --stream --chunks N --frames N` runs the streamed benchmark;
  `tools/v1_bench.py` gates frame mean/p99 and `tools/check_timings.py` the boot,
  fill and settle marks against `timings_baseline.txt`.
- The fill's stage totals are the perf report's per-phase `avg × count` lines —
  the instrument the notes' numbers were taken with.
