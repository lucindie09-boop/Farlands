## Goal
A Minecraft-style voxel engine (Godot 4 + C++ GDExtension) with chunked streaming, greedy
meshing, colored lighting, biome-based terrain, and frustum/LOD-prioritized rendering.

This file is the **engineering record**: the constraints that are not negotiable and the notes
that cut across systems (locking, the save format, testing and CI). For the current
description of how things work see [ARCHITECTURE.md](ARCHITECTURE.md); for anything
per-system, the description and the notes for it now live in `docs/` — shapes
([shapes.md](docs/shapes.md) / [shapes-notes.md](docs/shapes-notes.md)), streaming
([streaming.md](docs/streaming.md)), rendering ([rendering-notes.md](docs/rendering-notes.md)),
inventory and GUI ([gui-notes.md](docs/gui-notes.md)), the GDScript UI ([ui.md](docs/ui.md)),
build files ([schematic-notes.md](docs/schematic-notes.md)), terrain
([terrain-notes.md](docs/terrain-notes.md)), pathfinding
([pathfinding.md](docs/pathfinding.md)),
light ([light.md](docs/light.md)), fluids ([fluids.md](docs/fluids.md)) and the test/CI rules
([testing.md](docs/testing.md)).
For the tasks, schemas, vocabulary and instruments, [docs/](docs/README.md).

Every heading under *Major completed work* is a summary with a link; the full notes for a
subsystem are the file the summary points at, so nothing is written twice.

