# Architecture

This document describes the current, stable architecture of the voxel engine. For historical
context, progress tracking, and resolved issues, see
[docs/engineering-record.md](docs/engineering-record.md). Some subsystems
are big enough to have their full description beside this file — block shapes
([docs/shapes.md](docs/shapes.md)), streaming and LOD priority
([docs/streaming.md](docs/streaming.md)),
the GDScript UI ([docs/ui.md](docs/ui.md)) — and where that is the case the section here is the
summary and it links out.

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
on-GPU geometry (Godot `_process` → `VoxelEngineController` → `WorldUpdater::update`). Heavy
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
       · vertex/light arrays → RenderingServer → GPU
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
- **Flush on quit**: `ChunkManager::_exit_tree()` calls `flush_dirty_chunks(true, 5.0)`, which
  blocks until all outstanding saves finish so recent edits are never lost on exit.
- **Inventory persistence**: `Inventory` serializes to `user://chunks/inventory.bin` (magic
  `INVE`, version 1, hotbar + 27 main slots + selected slot). `PlayerController::_exit_tree()`
  saves it while nodes are still alive (the destructor's tree lookups always failed at
  teardown).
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
- Emissive textures: second `Texture2DArray` for per-face glow maps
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
- `LiquidTextureGen` (static binding) is the GDScript face: settings travel as a Dictionary
  whose keys are the field names, `default_settings(style, resolution)` returns a complete one,
  `describe()` echoes the clamped values the generator would really use, and `generate_strip()`
  returns the `Image`
- Live preview writes frames into the world's texture-array layer
  (`ChunkManager::push_texture_frame` → `Texture2DArray::update_layer`), which is why
  `TextureArrayGenerator::find_texture_layer()` exists separately from `get_texture_index()`:
  the latter answers 0 for "unknown", i.e. the fallback layer, so a writer using it would
  repaint stone. A GPU-compressed array cannot take a raw RGBA frame, so the lab rebuilds
  uncompressed for the duration of the preview and restores the user's setting afterwards
- `ChunkManager::fit_texture_frame()` is the verifiable half of that path (RGBA8, snapped to the
  array's resolution, mipmaps matched to the generator's flag). `get_texture_layer_image()` is
  best effort: Godot 4.7's `TextureLayered::get_layer_data()` answers null even for an array
  built in the same process, so nothing depends on it
- **It runs in the world, not only in the tool.** `liquid_animator.cpp` (autoload) plays each
  liquid's strip into its texture-array layer whenever the game is running:
  `user://liquids/<liquid>.json` if the Lab bound one, else the built-in preset, regenerated in
  C++ from those settings (deterministic, so the JSON is the whole source and the saved PNG is
  never read). Frames advance every `frame_time` ticks with the panel's rule (a looping strip
  wraps to index 1). Compression is off for the session while it animates, the Lab's Live pauses
  it per liquid, and `get_status()` exposes source/frames/frame/pushed per liquid, which is what
  a probe can hold to account. A liquid's still texture is baked from its own preset by
  `tools/bake_liquid_textures.gd` — needed, because no PNG means no layer to write into
