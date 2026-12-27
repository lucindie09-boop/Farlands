# Architecture

This document describes the current, stable architecture of the voxel engine. For historical
context, progress tracking, and resolved issues, see
[docs/engineering-record.md](docs/engineering-record.md). Some subsystems
are big enough to have their full description beside this file — block shapes
([docs/shapes.md](docs/shapes.md)), streaming and LOD priority
([docs/streaming.md](docs/streaming.md)),
inventory and GUI ([docs/gui-notes.md](docs/gui-notes.md)) — and where that is the case the
section here is the summary and it links out.

**Contents** — [Core constants](#core-constants) · [Threading model](#threading-model) ·
[Chunk lifecycle](#chunk-lifecycle) · [Memory layout](#memory-layout) ·
[Terrain generation](#terrain-generation) · [Rendering](#rendering) · [Collision](#collision) ·
[Player controller](#player-controller) · [Removed/experimental](#removedexperimental-features)
·
[Legacy/disabled](#legacydisabled-code) · [Key files](#key-files)

Looking for something else: [which document answers which question](docs/README.md),
[the data file schemas](docs/data-schemas.md), [what to touch for a change](docs/howto.md),
[the vocabulary](docs/glossary.md), [debugging instruments](docs/debugging.md),
[the probe suite](docs/probes.md), [what was already rejected](docs/decisions/README.md).

## Core Constants

- **Chunk size**: 32×32×32 blocks (`CHUNK_WIDTH`, `CHUNK_HEIGHT`, `CHUNK_DEPTH`)
- **World height**: 1024 blocks (`WORLD_HEIGHT_Y`)
- **Section size**: 16³ blocks (8 sections per chunk)
- **Shards**: 64 shards for chunk map locking

## Threading Model

### Thread Pool
- Single shared worker pool with `hardware_concurrency() - 1` threads
- High-priority queue for critical operations
- No split generation/mesh pools (split approach was tried and reverted due to throughput
  starvation)

### Locking Hierarchy

**ChunkMap Sharded Locking:**
- 64 shards, each with its own `shared_mutex` + `unordered_map`
- Hash: `key % 64`
- Lock types:
  - `ShardLock` (shared, `std::shared_lock`)
  - `ExclusiveShardLock` (exclusive, `std::unique_lock`)
  - `lock_chunk()` - single shard
  - `lock_keys()` / `lock_keys_exclusive()` - multiple shards in ascending order (deadlock-safe)
  - `lock_all()` / `lock_all_exclusive()` - all 64 shards

**Locking Rules:**
1. Single-chunk/block accessors lock only their own shard
2. Batch methods lock all relevant shards in ascending order to avoid deadlock
3. Hot paths with many sequential reads (light propagation, dirty-neighbor checks) batch-lock
   instead of per-call locking
4. **ChunkData writes**: Must hold `lock_all_exclusive()` or `lock_keys_exclusive()` for
   targeted shards
5. **`_locked` methods**: Caller MUST already hold exclusive lock, uses `_fast` accessors only,
   MUST NOT call auto-locking methods
6. **Auto-locking methods** (`get_chunk_data`, `get_chunk_render_data`,
   `mark_chunks_dirty_for_light`, `queue_dirty_chunk`): Acquire their own shared locks — MUST
   NOT be called under exclusive lock
7. **Public wrappers**: Acquire exclusive lock → call `_locked` → release lock → call
   auto-locking accessors for dirty-marking
8. **No recursive shared acquisition**: Never re-acquire a shard lock you already hold shared.
   Windows SRW locks block new shared acquisitions once a writer is queued on a shard, so this
   deadlocks whenever a worker is waiting exclusive. Use `queue_dirty_chunk_fast()` (dirty-queue
   under a caller-held lock) inside `lock_keys` scopes, and `ShardLock::reset()` before
   re-acquiring a periodically-refreshed lock (e.g. `BlockEditor::raycast` re-locks `lock_all()`
   every 8 DDA steps)

**Targeted Shard Locking:**
- `lock_keys_exclusive<N>()` locks only shards whose keys appear in input, in ascending shard
  order
- Used in all hot paths to reduce contention:
  - `propagate_block_light_region()` — 27 keys (3×3×3 neighborhood)
  - `place_block` — 27 keys (3×3×3 center)
  - `light_propagate_add` / `light_propagate_remove` — origin 3×3×3 + each seed node's 3×3×3
    (deduplicated)
  - `update_block_light_incremental` — 54 keys (origin + center 3×3×3)
  - `PlayerLight::update` — vector of up to 54 keys (old+new chunk 3×3×3)
  - `MeshBuildTask::execute` — 27 keys (center + 26 neighbors), **shared** `lock_keys` held for
    the whole data read, serializing the build against exclusive writers

**BFS Bounded Reach:**
- Max light level 15 < chunk size 32
- 3×3×3 neighborhood (27 keys) covers all BFS paths from a single seed chunk

## Chunk Lifecycle

### Frame Pipeline

Every frame the main thread walks a wall-clock-budgeted pipeline that turns a missing chunk into
on-GPU geometry (V1's `GameSession::update` → `StreamedWorld::tick` → `WorldUpdater::update` —
`src/client/render/vk_scene_session_loop.cpp`, `src/client/render/vk_stream.cpp`). Heavy
stages are handed to the shared worker pool; the `ChunkScheduler` queues between stages decouple
them, so a slow worker never blocks a frame.

```
 ONE CHUNK'S JOURNEY:  generate → light → mesh → upload
 (each stage is wall-clock-budgeted; worker pool = hardware_concurrency()-1 threads)

   STAGE 1 · GENERATE ── runs on WORKER
     ChunkGenerator::generate_chunk             (thread_local generator)
       · density field, biomes, vegetation
       · edit maps layered on top
       · sky light propagated in-worker (reads chunk above)
             │
             ▼  completed_chunks           (queue)
   STAGE 2 · LIGHT + INSTALL ── runs on MAIN thread
     ChunkWorld::process_completed_chunks        (budgeted)
       · installs chunk into ChunkMap, queues neighbor remeshes
       · every arriving chunk: additive sky scatter in the same worker task
         (no shade in the chunk → walks nothing at all)
       · emissive blocks in 3×3×3? → worker task BlockLightRegion::propagate_additive
       · result polled back on main (completed_light_propagations),
         then chunk + rim neighbors marked dirty for remesh
             │
             ▼  dirty mesh queue
   STAGE 3 · MESH ── dispatched on MAIN, built on WORKER
     MeshManager::process_queue → enqueue MeshBuildTask
     MeshBuildTask::execute                      (worker)
       · shared 27-key lock (center + 26 neighbors) held for the whole read
       · greedy meshing, or incremental ~3³ re-emit for block edits
             │
             ▼  completed_meshes           (queue)
   STAGE 4 · UPLOAD ── runs on MAIN thread
     MeshManager::process_completed_meshes       (budgeted)
       · nearest-first poll (stale epoch completions dropped)
       · vertex/light arrays → Vulkan upload (`src/client/render/vk_render_device.cpp`) → GPU
```

Async persistence shares the same pool: the main thread snapshots dirty chunks on a 5s timer and
workers RLE-encode + atomically write them; generation-gated saves abort in-flight superseded
workers.

### Generation
1. `ChunkWorld::generate_chunk()` checks if chunk exists in map
2. If not found, generates via `ChunkGenerator` (chunks are never stored whole; sparse
   `EditMap`s are layered on top)
3. Inserts into `ChunkMap` with `ChunkRenderData` wrapper
4. Queues for mesh build via `ChunkScheduler`

### Mesh Building
1. `MeshBuilder::build_mesh()` creates mesh data from `ChunkData`
2. Uses `ChunkNeighborAccessor` for 26 neighbor chunks
3. Greedy meshing with stride/detail reduction for LOD (controlled by
   `lod_distance`/`lod_detail_level`)
4. The build holds a shared `lock_keys` over the center chunk + 26 neighbors for the whole data
   read. This both pins the chunks (erasure requires an exclusive lock on the shard) and
   serializes the build against exclusive writers (block edits, light region recomputes) that
   mutate neighbor section palettes mid-build. The center chunk additionally carries
   `pending_mesh_builds`, which `try_unload_chunk` checks before erasing
5. Block edits take the incremental path (`build_mesh_incremental()`): a tight dirty-AABB
   re-emit merged with the previously emitted mesh, with fallback to a full rebuild when the
   bounds grow beyond a threshold

### Unloading
1. `try_unload_chunk()` checks if chunk can be unloaded (no pending mesh builds, not in frustum)
2. Snapshots the chunk data and hands it to the background save queue (superseding any in-flight
   save of the same chunk) — no blocking file I/O on the main thread
3. Removes from `ChunkMap`

### Persistence
- **Save format v3**:
  `[width:u32][height:u32][depth:u32][version:u32=3][crc32:u32][RLE body...]`
- **Atomic writes**: Write to `.tmp` file → create `.bak` backup of existing → atomic rename to
  target
- **CRC recovery**: On CRC mismatch, attempt to load from `.bak` backup; delete corrupted files
  if no valid backup
- Supports v3 (CRC32), v2 (legacy RLE), v1 (flat legacy) transparently
- **Async saves**: `flush_dirty_chunks(wait_for_completion, timeout_sec)` deep-copies each dirty
  chunk under its shard lock (cheap — 1–20KB palette-compressed data), clears the dirty flag at
  snapshot time, and hands the snapshot to the thread pool for RLE encode + write. All file I/O
  is serialized by `file_access_mutex`. `WorldUpdater::flush_dirty()` triggers a periodic
  non-blocking flush every 5s (`flush_interval`).
- **Generation gating**: each in-flight save carries a per-key generation from
  `next_save_generation`; a newer snapshot for the same chunk bumps the generation, and the
  superseded worker aborts at its gate (checked under `file_access_mutex`) instead of clobbering
  newer data. An epoch gate additionally drops stale saves after a world reset. This guarantees
  the newest state is always the last one written, with at most one live write per chunk file.
- **Flush on quit**: V1's quit path is `StreamedWorld::save_state` (`src/client/render/vk_stream.cpp`):
  it calls `flush_dirty_chunks(true, 5.0)`, which blocks until all outstanding saves finish so
  recent edits are never lost on exit, then writes the world metadata and inventory.
- **Inventory and world-metadata persistence**: `Inventory` serializes to
  `user://chunks/inventory.bin` (magic `INVE`, version 1, hotbar + 27 main slots + selected slot),
  and `TerrainParams` to `user://chunks/world.meta`. Both `ChunkWorld::save_world_metadata` and
  `ChunkWorld::save_inventory` (`src/world/chunk_world_persistence.cpp`) share one helper over
  `Platform::atomic_write_bytes` (`src/core/platform.hpp`): write a temporary file, flush it to
  disk, then rename over the target (removing the temporary on failure). Failures are logged at
  error level and returned as `false`; `StreamedWorld::save_state` checks both calls and reports
  a failed write rather than ignoring it. The same atomic writer backs `atomic_write_text` for
  text saves (`v1_settings.cfg`, `v1_controls.cfg`). On startup, `StreamedWorld::start` loads
  `world.meta` if present and writes one when the world has none.
- **Cross-chunk writes**: `apply_pending_placements()` marks the receiving chunk dirty, so
  deferred vegetation canopy writes to a neighbor chunk are persisted by the next flush.

## Memory Layout

### PaletteStorage
- 8 sections per chunk, each 16³ blocks
- Uniform sections (all air, all stone) cost only a palette entry
- Non-uniform sections use 4/8/16-bit indices as needed
- Per-chunk memory: ~1–20KB on typical terrain (vs ~130KB with dense layout)
- Block and light storage share generic `PalSection`/`section_get`/`section_set` machinery

### Block Definitions
- **Single source of truth**: `data/block_definitions.json`
- C++ `BlockRegistry::load_from_json()` reads from JSON
- Texture/emissive arrays generated from same file
- Do not hardcode block properties in C++

### Block Shapes
- Slabs, stairs, walls, poles, fences and the flat decorations are AABB lists in
  `data/block_shapes.json`, so a model is data rather than code; the box and part keys,
  the declaration that overrides the visible model and the pole that uses it are in
  [docs/data-schemas.md](docs/data-schemas.md).
- Neighbour-aware shapes (a pane's, a fence's arms) resolve at MESH time, in one rule
  table shared by five consumers, so the mesher, the collider and the icon renderer
  cannot disagree.

Full description, box model and what is still open: [docs/shapes.md](docs/shapes.md).
Decisions, costs and probes: [docs/shapes-notes.md](docs/shapes-notes.md).

## Terrain Generation

- **Signed 3D density field** over a macro heightmap:
  `density = (surface_y - y) + shape_noise * strength * surface_band` (positive = solid). The 3D
  fBm deforms only a band around the macro surface, producing overhangs, shelves, and arches.
- **4×4×4 world-aligned shape lattice**: the 3D shape noise is sampled once per lattice node and
  trilinearly interpolated per voxel, so chunk grids and single-point field queries stay
  bit-identical and lattice nodes land on shared world coordinates across chunk boundaries (no
  seams).
- **Chunk-level fast paths**: after the exact macro column pass, chunks entirely above/below the
  per-chunk height band fill plain water/air or stone over bedrock and skip all
  lattice/density/material work (~7× on deep-chunk generation). The height-band estimate runs on
  the cached lattices (81 macro/climate nodes + the blended-amplification lattice, combined per
  cell into rigorous min/max bounds) instead of per-column queries — ~2× cheaper and denser than
  the old 5-corner samples, and it covers every column.
- **Per-chunk macro-surface lattice**: the macro land height is evaluated once per 4-block node
  (81 evaluations per chunk) and bilinearly interpolated per column — the same lattice idiom as
  the climate fields — instead of 4 corner evaluations per column (~4096). Node values and
  interpolation are bit-identical to the per-call sampler, and the single-point query paths
  reuse the same lattice for the fast-path estimates.

Terrain is produced in three stages — a macro surface from stacked noise layers, a height-based
water post-pass, then a strength-gated 3D density field wrapped around that surface:

```
 MACRO SURFACE ── noise layers summed at a domain-warped sample point
 (sampled once per 4×4 world-aligned lattice node, bilinearly interpolated
  per column; one continuous field, so chunk seams cannot appear)

    domain warp   ~500-block field, two recursive octaves (amps 18/30/10/16)
    layers summed at the warped point:
      base       12,000-block octave    height_base_y (512) ± 500
      detail     ~1,000-block octave    ± 100
      flow       ~300-block ridged fBm  × 16 (3 octaves)
      mid-relief   ~500-block lattice field   (amplitude 90,  8-block nodes)
      small-relief ~150-block lattice field   (amplitude 25,  2-block nodes)
             │
             ▼  per-column macro height
 BIOME-FIRST / OCEAN-LAST ── the climate grid picks a land biome
      (Plains/Hills) on every column, then that biome's height knob shapes
      the column around sea level. Columns that still end below
      sea_level (200) are ocean LAST: biome → Ocean, water fills to sea
      level, and the sea bed keeps the height the land biome gave it
             │
             ▼
 WEIRDNESS MASK ── 2D fBm with ~42-block lobes, smoothstepped 0.10 → 0.75
      (most of the world at minimum strength; only the tail of each lobe
       ramps up)   →   strength = lerp(5, 50, weirdness)
             │
             ▼
 3D DENSITY ── density = (macro_height − y) + shape · strength · surface_band
      shape = 3-octave fBm (~38-block features, y ×1.35, ~250-block
              horizontal domain warp) on a 4³ world lattice, trilinearly
              interpolated per voxel
      surface_band fades the shaping fully out 9 → 28 blocks from the macro
      surface (so the 3D field can never leave density_margin() of it — 30
      at the neutral weirdness_size 1.0, grown by the widest biome's knob)
             │
             ▼
 PER-CHUNK MATERIALIZATION (32³ chunk, three passes)
      1  macro columns + weirdness, chunk-level fast paths:
           chunk entirely above terrain → air + per-column water surface
           chunk entirely below terrain → stone over bedrock, no density work
      2  density lattice pass → material pass: biome topsoil only near the
         macro surface, stone below (bedrock 0-5)
      3  cleanup: isolated-voxel removal, thin solid-sheet fix, water
         flood-fill below the water surface; vegetation on the real
         density surface, rejected underwater
```

- **Macro surface layers**: all tuning is data-driven (`data/terrain_config.json` →
  `TerrainParams`); the layer defaults are `height_base_y` 512, a ±500-block 12,000-block
  octave, ±100-block detail, ×16 ridged flow, plus the two bilinearly-lerped relief fields (mid
  ~500-block / amplitude 90 on 8-block nodes, small ~150-block / amplitude 25 on 2-block nodes).
  Domain-warp amplitudes (18/30/10/16) and frequencies are the flowing-ridge dials.
- **Biomes first, oceans last**: the 3×3 climate grid selects a land biome (Plains/Hills) on
  every column and that biome's amplification knobs shape the terrain first. Only after that
  shaping does height decide water: any column still below `sea_level` (200) becomes **Ocean** —
  the biome switches to the ocean set (water fills to sea level, sand surfaces) while the sea
  bed keeps the height the land biome gave it. Plains (height amp < 1) basins therefore shelf
  out shallow near coasts while Hills (amp ~1) basins drop steeply, and coasts stay seamless by
  construction. Shoreline material swaps come from a per-chunk 2-pass Manhattan distance
  transform seeded from the *actual* density surface (not the macro heightmap).
- **Weirdness gating**: a 2D fBm (`weirdness_scale` 0.024 → ~42-block lobes) through
  `smoothstep(0.10, 0.75)` picks where the 3D shaping is strong:
  `strength = lerp(shape_strength_min 5, shape_strength_max 50, weirdness)`.
- **Biome selection**: temperature/humidity samplers are live low-frequency 2D fields
  (~8000-block features at default `biome_size` 1, scales `climate_*_base_scale` in
  `data/terrain_config.json`), read through a recursive anisotropic domain warp
  (`climate_warp_amp_x1/z1/x2/z2`, same scheme as the macro height warp) so biome boundaries
  flow and meander instead of drawing smooth lines, and sampled on a 4-block world-aligned
  lattice with bilinear interpolation (same lattice idiom as the macro height field), so every
  chunk reads the same global nodes — no seams. The 3×3 climate grid maps the temperate
  (neutral-temperature) band to **Plains** and the cold/hot bands to **Hills**.
  **Continentalness** — the 12000-block base layer of the macro height stack, normalized to
  [0,1] — is now sampled live and carried in every column sample (`ColumnSample::cont`), but
  selection never gates on it: oceans are the final below-sea stage above, so a column's cont is
  what future profile-based selection will compare against each biome's
  `preferred_continentalness` (reference data in `data/biomes.json`). Worldgen emits
  **Plains**/**Hills** on land and **Ocean** below sea level. The `BiomeConfig` tables (surfaces
  + tree variants from `data/biomes.json`) drive per-biome surface blocks and vegetation
  weights.

Per-biome amplification knobs (`height`/`weirdness`/`min_weirdness`/`weirdness_size`) are
**blended across biome borders** (`weirdness_size` scales both halves of the 3D-shape envelope —
strength and surface band — and drives `ChunkGenerator::density_margin()`, which every height
range is padded by): each 4-block lattice node's effective knobs are the arithmetic mean over
the biome nodes within `climate_blend_radius_nodes` (2 nodes = 8 blocks at the default, in
`data/terrain_config.json`), which ramps the knobs linearly from one biome's plateau to the next
across the whole window (each node of radius ≈ 4 blocks of transition per side). An
inverse-distance kernel was tried first but front-loaded the transition into the two lattice
cells touching the border, leaving a sharp height step no matter how large the radius — the
uniform mean is what makes the band genuinely widen with the radius. Radius 0 disables blending
entirely: every column uses its own biome's knobs exactly, so a border is a clean step with no
lattice smear. The blend is evaluated on the climate lattice (cached per chunk, matching the
single-point path to within float rounding). Each node's window mean uses a separable 2D prefix
pass over the per-chunk biome grid, so the per-node window cost is O(1) regardless of radius
(cap `CLIMATE_BLEND_MAX_RADIUS = 20`, ≈160-block full band); at large radii the remaining cost
is classifying the wider biome halo once per chunk, not per window. The blend field is
climate-derived and never contains ocean, so ocean columns keep the ocean biome's own knobs for
3D shaping — but their macro seabed height comes from the land biome's (blended) knob applied
before the ocean override. `ChunkGenerator::amplification_for` is the single place that second
choice is made (own biome at radius 0, the blended field on land otherwise) and it returns the
knobs **by value**: the blended field is built as a temporary at several call sites, so a
returned reference would outlive the call expression it came from.
- Vegetation uses the real density surface with an underwater rejection guard; an
  isolated-singleton removal pass clears lone floating voxels the density field occasionally
  produces, and thin-solid-sheet/water-flood-fill cleanup keeps underwater columns clean.

## Rendering

### Frustum-Prioritized Loading
- The frustum sets order, not existence: generation is frustum-free, meshing is
  view-first, and that split is what keeps a turn from stalling on unseen terrain.
- The per-column sweep walks bands nearest-first under a shared per-frame check budget
  (512 checks/frame here), with the band frontier produced by a worker ahead of it.
- `key_to_shard` - a shard per COLUMN, not per chunk - is what turned the shard-lock
  convoy into a bounded wait.

The full write-up, measurements included: [docs/streaming.md](docs/streaming.md).

### LOD System
- Per-chunk distance-based reduction (not chunk merging), in three tiers:
  1. **Full detail** within `lod_distance` (+1)
  2. **Mid tier**: stride/detail reduction controlled by `lod_detail_level` inside the greedy
     mesher
  3. **Far tier**: identical stride/detail mechanism, with its own render start
     `far_lod_distance` and detail `far_lod_detail_level`; far-detail chunks are
     upgraded/downgraded via the same reprioritize transition-shell + tracked-set logic
- LOD-reduced chunks (detail < 1.0) are cached (`far_mesh_cache`) and merged into 8×8-chunk
  **far regions** — the coarse rings render as a handful of region instances instead of one
  per-chunk instance, keeping draw calls low
- Per-tier stride-1 "skirt" rings at each LOD transition prevent T-junction cracks
- Cap of 512 LOD remeshes/frame; far-region rebuilds debounced (250 ms)

### Mesh Completion
- `process_completed_meshes` is wall-clock-budgeted (`mesh_completion_budget_ms` = 0.75) plus a
  per-frame completion cap, so a backlog can never stall one frame
- Nearest-first scheduling: `ChunkScheduler::poll_completed_mesh_nearest()` scans both
  completion queues (backed by `std::deque`) for the chunk closest to the player; stale
  completions (epoch mismatch) are dropped during the scan and the frame's uploads go to the
  most visible chunks

### Upload dedup and the liquid invariant
- Upload deduplication compares a content hash against the last upload, so an unchanged chunk
  never re-uploads. That hash **covers both surfaces** (`src/mesh/mesh_content_hash.hpp`): the
  opaque and the liquid mesh go up in one `mesh_add_surface_from_arrays` pair, so hashing the
  opaque one alone skipped the whole upload whenever only the water changed — which is the
  common case, a liquid being transparent (same blocks, same light). The failure mode is water
  that exists in the world, collides and outlines, and has no geometry on screen until an
  unrelated edit moves an opaque vertex. Pinned by `tests/test_liquid_mesh_geometry.cpp`
- The renderer checks the invariant in the other direction too, from data to GPU: at every
  applied mesh, a chunk whose data holds liquid (`ChunkData::liquid_count`, maintained beside
  `block_count` on every write path) and whose opaque geometry is on the GPU must have liquid
  geometry on the GPU as well. If it does not, the chunk is remeshed once (guarded per
  `mesh_version`) and counted (`note_liquid_geometry`, mesh_manager_upload.cpp)
- The performance report carries those numbers, because a water drop is otherwise
  unobservable from inside the game: `Liquid missing` (chunks holding liquid with no liquid
  geometry, 0 expected), `Liquid repairs` (remeshes spent repairing that),
  `Mesh uploads / Dedup skips / Water-only skips` (a skip that carried a different water mesh —
  must be 0), and `Unrendered` (geometry in range, not covered by a far region, and no instance
  drawing it — must be 0)

### Mesh Surfaces
- Primary surface: opaque terrain with greedy meshing
- Secondary surface: translucent water with edge fade, tint, shimmer, flowing texture animation,
  and separate blend-mix surface. Its geometry is the per-corner surface from `mesh_fluid.hpp` /
  `mesh_builder_fluid.cpp` (a liquid cell's four corners take independent heights, so a pool's
  rim slopes and a waterfall's sides reach the cell boundary), which is why liquids are excluded
  from the greedy and per-AABB emitters — one merged quad carries one top height, and that is
  what used to render every pool as a stepped box
- `TextureArray` uploads one layer per value a chunk vertex's texture byte can hold, including
  the block art's own liquid still layers (`src/client/render/vk_texture.cpp`); the same
  array's per-face glow data supplies the emissive pass
- Far regions: LOD-reduced chunk meshes merged into region instances (`far_regions`,
  `far_mesh_cache` in `mesh_manager.*`/`chunk_render_data.hpp`) so the coarse ring costs a
  handful of draw calls
- Vertex compression: 24 bytes per vertex (-40% VRAM) with fixed-point positions

### Procedural liquid textures (`src/render/liquid_texture.hpp`)
- Animated water/lava/acid sprites are generated, not drawn: a three-field cellular automaton
  over an N×N grid of floats (`surface` = the visible height that becomes the pixel colour,
  `flow` = momentum the surface pushes into, `surge` = a decaying energy source re-ignited by a
  per-cell dice roll) stepped once per frame and mapped through a colour ramp. That is how the
  classic block game produced its still-water and still-lava sprites before textures became
  image files; the field names, kernels, defaults and colours here are ours (see the file
  header)
- Three kernels (`row` 3×1, `box` 3×3, `warp` 3×3 with a sine-wandering window, `plus` 5-point)
  and per-style presets. **The divisor must exceed the number of cells the kernel sums**
  (row→3.3, box→9.9) or the surface amplifies itself every step until a frame is one flat ramp
  stop and the animation stops animating; the suite pins both the flattening and the
  field-inside-the-ramp calibration of every preset
- The surge is deliberately not floored at zero: it settles at a small negative mean, which is
  what stops `flow` (which *is* floored) from integrating forever
- Output is one vertical strip, `resolution` wide and `resolution * frames` tall, frames stacked
  downward — the shape the classic resource-pack format used. `interpolate` emits cross-faded
  sub-frames that are blended in field space before the ramp, so a blend never invents palette
  entries
- **Looping**: the automaton is not periodic, so a strip's last frame does not naturally sit
  next to its first and the wrap pops. With `loop` on (the default) the last `loop_window`
  frames are morphed in field space into the run that led *into* frame 0, ending exactly on it:
  the last frame **is** the first frame, and the step into it is a normal-sized frame change.
  Measured on the shipped water preset at 16 frames: the seam step is 5 and the worst step
  inside the strip is 6, where the wrap used to be 36. A window of 1 is the bare duplicate (it
  just moves the pop one frame earlier), which is why the default is 8 — about the kernels' own
  decorrelation time. `Strip::looped` reports this, and a looping player must advance from the
  last frame to **index 1**, not 0: index 0 already played as the last frame, so wrapping to it
  would hold the image for two frame times. The lab does that in `_advance()`, and sub-frames
  after the last one blend towards index 1 for the same reason
- `LiquidTextureGen`'s V1 replacement is the pure generator itself
  (`src/render/liquid_texture.hpp` + `liquid_texture_settings.hpp`): settings live in a C++
  `Settings` struct, `clamped()` brings them into range, `style_settings(style, resolution)`
  returns the built-in presets, and `generate()` returns a `Strip` of frames. The Liquid Texture
  Lab screen (`src/client/makers/vk_liquid_screen*.cpp`, laid out from
  `src/ui/liquid_lab_panel.hpp` and `src/render/liquid_lab_state.hpp`) edits those settings,
  previews the strip and saves `.rgba` + `.json` under `user://liquids` (V1's `.rgba` substitute
  for the old `.png`). Its Live row reports from width rather than pushing into a world layer:
  V1's liquid layer is the static atlas row, documented in [docs/v1-open.md](docs/v1-open.md)
- **The world animates its liquid layers in place.** `src/client/makers/vk_liquid_frames.cpp`
  finds the water, lava and acid layers in the block texture array, generates each strip from
  the same built-in preset (`liquid::style_settings`), steps playback through
  `liquid::Animator` (`src/render/liquid_animation.hpp`, advancing the looping seam from the
  last frame to index 1), and writes only changed frames through `TextureArray::write_layer`,
  which rebuilds mips and encodes for the array's format. No PNG is read at run time and the
  image is not recreated; a still frame is generated with the array
- `tests/test_liquid_texture.cpp` covers the automaton (kernel wrapping, torus translation
  equivariance, flattening, scroll translation, determinism, interpolation, grain,
  posterization, clamping, ramp calibration); `--liquid-lab-demo` (`src/client/probes/vk_liquid_lab_demo.cpp`)
  drives the lab's rows and saved files headless without a window, and the V1 run exercises
  the world liquid frames in place

### Block file import (`src/schematic/`)
- **The file formats are read, never written, and decoded without an engine runtime or a compression
  library.** There are two families, and both decode into one shape: the *classic* file
  (`.schematic`, and `.nbt` in the same style) is a numbered-id build, and the *palette* file
  (`.schem`, the newer format) names its states and stores one base-128 varint index per cell —
  v2 at the root, v3 nested under a `Blocks` compound, the two told apart by that nesting rather
  than by the version number in the file. A classic file is a gzip'd NBT tree; NBT is tagged and
  byte-ordered per writer, so `nbt_reader` is a forward cursor (walk what you want, skip the
  rest — a tile-entity list can be the largest thing in a file and is never wanted) rather than
  a parsed tree, and `gzip_inflate` provides DEFLATE plus the gzip/zlib/raw framings with their
  checksums verified and the decompressed size capped. The standalone tools and the test binary
  link neither the engine nor zlib, and the reader has to run there, which is why the inflater
  is ours rather than a `FileAccess` call: the same code opens the file in-game and in
  `bin/schematic_report`
- **Three writer quirks are absorbed rather than assumed away, because each one produces a file
  that decodes into plausible-but-wrong blocks instead of failing.** The nibble-packed arrays
  are sometimes written one byte longer than the packed size (accepted and reported, since a
  length that is neither layout could only be read by guesswork, and guessing the `Data` layout
  scrambles every oriented block); a build may be wrapped in an unnamed root, so the build
  compound is located by shape — a `Blocks` array or a palette — and the root's name is reported
  rather than required; and a palette's indices are compacted on read, with a cell pointing
  outside its declared palette refused by name. `schematics/14664.schematic` and
  `schematics/29761.schematic` (a v3 file wearing a `.schematic` name) are both in the tree for
  exactly these reasons. **A fourth trap is in the reader rather than the file**: a skipped
  value must consume its own tag width, and because a width mistake moves the cursor rather than
  failing there, it surfaces much later and somewhere else — a Float read as one byte
  desynchronises the walk and reports `unknown tag type 128` from inside a dense tile-entity
  list. `schematics/10179.schematic` (1,328 tile entities, 170 entities, floats and doubles
  throughout) is that case, and `tests/test_schematic_reader.cpp` pins it with a purpose-built
  fixture
- **Decoding and meaning are separate steps.** The reader returns a palette of states with one
  palette index per cell — compact for a large build, and free of any assumption about which of
  our blocks an id should become. That mapping is data: `mc_palette.hpp/cpp` resolves
  `(id, data)` against `data/minecraft_blocks.json` into Unknown / Skipped / Mapped (with
  `substitute` and `fluid` flags and the row's own note), and a state the table has never heard
  of stays Unknown and is reported rather than guessed at. Rows share orientation conventions
  through named `variant_sets` with a `{family}` placeholder, so the eight stair orientations
  are written once and each stair material is one line
- **The table is read by `minimal_json.hpp/cpp`, not an engine JSON parser.** The table has to load in
  `bin/schematic_report` and in the test binary, neither of which has an engine runtime, so the
  reader is ours and is the same code in all three places. It accepts the JSON subset a data
  file uses and refuses the rest with the byte offset (trailing commas, comments, bare keys,
  duplicate keys, nesting past the cap), and a failed parse leaves the caller's value empty
  rather than half-built
- **Two arrays ride beside `Blocks`, and one of them has two possible layouts.** `Data` is a
  4-bit value per cell, and it is either one byte per cell or nibble-packed two to a byte; the
  layout is deduced from the array length (cell count vs `(cell count + 1) / 2`) and a file
  matching neither is refused with both numbers. Assuming one layout silently mis-decodes every
  oriented block — a per-byte array read as nibbles yields stair facings that look plausible and
  are wrong. `AddBlocks` carries the high nibble of ids above 255, always nibble-packed
- **Cell order is `(y * Length + z) * Width + x`.** Getting it wrong produces a file that still
  decodes into a building-shaped thing, so the tests assert every cell of a 4×3×5 fixture
  against the formula the fixture was written from instead of sampling a few ids
- **The tile-entity and entity lists are counted, not decoded.** Signs, chests and dropped items
  have no block to become yet; dropping them silently would be a lie, so the counts and the
  first tile-entity positions are reported and placement ignores them
- **A build's liquids land, and by default they land STILL.** A liquid row carries a `still`
  target beside its `block` — the same substance with no fluid state (`surface_water`,
  `surface_lava`, `surface_acid`), which the simulation never looks at, is drawn as the liquid
  it is and blocks flow like the sea does. That is what a paste places unless it is asked for
  `fluids`, so a building arrives with its lake intact instead of with holes where the water was
  or a lake that runs down the hill it was placed on. Only a liquid row with no `still` form is
  left out (`declined_fluid`), and a stand-in liquid still counts as `stilled` rather than
  `substituted`, since the counter answers what happened to the liquid. Palette-format files
  name their liquids rather than numbering them, so the table needs `names` rows for
  `minecraft:water` and `minecraft:lava` too — without them their water resolved as *unknown*,
  which is a hole rather than a decision
- **Planning and writing are separate, and the plan is engine-free.** `paste_plan.hpp/cpp`
  resolves a decoded file through `mc_palette` into world coordinates plus block ids and counts
  every cell into exactly one bucket (placed, substituted, declined liquid, declined stand-in,
  skipped, unknown, unresolved, air ignored). Nothing about the world enters that decision
  except `replace_solid`, which the writer enforces, so the numbers a player is shown are the
  file's own numbers. The pass is per distinct STATE rather than per cell — the table's
  reachable names resolve once up front, the table is asked once per palette slot, and the cells
  are walked flat in their stored order — because a build repeats a few states across a million
  cells and re-asking per cell costs 1.5× to 3× more (measured: 6.3 → 4.2 ms on a 1.39M-cell
  file, 3.8 → 1.2 ms on a 353-state `.schem`). The write itself is `BlockEditor::apply_paste`:
  one exclusive 3×3×3 band per chunk (not per block), sky light recomputed per touched column,
  one relight and dirty per touched chunk, every cell persisted through the edit map (which also
  wakes pasted fluid), and the displaced blocks kept as a one-level undo. It cannot go through
  `BlockEditor::place_block`, which refuses any cell where the old and new blocks are both
  non-air and would therefore drop every cell of a build that overlaps terrain. **A cell whose
  chunk is not resident is not skipped: the writer returns it and the controller retries.**
  `BlockEditor::apply_paste` and its cell retry/undo bookkeeping live in
  `src/world/block_editor_paste.cpp`; the V1 driver's `/paste` path (`src/client/player/vk_paste.cpp`)
  loads the palette once, anchors the plan on the aimed cell, runs `paste_at_cell`/`paste_into`
  and `paste_undo`, lists files, and scripts `--paste` and `--schematic` probes. The read-only
  preview is the plan's counters and volume (V1 has no ghost mesh, so it prints the numbers and
  draws a box outline for a pending plan)

## Collision

- Binary-search AABB approach (3D DDA variant was tried and reverted)
- Custom voxel collision queries chunk map directly (`CollisionResolver`), with no scene-graph
  physics bodies in the link
- Player collision via `CollisionResolver` (the body's AABB queries the chunk map through
  its locked accessors)
- **Step-up**: tests the player's full body AABB raised by `step_height`, then re-resolves
  horizontally and only accepts the step if it travels further than not stepping. (The old
  `[feet, feet+step_height)` headroom probe always contained the obstruction being stepped onto
  and could never succeed.)

## Player Controller

Two layers: the shared simulation and the V1 client body:

- **`VoxelEngine::PlayerSim`** (`src/engine/player_controller.*`) — pure, deterministic
  fixed-timestep simulation (20 ticks/s, velocities in blocks/tick). Vanilla-accurate ordering
  (jump + sprint boost applied before friction, matching the vanilla tick order), sticky sprint
  with a one-tick airborne staleness, sneak multiplier on ground only, and `on_floor` derived
  from the final resolved position (no swept floor probe). Standing/sneaking/landing eye-height
  transitions are smoothed at render time from the accumulator's partial-tick fraction. Also
  tracks fall distance from per-tick position deltas; a landing past `SAFE_FALL_DISTANCE` (3
  blocks) enters the receiving damage window (`src/engine/player_damage.hpp`), drained by
  `consume_damage_events()`. It also owns the receiving side of combat: `queue_damage()` adds a
  `DamageSource`, and at the end of each tick the queue is resolved against the hurt window (a
  full hit opens `kHurtResistTime` ticks of resistance and `kHurtAnimTime` of feedback; a repeat
  inside the first `kHurtResistWindow` ticks is resisted, or lands only its excess with no
  feedback), spending absorption before health and, for a registered hit that has an attacker,
  applying the base receiving knockback away from the attacker. Natural damage (a landing, a
  drown, a cactus, fire) has no attacker and does not shove. Each tick,
  before the queue resolves,
  `apply_environmental_hazards` also turns three world conditions into queued sources (so the
  hurt window paces the repeats): suffocation when the head cell is a full solid block
  (`CollisionResolver::is_suffocating_at`), drowning once the breath meter empties while the
  **eye** cell stays a liquid (it refills at `AIR_REFILL_PER_TICK` otherwise), and contact
  damage
  from a `contact_damage` block the body AABB overlaps
  (`CollisionResolver::contact_damage_for_aabb`).
- **`PlayerBody`** (`src/client/player/vk_player.hpp/cpp`) — V1's body: builds a
  `PlayerInput` from the action map (`src/client/player/vk_actions.hpp`), ticks the shared
  `PlayerSim` against the world's `CollisionResolver`, and writes the interpolated eye into the
  `Camera`. It handles grounded spawning (`spawn_on_ground` scans down from `WORLD_HEIGHT_Y` and
  waits until the standing box is clear), `/tp` (`teleport`), fly mode (`F` toggles `set_fly`;
  the body itself flies), health and air state, the `dead()` input gate, respawn at the recorded
  spawn point, and the run's summary output. `drive` selects the keyboard or scripted
  `--player-demo` path; a screen owning input sets `DriveOptions.ui_open` so the wish and held
  flags stay clear while gravity still finishes. Mouse look is
  `src/client/player/vk_look.cpp` + `src/client/render/vk_camera.cpp`. Manual hits pass through
  `core/mob_hurt.hpp`'s hurt window and `engine/player_damage.hpp`'s reduction chain
  (`PlayerBody::hurt`), with armor points (`set_armor_points`); `mob_hit` adds
  `PlayerSim::shove` away from the attacker when a hit lands. Each sim tick's environmental
  damage (`consume_damage_events`) lowers health the same way.
- **Third-person camera & aiming** — `apply_third_person` (`src/client/render/vk_camera.cpp`)
  places the camera 4.0 blocks behind (view 1) or in front (view 2) along the look ray, sampling
  every 0.25 blocks through `BlockEditor::query_block` and pulling in to 0.25 before a non-air
  cell. View 2 flips the drawn basis (`view_flipped`) without moving the aim: `camera_forward`
  always returns the eye-ray direction, and `aim_at_blocks` (`src/client/player/vk_edit.cpp`)
  casts from the eye along it through `BlockEditor::raycast_from_ray`. The crosshair, selection
  outline and edit therefore agree in every view. A hit's lean is a camera-frame 3×3
  (`Camera::lean`, from `hurt_lean_view`) applied only to the drawn basis. F5 cycles
  first/behind/front through `cycle_third_person`.
- **Third-person body & head look** — `ThirdPersonBody`
  (`src/client/player/vk_player_body.hpp` + `_geometry.cpp` / `_motion.cpp` / `_skin.cpp` /
  `_strike.cpp`, baked data in `src/render/player_model.hpp` and `player_animations.hpp`) draws
  `assets/models/player.glb`'s six-box rig with its walk/idle clips and impact lean, textured
  from the active 64×64 skin atlas. Its travel-facing yaw uses the shared `engine/body_yaw.hpp`
  rule, the head pitches with the aim, and the hands carry the selected block and offhand
  (`set_held` / `set_offhand`) plus the inspect pose. The strike's curve and angles live in
  `vk_player_body_strike.hpp`; the body is visible only outside first person.
- **Health & air rows** — `Hud::draw_vitals` (`src/client/ui/vk_hud.cpp`) draws both rows through
  the pure layout in `src/ui/vitals_bar.hpp`: ten 9-texel hearts on an 8-unit pitch above the
  hotbar's left edge (`heart_full.png` / `heart_half.png` / `heart_empty.png`) and ten bubbles
  (`bubble.png`) right-aligned above the bar while breath is below maximum. Health is in
  half-hearts (0–20), air in ticks (0–300); a depleted bubble uses the same art under a dark
  modulate. When health drops, `HudEffects::shatter_hearts` (`src/client/ui/vk_hud_hurt.cpp`)
  takes the red texels freed between the old and new heart states and throws them as shards
  under `src/ui/shatter_motion.hpp`'s physics. The HUD updates its own hurt window and health
  edge from the body each frame, driven by the shared `PlayerEvents` (`damaged`, `died`,
  `respawned`) in `vk_scene_hand.cpp`.
- **Hurt overlay** — `src/client/ui/vk_hud_hurt.cpp` draws the tinted edge with HUD quads (the
  middle wash plus 48 inward bands), reading the body's hurt-window amount through
  `Hud::set_hurt`; the beat and flash arithmetic is `src/ui/hurt_beat.hpp`. A hit flashes the
  edge and low health (two hearts or fewer) runs a two-thump heartbeat that speeds up toward
  zero. The overlay draws under the death sheet and takes no input.
- **Death & respawn** — `HudEffects::set_dead` (`src/client/ui/vk_hud_death.cpp`,
  `vk_hud.hpp`) shows a dark red sheet, `You died!` and one Respawn button; clicking it (or
  Enter) latches a respawn request that the session loop (`vk_scene_session_loop.cpp`) hands to
  `PlayerBody::respawn()`. `PlayerBody::respawn` restores full health, teleports back to its
  recorded spawn point with zero velocity, and increments its respawn counter; inventory is kept
  on death. While dead, `PlayerBody::step_with_input` stops walking and the HUD's
  `screen_open()` keeps world input gated; the cursor is unlocked for the button.
- **Inventory integration** — `GameSession` owns the `VoxelEngine::Inventory` (9 hotbar + 27 main
  slots, 64 stack limit), seeded by `Hud::seed` when no save exists. `Hud::handle_keys` routes the
  digits to the selected slot; `Hud` draws the hotbar and the held item's name from
  `src/client/ui/vk_hud.cpp` / `vk_hud_inventory.cpp`, laid out by
  `src/ui/inventory_layout.hpp`. The 36-slot pack and 2×2 grid live in `HudScreens`
  (`src/client/ui/vk_hud_screens.hpp`): E toggles the inventory, the pointer moves stacks by
  click/drag/drop (`vk_hud_inventory_input.cpp`), shift-quick-moves stacks
  (`vk_hud_shift.cpp`, rules in `src/ui/inventory_quick_move.hpp`), and double-click gathers
  matching stacks. Isometric block icons are built by `src/client/ui/vk_hud_icon.cpp` from
  `src/ui/block_icon_art.hpp` and `data/block_shapes.json` selection boxes. The screen's
  vignette and shadow come from `src/ui/inventory_effects.hpp` /
  `vk_hud_inventory_effects.cpp`.
- **Crafting integration** — `RecipeBook` (`src/core/crafting.hpp/cpp`) loads
  `data/recipes.json` in `HudScreens::load` and drives both the 2×2 grid and the 3×3 crafting
  table screen. `HudScreens` (`vk_hud_crafting.cpp`, `vk_hud_crafting_input.cpp`) renders the
  recipe preview gated on the grid's contents, takes output into the cursor (`take_output` /
  `table_take_output`), supports shift-craft-all, quick-move and wheel transfers; the cell
  model is `src/ui/craft_cells.hpp`, the table geometry `src/ui/crafting_table_layout.hpp`.
  Recipes name the game's block registry entries, so the book is loaded after the block table.
- **Chat integration** — `ChatBox` (`src/client/ui/vk_chat.hpp/cpp`) owns the log, input line,
  history and `/` command dispatch (`vk_chat_command.cpp`), with completion and parameter hints
  from `src/ui/chat_line.hpp` / `src/ui/chat_command.hpp`. `HudChatPanel`
  (`vk_hud_chat_panel.hpp`) draws the log and clickable copy/teleport spans; `install_chat`
  (`src/client/render/vk_scene_chat.cpp`, hooks in `vk_chat_world.cpp`) wires the world
  commands (`/tp`, `/coords`, `/summon`, `/paste`, `/time`, `/texturepack`, ...). Text input
  reaches the chat via `Window`'s character callback.
- **Lifecycle hooks** — `GameSession::setup_world` starts `StreamedWorld` (which loads
  `world.meta` before generation and writes one if absent), then loads the saved inventory via
  `StreamedWorld::load_inventory` or seeds a demo pack. The run tail calls
  `StreamedWorld::save_state(inventory)` (`src/client/render/vk_scene_report.cpp`), which flushes
  dirty chunks for up to 5 s, writes world metadata and inventory atomically, and logs write
  failures.
- **Viewmodel & animation** — First-person hand + held item/block live in the V1 `Viewmodel`
  (`src/client/player/vk_viewmodel.hpp` and `vk_viewmodel.cpp` / `vk_viewmodel_pose.cpp` /
  `vk_viewmodel_items.cpp` / `vk_viewmodel_shapes.cpp` / `vk_viewmodel_pipeline.cpp`, internal
  helpers in `vk_viewmodel_internal.hpp`), drawn in eye space after the world with the frame's
  environment set. The curves are the shared pure math in `src/core/viewmodel_math.hpp/cpp`
  (walk bob `step_walk_bob`, mouse sway `step_sway`, swing/equip pose `compute_swing_pose`,
  held swing transform `compute_swing_transform`, `smoothstep_01`); held-block cube and
  shaped boxes come from `src/core/viewmodel_meshes.hpp/cpp`, and item sprites are extruded
  from the item texture layers by `src/client/ui/vk_item_art.hpp/cpp`. Item pose names are
  read by `src/core/item_pose_table.hpp/cpp`. The punch (0.225 s) loops while breaking
  through `set_mining_active(edit.mining.active)`; the weaker place stroke (75% endpoint)
  fires on placement. Walk bobbing uses the player's grounded state and decays in air.
  F12 toggles the live pose adjuster (`toggle_pose_adjuster` / `cycle_pose_mode` /
  `pose_adjust`: ARM, BLOCK, ITEM, ITEM2, ITEM3; seven values each, rotation XYZ, scale and
  position XYZ) and the HUD reads its keys in `vk_hud_input.cpp`. The arm takes the player's
  skin texture (`set_skin`) and tone (`set_arm_tone`), and the hand reads the eye cell light,
  world grade and hurt amount.
- **Block break progress** — `MiningState` / `mine_tick` in `src/core/mining_progress.hpp`
  accumulates `delta * tool_speed / hardness` while LMB is held on the aimed block, where
  `tool_speed` comes from `mining_speed_multiplier()` (`src/core/mining.hpp`) against the
  block's `preferred_tool`/`min_tier` (plus a `hammer` against any block carrying a
  `crush_result`); releasing, looking away or opening a screen resets it, and a full pack
  pauses progress instead of finishing the break. `apply_edit_frame` in
  `src/client/player/vk_edit.cpp` drives it from the eye-ray aim; the stage is
  `break_stage(progress)` in 0..9. The same pass resolves the drop through
  `resolve_block_drop()`, so the inventory gate and `break_block()` agree. `Overlay`
  (`src/client/ui/vk_overlay*.cpp`) draws the selection outline, fill and the active crack:
  `Overlay::add_break_crack()` in `vk_overlay_marks.cpp` draws the current stage from the ten
  pictures `assets/textures/animated/l0_sprite_01..10.png`, loaded by
  `src/client/ui/vk_overlay_crack.cpp` (a missing picture reports and leaves its stage empty).
- **Hammer crushing** — a block's optional `crush_result` (`data/block_definitions.json`,
  resolved to an id in a `load_from_json` post-pass) is the hammer's whole contract: a
  hammer-class tool is fast against any block that names one, and `resolve_block_drop()` yields
  that block instead of the broken one. Crushing is keyed on the block actually broken and is
  not tier-gated (tier only scales speed). Cobblestone -> gravel, gravel -> sand.
- **Block drops** — a block's optional `drops` names what it yields when broken, whatever the
  tool; it is separate from `crush_result` (a crush wins) and both resolve in the same
  post-pass. Stone -> cobblestone, so stone blocks themselves are no longer obtainable by mining.
- **Break debris** — `break_block()` / `apply_edit_frame` report the broken block and cell in
  the frame's edit state; `update_hand` (`src/client/render/vk_scene_hand.cpp`) calls
  `BreakChips::spawn()` (`src/client/render/vk_break_chips.hpp/cpp`). One block sheds 16 small
  cubes from the block's side texture, thrown upward/sideways under gravity and damping,
  shrinking over the last 30% of a 0.5 s life. At most 16 bursts are alive and the oldest is
  dropped past that; the chips are drawn through the skin pass (`src/client/makers/vk_skin_pass.*`)
  so each chip is lit by the cell it is in and hidden by terrain in front of it.

- **Liquids are passable** — `BlockType::stops_bodies()` (false for any block with the `Liquid`
  property) is the single answer used by `CollisionResolver::is_aabb_solid_fast`, the sneak
  edge-guard and the camera's `is_solid_at` clear distance; `chunk_map.is_block_solid()` stays a
  raw non-air query. A liquid's shape is a surface height, not a wall, so a body falls into
  water instead of standing on it and the camera looks through it.
- **Water movement** — `PlayerSim::tick` samples the liquid state once per tick at foot and head
  level (any submerged part of the body counts, so standing on a submerged slab is wet) and,
  when wet, replaces gravity with a slow sink, horizontal friction with water drag, scales
  acceleration to 1/5, rises while jump is held, lifts the body when it swims into a wall, and
  zeroes the tracked fall distance so water landings never hurt. `WATER_*` constants live in
  `src/engine/player_controller.hpp`; `PlayerController::is_in_water()` exposes the state.

No `CharacterBody3D`, `move_and_slide`, or `CollisionShape3D` — all collision goes through
`CollisionResolver` against the chunk map.

## Removed/Experimental Features

The following experimental features were attempted but removed or reverted:

- **2×2×2 LOD group merging**: Replaced with per-chunk three-tier LOD with 8×8 region merging
- **Cloud layer system**: Removed atmospheric cloud layer with fbm noise
- **Lighting preset system**: Reverted Main/Spooky preset system with separate visual sky
- **Occluder boxes**: Removed the occluder boxes for fully-solid chunks
- **Complex biome systems**: Removed Tundra/Taiga/Savanna/StonePlateau biomes in favor of the
  current JSON system (Ocean/Hills/Plains)
- **Erosion-driven mountains**: Removed experimental mountain generation systems
- **3D DDA collision**: Reverted to binary-search AABB collision
- **11-biome climate system**: Simplified from 11 biomes to the current JSON system
  (Ocean/Hills/Plains)

## Legacy/Disabled Code

The following code remains in the codebase but is disabled or unused:

- **Cave system**: `kCavesEnabled = false` in `ChunkGenerator` - cave carving code exists but is
  globally disabled
- **is_occluder() method**: Defined in `ChunkNeighborAccessor` but never called anywhere in the
  codebase
- **mountain_scale parameter**: Read from save files in persistence but ignored in current
  terrain generation
- **Generated water is inert**: `surface_water` (what worldgen fills every sea, lake and cave
  pool with) declares no fluid state, so it never enters the flow simulation. Only water a
  player pours flows
- **Lava and acid are blocks of their own**: `lava` + `lava_runoff_1..3` + `lava_fallen` and
  `acid` + `acid_runoff_1..7` + `acid_fallen` in `data/block_definitions.json`, placed by
  pouring the matching bucket (`lava_bucket`/`acid_bucket` carry the same
  `"use": {"kind": "pour"}` the water bucket does). They flow by the same rules with their own
  numbers — lava stops three cells out and creeps a cell a second, acid matches water's reach on
  a faster clock and is the one substance that does not pool from a pair of sources — and they
  are meshed by the liquid surface pass because `mesh_fluid::family_of` reads the kind off the
  block. Their layers in the texture array start on the preset's first frame
  (`vk_texture.cpp`'s `replace_liquid_layers`) and the step animator in
  `src/client/makers/vk_liquid_frames.cpp` copies the moving frame into the layer in place,
  rebuilding that layer's mips; rebuilding via `/texturepack` starts again from the presets

## Key Files

### Core
- `src/core/chunk_data.hpp/cpp` + `palette_storage.hpp` — `PaletteStorage`, `PalSection`,
  section-based accessors (`chunk_data.cpp` compiles three times, so its palette half lives in
  the header the other two consumers include)
- `src/core/terrain_cache_format.hpp/cpp`, `terrain_cache_key.cpp`,
  `terrain_cache_manifest.hpp/cpp`, `terrain_cache_reader.hpp/cpp` and
  `terrain_cache_writer.hpp/cpp` — generated-terrain cache codec, reader and writer: the
  engine-free FNV key, palette-section/chunk payloads with spill lists, 8x8 pack headers and
  indexes with per-chunk/per-index CRCs, the `cache.meta` manifest, a reader that loads only the
  indexes and then reads each chunk payload by offset from one shared per-pack handle, and a
  writer that stages encoded chunks per region, merges a region's existing pack and bounds
  staging by idle time and size. No engine types in these files;
  `src/world/terrain_cache.{hpp,cpp,write.cpp}`
  is the adapter. Off by default: the phase-4 A/B measured 23.4%/13.7%/5.2% load gains at
  4/6/16 threads and rejected default enablement ([plan](docs/archive/terrain-cache-plan.md)).
- `src/core/chunk_map.hpp` + `shard_lock.hpp` / `chunk_map_inline.hpp` — Sharded locking,
  `lock_keys_exclusive`, auto-locking methods. `shard_lock.hpp` holds `kShardCount` (with a
  `static_assert` tying it to the lock-order checker's 64-bit bitset) and the RAII guards
  (`ShardLock`, `ExclusiveShardLock`), and `chunk_map_inline.hpp` holds the definitions of the
  locked accessors, so the class keeps its declarations while the bodies can be read one screen
  at a time
- `src/core/chunk_coords.hpp` — Constants (`CHUNK_WIDTH`, `SECTION_HEIGHT`, `WORLD_HEIGHT_Y`)
- `src/core/frustum.hpp` — Frustum utility (AABB test, chunk visibility)
- `src/core/block_types.hpp/cpp` + `block_properties.hpp` / `block_shape_types.hpp` /
  `block_types_shapes.cpp` / `block_types_load.cpp` / `block_types_families.cpp` /
  `block_types_defaults.cpp` / `block_types_internal.hpp` — `BlockRegistry`, `load_from_json`
  (`block_types_load.cpp` parses each entry through one helper per group of JSON keys;
  `block_types_families.cpp` then resolves the cross-block references and builds the
  slab/stair/wall family tables)
- `src/core/shape_resolver.hpp/cpp` + `shape_resolver_rules.cpp` / `shape_resolver_internal.hpp`
  — The neighbour-aware shape walk (see the shape section above); the rules themselves live in
  `_rules.cpp`, and the two declarations both halves need are in the internal header
- `src/debug/crash_dump.cpp` + `crash_dump_report.cpp` / `crash_dump_internal.hpp` — The crash
  handler's hook lifecycle against the report it writes; the state resolved at install time is
  shared through the internal header
- `src/debug/system_stats.hpp` + `system_stats_windows.cpp` / `system_stats_posix.cpp` +
  `smbios_memory.hpp` + `src/client/platform/vk_monitor.hpp` — The per-process CPU/GPU
  numbers and machine details for the F3 PERFORMANCE section and P report page, deliberately
  this process's own share rather than the machine's: CPU is `GetProcessTimes` (Windows) or
  `/proc/self/stat` (Linux) against the wall clock, normalised by the core count so the row
  reads as a share of the whole machine, and GPU is the PDH "GPU Engine" counters on Windows
  summed over the instances whose names carry this process's pid (Task Manager's per-app
  column), capped at 100 because engines overlap. Linux answers the GPU row as unknown, since
  its DRM `gpu_busy_percent` file is card-wide -- a number other applications could move is
  worse than a `-`. The card's total video memory comes from DXGI's largest non-software
  adapter (`DedicatedVideoMemory`) on Windows and the DRM `mem_info_vram_total` file on Linux,
  asked once per session; working set is the process's resident pages. The RAM's own
  description (generation, rated speed, module sizes) comes from the firmware's SMBIOS Memory
  Device records -- `GetSystemFirmwareTable('RSMB')` on Windows,
  `/sys/firmware/dmi/tables/DMI` on Linux (root-only) -- through the engine-free parser in
  `smbios_memory.hpp`, pinned by a synthetic table in the tests. `CpuSample::percent_since` is
  header-only so `tests/test_system_stats.cpp` links it without the library; `ProcessMonitor`
  in `vk_monitor.hpp` is the single 500 ms sampler (`shared_process_monitor()`, warmed at
  startup through `warm_gpu()`), leaves a failed reading as `-` rather than zero, and the P
  page prints the result
- `src/core/inventory.hpp/cpp` — `Inventory`, `InventorySlot`: hotbar/main storage,
  add/consume/can_add, 64 stack limit
- `src/core/crafting.hpp/cpp` — `RecipeBook`, `CraftingRecipe`, `craft_item`: shapeless
  (sorted-multiset) and shaped (bounding-box trim + mirror) matching over an N×N grid;
  engine-free JSON loading through `core/json_config.hpp` over `schematic::minimal_json`
  keeps the matching core fuzz/test friendly
- `src/core/item_registry.hpp/cpp` — `ItemRegistry`, `ItemToolStats`, `ItemUseAction`,
  `ItemLight`, `ItemPlace`: normally non-placeable inventory objects in their own id space above
  blocks, loaded from `data/items.json`, with optional per-item tool stats
  (`class`/`tier`/`speed`), an optional in-world use action (`"use": {"kind", "block"}` — `pour`
  writes that block into the cell the crosshair is against, `fill` empties the fluid SOURCE the
  crosshair is on and swaps the item for that fluid's bucket, the two halves of one loop;
  resolved by name at load since blocks load first), an optional held light
  (`"light": {"level", "color"}` — while it is in the selected slot it owns the player's dynamic
  light, see `PlayerController::update_held_light`), and an optional declared placement
  (`"place": {"block", "wall": {n,s,e,w}}` — the one bridge from the item space into the block
  space; `ItemPlace::resolve` turns the raycast's face normal into the block to write, and
  `place_block` consumes the item). Entry order is the id, so new entries are appended. The
  file's optional `"pose"` field is read by `src/core/item_pose_table.*` (not the registry)
  since it selects a resting position, not an item mechanic; both hands share that table, with
  `Viewmodel` using it for the first-person seat and `ThirdPersonBody` / `vk_mobs_held` turning a
  held sprite into the third-person hand item and giving `item2`/`item3` their own seats
- `src/core/mining.hpp` — header-only `tool_mining_speed` / `crushed_block` (pure, unit-tested)
  plus `mining_speed_multiplier` and `resolve_block_drop` (registry lookups): the break-speed
  multiplier a held tool grants against a block's `preferred_tool`/`min_tier` (and a hammer
  against anything crushable), and the inventory stack a broken block yields after variant
  collapse, `drops` and any crush
- `src/core/crc32.hpp` — IEEE 802.3 CRC32 for chunk save checksum (also verifies gzip members)
- `src/schematic/gzip_inflate.hpp/cpp` — Self-contained DEFLATE plus gzip/zlib/raw framing,
  checksum-verified and size-capped, for readers that must run without the engine or zlib
- `src/schematic/nbt_reader.hpp/cpp` — Strict forward NBT cursor (big- or little-endian, value
  skipping without allocation, nesting cap)
- `src/schematic/schematic_reader.hpp/cpp` + `schematic_reader_classic.cpp` /
  `schematic_reader_palette.cpp` / `schematic_reader_internal.hpp` — Decoder for both families:
  the classic `Schematic` root (dimensions, `Blocks`/`Data`/`AddBlocks`, both `Data` layouts,
  writer origin) and the palette formats v2/v3 (named states with properties, varint indices),
  each normalised to a palette of states plus one index per cell, with tile-entity/entity counts
  kept
- `src/schematic/minimal_json.hpp/cpp` — Strict JSON reader for data files that must load
  without the engine runtime (the translation table, in the report tool, the tests and the game
  alike)
- `src/schematic/mc_palette.hpp/cpp` + `mc_palette_classic_rows.cpp` / `mc_palette_resolve.cpp`
  / `mc_palette_internal.hpp` — Reader and resolver for `data/minecraft_blocks.json`: legacy
  `(id, data)` → a block name, a deliberate skip, or Unknown, with `substitute`/`fluid` flags
  and the row's note
- `data/minecraft_blocks.json` — The translation table itself: one row per legacy id, plus named
  `variant_sets` sharing each shape's data layout
- `src/schematic/paste_plan.hpp/cpp` — The paste policy: what a file would change, in world
  coordinates, with a counter for every cell (including `stilled`, the liquids placed as their
  still form) and a one-level undo record
- `tools/schematic_report.cpp` + `schematic_report_format.cpp` / `.hpp` —
  `cmake --build --preset debug --target schematic_report`: decodes a block file off disk and prints its format, layout,
  dimensions, fill, bounding box, the full block-state palette with counts and per-state
  targets, and the coverage summary with the gaps left; `--plan` builds the real paste plan and
  times it, which is how a file's paste cost is measured without launching the game
- `src/world/block_editor.cpp` (`apply_paste` / `undo_paste`) — The bulk write: one locked band
  per chunk, per-column sky light, one relight and remesh per touched chunk, edit-map
  persistence and one-level undo. `apply_paste` hands back the cells whose chunk is not resident
  (that list IS the caller's retry state) and `undo_paste` hands back the cells a revert could
  not reach and keeps them in the record, so neither direction can lose a cell to a chunk that
  moves under it
- `src/client/player/vk_paste.cpp` — The V1 client's paste driver (`/paste`, list/preview/
  place/undo): loads `data/minecraft_blocks.json`, resolves block names once, plans a file
  through `schematic::plan_paste` and `anchor_plan_on_content`, runs
  `BlockEditor::apply_paste` / `undo_paste`, and lists `schematics` plus `user://pastes`
- `src/core/thread_pool.hpp` — Shared worker pool, high-priority queue

### Mesh
- `src/mesh/mesh_manager.hpp` + `mesh_manager.cpp` / `mesh_manager_worker.cpp` /
  `mesh_manager_upload.cpp` / `mesh_manager_rebuild.cpp` / `mesh_manager_far.cpp` /
  `mesh_manager_lifecycle.cpp` / `mesh_manager_internal.hpp` —
  Per-chunk mesh builds, upload, instance management, three-tier LOD, far-region merging,
  nearest-first completion, and the culling compensation for the two vertex effects (World Bend
  and the Horizon Curve)
- `src/core/world_cull.hpp` — The vertex effects' culling maths: how far each of them can move a
  point of a box, so the engine's own culling can be given a box that still contains it, and the
  pair of them applied to one box. Mirrors `src/client/render/shaders/environment.glslinc`,
  which is the authority on the effects themselves
- `src/mesh/mesh_builder.cpp` / `mesh_builder_solid.cpp` / `mesh_builder_greedy.cpp` /
  `mesh_builder_faces.cpp` / `mesh_builder_fluid.cpp` + `mesh_builder.hpp`'s types in
  `mesh_builder_types.hpp`, the AABB-face half of `mesh_builder_faces.cpp` in
  `mesh_builder_faces_aabb.cpp`, and `mesh_builder_solid.cpp`'s three passes in
  `mesh_builder_solid_faces.cpp` / `_cull.cpp` / `_emit.cpp` (+ `_internal.hpp`) — Greedy
  meshing, incremental partial remeshes, and the liquid surface pass
- `src/mesh/mesh_fluid.hpp` — The liquid surface rule, pure and header-only: per-corner heights,
  the surface family a block belongs to, and whether a face shows against a given neighbour. No
  chunk, no mesh builder, no registry scan, so `tests/test_fluid_surface.cpp` drives it over a
  map of cells
- `src/mesh/chunk_neighbor_accessor.hpp/cpp` — 26 neighbor pointers for mesh building
- `src/mesh/chunk_render_data.hpp` — `ChunkRenderData` (per-chunk render state stored in the
  chunk map), `CachedFarChunkMesh`, `CompletedMesh`
- `src/mesh/mesh_types.hpp` — Mesh types, light checksum grid for incremental rebuilds
- `src/mesh/mesh_queue.hpp` — `DirtyChunkEntry` + frustum/distance-prioritized mesh rebuild
  queue

### World
- `src/world/chunk_world.cpp` + `chunk_world_edits.cpp` / `chunk_world_persistence.cpp` /
  `chunk_world_generate.cpp` — Edit application (block edits, pending/vegetation placements,
  unload/clear) and save/load (async `flush_dirty_chunks`, generation + epoch gated
  `enqueue_chunk_save` / `save_chunk_snapshot`, `write_chunk_file_locked`, inventory save/load).
  All hot paths use `lock_keys_exclusive()`
- `src/world/block_editor.cpp` + `block_editor_raycast.cpp` / `block_editor_paste.cpp` —
  `place_block` with targeted locking, the selection raycast, and the bulk paste
- `src/world/player_light.hpp` — Player light level/colour/enabled state, pushed as a
  shader-uniform glow. It carries no locking and touches no chunk map: the earlier design that
  injected a real light block into the light grid was disabled and has been removed
- `src/world/world_updater.hpp/cpp` + `world_updater_types.hpp` / `world_updater_generation.cpp`
  / `world_updater_columns.cpp` / `world_updater_streaming.cpp` — Frustum integration, budgets,
  periodic dirty flush, and the fluid step: `update()` runs generation → unload →
  `fluid_sim.advance(delta)` → mesh budgets, so the cells it looks at are the ones that exist
  now and the chunks it dirties can remesh the same frame. Its `FluidSink` is what turns a
  tick's writes into persisted edits (with `notify=false`: the simulation schedules what it
  wrote itself) and one remesh request per chunk
- `src/world/column_prefetch.hpp` — The handoff that moves a column's content bounds off the
  frame: request/claim by absolute column key, answers validated by an epoch so a task that
  outlived its terrain is refused rather than cached, and every request retired in every path.
  Header-only so the library and the test binary compile the same definition
- `src/world/chunk_scheduler.hpp` — Completion queues, `poll_completed_mesh_nearest`
- `src/world/day_night_cycle.hpp` — Sky-light cycle

### Worldgen
- `src/worldgen/chunk_generator.hpp/cpp` + `chunk_generator_sampling.cpp` /
  `chunk_generator_columns.cpp` / `chunk_generator_terrain.cpp` /
  `chunk_generator_lattice.hpp` / `chunk_generator_lattice.cpp`
  — Stacked-noise macro surface, height-based oceans, signed 3D density field with 4×4×4 shape
  lattice, chunk-level fast paths (see Terrain Generation above). The per-cell samplers stay
  inline in the header; the cold layer (sampling, the debug accessors, construction) is out of
  line, and `ChunkGeneratorLattice` owns the chunk-scoped node arrays `generate_chunk` fills
- `src/worldgen/vegetation_generator.hpp/cpp` — Tree placement with variant-weighted per biome,
  minimum spacing, deferred cross-chunk writes
- `src/worldgen/biome_config.hpp` — Biome config loaded from `data/biomes.json`
- `src/worldgen/vegetation_config.hpp` — Vegetation config loaded from `data/vegetation.json`
- `src/core/terrain_params.cpp` — Terrain parameters loaded from `data/terrain_config.json`

### UI
- `src/client/ui/` holds the HUD, chat, hotbar, health bar, air bar, death screen,
  inventory, crafting, the F3 debug screen, the title launcher and the settings menu.
- The Shaders settings page is built from `data/shaders.json`
  (`src/ui/shaders_page.hpp`), and `src/client/platform/vk_apply_shaders.cpp` applies
  its rows.
- The Skin Maker, Block Maker, Liquid Texture Lab and viewmodel previews live in
  `src/client/makers/` and `src/client/player/`.

See [docs/gui-notes.md](docs/gui-notes.md) for the inventory, crafting and viewmodel notes.

### Engine
- `src/engine/collision_resolver.hpp/cpp` — Binary-search collision, step-up
- `src/engine/collision_resolver_turned.cpp` + `collision_resolver_internal.hpp` — the
  turned-box SAT path and the shape/lock helpers it shares with `collision_resolver.cpp`
- `src/pathfinding/nav_types.hpp` — Planner cell classes, `NavCosts`, packed node keys,
  `NavPath`/`NavStats`
- `src/pathfinding/nav_view.hpp/cpp` — Lazy memoised view of the world: per-column topmost
  standable surface, body clearance, liquid flag; unresident chunks resolve to `Unknown` and are
  never traversable. Takes an optional ranged `Reader` and prefetches each resolved column's
  scan window into a buffer, so a scan costs one map lock instead of one per cell; cells the
  buffer does not hold fall back to the per-cell sampler
- `src/pathfinding/move_generator.hpp` — Movement primitives between columns (walk, diagonal,
  step up, drop, hop across a one-cell gap) with their legality rules and costs
- `src/pathfinding/pathfinder.hpp/cpp` — Budgeted deterministic A* over the movement graph
  (octile + vertical heuristic, expressed in `NavCosts` units). Two caps: `max_expansions` and
  an optional `max_ms` wall clock, checked every 64 expansions; `truncated` = a cap ran out (not
  "no route"), and either way the partial route is a legal chain of moves starting at the agent.
  The goal test requires the goal's own anchored cell, not merely its column: a column can hold
  several standable surfaces (the ground under a floating staircase is in the same column as the
  step above it), so a column-only test accepts an arrival well below the target
- `src/pathfinding/block_class.hpp` — The single block→nav-cell conversion (air / air-passable
  liquid / partial shape / full solid), deliberately not trusting `BlockType::is_full_cube()`
- `src/pathfinding/chunk_nav_source.hpp` — Reads the live `ChunkMap` for the planner. `sample()`
  = one locked accessor per cell; `read_column()` = a whole column range under one `lock_keys`
  (ascending shard order), released before returning. Every lock is scoped to a single call:
  holding one across calls stalls generation writes on that shard and can deadlock. Unresident
  chunks report Unknown and stay that way for the life of the source
- `src/pathfinding/path_service.hpp/cpp` — Async job runner: queues searches on the engine
  `ThreadPool`, returns finished `PathResult`s (support-block coordinates) to the main thread by
  job id. The pool is passed to `submit()` per call rather than held: the controller tears its
  pool down and rebuilds it on a runtime reset (`clear_editor_chunks`), so a stored
  `ThreadPool&` would be a dangling queue target afterwards
- `src/pathfinding/path_smoother.hpp/cpp` — String-pull smoothing over an exact 8-connected
  walkability test
- `src/engine/player_controller.hpp/cpp` — `PlayerSim` (fixed-timestep simulation, collision
  queries, fall distance and landing damage, swimming and knockback); `player_damage.*` resolves
  the damage queue and armor; `item_body_solver.*`, `item_pair_solver.*`, `entity_push.*`,
  `body_yaw.hpp`, `sleep_policy.hpp/cpp` and `tick_bracket.hpp` hold item bodies, pushing, body
  yaw, sleep rules and tick timing helpers. There is no engine-controller indirection:
  `ChunkWorld` / `BlockEditor` own the world and V1's `PlayerBody` drives `PlayerSim`.

### Fluids
- `src/fluids/fluid_rules.hpp` — The flow rules and their whole interface: `FluidKind`,
  `FluidCell` (source / runoff depth / falling), `FluidTraits` per kind, the `FluidWorld` query
  interface the rules ask, and `FluidStep` (what this cell becomes, plus the writes it pushes
  outward). The header carries the rule list as prose because the rules ARE the specification
- `src/fluids/fluid_rules.cpp` — `tick()`: recompute the cell from its neighbours, the falling
  rule (fed from above, which can revive a cell that has no side supply at all), the
  two-sources-over-something-solid source rule (per substance: water and lava pool, acid does
  not), dry-up, and the push outward — down first, else sideways toward the directions with the
  shortest distance to a drop. That search is bounded to the substance's `search_distance` (4
  steps for water, 3 for lava, 5 for acid) and short-circuits entirely when a neighbour can drop
  straight off, which keeps it constant and world-size independent (~1400 reads in the worst
  case, measured by `tests/test_fluid_rules.cpp`). `traits_for(kind)` above it is the whole
  per-substance table: water is the struct's defaults, lava is `{1, 3, 20, 3, true}` (three
  cells out, a second between cells, pools) and acid is `{1, 7, 3, 5, false}` (water's depth on
  a faster clock, hunts a drop further, never pools from a pair of sources)
- `src/fluids/fluid_state_table.hpp/cpp` — The only place a fluid state meets a block id: built
  by SCANNING the registry for blocks that declare a `fluid` state, never from a hardcoded id
  list, because the JSON the game loads and the C++ defaults the tests run on number the same
  states differently
- `src/fluids/chunk_fluid.hpp/cpp` — The chunk-side adapter: `read_window()` copies an 11×11×3
  window under one ranged `lock_keys` and reports whether every chunk it needed was resident (a
  missing chunk reads as air, so judging against one would pour fluid into space that gets
  regenerated over it and would delete the water at the edge of loaded space); `apply_writes()`
  groups a tick's writes by chunk and takes ONE exclusive lock, one mesh-dirty and one
  `FluidWriteSink` call per chunk
- `src/fluids/fluid_sim.hpp/cpp` — The 20 Hz tick driver: a due-ordered pending set (earliest
  tick per cell wins, and a cell whose turn has already come keeps its token even when a write
  pushes its next wake later — both ticks are owed, which is what makes a flood spread as a
  diamond rather than a rectangle), a per-tick cell budget, catch-up capped at two ticks a
  frame, and "recompute; if the cell did not change, stop asking it" instead of the reference's
  flowing/settled block pair. Nothing about the schedule is saved — a chunk that loads is seeded
  from the fluid states in its edit map, so a flood survives a reload. `WorldUpdater` advances
  it and `world_updater.hpp`'s `FluidSink` puts its writes back into the edit map and the remesh
  queue

### Rendering
- `src/render/liquid_texture.hpp` + `liquid_texture_settings.hpp` / `liquid_animation.hpp` —
  Pure procedural animated-liquid generator (three-field automaton, style presets, colour ramp,
  vertical frame strip) and the frame-step animator, engine-free so the lab, client animator and
  tests run the same code
- `src/client/render/vk_environment.hpp/cpp` — Sky/fog/player-light parameter pushes and frame
  environment UBO/descriptor management
- `src/client/render/vk_texture.cpp` + `vk_texture_mips.cpp` / `vk_texture_mips_bc1.cpp` /
  `vk_texture_mips_format.cpp` / `vk_texture_sources.cpp` / `vk_texture_image.cpp` /
  `vk_texture_reload.cpp` + `src/client/makers/vk_liquid_frames.cpp` — Texture-array construction
  and reload: PNG decode and layer naming, mip generation and BC1 compression, diffuse and
  emissive arrays, preset first-frame liquid replacement, and per-layer in-place animation
- `src/client/render/vk_context.cpp` + `vk_pipeline.cpp` / `vk_water.cpp` / `vk_sky.cpp` /
  `vk_sky_image.cpp` / `vk_clouds.cpp` / `vk_post.cpp` / `vk_presenter.cpp` — Vulkan context and
  pipelines, sky/cloud/water passes, post-processing and presentation
- `src/client/render/vk_stream.cpp` + `world_session.cpp` / `world_session_lod.cpp` /
  `world_session_report.cpp` / `vk_render_device.cpp` / `vk_scene_session.cpp` /
  `vk_scene_session_loop.cpp` / `vk_scene_setup.cpp` / `vk_frame_passes.cpp` —
  chunk streaming, frustum/LOD selection, the `RenderDevice` implementation over Vulkan and the
  V1 frame loop
- `src/render/world_render_stats.hpp` — `WorldRenderStats` snapshot consumed by `PerfReport`

### Client
- `src/client/platform/vk_platform.hpp/cpp` + `vk_window_glfw.cpp` / `vk_window_sdl.cpp` /
  `vk_options.cpp` / `vk_apply.cpp` — Platform seam, windowing, command-line options and
  settings application; `vk_audio.cpp` owns the miniaudio device and three clips
  (`core/sound_events.hpp` maps Place/Break/Step), opened by `--audio`; `vk_monitor.hpp`
  wraps the 500 ms CPU/GPU sampler
- `src/client/render/` — Vulkan renderer and frame loop (`vk_context`, `vk_environment`,
  `vk_texture`, `vk_pipeline`, `vk_water`, `vk_sky`, `vk_post`, `vk_presenter`,
  `vk_render_device`, `vk_stream`, `vk_scene_session`, `vk_scene_session_loop`, `vk_scene_setup`,
  `vk_scene_report`, `vk_scene_hand`, `vk_frame_passes`, `vk_break_chips`, `vk_capture`)
- `src/client/player/` — `PlayerBody` (`vk_player.*`), `ThirdPersonBody`
  (`vk_player_body*`), `Viewmodel` (`vk_viewmodel*`), actions (`vk_actions.*`), look
  (`vk_look.*`), editing/mining (`vk_edit*`), paste (`vk_paste.*`) and pose tools
- `src/client/mobs/` — `MobSim`, mob bodies/behaviours/held items, drops' client path and the
  dummy; `src/client/makers/` — Skin Maker, Block Maker, Liquid Texture Lab, shared skin pass and
  makers' row/PNG helpers; `src/client/ui/` — HUD, chat, screens, menu, launcher, overlay,
  widgets and `vk_tools_screen.*`
- `src/client/probes/` — `main.cpp`, command-line demo/probe entry points and `vk_parity.cpp`

### Lighting
- `src/lighting/light_propagator.hpp/cpp` — Block light: public wrappers + `_locked` BFS
  variants
- `src/lighting/light_propagator_sky.cpp` — Sky light: the scalar walk, the per-column recompute
  a
  block edit runs, and the additive pass a newly installed chunk runs
- `src/lighting/block_light_region.hpp/cpp` — Single-chunk additive-only propagation
- The model, the three entry points and what is deliberately left out:
  [docs/light.md](docs/light.md)

### Data
- `data/block_definitions.json` — Single source of truth for block properties
- `data/block_shapes.json` — Shared shape registry for non-full blocks (slabs, stairs, walls,
  poles, crucible); a list of AABBs per shape, with optional collision boxes distinct from the
  visible ones
- `data/biomes.json` — Biome definitions with per-biome materials, climate thresholds, tree
  density, and tree variant weights
- `data/vegetation.json` — Vegetation parameters for the hills biome
- `data/terrain_config.json` — Macro-surface tuning: `height_base_y`, domain-warp amplitudes,
  mid/small relief fields, shape-strength range, weirdness thresholds
- `assets/textures/` — Asset organization (see `assets/textures/README.md`):
  - `assets/textures/blocks/` — Block textures (bedrock, dirt, grass, stone, sand, water, etc.)
    — the
    only directory the texture arrays build from, a liquid's baked still frame included
  - `assets/textures/items/` — Item and tool sprites, named by `data/items.json` and resolved by
    `BlockTextures`
  - `assets/textures/animated/` — The ten cracked-block overlay frames the break animation steps
    through
  - `assets/textures/gui/` — UI textures (hotbar, inventory background, effects, settings and
    tool
    icons)
  - `assets/textures/particles/` — Particle textures (one heart; nothing loads it yet)
  - `assets/textures/atmosphere/` — Atmospheric textures (sun, north star)
  - `assets/textures/mobs/` — Mob skins
  - `assets/textures/Archive (Unused)/` — Archived/deprecated textures (old versions kept for reference)

### Testing
- `tests/` — 155 `.cpp` files (1,373 test cases / 412,453 assertions, declared across 206 of them:
  `test_main.cpp` is the doctest entry point; `src/world` and `src/mesh` link into the suite through
  `farlands_core`, so ChunkWorld and MeshManager run with no engine),
  auto-discovered via `Glob("tests/*.cpp")`. A split test file keeps the original name for its
  main subject and takes `_<topic>` files beside it, with the fixtures they share in a
  `*_test_support.hpp` (`shape_resolver_test_support.hpp`, `concurrency_test_support.hpp`,
  `mesh_builder_test_support.hpp`, ...): a header in a named namespace whose helpers are
  `inline`, because a fixture that two `.cpp` files need cannot stay file-local
- `tests/test_concurrency.cpp` + `_light.cpp` / `_cross_chunk.cpp` / `_edit_map.cpp` /
  `_thread_pool.cpp` / `_lock_order.cpp` — 27 tests for shard locking, deadlock prevention,
  PaletteStorage, cross-chunk writers, and thread-pool work stealing (the fixtures they share —
  `TestShardMap`, `CrossChunkWriter`, `PendingLightRemovals` — are in
  `concurrency_test_support.hpp`)
- `tests/test_inventory.cpp` — Inventory add/consume/edge-case tests
- `tests/test_crafting.cpp` — Shapeless/shaped matching (trim, mirror, offset, rotation/partial
  misses) + atomic craft_item tests (success, insufficient ingredients, full inventory
  rejection)
- `tests/test_mining.cpp` — Tool-vs-block break-speed decisions: neutral defaults, class
  match/mismatch, `min_tier` gating (which never blocks the break), speed read from the tool,
  and the registry lookup only rewarding real item tools
- `tests/test_light_propagation.cpp` — Cross-chunk BFS edge case tests
- `tests/test_light_removal.cpp` — Overlapping multi-source light removal tests
- `tests/test_player_controller.cpp` + `_water.cpp` / `_tick.cpp` / `_airborne.cpp` — PlayerSim
  movement/sprint/sneak/collision tests, fall damage (safe jump landing, 7.5-block drop → 4
  half-hearts, teleport reset clearing pending damage)
- `tests/test_player_damage.cpp` / `_window.cpp` / `test_player_hazards.cpp` — the reduction
  chain,
  the hurt window (overlapping sources, absorbed/repeat reporting) and the continuous hazards
  (drowning on the eye cell, cactus contact, suffocation)
- `tests/test_soak.cpp` — Multi-threaded fly-through-the-world stress test
- `tests/test_persistence.cpp`, `tests/test_collision_resolver.cpp`,
  `tests/test_density_field.cpp` — format, collision, and terrain tests
- `tests/test_viewmodel_math.cpp` — 10 byte-for-byte cases pinning the viewmodel bob/sway/swing
  math
- `tests/test_viewmodel_meshes.cpp` — 5 byte-for-byte cases for the held-block/shaped-box/sprite
  mesh geometry (locked against an independent Python port)
- `tests/test_block_outline_mesh.cpp` — Outline mesh union/dedup/thickness cases for the native
  `BlockOutline`
- `tools/benchmark.cpp` — 5 hot paths + memory, with `--check <baseline>` regression mode
- `tools/fuzz_*.cpp` — libFuzzer harnesses (`fuzz_palette`, `fuzz_chunk_load`,
  `fuzz_chunk_recovery`, `fuzz_light_propagation`, `fuzz_mesh_builder`,
  `fuzz_gzip_inflate`, `fuzz_nbt_reader`)
- `tools/check_file_sizes.py` — the 500-line guard (`cmake --build --preset debug --target sizecheck` + the CI step): fails with
  the offender list, warns at 480
- `tools/check_portability.py` — the `_WIN32` guard (`cmake --build --preset debug --target portability` + the CI step): fails
  on a Windows-only include, `#pragma`, intrinsic or Win32 type outside an `#ifdef _WIN32`
  region, and on a standard attribute placed after a decl-specifier. Both compile on MSVC and
  are fatal on GCC/clang, which is exactly why the tree is compiled by something other than MSVC
  before it is accepted
- **clang-tidy** — the static-analysis job's gate, over `find src -name '*.cpp'` (397 files)
  with `bugprone-*`, `concurrency-*` and `performance-*` minus the four documented exceptions
  (`.github/workflows/build.yml`: `bugprone-easily-swappable-parameters`,
  `bugprone-narrowing-conversions`, `clang-analyzer-optin.core.EnumCastOutOfRange`,
  `performance-move-const-arg`); ANY finding in project sources fails the job, so it belongs to
  the same family as the two guards above: a check that only runs in CI. It runs on
  `ubuntu-latest`, so a Windows-only region is outside its reach by construction, and the two
  mandatory Win32 casts in `debug/crash_dump_report.cpp` (`GetModuleHandleExW`'s from-address
  argument, and walking `CONTEXT::Rsp`) are `performance-no-int-to-ptr` findings on Windows
  alone — they carry a scoped `// NOLINTNEXTLINE(check) - reason` in the house form rather than
  being restructured. Reproducing it locally needs two adjustments to be faithful: dedupe
  `compile_commands.json` by `.file` the way the workflow's `jq 'unique_by(.file)'` does, and
  drop `clang-diagnostic-*` findings, because a locally generated database is full of MSVC-only
  flags (`/c`, `/external:anglebrackets`) that make clang report
  `clang-diagnostic-unused-command-line-argument` on nearly every file — an artifact no Linux
  runner can produce