**Contents** — [Goal](#goal) · [Working with subagents](#working-with-subagents) ·
[Constraints & preferences](#constraints--preferences) ·
[Major completed work](#major-completed-work): core engine, terrain generation, worldgen
config, pathfinding, block files, fluids, testing and CI - each a summary of the page it links
· [Technical details](#technical-details): locking, LOD, save format · [Notes](#notes)

The six gates this file's constraints describe are `scons sizecheck`, `scons portability`,
`scons enginefree`, `scons rescheck`, `scons docscheck` and clang-tidy — see
[docs/README.md](docs/README.md).

## Working with subagents
- **Parallel edits, one build.** Subagents go in parallel across **disjoint files**; the *build*
is the only thing that has to be serial, so it happens **once, after every agent has finished**.
Do not shrink a batch or serialise the agents because "they would fight over the build" — forbid
mid-way builds instead. Instruction to give every agent, verbatim: **no `scons`, no
`bin/run_tests`, no Godot run, no git command**; write the edits for a single build that the
parent runs afterwards. The one exception is a probe that needs no build (a `.gd` under
`probes/`): one agent may run the engine, and only while no `scons` is running, because a
running Godot holds the extension DLL.
- **Give each agent its files and its exclusions by name.** A disjoint set plus "do not touch
X, Y, Z, `SConstruct`, `base_types.hpp`, `assets/`, `prototypes/`, `.freebuff/`". If the work
needs a file outside its set, it **reports that** rather than editing it — a signature change
that ripples into a sibling's file is how a green tree becomes a broken one at merge time.
- **Verify the footprint before believing the report.** A batch of four reported two agents
with no edits; one had added 140 lines (over the 500 cap, and the file had to be reverted) and
its test did not compile at all. `git status --short`, `git diff --stat` and the build are the
record; the summary is a claim.
- **Hand them the recipe that is already proven, not the problem.** Strings cross into a
converted file as `std::string_view` and are materialised **once** as the engine's own
`godot::String` at the top of the function (`const godot::String name_gd(std::string(name).c_str());`
— there is no `(pointer, length)` constructor), leaving every diagnostic as it was: that fixed
eleven messages at once, while rewriting them one at a time was six failed builds. Types come
from `core/base_types.hpp`, whose field names match the engine's so the swap is mechanical.
- **What a build-less agent can still deliver:** the analysis that changes the plan. That is
worth the run — the last batch established that `data/block_definitions.json` has an **array**
root so `read_json_dictionary` is not its reader, and that `read_json_dictionary`'s real callers
are the strings batch, before any of it was converted blind.

## Constraints & Preferences
- Bias toward minimal, high-impact changes that reuse existing infrastructure
- **Never declare `static` (including `static inline` member) variables of godot-cpp types**
  (`PackedStringArray`, `String`, `Array`, `Dictionary`, `Image`, ...) at namespace/class scope
  in extension code: their constructors call into the gdextension interface table, which is a
  null function pointer until the engine calls `gdextension_init` — the static init runs at DLL
  load and crashes it (Godot reports "Can't open dynamic library ... Error 5: Access is denied",
  raw `LoadLibraryW` gives WinError 1114). Use std types (`std::vector<std::string>`, ...) or
  function-local statics built on first use. `Ref<T>` and `std::unordered_map`/`bool` statics
  are safe.
- Camera3D child named "Camera3D" on the player node is the frustum source
- Chunk size is 32×32×32, world height 1024 blocks (`WORLD_HEIGHT_Y` in `chunk_coords.hpp`)
- Block properties live in `data/block_definitions.json` — single source of truth
- Block IDs are positional (entry order = save-format ID): **always append** new blocks to
  `block_definitions.json`, never insert mid-list — inserting shifts every later ID and corrupts
  existing worlds
- Crafting recipes live in `data/recipes.json` — shaped (`pattern`+`key`) and shapeless entries
  resolved by block name; a `key` entry may list several acceptable ingredients (expanded per
  symbol at load)
- Block shapes live in `data/block_shapes.json` — shared shape registry for non-full blocks
  (slabs, stairs, walls, poles)
- Worldgen tuning is data-driven: `data/terrain_config.json` (macro-surface layers: base height,
  warp amps, relief fields, strength range, weirdness thresholds, climate base scales),
  `data/biomes.json` (per-biome surface materials, amplification, tree variants, preferred
  climate), `data/vegetation.json` (sparse-tree knobs)
- glTF (and .glb) has **no** Blockbench pivot metadata — a node's origin IS a part's rotation
  anchor for every importer (Godot, Blender, three.js). Blockbench 5.1.6's glTF exporter
  flattens cube pivots by anchoring nodes at bottom corners, so a part swings around the wrong
  point unless the file is fixed. `player.glb` is re-baked by `tools/rebake_player_pivots.py`
  (idempotent): it moves each node onto its true joint and shifts that mesh's vertices by the
  delta so world placement stays byte-identical. After re-baking, delete
  `.godot/imported/player.glb-*` so Godot reimports
- **No C++ source file above 500 lines** (`.cpp` or `.hpp`, in `src/`, `tests/` and `tools/`).
  `scons sizecheck` (and the CI step that runs it) fails with the offender list and warns at
  480. Split along responsibilities rather than by size: the original filename stays the entry
  point, new pieces are `<name>_<topic>.cpp` beside it, helpers two files need go in
  `<name>_internal.hpp` (and test fixtures in `tests/<name>_test_support.hpp`), and a split
  moves text verbatim before it changes any. The recipe, the per-phase history and the traps are
  in `docs/file_size_plan.md`. Two constraints that are easy to miss: a new `.cpp` is globbed by
  `SConstruct` (no edit needed) unless its file is named in `shared_sources`, the fuzz source
  lists or a tool's `Program()`, and a helper that was `static` (or in an anonymous namespace)
  has to become `inline` in a named namespace once two translation units share it — a header
  does not inherit the includer's `using namespace` either. Those fuzz source lists are also
  **godot-free by construction**: the harnesses link a pure core with
  `FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION`, so a source in one of them may not reach a
  registry or loader that sits behind that define — it links on no machine but the CI runner,
  and a file is in the list because a harness needs it, not because it is nearby
- **`_WIN32` is the only gate for Windows-only code, and standard attributes come first.** MSVC
  accepts `inline [[nodiscard]] bool f()` and finds `dbghelp.h`; GCC and clang reject both, and
  the Linux jobs run only in CI, so such a mistake sits in the tree looking green.
  `scons portability` (and the CI step) fails when a Windows-only include,
  `#pragma comment`/`#pragma warning`, an MSVC intrinsic or a Win32 type sits outside an
  `#ifdef _WIN32` region, or when `[[...]]` is written after a decl-specifier.
  `python tools/check_portability.py --selftest` proves the checks fire. `scons enginefree` holds
  the neighbouring line for the six directories the test binary and the fuzz harnesses build with
  no Godot in the link (`src/ui`, `src/fluids`, `src/pathfinding`, `src/schematic`, `src/worldgen`,
  `src/lighting`): a `godot::` name or a `godot_cpp` include there compiles on this machine and
  breaks those legs. Two more members of
  that class, worth knowing before a change that creates files: a strict second opinion is one
  command away — `clang-cl -fsyntax-only` with the flags from `compile_commands.json`, since
  clang diagnoses what MSVC waves through — and a helper local to one `.cpp` belongs in an
  anonymous namespace (or `static`), or its external linkage can collide with the same name in a
  sibling file at link time
- **The static-analysis job is the third structural gate, and the only one that reads C++
  semantics rather than shapes.** clang-tidy runs over `find src -name '*.cpp'` (339 files) with
  `bugprone-*`, `concurrency-*` and `performance-*` on `ubuntu-latest`, and any finding in
  project sources fails the job, so a split that smuggles in a new shape surfaces here one
  finding at a time. Two shapes are worth knowing before writing the next helper, and both are
  silent on Windows: a `const std::string name = value.as_string();` copy-*initialization* from
  a function returning `const std::string&` is `performance-unnecessary-copy-initialization`
  (bind the reference), and **returning a `const&` PARAMETER** is
  `bugprone-return-const-ref-from-parameter` — which is not style, it is a use-after-free:
  `amplification_for` returned its `blended` argument by reference while one caller built that
  argument as a conditional temporary, so on the blending path the reference dangled the instant
  the initializing statement ended. Returning the knobs by value (five floats) is both the fix
  and the contract. Reproducing the gate locally needs the workflow's `jq` dedupe plus a filter
  that drops `clang-diagnostic-*` findings, because a locally generated `compile_commands.json`
  carries MSVC-only flags (`/c`, `/external:anglebrackets`) that make clang report
  `unused-command-line-argument` on nearly every file — an artifact no Linux runner produces.
  Windows-only regions are outside the gate's reach either way, so their idioms (an address cast
  into `GetModuleHandleExW`, walking `CONTEXT::Rsp`) carry a scoped
  `// NOLINTNEXTLINE(check) - reason` in the house form rather than being restructured
- **The five structural gates are CI's, and the counts are `--fix`'s.** `build.yml` runs the
  file-size, portability, engine-free, `res://`-case, documentation and clang-tidy checks on
  every push and pull request, so a change does not need them after every file: `scons gates`
  runs the five cheap scripts in one invocation before a batch's commit, and clang-tidy waits for CI (minutes
  locally, the same checks on `ubuntu-latest`; a finding it reports there is the one to fix).
  `python tools/check_docs.py --fix` rewrites the numbers every file-adding change invalidates —
  test cases, assertions, the `.cpp` counts, the declaring-file count and the registry sizes —
  and leaves citations, anchors, section sizes and the line-count arithmetic to the check, which
  is still what decides. What stays local on every change is the build and the test suite
  (seconds, and the change's own proof) and the probes, which CI cannot run at all: they need a
  window and a frame to hash
- **A node put into a Variant goes through `as_variant()`** (`src/godot_bindings/variant_util.hpp`).
  godot-cpp has both `Variant(const Object*)` and `Variant(bool)`, and a pointer converts to
  `bool`; when the pointee type is **incomplete in that translation unit** the derived-to-base
  conversion cannot be formed, the bool overload is the only candidate, and the node silently
  becomes `true` -- in a Dictionary, an Array, `set_meta`, a `Callable::bind`, a `.call` or a
  `Variant` parameter of our own helpers -- with no error and no warning. That is what made every
  row's control in the settings page `true` (the first tagged one was a `ColorPickerButton` whose
  header was missing) and crashed the crosshair area. `as_variant()` takes a `const Object*`, so
  it also fails to compile where the class is not included, which is the check worth having
- Block targeting must cast from the player's **eye along the look direction**
  (`PlayerController::get_aim_origin`/`get_aim_direction`), never from the `Camera3D` — the
  third-person camera sits off the eye, so camera rays diverge at close range and first/third
  person aim at different blocks. The third-person camera belongs **on the look ray** with the
  player's own look rotation (front view mirrors it), and the player head tracks the **aim**,
  not the camera, because the front-view camera is yaw-flipped 180°

## Major Completed Work

### Core Engine Foundation
- **Frustum-prioritized loading**: Camera frustum extracted each frame; visible chunks get
  priority for generation, meshing, retention, and LOD detail
- **Sharded chunk map**: 64 independently-locked shards (`shared_mutex` each), so a write on one
  shard never blocks readers on another
- **Palette-compressed storage**: Block and light data stored as 8 paletted 16³ sections per
  chunk instead of dense arrays, cutting per-chunk memory from ~130KB to ~1–20KB on uniform
  terrain
- **Budget-capped main thread**: Generation completion, mesh uploads, and light propagation are
  wall-clock-budgeted per frame; nearest-to-player completed mesh uploads first
- **Dynamic mesh budget (REMOVED — it never ran)**: the budgets were scaled by a
  `visible_chunk_ratio_` the retired frustum pass was meant to write, and nothing ever assigned
  it, so the scale was a constant 1.0 and the two lines were dead arithmetic. The ratio and its
  cursor are gone; what is left is the fixed idle/active budget split below
- **Targeted shard locking**: `lock_keys_exclusive()` locks only shards whose keys appear in
  input, reducing contention from all-64-shard locks to only the 1–54 shards actually needed
- **Work stealing thread pool**: Adaptive idle polling with work stealing for better CPU
  utilization
- **Per-worker task queues**: Round-robin task distribution replaces single global mutex for
  better throughput

### Block Shapes & Collision
- Slabs, stairs, walls, poles and the flat batch, with multi-box models as data; a
  `shape` name that fails to resolve leaves a FULL CUBE and only logs an error.
- Liquids are passable, and `BlockType::stops_bodies()` is the single predicate the
  collision resolver, the sneak edge-guard and the third-person camera all consult.
- Collision defaults to the visible model (the pole is the documented exception),
  bottom faces are emitted only where they can be seen, and the art for every shape is
  generated from its own selection boxes.

Full notes: [docs/shapes-notes.md](docs/shapes-notes.md).

### Rendering & Visual Features
- Three-tier LOD with 8x8-chunk region merging, and the two emitters that must agree
  about where a liquid cell is drawn (the mesh content hash covers both surfaces).
- A full cube hides a face only if it is also OPAQUE - the difference leaves and
  falling water expose, pinned per shape by its own test.
- Sky, fog, god rays, turbidity, emissive maps and soft curved AO.
- Animated liquid textures are generated (a cellular automaton mapped through a colour
  ramp), not drawn; the Liquid Texture Lab (pause menu → Tools) is the tool and
  `liquid_animator.cpp`
  animates the world's own liquids.
- The shader-effect stack: kinds and parameters from `data/shaders.json`, then Hand
  Drawn, CRT Screen, Phosphor Trail, Invert/Sepia, Camera Jitter, World Bend and the
  Horizon Curve.
- A second, non-voxel far mode: `Far Mode` in the settings samples the world seed on
  a world-aligned grid and draws the surface from the samples beyond the loaded
  world, with no chunk behind it (off by default, 256-block tiles, spacing doubling
  with distance, the world's own textures). Its trap is recorded: geometry in world
  coordinates plus an instance transform at the tile origin drew every tile but the
  first at double its offset, so a ring of tiles built and one mesh was visible.
  Three later ones are recorded too, because each looked like a different bug: the
  texture coordinate is the world coordinate, so a 32-block cell lands on a mip that
  has averaged the face away ("just yellow, blue or green") and the face is put back
  as a RATIO at a fixed world scale, `detail_scale` blocks a repeat (8, halved once);
  a biome boundary was a razor line along a cell edge, so the layer pair and a
  per-corner weight now come from the node's own five-node neighbourhood and blend in
  the shader; and the fill dispatched 12 tiles a frame because the in-flight ceiling was
  read as a ceiling when it is a per-frame rate -- the reach's 45,369 tiles took 97 s
  that way, 20.5 s once it was (a deeper queue and a per-level merge interval, which
  leaves the sampler's own 4 ms columns as what is left). Its coastline rule has been
  through three reports, and the cell's own width is why: a cell is 128 to 256 blocks,
  so whatever a straddling cell decides is a quarter of a kilometre of shore. A cell
  now draws its sheet over the whole of itself and its GROUND only above the water
  plane, which puts the coast wherever the samples' own crossing is -- no gap, no two
  surfaces over one ground, and no sea floor a block under the sheet for the depth
  buffer to pick between.

Full notes, effect by effect: [docs/rendering-notes.md](docs/rendering-notes.md).

### Lighting
- Two channels share one cell: a scalar sky level and a coloured block light level, four bits
  each in the same 16-bit word. A step costs one level plus the destination's `light_opacity`,
  and
  an opaque block takes nothing — one rule, both channels.
- Sky light is a per-column scan plus a six-neighbour walk. The scan is exact inside a column
  and
  says nothing about the cell beside it; the walk is what makes shade a gradient (a 3x3 roof
  leaves 14 under its edge and 13 under its middle, and a 4x4 leaves a 13 middle inside its 14
  ring) instead of a hole under any ceiling.
- It is a relaxation, not a recompute: **the walk only ever raises a level**, so partial passes
  are
  safe, re-runs are no-ops, and the order chunks arrive in cannot change the result.
- The install pass is additive and gated by a flag the column scan sets, so a plain, an ocean
  and
  a solid chunk walk nothing while streaming. Liquids are deliberately not filled sideways.

Full notes: [docs/light.md](docs/light.md).

### Inventory & GUI
- The C++ inventory, crafting and item-registry cores, and the GDScript screens over
  them (hotbar, inventory, 2x2 crafting, drag operations, persistence).
- The settings menu: one size table rather than raw pixels, per-row labels, and a
  shareable code per category. Every section of a scrolling page stands on a soft
  plate — the inventory screen's own drop shadow, at its alpha, falloff and drop —
  with a 24-unit gap between sections so two plates never meet
  ([docs/settings-menu.md](docs/settings-menu.md)).
- The in-game editors (Skin Maker, Block Maker) with shared paint tools and input
  guards, block break animation and hardness, hammer crushing, and block `drops`.
- The first-person viewmodel (held item/block, swing, bob, head look, F5 camera cycle,
  eye-ray targeting; the hand itself is the native `Viewmodel` node, its math and mesh builders
  already native beside it), the third-person body's punch/place swing played from that hand's own
  `swung` signal, and the overlay tools around it. The third-person body holds the selected
  block too, parented to the rig's right arm so the walk carries it; a goblin's own body hangs
  an offhand torch from its left arm with the same grip maths, lights the world with it and
  always drops it on death ([docs/gui-notes.md](docs/gui-notes.md), [docs/ui.md](docs/ui.md)).
- The player's own body plays **two poses and a rest**: `assets/animations/Idle.anim` standing
  and
  `assets/animations/Run.anim` walking, both blended onto a still `rest` clip with the idle
  added
  over the result. The native `PlayerModel` (`src/godot_bindings/player_model*.cpp`, the root of
  `assets/models/player_model.tscn`, which `Main.tscn` instances at `Player/PlayerModel`) builds
  its own `AnimationPlayer`
  (`Clips`, the animations' host, never played) and an `AnimationTree` (`ClipsTree`) that turns
  the parts. **One number is
  the walk**, the one number Minecraft derives it from (the distance covered in a tick × 4,
  capped at 1 and eased 40% a tick):
  it is the `Blend2(rest, run)` weight (so half of it swings the legs half as far -- 40.1
  against
  80.2 degrees, measured), it is the run's `AnimationNodeTimeScale`, and its easing is the fade
  (about 0.4 s to rest; the leg is under 2 degrees 360 ms after a stop, and the arms' roll's
  biggest frame-to-frame change through it is 0.02 degrees). The clip's keys are therefore
  always
  at vanilla's FULL swing and nothing rewrites them -- two amplitude writers would multiply. (The
  one exception is vanilla's own held-arm rule: while that hand carries something its walk swing
  is halved in the clip, `HELD_ARM_SWING`, a scale on one limb set when the hand changes rather
  than a second amplitude for the walk.) The
  clip's
  own base is none of vanilla's -- 16.8 degrees at one cycle a second -- so it is measured at
  load
  and rescaled to vanilla's 80 degrees of leg, 57 of arm and 0.4716 s cycle, which is what makes
  it
  read as the same walk. Each track is fitted to one cosine before that (`ClipRetarget::
  smooth_cycle`), because a hand-authored clip eases into and out of its own loop point and that
  crawl at every wrap is visible once the swing is 80 degrees. The arms' hang and breathing are
  **layered, not copied**: `AnimationNodeAdd2` adds the idle over the blend at a fixed amount of
  1,
  so the walk wears the idle's own 0-3.4 degree hang and its 4.2 s drift. One node, never
  re-entered -- which is why a stop keeps the idle's phase instead of rewinding it -- and
  standing
  the walk's weight is 0, so the hang is never applied twice. A node has one quaternion, so
  layering is the only way two clips can share a limb; a track cannot, and a blend tree output
  feeds exactly one input, which is why the rest pose is a clip of its own rather than an
  absence
  (a blend holds nothing for a part neither side names). `skip_head_look` deactivates the tree and
  writes the captured rest pose over the six body parts (`_apply_rest_pose`), so a pose clone is
  a still rather than a body paused on the mixer's last key; the script's own hand and swing
  pivots are left where they were last written. That rest write is a deliberate REPAIR, not a
  literal port: the old script only deactivated the tree and could freeze a clone mid-stride.
  Both are re-homed onto the rig's part names at
  load by the native `ClipRetarget` and forced to loop. `Run.anim` is a run cycle separated out
  of
  `assets/models/source/runanimation.glb` (six per-part actions merged into one 1 s loop; the GLB
  is a SOURCE, kept for re-extraction and loaded by nothing). The head's
  rotation stays the code's. The `Idle_new`/`Walk` pair an earlier attempt used has been
  removed, so `Idle.anim` and `Run.anim` are the body's only clips.
- The title screen (`src/godot_bindings/menu_layer.cpp` over the live world, `src/godot_bindings/title_screen.cpp` drawing it)
  offers five rows, starting 22 units under the wordmark's rule — a steel beam 14 units under
  the
  word's own baseline, the column's full width, tapering to a point at both ends: CONTINUE (PLAY
  when no
  world existed before launch), SINGLEPLAYER, MULTIPLAYER, SETTINGS, QUIT. SINGLEPLAYER is a
  second PAGE of the same screen - the column becomes the world list, the footer the selected
  world's seed and last save, BACK and Escape return - because a separate screen would copy the
  scrim, the wind and the focus handling; MULTIPLAYER has no netcode and answers in the footer
  for three seconds instead of swallowing the press. The right-hand emptiness holds the update
  log: a card of the scrim's own squares, 0.58 of its tint ± the plate's own 0.06 per-square
  noise, the palest cell of which is the 4.75:1 measured on the brightest sky (the three
  right-hand panels vary per square and never move), read
  from `data/changelog.json`, whose `version` a probe holds against the build's. A travelling
  sheen
  runs along the three cards' bevels and nowhere else: one broad warped violet band (240 units
  apart, 28% of each period lit, mottled insides) from `assets/shaders/ui_sheen.gdshader`, at
  low strength
  and always on (the Reduce Motion setting that put it out is gone). It crossed the rows and then the wordmark and both were removed -
  a
  sheet of violet over a 40-unit row fought the row's own colour signal, and a band moving
  through
  the title's letters is motion in the middle of the thing being read. Entering the
  world is covered by `ui_block_curtain.cpp` — 12 columns of pure-black rigid
  bodies, let go at rest, that fall, collide and pile on the engine's own physics; each square
  then
  swells until a scanline pass proves the viewport is covered with no gap, and the pile is
  swapped
  for a lattice that drops cell by cell from the bottom up, so the exit reads as cubes rather
  than a
  sliding sheet. A press during the transition blows that wall apart outward from the press
  instead
  of cutting it. The fade form the removed Reduce Motion setting used (`play_cover(true)`) is still
  there, with nothing calling it. Its physics runs at 300 Hz
  while
  it is up: at 60 a block arriving at 3,100 px/s moves 52 px between contact checks, which is
  the
  difference between a wall landing and a wall shaking. Both the settle and the swell have
  wall-clock fuses, because a transition that cannot finish is a screen that waits for a click.
  There is no New World button until the engine can reset a world safely. The research behind
  the layout, colour and timing is [docs/main-menu.md](docs/main-menu.md).

Full notes: [docs/gui-notes.md](docs/gui-notes.md).

### Async Chunk Saving
- **Off-main-thread writes**: `flush_dirty_chunks` deep-copies each dirty chunk under its shard
  lock and hands the snapshot to the thread pool for RLE encode + atomic write; periodic 5s
  flush is non-blocking
- **Generation gating**: per-key save generations (`next_save_generation`) so a newer snapshot
  supersedes an older in-flight save — superseded workers abort at their gate instead of
  clobbering newer data; epoch gate drops stale saves after a world reset
- **Flush on quit**: `ChunkManager::_exit_tree()` blocks on `flush_dirty_chunks(true, 5.0)` so
  recent edits are never lost on exit
- **Cross-chunk canopy persistence**: `apply_pending_placements` marks the receiving neighbor
  chunk dirty so deferred tree-canopy writes survive reload

### Terrain Generation
- A stacked-noise macro surface with a signed 3D density field over it, a 4x4x4
  world-aligned shape lattice, and chunk-level fast paths.
- Biomes shape the terrain first and the oceans decide water last; the 3D shaping is
  gated by strength ("weirdness") zones, with shoreline handling near water.
- Data-driven: `data/biomes.json`, `data/vegetation.json` and
  `data/terrain_config.json` are what worldgen reads.
- The generated-terrain cache is implemented through phase 3: the pure codec
  (`src/core/terrain_cache_format.*`), the manifest/index reader
  (`terrain_cache_manifest.*`, `terrain_cache_reader.*`) and the staging/merge
  writer (`terrain_cache_writer.*`). Workers read a chunk payload by offset
  through one shared `FileAccess` per pack, guarded by that pack's mutex (62
  handles, under the engine CRT's 512-file limit); a miss captures the
  generator's own blocks plus its spill list before edits/light/solid, and the
  writer flushes idle or full 8x8 regions to one pack behind an atomic
  `cache.meta`; on Windows the writer closes that pack's reader handle around
  the rename and leaves it closed for the session, because reads do not share
  delete access and the in-RAM index still describes the old pack. `src/world/terrain_cache.*`
  owns the key, discovery, eviction
  (512 MiB, least-recently-used worlds) and the shared handles. It is off by
  default (`FARLANDS_TERRAIN_CACHE=1`), and the phase-4 A/B rejected default
  enablement: 23.4% load gain at 4 cores against a 25% bar, 13.7% at 6 against
  15%, and 5.2% at 16 with no regression. The read fix (10.2 s -> 0.33 s at 3
  workers) is real, but decode (~4.3 s) and the install/tail are now the wall.
  The hit/miss parity gate remains open in [the cache plan](docs/terrain-cache-plan.md).

Full notes: [docs/terrain-notes.md](docs/terrain-notes.md). The fields of each file:
[docs/data-schemas.md](docs/data-schemas.md).

### Worldgen Config Data
- The three files worldgen reads are `data/biomes.json`, `data/vegetation.json` and
  `data/terrain_config.json`; what each one drives is in
  [docs/terrain-notes.md](docs/terrain-notes.md), and every field is in
  [docs/data-schemas.md](docs/data-schemas.md).

### Pathfinding (`src/pathfinding/`)
- A ground-route planner with no Godot dependencies: the goal is a cell rather than a
  column, and the heuristic is in the cost table's own units.
- `Unknown` (an unresident chunk) is never traversable, nodes are feet cells, and a
  column's result is memoised per `(x, z, hint)`.
- `NavPath::truncated` means a budget ran out, not that no route exists; every cost
  lives in `NavCosts`.

Full notes: [docs/pathfinding.md](docs/pathfinding.md).

### Block files from other tools (`src/schematic/`)
- A read-only decoder for both families of build file, with no Godot and no zlib, that
  tolerates the three quirks real writers produce.
- `data/minecraft_blocks.json` is the translation table, read by `minimal_json` rather
  than `godot::JSON`; a legacy id is not a block, and unmapped ids are dropped loudly.
- Planning a paste is engine-free and separate from writing it; the writer is
  `BlockEditor::apply_paste`, not a loop over `place_block`, and cells whose chunk is
  not resident WAIT for it rather than being skipped.

Full notes: [docs/schematic-notes.md](docs/schematic-notes.md).

### Fluid flow (`src/fluids/`)
- Poured water flows and generated water does not; lava and acid are the same rules
  with their own numbers.
- A cell's state is the whole state - there is no flowing/settled block pair - and
  every depth has its own height, which is data rather than code.
- The driver is single-threaded: a wake that comes from a worker is POSTED and drained
  on the main thread, never applied where it was raised.

Full notes: [docs/fluids.md](docs/fluids.md).

### Mob behaviour (`src/core/mob_behavior*`)
- A mob is a combination of orthogonal axes — disposition, movement, group, reactions, hunting,
  territory, activity, needs — selected by `data/behaviors.json`, not a `behavior_type` enum. The
  second mob is a new combination of shared profiles, not a new class. `hunts` is the acquisition
  half: it takes a player it can see, where `disposition` only answers what a body may do once it
  has a target (the goblin waits to be hit; the zombie does not).
- `BehaviorPolicy::decide(profile, state)` is one pure function: no world, no scene, no RNG and no
  branch on a mob's name. It runs in the test binary, in a probe with a stub body and in a body in
  the world, and answers the same thing in all three — which is why the hot path has no per-mob
  if-chain.
- Loading is a transaction. Both files are staged, every profile validated, and every mob's
  `behavior` — stated in its own entry in `data/mobs.json`, beside its health and speed — resolved
  against the staged profiles before either registry is committed. A bad file leaves the last good
  configuration in force and names the profile or mob and the field.
- Every number defaults to the goblin's own constant in `goblin_config.hpp`, and
  `tests/test_mob_behavior.cpp` holds the two in step: a profile that states only its disposition is
  a wolf-shaped goblin, and a missing `behaviors.json` is still a goblin.
- Goblin equivalence is the bar. `probe_mob_behavior_trace.gd` pins the decision layer on the real
  body and the six probes the goblin already had are the other half. The one deliberate change is
  that a recovered body now stops fleeing (the old flag was set and never cleared); it has its own
  trace case.
- `data/behaviors.json` ships seven profiles but only `goblin` is bound to a body. The other six are
  assigned to a real `Goblin` by a probe (`_behavior`), which is what proves the axes before the
  models exist.

Full notes: [docs/mob-behavior.md](docs/mob-behavior.md).

### Testing & CI
- 948 test cases / 417,896 assertions, written with `CHECK`/`CHECK_FALSE` only: this
  build disables exceptions, so `REQUIRE` is a compile error.
- Move work off the frame before making it cheaper, and prove the move with a total:
  the phases must add up to the frame.
- A probe that runs for more than a few frames is a benchmark; a probe that edits the
  world must snapshot it first and then verify the write.
- The jobs: Linux and Windows builds, concurrency tests, the soak test, the benchmark
  check, the fuzzers, coverage, and the four static gates above.

Full notes: [docs/testing.md](docs/testing.md).

### Persistence & Format
- **Save format v3**: RLE-compressed with CRC32 checksum; atomic writes with `.tmp` → `.bak` →
  target pattern
- **Legacy support**: Handles v3 (CRC32), v2 (legacy RLE), and v1 (flat) transparently
- **Corrupted file recovery**: Attempts to load from `.bak` backup on CRC mismatch
- **Async background saves**: Dirty chunks are snapshotted and written on the thread pool;
  per-key generation + epoch gating ensures the newest state reaches disk
- **Sparse edit map persistence**: Replace whole-chunk snapshots with sparse edit map
  persistence for cross-version compatibility
- **Inventory persistence**: `user://chunks/inventory.bin` (`INVE` magic, version 1) written at
  `PlayerController::_exit_tree`

### Locking & Concurrency Fixes
- **8 deadlock classes resolved**: Self-deadlock in light propagation, shard lock ordering,
  `_locked` method contracts, and **recursive shared shard-lock acquisition** (Windows SRW locks
  block new shared acquisitions once a writer is queued on a shard, so re-acquiring a shard you
  already hold shared freezes the whole game). The recursive class was fixed with
  `queue_dirty_chunk_fast()` (dirty-queue under a caller-held lock) and `ShardLock::reset()`
  (release-then-re-acquire for periodic lock refreshes like the block raycast's all-shard lock)
- **Player light thread safety**: Fixed unlocked writes while BFS runs concurrently
- **Cross-chunk writer race**: Fixed vegetation cross-chunk block writes with proper exclusive
  locking
- **Mesh-build serialization**: `MeshBuildTask::execute` holds a shared 3×3×3 `lock_keys` over
  the center chunk + 26 neighbors for the whole data read, serializing the build against writers
  (block edits, light region recomputes) that mutate neighbor section palettes mid-build
- **Overlapping light removal**: Per-channel removal clears a channel only when the removed
  source emitted it and the cell's level is strictly below the source's; surviving channels are
  re-added so they refill the cleared region, and each (cell, channel) is cleared at most once
  so the BFS terminates with overlapping sources
- **Worker→simulation wake**: A generated chunk applies its saved edit map on the thread pool,
  which used to wake the fluid simulation directly (mutating a queue the main thread ticks) and
  surfaced later as heap corruption on a worker. `ChunkWorld` now carries a second listener for
  that path, and it posts (`FluidSim::post_block_changed`) instead of applying; the main thread
  drains the inbox at the top of `advance()`. See the fluid section for why the drain sits
  before the idle early-return

### Crash Reporting
- **Our own handler, installed before any class registers** (`debug/crash_dump.hpp`, wired in
  `register_types.cpp`): an unhandled exception writes `user://crashes/crash-<stamp>.txt` —
  exception code, read/write and address, the module and offset of the instruction pointer, the
  faulting thread's stack with a symbol per frame, the loaded modules, and our DLL's build time
  — then `crash-<stamp>.dmp` beside it, plus a `<stamp>-firstchance.txt` capped at 8 writes. The
  report is written before the dump because it is what can be read without a debugger, and the
  handler returns `EXCEPTION_CONTINUE_SEARCH` so the engine's own handler still runs. It exists
  because the process dies before the engine can print anything, so its log just stops
  mid-initialization
- **`dbghelp` and `/DEBUG:FULL` are linked on Windows** (`SConstruct`): a minidump of an
  optimized DLL with no symbols is a column of numbers
- **The proof fault is debug-build and env-armed only**: `ChunkManager::debug_crash_for_test()`
  exists under `DEBUG_ENABLED` and `crash_for_test()` answers false without
  `FARLANDS_CRASH_TEST=1`, because a synthetic crash in the player's crash folder sits beside
  the real ones. `probes/run_crash_probe.sh` runs it armed and prints what landed

### Collision & Physics
- **Binary-search AABB collision**: Custom voxel collision queries directly against chunk map
- **Multi-box collision support**: Non-full block shapes (stairs, slabs, walls, poles) have
  accurate multi-box collision detection
- **Step-up fix**: Tests player's full body AABB raised by step_height (old approach always
  failed)
- **Minecraft-accurate physics**: Fixed 20-tick/s simulation with vanilla jump/sprint/sneak
  ordering, removed 0.98 input scaling, proper sprint state machine with sticky flag and
  one-tick stale airborne, sneak multiplier only on ground
- **Move speed multiplier**: Adjustable player movement speed multiplier property
- **Fall damage**: `PlayerSim` accumulates fall distance from per-tick position deltas
  (including the collision-clipped landing segment — it must be added before the landing check
  or every fall loses its final stretch), and a landing past `SAFE_FALL_DISTANCE` (3 blocks)
  queues `floor(distance − 3)` half-hearts through the receiving damage window
  (`src/engine/player_damage.hpp`), drained by `consume_damage_events()`;
  `PlayerController` applies it to a clamped `health` property (0–20 half-hearts,
  `get_health`/`set_health` bindings) that `healthbar.cpp` renders; ascending doesn't accumulate
  and `reset()` (teleport/fly) clears everything
- **Receiving damage**: the arithmetic is a pure chain in `src/engine/player_damage.hpp`
  (difficulty → blocking → armor → resistance → protection → absorption, with the caps and the
  two bypass flags), and the state is `PlayerSim`: queued sources resolve against a per-tick
  hurt
  window (a full hit opens 20 ticks of resistance / 10 of feedback; a repeat inside the first
  half is resisted, or lands only its excess with no feedback). A registered full hit that has
  an attacker adds the base receiving knockback (`apply_knockback`: halve every axis, add the
  horizontal push along the hit's bearing and 0.4 up capped — the same numbers the native `Dummy`
  applies), pushed directly away from the attacker. Natural damage — a landing, a fire, a drown,
  a cactus — has no attacker to be shoved from and does not shove at all; it trips the screen
  tilt only. The window
  constants (`kHurtResistTime`/`kHurtResistWindow`/
  `kHurtAnimTime`) live beside the chain so the player and the dummy read one set. The node
  turns
  the drain into the game: `damaged(amount)` fires on every registered hit (the amount survives
  absorption, so a hit the yellow buffer fully ate still announces itself), a `difficulty`
  property (0-3, normal by default) seeds the chain's first stage, and the animation window
  leans the view — a 14° lean (`kHurtLeanMaxRadians`) traced by `sin(f^4·π)` over the window
  (`hurt_lean_angle`), so it is zero the instant the hit lands, peaks partway through and
  settles
  back, aimed back toward the hit (`hurt_lean_view`; toward the attacker, or a
  sideways roll for a fall/drown, whose bearing is the random side the node picked), sampled
  forward
  between sim ticks (`get_render_hurt_anim_ticks`) so it ramps at the render rate with no 20 Hz
  step and no one-tick delay (cosmetic: the aim ray comes from the player's yaw/pitch, so the
  crosshair never moves). The push direction rides the drain in `DamageEvents` (attacker flag +
  position) and the node snapshots it for the whole window
- **Continuous hazards**: `PlayerSim::apply_environmental_hazards` runs each tick before the
  queue is resolved and turns three world conditions into the same queued sources, so the hurt
  window paces the repeats rather than a separate timer. A head cell that is a full solid block
  (`CollisionResolver::is_suffocating_at` — `stops_bodies() && is_full_cube()`, so a liquid
  never
  counts) queues `Suffocate`; the breath meter drains while the **eye** cell is a liquid and
  refills at `AIR_REFILL_PER_TICK` otherwise, queueing `Drown` once it reaches zero (the eye is
  `position_.y + get_eye_height()`, so a body with only its feet wet breathes); and a body AABB
  overlapping a `contact_damage` block (`CollisionResolver::contact_damage_for_aabb`, the strict
  `AABB::intersects` over the box's cells) queues `Cactus` for the block's own half-hearts. The
  meter is exposed as `get_air_ticks()` / `MAX_AIR`, surfaced to the node as `get_air` /
  `get_max_air` and drawn by `airbar.cpp` as ten bubbles above the hotbar's right edge (the
  mirror
  of `healthbar.cpp`; hidden while the breath is full).
- **Death & respawn**: `set_health` reaching 0 triggers `die()` — sets a `dead_` flag that
  freezes `_process`/`_input` (no movement, look, break/place, hotbar), forces the mouse cursor
  visible via `update_mouse_mode()`, and emits `died`; `respawn()` restores full health,
  teleports to the `_ready`-captured spawn point (clearing fall state), emits `respawned`.
  `death_screen.cpp` shows a vanilla-style "You died!" + Respawn overlay on those signals;
  inventory is kept on death

### Code Quality & Hygiene
- **GDScript lint fixes**: Fixed extra closing parentheses in timer connections, renamed
  shadowed parameters (scale → scale_factor to avoid Control base class conflict, char → ch to
  avoid shadowing built-in function), resolved integer division warnings with explicit float
  division and int() casts, removed redundant int division casts, dropped unused variables, cast
  deserialized bindings to Key/MouseButton enums, renamed lambda locals to avoid shadowing
  Node.name
- **Documentation format**: Migrated roadmap from .txt to .md for proper markdown formatting and
  GitHub rendering
- **Single source of truth**: `data/block_definitions.json` for all block properties
- **Stable block-name storage**: `BlockRegistry::load_from_json` stores `bt.name` pointers into
  a static `std::deque<std::string>` (was `std::vector`, which dangled every previously-stored
  name on reallocation — late lookups like recipe resolution read freed memory and
  intermittently failed)
- **A 500-line cap now holds across the whole tree** (`scons sizecheck` + a CI step, warning at
  480): 36 files were over it — the largest `chunk_generator.hpp` at 888 — and each was split
  along responsibilities rather than by size, the original name keeping its subject while
  `<name>_<topic>.cpp` takes a piece, `<name>_internal.hpp` holds what two translation units
  share and `tests/<name>_test_support.hpp` holds shared fixtures. Two conventions came out of
  it that cost an afternoon each: a helper that was file-local (`static`, or in an anonymous
  namespace) has to become `inline` in a named namespace once two files use it, and a support
  header does not inherit the includer's `using namespace`, so it may need its own. The recipe,
  the phase history and every trap are in `docs/file_size_plan.md`
- **Source reorganization**: Split `mesh_manager.cpp` into worker/upload/rebuild/far/lifecycle
  TUs (shared `mesh_manager_internal.hpp`), `mesh_builder.cpp` (`mesh_builder_solid.cpp`), and
  `chunk_world.cpp` (`chunk_world_edits.cpp`, `chunk_world_persistence.cpp`). Moved
  render-facing types out of the `core/chunk_types.hpp` junk drawer:
  `ChunkRenderData`/`CachedFarChunkMesh`/`CompletedMesh` → `mesh/chunk_render_data.hpp`,
  `DirtyChunkEntry` → `mesh/mesh_queue.hpp`, `WorldRenderStats` →
  `render/world_render_stats.hpp`; relocated `texture_array_generator.hpp` to `render/`; deleted
  orphaned `.obj` artifacts
- **Removed old LOD system**: Deleted 2,435 lines of 2×2×2 group-mesh-merging code, replaced
  with per-chunk three-tier LOD with region merging
- **Removed experimental features**: Cloud layer system, lighting preset system (Main/Spooky),
  occluder boxes - all reverted or removed
- **Terrain simplification**: Removed complex biome systems (Tundra/Taiga/Savanna/StonePlateau)
  and experimental mountain/erosion systems in favor of the current 3-biome JSON-driven system
  (`data/biomes.json`: plains, hills, ocean — the 3×3 temperature×humidity grid maps land
  columns to the first two and the below-sea stage produces the third); domain warp retained for
  flowing terrain ridges
- **Dead code cleanup**: `is_occluder()` method defined but unused, legacy `mountain_scale`
  parameter in persistence (ignored), cave system disabled (`kCavesEnabled = false`)
- **Clang compatibility**: Fixed NSDMI compile error for nested structs
- **Repo cleanup**: Removed leaked `.lnk` shortcuts, orphaned `.import` files, added
  `.gitignore` rules
- **License**: Added GPL-3.0 license (repo was previously all-rights-reserved)
- **Shadow optimization**: Disabled sun shadow map (both terrain shaders are unshaded)

### Performance Optimizations
- **Vertex format optimization**: Fixed-point positions reduce quad cache memory usage,
  ARRAY_CUSTOM format for GPU compatibility
- **Chunk generation optimization**: Fill blocks for uniform chunks, chunk-level fast paths for
  chunks far from terrain surface
- **AO optimization**: Pass BlockRegistry by reference, use get_block_fast() for hot path,
  incremental AO tracking removes redundant passes
- **GDScript performance**: Gate queue_redraw() calls, throttle block outline raycast, skip
  per-frame redraw churn
- **First-person hand native**: the 1,214-line GDScript hand (now deleted) had the largest
  measured per-frame cost in normal play of the four porting candidates, and ran every frame in
  first person; its step
  measured **18.9 µs min / 19.1 µs median**, and the native `Viewmodel` reads **10.2-11.8 µs min
  across fifteen runs** (medians 10.8-12.4 in nine of eleven recorded, 13.3 and 15.9 under machine
  load), **1.6-1.9x** on the min,
  same scene and call count (`probes/probe_viewmodel_cost.gd`). The node, its `swung` signal,
  exports, methods and the probe-read members are unchanged; `Main.tscn` carries
  `type="Viewmodel"`
- **Shader-effect overlay native**: the 745-line GDScript overlay (now deleted) ran every frame
  in the HUD whether any effect was on or not; its step measured **8.53 us min / 8.65 us median**
  with the stack off and **11.71 / 11.75 us** with CRT, Phosphor and Camera Jitter on. The native
  `ShaderOverlay` reads **1.41-1.53 / 1.42-1.56 us** off and **3.13-3.38 / 3.16-3.38 us** on in
  seven runs (**5.6-6.0x** and **3.5-3.7x** on the min), same scene and call count
  (`probes/probe_shader_overlay_cost.gd`); the API, the `HUD/ShaderOverlay` node and the six
  pass layers are unchanged, `Main.tscn` carries `type="ShaderOverlay"`. `probe_shader_overlay.gd`
  holds the registry and every layer kind, and `probe_shader_overlay_pixels.gd` hashes a fixed
  320x180 card through the `invert` pass (same bytes as the script: off 3829449955, on 1643565604)
- **Cloud layer native**: the 414-line GDScript cloud volume (now deleted) generated three
  512x512 masks, their threshold sorts and greedy meshes at startup. `probes/probe_cloud_boot.gd`
  times one layer's stages (579.0 ms: values 300.3, greedy mesh 127.4), while
  `probes/probe_cloud_ready.gd` measures the real three-layer `_ready` -> attach: **1,246-1,252 ms**
  with the script (measured before its deletion) and **135.4-135.9 ms** native (**9.2x**). The native node
  (`src/godot_bindings/cloud_layer.cpp`, `cloud_layer_generation.cpp` and
  `cloud_layer_mesh.cpp`) reads 171.6-176.0 ms for the one-layer stages (values 6.5-6.8, mesh
  26.4-27.2), and every layer, mask, mesh and texture hash matches the script's recorded bytes.
  The boot probe's base hashes are unchanged (`values=2413463503 mask=1239665756
  verts=3025404319 colors=2720201534 normals=2927097694 indices=175101349`); the frame body
  (tile snap, wind, day/night tint) fell from **1.74 / 1.77 us** min/median to
  **1.24-1.25 / 1.24-1.26 us** in the same 2,000-call x 5-round scene
  (`probes/probe_cloud_cost.gd`). `probes/probe_cloud_shot.gd` renders a fixed 640x360 camera
  and hashes the frame; it is **3581239315** for both the script and the native node. The node,
  properties, setters and probe methods are unchanged,
  `Main.tscn` carries `type="CloudLayer"`, and generation still runs on one thread; that thread
  now fills plain vectors and the main thread builds the `ImageTexture` and `ArrayMesh`.
- **Hotbar native**: the 537-line GDScript HUD bar (now deleted) was the largest
  remaining self-contained per-frame script. Its `_process` measured **5.42 us min / 5.45 us
  median** in the real `Main.tscn` with the real `PlayerController`; the native `Hotbar` reads
  **1.38 / 1.39 us** in the same scene and call count, a **3.9x** frame-body saving
  (`probes/probe_hotbar_cost.gd`, 1.26-1.41 us min across runs). The drawn panel is
  byte-identical: `probes/probe_hotbar_shot.gd` hashes the fixed 364x44 panel at 1,280x720 and
  GUI scale 2 at **3846896669** for the script and the native node alike, with the icon
  renderer removed and the block-texture fallback pinned; the held-name band above it is hashed separately at
  **2606350468**. `probes/probe_hotbar_input.gd` pushes real wheel events and real Q,
  echo-Q and Ctrl+Q through `_input`; it checks the wrap, the one-unit/whole-stack drop, the
  echo guard and all three UI guards. `probes/probe_drop_icon.gd` and
  `probes/probe_drop_swing.gd` call `_drop_selected` directly and cover the whole-icon clone,
  the thrown-empty slot that must not shatter, the spent-stack shatter and the full punch.
  `Main.tscn` carries `type="Hotbar"`; the properties, probe fields (`_thrown`, `_shards`,
  `_last_ids`, `_last_counts`, `_slot_pop`, `_name_text`, `_name_time`, `_last_selected`),
  `_drop_selected`, `_slot_icon_rect`, `_panel_rect`, `_announce_selection` and the
  `item_swapped` connection are unchanged. `BlockIconArt` and `ItemNames` are the same static
  scripts. The shatter and the whole-icon throw are the native `UIShatter` and `UIIconThrow`
  (`src/godot_bindings/ui_shatter.cpp`, `src/godot_bindings/ui_icon_throw.cpp`) the two GDScript RefCounted helpers became, handed
  the same pixels, rects and CanvasItem: the hotbar, the healthbar and the crafting grid all
  burst through the native class now, so the two GDScript files
  are gone. The interface's 9-slice art (`UIArt`) followed the same route in the round after:
  the tooltips, the wand menu's tabs and the liquid lab's panel and controls call the native
  statics, and the script is gone too — which also un-parsed the liquid lab's own script, whose
  `const UIArt := preload(<the script>)` had come to shadow the native class, so the Tools page's
  Liquid Lab button did nothing at all. The split is `hotbar.cpp` (bindings, frame
  body, redraw gate, input, drop), `hotbar_draw.cpp` (drawing) and `hotbar_internal.hpp` (shared
  geometry/clock constants).
- **Mob lights native**: the 344-line torch gather script (now deleted) walked
  the carrier list, tested a nine-block sphere against the camera frustum and handed the nearest
  four DRAWN hand positions to `ChunkManager.set_entity_lights`. On 100 goblins with exactly 25
  torch carriers (the spawn roll cleared so the count is fixed) a paired probe measured the
  GDScript gather at **74.97-79.04 us** and its `_process` at **65.68-70.18 us**; native
  `MobLights` reads **24.49-24.84 us** and **32.00-32.55 us**, **3.0-3.2x** and **2.0-2.2x**,
  same camera and bodies. With 49 carriers (the probe's random offhand roll left in) the same pair
  read 118.30 / 97.85 us script and 39.10 / 46.41 us native, so the ratio survives the carrier
  count. A 600-step paired run covered the initial set, a body added after the first rebuild, a
  late main-hand carrier, a body removed from the tree, the empty set (exactly one empty push,
  then no push) and the restored set; `_last_positions`, `_last_ids`, `frustum_pass`,
  `frustum_seen` and `_pushed` matched at every step. `probes/probe_mob_lights.gd` keeps the
  checks (the restored set's nearest four are checked by id and position) and prices the
  native node; its own post-checks reading across runs was
  **25.6-38.0 us** gather and **34.0-42.1 us** process, so the paired A/B is the speedup and the
  probe reading is a sanity check. `Main.tscn` carries `type="MobLights"`; the script's properties
  (`process_usec`, `process_frames`, `push_usec`, `frustum_pass`, `frustum_seen`, `_last_positions`,
  `_last_ids`, `_pushed`) and the `_process_lights`/`_rebuild_bodies`/`_refresh_carriers`/
  `_light_in_frustum`/`_hand_id`/`_remember`/`_send` methods are unchanged. The split is
  `mob_lights.cpp` (bindings, ready, 120 Hz gate), `mob_lights_gather.cpp` (carrier cache, frustum,
  nearest four, push) and `mob_lights.hpp`. Two script costs are gone: `has_method` is skipped for
  a native `Goblin` (the methods are bound), and the four results are shifted in fixed arrays
  rather than through three `Packed*::insert` engine calls per candidate.
- **Mob crowd native**: the 489-line crowd node (now deleted) solved every registered body's
  mutual push on a 20 Hz physics frame, ranked the awake cutoff, polled the player's look and
  dropped items once for the whole crowd, handed out eight wake slots a frame and dispatched the
  native `MobSleep` policy. The native `MobCrowd` keeps the class name, `register`/`unregister`,
  `push_tick`/`poll_tick`, the `note_*` calls, `take_wake_slot`, the property names and the
  signal timing. On 97 goblins in the same settled world the paired tier probe read script
  **5.8 us** a frame and **1,519 us/s** in the solve against native **1.7-1.9 us** and **441-476 us/s**
  (**3.0-3.4x**), with `sleep_us_frame` **1.5 -> 0.9-1.0 us**; `physics_ms` is **0.60-0.67**, within
  noise, at the same
  20 Hz cadence and asleep counts. `probes/probe_mob_crowd.gd` pins the exact 10-body solve
  against `Bodies.push_pairs`, the parked-body skip, unregister, the wake budget and the shared
  poll; `probe_goblin_swarm -- --support` passes on both arms (97/97 recorded; native spawns 87/87 and
  70/70), and
  `probe_mob_push` passes. `Main.tscn` carries `type="MobCrowd"`. The split is `mob_crowd.cpp`
  (bindings, lifecycle, registration, sleep dispatch, poll), `mob_crowd_solve.cpp` (push/solve)
  and `mob_crowd.hpp`.
- **Mesh queue optimization**: O(1) mesh-queue removes, bounded lock_keys instead of whole-map
  locks
- **Off-screen meshing starvation fix**: the dirty mesh queue was one heap ordered
  `urgent > in_frustum > dist_sq`. During streaming the queue is permanently saturated (every
  install dirties itself and its neighbours, several times what the 16/frame active budget
  drains), so an unbounded view-first tier meant a chunk that was merely off-screen never
  reached the front at all — it stayed un-meshed until the player turned round, at which point
  it jumped the queue and appeared ("forgets to mesh stuff until you look at it"). Now two heaps
  (visible / everything else), the visible pass getting `max_rebuilds - reserve`, its unspent
  share handed to the other heap, and `max_rebuilds/4` reserved for distance-ordered work every
  frame. A frame with nothing visible still spends the full budget; an entry that comes into
  view moves back into the visible heap on its next pop; with no frustum fed (benchmarks, tools)
  no reserve applies. `tests/test_mesh_queue.cpp` pins all four
- **LOD rescan walks the shell, not the box**: the transition-band rescan tested
  `max(|dx|,|dy|,|dz|) in [tier-1, tier+1]` cell by cell over the enclosing box — ~1.7M
  iterations per tier per frame to reach ~100k band cells — which was most of the
  `dirty_mesh_queue` phase's cost (avg 1-4.7 ms, max 157 ms). `for_each_shell_cell`
  (`src/mesh/lod_shell.hpp`) visits the band directly, with `tests/test_lod_shell.cpp` pinning
  the visited set against the old box filter
- **Mesh budget does NOT scale with the backlog** (tried, reverted): raising the rebuild count
  4× when the queue is deep drained the queue sooner but took `dirty_mesh_queue` from a ~1.0 ms
  to ~2.7 ms median in a live session, because each rebuild is 7 chunk lookups plus a 64-chunk
  walk per far region — all main-thread, against a map that already has a writer convoy. The
  same chunks arrive in the same order, only sooner
- **Generator buffer reuse**: Reuse generation buffers to reduce allocations
- **Shader fog gating**: Gate sun-scatter/haze math behind fog check for performance
- **LOD solid cache fix**: Fix O(stride²) solid_cache population in LOD mesh builder, stores
  BlockID instead of bool
- **Light propagation optimization**: Offload to worker threads with fast-path atomic check,
  poll results on main thread
- **Sub-chunk dirty tracking**: Fine-grained invalidation instead of full-chunk rebuilds
- **Batched edit persistence**: a paste and the fluid sink both persist a chunk's cells through
  `ChunkWorld::add_block_edits` — one edit-map lock, one chunk lookup, one dirty mark and one
  hash-table reserve for the run instead of one of each per BLOCK (the per-cell form was paying
  three mutex acquisitions and two hash lookups per block on a build with hundreds of thousands
  of cells). It deliberately does NOT notify the edit listener, so the caller picks the cells
  worth waking: `apply_paste` computes that where the chunk is already in hand
  (`paste_cell_needs_fluid_wake` — the written cell became or stopped being a fluid, or a
  face-neighbour is one, which is the simulation's own `notify_block_changed` filter answered
  from the chunk array rather than through a world read), and wakes them once every write band
  is released. Undo goes through the same `apply_paste`, so it gets both halves. **A face
  neighbour has to be read with the `_fast` accessor** (`get_block_world_fast`), not the locking
  one, because the predicate runs while the caller holds the 3×3×3 exclusive band and a
  neighbour is at most one chunk out — so its shard is one the caller already owns, and a shared
  lock on it is a deadlock, not a slow path. A paste that spans chunks always has cells on a
  face, so the locking form hangs every large paste; the debug lock-order checker now reports it

## Technical Details

### Locking Hierarchy
- 64 shards, each with `shared_mutex` + `unordered_map`
- Hash: `key % 64`
- Lock types: `ShardLock` (shared), `ExclusiveShardLock` (exclusive)
- Single-chunk accessors lock only their own shard
- Batch methods lock all relevant shards in ascending order to avoid deadlock
- `_locked` methods: Caller MUST already hold exclusive lock, uses `_fast` accessors only
- Auto-locking methods: Acquire their own shared locks — MUST NOT be called under exclusive
  lock. This is the same non-recursive rule as the bullet below but from the other side, and its
  failure mode is worse: an exclusive holder calling one never returns, so there is no stack, no
  report and no log line, just a window that stopped responding. Every exclusive lock now tells
  the checker which shards it holds (`LOCK_ORDER_ACQUIRE_EX`), and every locking read asks first
  (`LOCK_ORDER_REQUIRE_SHARED`, in `get_block_world`, `get_chunk_data`, `get_chunk_render_data`,
  `has_loaded_chunk`, `is_block_solid`, `contains`, `pin_chunk`, `unpin_chunk`, and the
  `lock_chunk`/`lock_keys`/`lock_all` factories), so a debug build names the accessor, the shard
  and the fix instead of hanging — the check has to run BEFORE the lock is taken, since after it
  there is nothing left to print with. `_fast` is the answer inside such a scope, and
  `tests/test_chunk_map.cpp` pins that it reads a neighbouring chunk correctly under the band
- Recursive shared acquisition is forbidden: never re-acquire a shard you already hold shared
  (e.g. calling `queue_dirty_chunk` inside a `lock_keys` scope, or building a fresh `lock_all()`
  while one is alive). Use `queue_dirty_chunk_fast()` / `get_chunk_render_data_fast()` and
  `ShardLock::reset()` before re-locking. Windows SRW blocks new shared acquisitions once a
  writer is queued, turning the recursion into a hard deadlock

### Targeted Shard Locking Usage
- `propagate_block_light_region()` — 27 keys (3×3×3 neighborhood)
- `place_block` — 27 keys (3×3×3 center)
- `light_propagate_add` / `light_propagate_remove` — origin 3×3×3 + each seed node's 3×3×3
  (deduplicated)
- `update_block_light_incremental` — 54 keys (origin + center 3×3×3)
- `PlayerLight::update` — vector of up to 54 keys (old+new chunk 3×3×3)
- `MeshBuildTask::execute` — 27 keys (center + 26 neighbors), **shared** `lock_keys` held for
  the whole data read
- `ChunkFluidWorld::read_window` — up to 8 keys (an 11×11×3 window spans at most 2 chunks per
  axis), passed as **array + count**
- **`lock_keys` has two forms and they are not interchangeable**: the array template locks its
  whole extent (`lock_keys(uint64_t[8])` takes all 8 shards), while `lock_keys(keys, count)`
  locks only what was filled. A caller that fills part of a fixed array — the fluid window fills
  1 to 8 slots — must pass the count: the array form reads the untouched slots (undefined
  values) and takes shards nothing asked for, which the analyzer reports as "argument is an
  uninitialised value"

### LOD System Details
- Three tiers: full detail → mid stride/detail reduction → far tier with its own detail level
- Per-tier stride-1 "skirt" rings at each LOD transition prevent T-junction cracks
- Cap of 512 LOD remeshes/frame
- Far-region rebuilds debounced (250 ms)

### Save Format v3
- Header: `[width:u32][height:u32][depth:u32][version:u32=3][crc32:u32]`
- Body: RLE-compressed block data
- CRC32 verified on load; corrupted files rejected
- Atomic write pattern: `.tmp` → `.bak` → target

## Notes
- For current architecture details, see [ARCHITECTURE.md](ARCHITECTURE.md)
- For build and running instructions, see [README.md](README.md)
- For project roadmap, see [roadmap.md](roadmap.md)