- `tests/test_liquid_texture.cpp` covers the automaton (kernel wrapping, torus translation
  equivariance, flattening, scroll translation, determinism, interpolation, grain,
  posterization, clamping, ramp calibration); `probes/probe_liquid_lab.gd` drives the real
  tool against the real world and the real texture array, and `probes/probe_lava_acid.gd`
  drives the animator (frames landing, the compression refusal, the Lab's Bind handoff) plus
  lava's and acid's blocks, buckets and floods

### Block file import (`src/schematic/`)
- **The file formats are read, never written, and decoded without Godot or a compression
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
- **The table is read by `minimal_json.hpp/cpp`, not `godot::JSON`.** The table has to load in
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
  `VoxelEngineController` turns those cells into a job that requests their chunks urgently
  (ahead of the streaming sweep, which would never generate the sky above a build), pins them
  against the unload pass, and re-runs the write every frame until nothing is left, 16 chunks in
  flight and 30 s at a time — a build bigger than the streaming frontier is a pause, not a
  partly-placed building. The written/not-yet-written split comes back FROM the writer rather
  than being re-derived from the chunk map, because a chunk can arrive mid-write and a cell the
  writer had already given up on would then look resident and be dropped for good. Undo is
  symmetric: it reports `cells` (restored), `unchanged` (the world already has the pre-paste
  block — it can be regenerated, so this is an outcome, not a failure), `out_of_bounds` and
  `unloaded`, which add up to what the paste wrote, and it keeps the record narrowed to the
  cells it could not reach so a second `/paste undo` finishes the job.
  `ChunkManager.inspect_schematic` is the read-only half (decode + plan, no write) and is what a
  preview or a size query uses; `/paste` is the chat command over the writing half

## Collision

- Binary-search AABB approach (3D DDA variant was tried and reverted)
- Custom voxel collision queries chunk map directly instead of Godot physics nodes
- Player collision via `ChunkManager::resolve_voxel_collision()`
- **Step-up**: tests the player's full body AABB raised by `step_height`, then re-resolves
  horizontally and only accepts the step if it travels further than not stepping. (The old
  `[feet, feet+step_height)` headroom probe always contained the obstruction being stepped onto
  and could never succeed.)

## Player Controller

Two layers mirroring the ChunkManager/VoxelEngineController pattern:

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
- **`PlayerController`** (`src/godot_bindings/player_controller.*`) — Godot `Node3D` scene node
  registered via ClassDB (used directly by `Main.tscn`). Polls input, drives the tick
  accumulator from `_process(delta)`, handles mouse look (pitch clamped ±90°), fly mode
  (`fly_speed`), camera eye-height smoothing, raycast-based break/place, block selection (keys
  1–9), and the **F5 three-view camera cycle** (`third_person_view_` 0/1/2: first person →
  behind → in front). Left-click punches the K-key pose-clone dummy when it's under the
  crosshair (`try_punch_dummy`, 3.0-block reach, vanilla 1.8.8 knockback with sprint bonus +
  10-tick hurt-resistance gate; mining is suppressed while the dummy blocks the aim). After
  ticking it consumes the resolved damage events (`consume_damage_events`) into a clamped
  `health` property (0–20 half-hearts, `get_health`/`set_health` bindings), emits a
  `damaged(amount)` signal for each registered hit (the amount is post-reduction,
  pre-absorption,
  so a hit the yellow buffer fully soaked still reports its weight), and leans the camera — a
  14° lean (`hurt_lean_angle`, shaped by `sin(f^4·π)`) that is zero the instant the hit lands,
  peaks partway through the window and settles back, aimed back toward the hit
  (`hurt_lean_view`: toward the attacker, a sideways roll for a fall or drown), sampled forward
  between sim ticks (`get_render_hurt_anim_ticks`) so it ramps at the render rate — no 20 Hz
  staircase and no one-tick delay.
  A `difficulty` property (0–3, normal by
  default) is pushed into the sim's `DamageInputs` as the chain's first stage.
- **Third-person camera & aiming** — The back/front cameras sit on the player's look ray at
  `kThirdPersonOffset` (4.0) blocks and are pulled in before any solid block by
  `camera_clear_distance` (0.25-block samples through `CollisionResolver::is_solid_at`, min
  0.25) so they never clip terrain. The camera rotation is the player's look rotation directly
  (front view mirrors: `(−pitch, π)`) rather than an aim-at-player direction — aim-derived
  rotations locked up near vertical, where the horizontal component of the aim vector vanishes.
  Block targeting is view-independent: the bound `get_aim_origin()`/`get_aim_direction()` cast
  from the player's eye along the look ray (vanilla's eye-ray trace), and
  `ChunkManager::raycast_from_camera` prefers them over the camera (falling back for scenes
  without a controller), so first/back/front views always aim at the same block and the
  crosshair/outline agree.
- **Third-person body & head look** — The visual body is reparented under a runtime
  **`ModelPivot`** wrapper in `_ready` so it can lag behind the look: the torso eases toward the
  horizontal travel direction at 0.3 of the gap per 20 Hz tick (moving, including midair) and
  holds while standing, clamped so the head can lead the body by at most ±35° (`kBodyMaxYaw`)
  before dragging it — vanilla's body-yaw model. The native `PlayerModel`'s head look points
  the `head` mesh at the player's **aim** (controller world yaw + pitch), never the camera — the
  front-view camera is yaw-flipped 180°, so camera-tracking spun the head around. The model's
  x/z is centered on the player (head rotation axis on the eye axis), and the glb node pivots
  are baked onto the true joints (see `tools/rebake_player_pivots.py`), so the head tilts around
  the neck like `vanilla model`.
- **Health integration** — `healthbar.cpp` renders 10 hearts (`heart_full.png` / `heart_half.png`
  / `heart_empty.png`, 9×9 art) above the hotbar's left edge. Each heart is its own 9 units on
  an 8-unit pitch, so neighbours share their outline column and the row spans 81 units; it is
  laid out through `UIScale`'s helpers
  and drawn NEAREST like the rest of the HUD. It polls `get_health()` each frame and redraws
  only on change.
  Damage shatters the heart it takes red off: the texels red in the old state and not in the new
  one are read off the art, and each leaves as a shard of its own, drawn at its texel's own size
  and place, thrown up and outward from the heart's middle, then dropped by hard gravity — the
  motion itself is the native `UIShatter` (`src/godot_bindings/ui_shatter.cpp`), shared with any
  other surface whose art comes apart.
  See [docs/gui-notes.md](docs/gui-notes.md) and `probes/probe_heart_shatter.gd`, which reads
  the
  fall back out of the frames.
- **Air bar** — `airbar.cpp` draws ten bubbles (`bubble.png`, 9×9, generated by
  `tools/make_gui_textures.py`) above the hotbar's right edge, mirroring the hearts: the same
  9-unit sprite on an 8-unit pitch, right-aligned within the hotbar's 81-unit row, on the
  hearts'
  baseline. It is drawn only while `get_air()` is below `get_max_air()` (the eye under a liquid;
  a full breath shows no row), each bubble covering one tenth of the maximum, and a depleted
  slot
  is the same art under a dark modulate rather than a second sprite.
- **Death & respawn** — `set_health` hitting 0 calls `die()`: a `dead_` flag freezes
  `_process`/`_input` (movement, look, break/place, hotbar keys), `update_mouse_mode()` releases
  the cursor, and the `died` signal fires. `respawn()` restores full health, teleports to the
  spawn point captured in `_ready` (via `teleport_to`, clearing fall state), and emits
  `respawned`. `death_screen.cpp` (HUD overlay) listens to both signals and shows/hides a "You
  died!" + Respawn button screen; the button calls `respawn()`. Inventory is kept on death.
- **Inventory integration** — `PlayerController` owns a `VoxelEngine::Inventory` (9 hotbar + 27
  main slots, 64 stack limit). Breaking a block collects it only if `can_add_block` succeeds;
  placing consumes from the selected hotbar slot. Hotbar/inventory state is exposed to GDScript
  via ClassDB bindings (`get_hotbar_slot_block_id`, `set_inventory_slot`, `select_hotbar_slot`,
  etc.) and rendered by the native `Hotbar` / `inventory.cpp` `Control` overlays (E toggles, mouse
  wheel cycles the hotbar, click-to-hold/drag-drop stack movement). The inventory UI uses
  isometric 3D block icons (300×300) rendered by `BlockIconRenderer` at vanilla's dimetric angle
  (45° yaw, 30° pitch) with support for custom block shapes (slabs, stairs, walls, poles) built
  from `data/block_shapes.json` selection boxes. Icons are pre-rendered asynchronously at
  startup and cached for performance.
- **Crafting integration** — `RecipeBook` (`src/core/crafting.*`) loads recipes from
  `data/recipes.json` in `load_world_configs()` and is exposed through two ClassDB bindings:
  `match_recipe(grid_ids, grid_counts)` previews the output slot (gated on ingredient
  availability so the preview disappears once the grid runs dry), and
  `craft_recipe(grid_ids, grid_counts)` atomically verifies + deducts the grid and returns the
  new counts plus the result. The grid dimension comes from the cell count (4 → 2×2, 9 → 3×3),
  so both the inventory's 2×2 grid (`inventory.cpp`) and the crafting table's 3×3 grid
  (`crafting_table_menu.cpp`) use the same RecipeBook; both live GUI-side and persist across
  open/close. Crafting-area geometry is measured from the color-coded slot pixels in the atlas
  (`#7e7d7e` inputs, `#7e7d7f` output vs. `#7e7d7d` regular slots).
- **Chat integration** — `PlayerController` provides chat state management (`set_chat_open`,
  `is_chat_open`) and inventory clearing (`clear_inventory`). The chat system (`chat.cpp`)
  features advanced autocomplete with ghost text suggestions, tab cycling, and parameter hints.
- **Lifecycle hooks** — `PlayerController::_ready()` caches the `ChunkManager` pointer (no
  per-call tree lookups) and loads the saved inventory; `_exit_tree()` saves the inventory while
  every node is still allocated, guarded by `inventory_saved_` so the destructor's fallback save
  is a no-op.
- **Viewmodel & animation** — First-person hand + held item/block live in the native
  `Viewmodel` node (`src/godot_bindings/viewmodel*.cpp`, child of `Camera3D`, eye space); the
  per-frame math and mesh geometry are native helpers beside it.
  `ViewmodelPose` (`src/core/viewmodel_math.*`) owns the walk bob (`step_walk_bob`), mouse sway
  (`step_sway`), punch/place swing + equip pose (`compute_swing_pose`), held item/block swing
  transform (`compute_swing_transform`), and `smoothstep_01`. `ViewmodelMeshes`
  (`src/core/viewmodel_meshes.*`) builds the held-block cube, shaped-block selection boxes, and
  extruded-sprite item meshes (also reused by `BlockBreakOverlay`, `block_preview.cpp`, and
  the block gallery). The punch (0.225s) drives an arm depth curve reshaped by a cubic
  smoothstep plus a two-sided circular arc sweep; it **loops while breaking**
  (`get_break_state()["active"]`) and is gated on captured mouse so UI clicks never swing. A
  separate weaker **place animation** (75% endpoint) fires only on the C++ `block_placed` signal
  (verified land + inventory consumed). Walk bobbing (`_walk_dist*PI*0.6`) uses a `_bob`
  envelope that decays to zero when airborne, driven by the `PlayerController::is_on_floor()`
  binding (wraps `sim_.is_on_floor()`). Peak pose constants (`PEAK_ROT`/`PEAK_POS`, etc.) stay
  in the node and are passed in as Vector3 pairs so they remain the single source of truth.
- **Block break progress** — `update_break_progress` accumulates `delta * tool_speed / hardness`
  while LMB is held on the raycast target, where `tool_speed` comes from
  `mining_speed_multiplier()` (`src/core/mining.hpp`) against the block's
  `preferred_tool`/`min_tier` (plus a `hammer` against any block carrying a `crush_result`);
  releasing LMB or losing the target resets `break_progress_`/`break_target_valid_` (so the
  crack and looping punch stop). `get_break_state()` exposes `{active, x/y/z, stage 0-9}` to
  `BlockBreakOverlay` (`src/godot_bindings/block_break_overlay.cpp`), which draws one crack cube
  per selection box of the block's
  RESOLVED shape (`get_selection_boxes_at`, so a slab, stair or fence cracks on its own
  geometry and the boxes follow a world-dependent shape) and rebuilds only when the set
  changes. The same pass resolves the drop through `resolve_block_drop()`, so
  the inventory gate and `break_block()` agree on what a break yields.
- **Hammer crushing** — a block's optional `crush_result` (`data/block_definitions.json`,
  resolved to an id in a `load_from_json` post-pass) is the hammer's whole contract: a
  hammer-class tool is fast against any block that names one, and `resolve_block_drop()` yields
  that block instead of the broken one. Crushing is keyed on the block actually broken and is
  not tier-gated (tier only scales speed). Cobblestone → gravel, gravel → sand.
- **Block drops** — a block's optional `drops` names what it yields when broken, whatever the
  tool; it is separate from `crush_result` (a crush wins) and both resolve in the same
  post-pass. Stone → cobblestone, so stone blocks themselves are no longer obtainable by mining.
- **Hurt overlay** — the native `HurtOverlay` (`src/godot_bindings/hurt_overlay.cpp`, the
  `HUD/HurtOverlay` full-rect `ColorRect` with `assets/shaders/hurt_vignette.gdshader`; its beat
  and flash arithmetic is the pure `src/ui/hurt_beat.hpp`) is the screen's half of taking
  damage: the
  `damaged`
  signal flashes a red edge that fades over `FLASH_SECONDS`, and health at or below
  `LOW_HEALTH` (two hearts) runs a two-thump heartbeat that beats harder the closer to zero.
  It reads the same health the bar does, draws under the death screen, takes no input, and is
  the HUD counterpart of the engine's camera lean (`hurt_lean_view`).
- **Break debris** — `break_block()` emits `block_broken(block_id, position)` after the edit,
  where `block_id` is the block that was there rather than the drop it yielded. The scene's
  native `BlockBreakParticles` answers it with one one-shot `CPUParticles3D` burst of 16
  chips at the cell, drawn with the item shader (`assets/shaders/item_shader.gdshader`) and the
  cell's
  own light as the burst's `item_light` instance uniform, so debris in a dark cave is dark. A
  burst frees itself on `finished`; at most 16 are alive and the oldest is dropped past that.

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
- **Occluder boxes**: Reverted Godot occluder boxes for fully-solid chunks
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
  block. Their still textures are baked from the generator's own presets by
  `tools/bake_liquid_textures.gd`

## Key Files

### Core
- `src/core/chunk_data.hpp/cpp` + `palette_storage.hpp` — `PaletteStorage`, `PalSection`,
  section-based accessors (`chunk_data.cpp` compiles three times, so its palette half lives in
  the header the other two consumers include)
- `src/core/terrain_cache_format.hpp/cpp`, `terrain_cache_key.cpp`,
  `terrain_cache_manifest.hpp/cpp`, `terrain_cache_reader.hpp/cpp` and
  `terrain_cache_writer.hpp/cpp` — generated-terrain cache codec, reader and writer: the
  Godot-free FNV key, palette-section/chunk payloads with spill lists, 8x8 pack headers and
  indexes with per-chunk/per-index CRCs, the `cache.meta` manifest, a reader that loads only the
  indexes and then reads each chunk payload by offset from one shared per-pack handle, and a
  writer that stages encoded chunks per region, merges a region's existing pack and bounds
  staging by idle time and size. No Godot types in these files;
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
- `src/debug/system_stats.hpp` + `system_stats_binding.hpp/cpp` + `system_stats_windows.cpp` /
  `system_stats_posix.cpp` + `smbios_memory.hpp` — The two per-process numbers Godot does not
  expose, for the F3
  screen's PERFORMANCE section, and deliberately this process's own share rather than the
  machine's: CPU is `GetProcessTimes` (Windows) or `/proc/self/stat` (Linux) against the wall
  clock, normalised by the core count so the row reads as a share of the whole machine, and GPU
  is the PDH "GPU Engine" counters on Windows summed over the instances whose names carry this
  process's pid (Task Manager's per-app column), capped at 100 because engines overlap. Linux
  answers the GPU row as unknown, since its DRM `gpu_busy_percent` file is card-wide — a number
  other applications could move is worse than a `-`. The card's total video memory is there too,
  because Godot's monitor reports allocations and never capacity: the largest non-software
  adapter's `DedicatedVideoMemory` from DXGI on Windows, the DRM `mem_info_vram_total` file on
  Linux, asked once per session. The RAM's own description (generation, rated speed, module
  sizes) comes from the firmware's SMBIOS Memory Device records —
  `GetSystemFirmwareTable('RSMB')`
  on Windows, `/sys/firmware/dmi/tables/DMI` on Linux, which is root-only — through the
  godot-free parser in `smbios_memory.hpp`, so the offsets are pinned by a synthetic table in
  the tests rather than only by the machine it was written on. `CpuSample::percent_since` is the
  whole
  arithmetic and stays header-only so `tests/test_system_stats.cpp` links it without the
  library; the Godot half (`SystemStats`, a `RefCounted`) samples at most every 500 ms, because
  the OS answers a percentage over the interval between two reads, and reports -1 rather than 0
  where a platform has no counter — the HUD draws that as `-`, so an unknown reading never looks
  like an idle machine
- `src/core/inventory.hpp/cpp` — `Inventory`, `InventorySlot`: hotbar/main storage,
  add/consume/can_add, 64 stack limit
- `src/core/crafting.hpp/cpp` — `RecipeBook`, `CraftingRecipe`, `craft_item`: shapeless
  (sorted-multiset) and shaped (bounding-box trim + mirror) matching over an N×N grid;
  Godot-guarded JSON loader keeps the matching core fuzz/test friendly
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
  file's optional `"pose"` field is read by the native `Viewmodel` (not the registry) since it
  selects a viewmodel resting position, not an item mechanic — and, through the native `ItemPoses` (the
  one reader both hands share), by the native `PlayerModel`, which turns a held sprite and gives an
  `item2` one a seat of its own in the third-person hand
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
  `scons schematic_report`: decodes a block file off disk and prints its format, layout,
  dimensions, fill, bounding box, the full block-state palette with counts and per-state
  targets, and the coverage summary with the gaps left; `--plan` builds the real paste plan and
  times it, which is how a file's paste cost is measured without launching the game
- `src/world/block_editor.cpp` (`apply_paste` / `undo_paste`) — The bulk write: one locked band
  per chunk, per-column sky light, one relight and remesh per touched chunk, edit-map
  persistence and one-level undo. `apply_paste` hands back the cells whose chunk is not resident
  (that list IS the caller's retry state) and `undo_paste` hands back the cells a revert could
  not reach and keeps them in the record, so neither direction can lose a cell to a chunk that
  moves under it
- `ChunkManager.inspect_schematic` / `paste_schematic` / `undo_paste` — The script-facing half,
  driven by `/paste` in `chat.cpp`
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
  pair of them applied to one box. Mirrors `assets/shaders/world_bend.gdshaderinc` and
  `assets/shaders/world_horizon.gdshaderinc`, which are the authorities on the effects
  themselves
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

### UI (GDScript)
- HUD: chat, hotbar, healthbar, airbar, death screen, inventory, crafting, the F3 debug
  screen and the settings menu - one file per screen, with the settings layout driven by
  a size table rather than raw pixels.
- `ShaderOverlay` (`src/godot_bindings/shader_overlay*.cpp`) is the effect stack: kinds, parameters and ordering all come
  from `data/shaders.json`, so a new effect is an entry rather than menu code.
- The model and preview scripts (Skin Maker, Block Maker, `player.glb`, the viewmodel)
  and the headless baking tools.

Every file, with what it owns: [docs/ui.md](docs/ui.md).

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
- `src/engine/player_controller.hpp/cpp` — `PlayerSim` (fixed-timestep simulation, fall-distance
  tracking + landing damage)
- `src/engine/voxel_engine_controller.hpp/cpp` + `voxel_engine_config.cpp` /
  `voxel_engine_schematic.cpp` / `voxel_engine_paste.cpp` / `voxel_engine_report.cpp` — Bridges
  `ChunkManager` state to the world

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
- `src/render/environment_controller.cpp` — Sky/fog/player-light parameter pushes
- `src/render/material_manager.hpp/cpp` — Terrain + water materials, texture arrays
- `src/render/texture_array_generator.hpp` + `texture_array_generator.cpp` /
  `texture_array_generator_emissive.cpp` / `texture_array_generator_internal.hpp` — Diffuse +
  emissive `Texture2DArray` generation (the header is the interface and the inline singleton;
  every body is in the two `.cpp` files, so editing the build rebuilds one TU);
  `find_texture_layer()` reports "no such layer" as -1 (the writer's lookup) and
  `get_texture_index()` keeps its 0 fallback (the mesh path's)
- `src/render/liquid_texture.hpp` + `liquid_texture_settings.hpp` — Pure procedural
  animated-liquid generator (three-field automaton, style presets, colour ramp, vertical frame
  strip), no Godot types, so the lab, the animator and the tests run the same code
- `src/render/world_render_stats.hpp` — `WorldRenderStats` snapshot consumed by `PerfReport`

### Godot bindings
- `src/godot_bindings/register_types.cpp` — Registers every GDExtension class/static binding
  (`BlockTextures`, `BlockOutline`, `BlockOutlineBuilder`, `ViewmodelPose`, `ViewmodelMeshes`,
  `SkinPixels`, `ChunkManager`, `PlayerController`, ...)
- `src/godot_bindings/chunk_manager.cpp` + `chunk_manager_properties.cpp` /
  `chunk_manager_world_api.cpp` / `chunk_manager_schematic.cpp` / `chunk_manager_render.cpp` —
  Inspector properties, camera/frustum entry point, block API, `flush_dirty_chunks`,
  `_exit_tree` quit flush; `raycast_from_camera` casts from the `PlayerController`'s eye-ray
  (`get_aim_origin`/`get_aim_direction`) with a Camera3D fallback
- `src/godot_bindings/player_controller.cpp` + `player_controller_input.cpp` /
  `player_controller_interact.cpp` / `player_controller_place.cpp` /
  `player_controller_inventory.cpp` / `player_controller_internal.hpp` — `PlayerController`
  node: input, mouse look (±90°), fly
  mode, F5 view cycle, camera-collision sampling, eye-based aim bindings, `ModelPivot` body-yaw
  lag, break/place, inventory bindings, chat bindings, health bindings, `_exit_tree` inventory
  save
- `src/godot_bindings/mob_body.hpp/cpp` — `MobBody`, a `RefCounted` over one `PlayerSim` for a
  body
  that is not the player: the player's own 20 Hz ticks, collision, step-up, swimming and render
  interpolation, driven from script by a wish direction and the jump control (the strolling
  goblins)
- `src/godot_bindings/goblin_behavior.cpp` + `mob_behaviors.hpp/cpp` — the body's behaviour as
  data: the profile it runs, the state a decision is made from, the territory walk, and the
  `MobBehaviors` binding that loads `data/mobs.json` + `data/behaviors.json` as one transaction
  ([docs/mob-behavior.md](docs/mob-behavior.md))
- `src/godot_bindings/block_outline.hpp/cpp` — Native `BlockOutline` `Node3D` (replaces
  `block_outline.gd`): 16 exposed settings, raycast throttling, pulse animation,
  material/geometry management; mesh built by the tested
  `BlockOutlineBuilder`/`block_outline_mesh.cpp` core
- `src/godot_bindings/viewmodel_pose.hpp/cpp` — `ViewmodelPose` static binding over the
  `src/core/viewmodel_math.*` per-frame animation math (bob/sway/swing)
- `src/godot_bindings/viewmodel_meshes.hpp/cpp` — `ViewmodelMeshes` static binding over
  `src/core/viewmodel_meshes.*` held-block/shaped-box/sprite geometry
- `src/godot_bindings/liquid_texture_gen.hpp/cpp` — `LiquidTextureGen` static binding over
  `src/render/liquid_texture.hpp`: `style_names()`, `default_settings(style, resolution)`,
  `describe(settings)`, `generate_strip(settings)`
- `src/godot_bindings/skin_pixels.hpp/cpp` — `SkinPixels` static binding: native pixel/noise
  helpers (noise map, gray noise, UV-to-texel bounds) used by the native `SkinManager` and the settings
  galleries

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
- `tests/` — 155 `.cpp` files (1,361 test cases / 412,327 assertions, declared across 202 of them:
  `test_main.cpp` is the doctest entry point and `mesh_manager_stub.cpp` supplies link stubs),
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
- `tools/check_file_sizes.py` — the 500-line guard (`scons sizecheck` + the CI step): fails with
  the offender list, warns at 480
- `tools/check_portability.py` — the `_WIN32` guard (`scons portability` + the CI step): fails
  on a Windows-only include, `#pragma`, intrinsic or Win32 type outside an `#ifdef _WIN32`
  region, and on a standard attribute placed after a decl-specifier. Both compile on MSVC and
  are fatal on GCC/clang, which is exactly why the tree is compiled by something other than MSVC
  before it is accepted
- **clang-tidy** — the static-analysis job's gate, over `find src -name '*.cpp'` (359 files)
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
