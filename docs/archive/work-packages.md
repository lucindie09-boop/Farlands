# Work packages: the conversion away from Godot types

The plan this tree is being converted under: 21 packages in three waves, at most 7 agents running
at once. It lives here rather than in a chat so a new session can pick it up from the repository.

Wave 0 is done (see the end). Wave 1 starts after Wave 0's merge, which has happened.

## Why the cap is 7 and not 20

- **Review is the bottleneck.** Review has caught 21 missed accessor sites and an unsized `Array`
  in this tree. Every package needs a read of its diff, and more than about seven merges in a wave
  stops being readable.
- **Builds are heavy.** The extension build hit a locked-DLL false success on this machine once
  already.
- **One shared header.** `src/core/base_types.hpp` is the hub; a wave that needs a new type in it
  waits for the gift package to land first.

## Ground rules

- **Parallel edits, one build.** Agents edit disjoint files; the build is the only serial step and
  it runs once, by the orchestrator, after the wave. Agents get: no `scons`, no `bin/run_tests`, no
  Godot run, no git command. A `probes/` script may run only while no `scons` is running (the
  engine holds the extension DLL). See [AGENTS.md](../../AGENTS.md#working-with-subagents).
- **One owner per file.** The package lists do not overlap. Off limits to agents: `base_types.hpp`
  (frozen after F1), `SConstruct`, `tools/check_engine_free.py`, the count lines in `AGENTS.md` /
  `ARCHITECTURE.md` / `README.md` / `CONTRIBUTING.md`, and `voxel_engine_controller.*` (498/500
  lines, E3 only). The orchestrator runs `check_docs.py --fix` once per merge.
- **Definition of done for every package:** plain `scons` (not only `scons test`) when it touches an
  extension-only file; `scons test`; all gates; `probes/run_baseline.sh` (benchmark `--check`, and
  the worldgen digest before and after -- the constant it compares against is stale, see
  [the baseline digest](#the-baseline-digest-no-longer-reproduces-on-this-machine)); no file over 500
  lines; the agent reports files
  changed, gates run and the coupled-file delta; a fresh reviewer agent reads the diff with no
  context from the author before merge.
- **Convert at the boundary.** The bindings convert Godot types to the core types at the edges
  (`src/godot_bindings/convert.hpp`), and no stored Godot types remain in converted files.
- **Reclassify, don't zero.** Some files are inherently Godot-facing adapters (textures, sky,
  materials). The target is that all Godot includes live behind the adapter layer, not that every
  file is Godot-free.

## Wave 1: bulk conversion (7 packages)

| ID | Scope | Risk |
|---|---|---|
| E1 | Physics: `collision_resolver*`, `entity_push`, `player_controller*`, `player_damage` (7 files) | High: must stay byte-identical, so use the play-session tests |
| E2 | Item bodies: `item_body_*`, `item_pair_*` (5 files) | Medium |
| W1 | Persistence and file access: `chunk_world.hpp`, `chunk_world_persistence`, `terrain_cache*` | Medium, uses F2's `platform.hpp` |
| W2 | Streaming and editing: `world_updater*`, `block_editor*`, `day_night_cycle`, `player_light` | Low, mostly transitive includes |
| M1 | Mesh CPU side: `mesh_types.hpp`, `mesh_manager_worker`, `mesh_manager_pending`, `mesh_manager_region_spike`, moving the packed arrays to raw byte vectors | Medium, feeds the surface streams |
| R1 | Split `render/` (12 files) into pure logic (texture pixel packing, emissive, sky and day maths) and adapters moved under `godot_bindings/` | Medium |
| M2 | The render handle swap: `ChunkRenderData` and the mesh_manager files not owned by M1, plus `chunk_world_edits`. A compile-driven type change | High: gated on the baseline, `no_live_handles()` and a visual check |

## Wave 1, done (2026-12-08)

Six packages edited in parallel across disjoint files, built once, integrated here. M2 still to come.

| ID | Result |
|---|---|
| E1 | `collision_resolver_internal.hpp` is engine-free (`chunk_keys_for_box` takes `farlands::Vec3`); both resolver TUs build their padded key sets from the same float expressions, so the key set is unchanged. The public headers stay Godot-typed: `voxel_engine_controller.hpp`, `godot_bindings/player_controller*`, `mob_body`, `bodies`, `dummy` and the tests include them, and the controller is E3's. Finding for that commit: `farlands::Aabb::intersects` is INCLUSIVE at the boundary while `godot::AABB::intersects` is strict, and `contact_damage_for_aabb_fast` relies on the strict form -- a mechanical swap would silently change contact damage. |
| E2 | Both solvers compute in `farlands::` types; `item_pair_solver`'s private `Contact`/`Guard` vectors and `item_inertia_xform` gained core-typed forms. `item_body_state.hpp` stays the boundary `chunk_manager_item_physics.cpp` fills. `godot::Quaternion` is kept for the rotation product only: `base_types.hpp`'s `Quat` has no product and no `normalized()`. |
| W1 | `chunk_world_persistence.cpp` and `terrain_cache_write.cpp` are engine-free; every read, write, rename, stat and listing goes through `core/platform.hpp`. `chunk_world.hpp` lost five unused godot includes and keeps only `godot::Node`. Two deliberate deltas: a truncated `world.meta` now returns false, and `list_directory` also returns directory names (no path creates one with a matching suffix). Still engine-side in `terrain_cache.cpp`: the shared per-pack handle and `get_modified_time`, because `Platform` has no range read and its Godot `stat().mtime_unix` is 0. A `read_range` would finish it. |
| W2 | Seven TUs lost a dead `using namespace godot`; `block_editor_raycast.cpp`'s slab test and DDA run in `farlands::Vec3` with one convert at each end. `world_updater.hpp`, `block_editor.hpp`, `day_night_cycle.hpp` and `player_light.hpp` keep their API for the controller and R1's `environment_controller`. |
| M1 | `src/mesh/mesh_streams.hpp` (engine-free): `ChunkSurfaceStreams` holds the four streams as `std::vector<uint8_t>` plus `uint32_t` indices, sizes every stride from `render::kChunkStreamStrides` with a static_assert pinning them to `kChunkVertexBytes`, and produces a `render::SurfaceView`. `mesh_manager_worker.cpp` packs through it. The packed-array switch in `mesh_types.hpp`/`ChunkRenderData` is M2's. |
| R1 | Four new engine-free units in `src/render/`: `sky_math.hpp` (palette + `lerp_rgb`), `fog_math.hpp` (`fog_end`/`fog_scatter`), `texture_array_pixels.hpp` (checker/black RGBA8), `texture_array_names.hpp` (the layer-order walk). `sky_controller`, `fog_controller` and both texture-array generators are thin adapters over them. The physical move into `godot_bindings/` waits on E3: the controller, `chunk_manager*` and `mesh_manager*` include these paths. |

`godot_bindings/convert.hpp` had never been compiled -- F1 added it and nothing included it until now.
The first build found it written against a `Basis` with public `x/y/z` columns and `get_rotation()`; this
godot-cpp stores the basis transposed in `rows` and offers `get_column`, `get_rotation_quaternion`,
`Basis::from_scale`. It is fixed against the real API, and `to_godot(Transform)` now builds
`rotation * from_scale(scale)`, which is the engine's basis order.

Proof: plain `scons`, `scons test`, 948 cases / 2,251,656 assertions, all five gates but `docscheck` (the
seven pre-existing cardguide citations from an uncommitted texture move), and `probes/run_baseline.sh`
-- digest `5008077255956043704`, benchmark within baseline.

## M2, done (2026-12-08)

The chunk render path is on the seam. `ChunkRenderData` holds a `render::MeshHandle` and a
`render::DrawableHandle` instead of two RIDs, and every engine call that made, filled, positioned,
culled, hid or freed them now goes through `render::installed_device()`
(`create_mesh`/`clear_mesh`/`set_mesh_bounds`/`add_surface`/`set_surface_material`/`create_drawable`/
`set_drawable_mesh`/`set_drawable_transform`/`set_drawable_bounds`/`set_drawable_visible`/
`set_drawable_cast_shadows`/`destroy_mesh`/`destroy_drawable`). `PackedBuiltMeshData` is gone: a built
chunk is `ChunkSurfaceStreams` (M1) the whole way to `add_surface`, and `mesh_types.hpp` is engine-free.

Four things worth knowing:

- **The far-region path stays on RIDs and direct RenderingServer calls.** Its surface upload runs in
  `thread_pool->fire_and_forget`, and `GodotRenderDevice` is frame-thread-only (`check_thread()`). Moving
  it is R2, gated on measurement, so `mesh_manager_region_upload.cpp` keeps a local `engine_surface()`
  adapter that turns the streams back into engine arrays at the worker's boundary.
- **Materials cross the seam opaquely.** `RenderDevice::register_material(const void*)` is non-pure
  (default `kInvalidMaterial`, so the stub needs nothing); `GodotRenderDevice` reads the pointer as a
  `const godot::RID*`. That keeps `mesh/` free of `godot_bindings/`.
- **`release_mesh_resources` takes two frees**, because a mesh and its instance are now different handle
  types. Its tests use distinct local types so a return to one free function stops compiling.
- **Scenario membership belongs to the device.** `GodotRenderDevice::set_scenario` re-points every live
  drawable, so `ChunkManager::_enter_tree` keeps no loop over the chunk map and `set_chunk_scenario`
  collapses to "point the device at this world, show the chunk". The `drawable_rid()` bridge is left in
  the adapter, unused by the chunk path.

Proof: plain `scons`, `scons test`, 948 cases / 2,251,656 assertions, the five gates but `docscheck` (the
same seven pre-existing cardguide citations), `scons` sizecheck clean at 800 files, and
`probes/run_baseline.sh` -- digest `5008077255956043704`, benchmark within baseline. Not proven: anything
about how the chunks look, and `no_live_handles()` at shutdown -- both need a run in the editor.

## Wave 2, done (2026-12-08)

Four packages rewritten in parallel across disjoint files, then X1 and R2 by the orchestrator
because both own `mesh_manager.hpp`, built once.

| ID | Result |
|---|---|
| E3 | Three conversions and four refusals. `create_thread_pool` reads `FARLANDS_WORKER_COUNT` through `core/platform.hpp` (the `NOLINTNEXTLINE(concurrency-mt-unsafe)` is gone); `update_frustum` converts planes with `convert::to_farlands`; `preview_schematic`'s sampling stride and cell count now come from one function instead of a counting loop beside the fill loop. Refused, with reasons: the controller header is the GDScript adapter (`chunk_manager*` and `player_controller*` consume its `Dictionary`/`Vector3`/`Plane` accessors); `voxel_engine_config.cpp` reads `res://` through `FileAccess` because a `.pck` has no disk path; `voxel_engine_paste.cpp`'s nearest-first ordering needs a key codec `core/chunk_coords.hpp` does not have (`core/chunk_map.hpp` includes `godot::Vector3`); `voxel_engine_report.cpp` and `voxel_engine_lod_grid.cpp` hold no godot-typed computation. |
| L1 | The LOD grid draws through the seam: no `RenderingServer` call is left in `src/lod`. Its surface is not a chunk's, so `render_device.hpp` gained the honestly different layout (`kLod*`, 44 bytes per vertex -- 12 position, 16 float colour, 8 UV, 8 UV2, no index buffer), `make_lod_surface`, `AttributeUsage::kUv2`, `AttributeFormat::kFloat32x4`, and `SurfaceView::compress_attributes` (false for LOD, true for chunks, so the chunk upload is byte-for-byte what it was). The float colour exists so `shade`/`mix` interpolate instead of banding; the shader's contract is unchanged (`COLOR.rgb` shade, `COLOR.a` mix), which is what `test_lod_shader_depth` now pins at the four pushes. The array building moved to `render_device_godot_surface.*` to keep the device under the cap (377 lines). |
| X1 | `core/world_cull.hpp` is engine-free: `farlands::Aabb`/`Vec3`/`Vec2`, no godot include, so the two parity tests (`test_world_bend`, `test_world_horizon`) and `tests/world_effect_warp.hpp` now build the shader's arithmetic on the same core types culling uses -- still 980 cases, so the numbers agree to the bit. `ChunkRenderData::cull_growth` and `FarRegionRenderData::cull_growth` are `farlands::Vec2`, `cull_for` returns `farlands::Aabb`, and the engine boxes are converted once at `cull_apply_drawable`/`refresh_world_cull_region`. `device_bounds` takes either box so the call sites did not have to move. |
| U3 | Three engine-free units with tests: `ui/inventory_layout.hpp` (slot grid and crafting geometry, hit tests with `Rect2::has_point`'s edges, atlas cells, debris union), `ui/craft_cells.hpp` (the click rules both crafting surfaces had written twice: pick up, place, merge with the clamped cell, half-rounded-up, swap, and the "nothing moved" answers), `ui/debug_readout.hpp` (day-clock minutes with the midnight wrap, whole percents). `inventory_internal.hpp` now aliases the atlas constants so they exist once; `inventory_slots`, `inventory_craft`, `crafting_table_menu_craft` and `debug_screen_readings` are adapters over them. Left in the nodes: anything that writes through `set_slot`/the player controller, the recipe lookup, the table's own art geometry, and the title screen (its layout is measured off the font and the nodes it positions). |
| R2 | The far-region upload runs on the frame thread through the device: `queue_far_region_upload` now only queues streams and two material RIDs, and `process_completed_region_uploads` creates the mesh, adds the surfaces, sets the materials and swaps it in -- so `publish_retries` (a thirty-frame wait for the server to apply a worker's command) and `engine_surface()` are gone, and `RenderingServer` is out of the region path. `FarRegionRenderData` holds a `render::MeshHandle` and a `render::DrawableHandle`, `cull_apply(RID)` is deleted, `wait_for_region_uploads`/`in_flight`/`idle_cv` went with the worker (a queued build owns no GPU resource, so shutdown just drops the queue). Its one loose end -- frame time bounded by a count alone -- is closed by `9b8abf8a`, below. |
| P1 | `tests/test_pipeline_headless.cpp` drives generate -> light -> mesh -> `ChunkSurfaceStreams` -> `render::RecordingRenderDevice` with no Godot in the link, asserts structure only (27 chunks, surfaces >= chunks with geometry, bytes == vertices*24 + indices*4, stream strides, stub counters, `no_live_handles()`), and prints the numbers. Measured here: 27 chunks in 102.6 ms (263 chunks/s), 552,960 vertices, 829,440 indices, 16,588,800 stream bytes; generate 3.1 ms, light 0.0 ms, mesh+pack 99.4 ms, upload 0.1 ms. The mesh builder is the pipeline; upload against the stub is free by construction. |

The `9b8abf8a` follow-up to R2. The upload ran on the frame thread but only a count bounded it, and the
comment at the top of `mesh_manager_region_upload.cpp` claimed a deadline that did not exist.
`process_completed_region_uploads(epoch, max_uploads, budget_ms)` now takes a wall-clock ceiling from the
caller and checks elapsed time before taking the next completion, exactly as the chunk loop does;
`process_completed_region_meshes` passes `kFarRegionUploadBudgetMs` (1.0 ms, `mesh_manager_internal.hpp`),
so uploads and builds share one ceiling, and a completion left on the queue keeps its `pending_uploads`
entry. The same commit made `CachedFarChunkMesh` take `completed.mesh_data`/`water_mesh_data` by
`std::move`: the completion had been duplicating every chunk's whole mesh on the frame thread for streams
nothing read afterwards.

Proof: plain `scons`, `scons test`, 980 cases / 2,251,656 assertions, the five gates but `docscheck` (the same
seven pre-existing cardguide citations), 809 C++ files none above 500 lines, and `probes/run_baseline.sh`
-- digest `5008077255956043704` as recorded then, benchmark within baseline.

Not proven: the region upload's real cost, because it is now frame time and the only harness that
would show it is the game (P1 measures the chunk path against the stub), and whether the 1 ms ceiling
actually bites on a frame that has a region backlog; and anything about how the far field, the cull boxes
or the LOD tiles look -- all of that needs a run in the editor.

### The baseline digest no longer reproduces on this machine

`probes/run_baseline.sh` prints `4624910998774373393` and fails against the constant
`5008077255956043704` that Wave 1, M2 and Wave 2 were recorded with. No source in the tree produces the
old number: reverting `40ad1eba`'s `Image` constructors, then its settings-row read, and rebuilding
reproduced `4624910998774373393` every time. Terrain did not move (`ground y range 248..381` in both
runs, about 625 transect columns each); what differs is the set of surface block ids -- 6 distinct
before, 30 now -- which is the block mix decided by `user://` save and settings state, not by the tree.
So the expected constant is stale relative to this machine's user data, and the probe is not
machine-independent once a save exists. The check that still holds is the digest a change prints before
against the one it prints after: for the region-budget commit `9b8abf8a` those are identical.

## Wave 2: the hub and the proof (6 packages)

| ID | Scope |
|---|---|
| E3 | Engine hub: `voxel_engine_controller*`, config, paste, schematic, report |
| L1 | `lod_grid*` behind the device (its surface format differs from chunks) |
| X1 | `world_cull.hpp` plus mesh_manager's stored `cull_growth` and boxes |
| U3 | Inventory, crafting, title and debug screen logic into `src/ui/` |
| R2 | Region upload moved to the frame thread, measured against the benchmark |
| P1 | Headless pipeline run (generate, light, mesh, upload to the stub) with throughput numbers |

## Wave 3

V1: a standalone Vulkan window that draws the engine's own chunk data with no Godot in the link, then a
short decision memo with the measured costs. V1's goal is to prove the core's data is drawable through
a second renderer, and to price what replacing Godot costs.

Most of what it needs already exists:

- **Chunk data.** `tests/test_pipeline_headless.cpp` already drives generate -> light -> mesh ->
  `ChunkSurfaceStreams` with no Godot in the link (P1).
- **Device interface.** `render::RenderDevice` takes plain bytes; the chunk surface is four streams at 24
  bytes per vertex, and the layout constants are in `render/render_device.hpp`.
- **Texture.** `render/texture_array_pixels.hpp` has an engine-free checker texture, so the first window
  needs no PNG decoder.
- **Build pattern.** The `tools/*` programs link `shared_objects` with no Godot; V1 follows them.

**The trap, as a constraint:** `SConstruct` globs `src/*/*.cpp` into the extension, so a Vulkan backend
under `src/` would break the Godot build. V1 lives under `src/client/` and is named only in its own
`Program()`.

**The split**, done only after the orchestrator writes the shared interface header first:

| Part | Scope |
|---|---|
| A | Vulkan context, swapchain and frame timer |
| B | `VulkanRenderDevice`, a `render::RenderDevice` implementation |
| C | Shaders and texture upload: the GLSL decodes the four streams as position `float3`, light `unorm8x4`, material `unorm8x4` (texture, ao, normal, emissive), uv `half2` -- `kChunkStreamFormats` in `render/render_device.hpp` names those four and the order they arrive in |
| D | Scene driver: chunks, a fly camera, no culling |

**Window: GLFW 3.4 for V1.** `glfwCreateWindowSurface` and `glfwGetRequiredInstanceExtensions` are the
whole surface story, it is one small dependency to ship, and no event or audio layer has to be designed
before the seam is priced. SDL3 remains the better permanent platform layer -- it also covers the audio
and input the adapter layer carries -- and the decision memo revisits that with V1's numbers.

**The memo's replacement list**, costed against what V1 actually took: the 64k-line adapter layer, the 29
shaders (26 in `assets/shaders`, 2,664 lines across those 26, plus 3 in `probes/`), audio, input and the
scene tree.

## Wave 3, V1 done (2026-12-08)

`src/client/` builds `bin/vulkan_v1.exe` against the installed Vulkan SDK (1.4.363.1: headers,
`vulkan-1.lib`, `glslc`) and **GLFW 3.5.1's own sources** -- the source tree is what is installed, there is
no prebuilt library and no CMake in this toolchain, so `SConstruct` compiles its Win32 backend and the
platform-neutral files directly. Both dependencies are external, so the target is skipped with a notice
when either is missing, and `VULKAN_SDK` / `GLFW_DIR` override the discovery. The extension and the tool stay
separate: `sources` globs `src/*/*.cpp` and nothing under `tools/` is in it.

| Part | Files | Result |
|---|---|---|
| A | `vk_context.cpp`, `vk_context_device.cpp`, `vk_context_targets.cpp`, `vk_context_scene.cpp`, `vk_context_frame.cpp` | instance, surface, device, swapchain (FIFO by default, mailbox or immediate behind `--novsync`, sRGB preferred, depth `D32_SFLOAT` with a `D32_SFLOAT_S8_UINT` fallback), one frame in flight with timestamp-query GPU timing; the render pass begins in `begin_frame` and a rebuild happens before the acquire |
| B | `vk_render_device.cpp`, `vk_render_device_upload.cpp`, `vk_render_device_draw.cpp` | the fifteen `render::RenderDevice` pure virtuals plus `register_material`; chunk-layout surfaces only, any other stream layout refused and counted; one-shot staging upload per surface |
| C | `vk_pipeline.cpp`, `vk_texture.cpp`, `vk_texture_sources.cpp`, `vk_texture_image.cpp`, `shaders/chunk.{vert,frag}` | vertex input generated from `kChunkStream*` (four bindings at 12/4/4/4), a 256-layer array of the game's own block textures (one layer per index byte, decoded by stb_image), and the material channel mapping from `mesh_streams.hpp` and `voxel_shader.gdshader` |
| D | `main.cpp`, `vk_scene.cpp`, `scene_chunks.cpp` | GLFW window (`GLFW_NO_API`), fly camera with a hand-written column-major perspective (Y flipped for Vulkan's clip space), a 4-column region spanning y 512..639 generated first, then lit, meshed with the worker's 26 neighbours and uploaded once, with `--chunks`, `--frames`, `--novsync`, `--novalidation` and `--draw-tiny` as the harness |

Measured at 1280x720 on the RTX 5060 Ti, with `--novsync --novalidation` unless a row says otherwise: no
vsync, so the frame time is not the display's period, and no validation layer, which inflates wall time and
not GPU time. The wall time is the loop's clock; the GPU time is the frame's own timestamp pair.
`--chunks N` sets the region, `--frames N` stops after N frames, and `scons v1release` builds the same
program at `/O2`.

**The region crosses the surface, lit and textured, and the mesher sees neighbours.** 16 columns is 1024
chunks spanning world y 512..639: 182 with geometry, 842 with none -- and the 842 are not a bug, because a
chunk buried behind its neighbours emits no faces at all once the 26 neighbours are passed. Greedy is the
game's setting everywhere except within 16 blocks of the player (`mesh_manager_rebuild.cpp`); V1 has no
player and edits nothing, so it uses the merged form throughout.

**Two earlier spans were wrong, and both looked right in the run log.** The first was entirely underground
(y 160..319) with no neighbours, and reported exactly 10,240 triangles on every chunk -- all six borders'
worth of faces. The second (y 256..383) passed neighbours and turned greedy on, and reported `highest solid
y 383`, which is not the terrain's height: it is the region's own ceiling, so the ground was cut off inside
the mesh and its top faces were faces the game does not have. The seeded terrain under this window peaks at
y 612, five layers above that ceiling. **The 540,672-triangle / 0.16 ms row this section carried before this
batch was measured on that clipped mesh and should not be quoted**: the table below is the first one taken
with the whole surface inside the region, the check being `highest solid y` strictly inside the span.

| Region, release | Chunks | Draws | Vertices | Triangles | GPU avg | Wall avg |
|---|---|---|---|---|---|---|
| 16 columns, full geometry | 1024 (182 drawn) | 182 | 733,924 | 366,962 | 0.08 ms | 0.27 ms |
| 16 columns, `--draw-tiny` | 1024 (182 drawn) | 182 | 546 | 182 | 0.02 ms | 0.24 ms |
| 4 columns, full geometry | 64 (15 drawn) | 15 | 64,028 | 32,014 | 0.03 ms | 0.47 ms |
| 4 columns, `--draw-tiny` | 64 (15 drawn) | 15 | 45 | 15 | 0.01 ms | 0.51 ms |

`--draw-tiny` records three indices per surface instead of the surface's own indices: the same number of
`vkCmdDrawIndexed` calls with almost no geometry behind them, which is the experiment that separates a
frame's draw-call cost from its triangle cost.

What these numbers do and do not say:

- **The earlier 6.06 ms / 165 fps was the monitor.** FIFO present, one frame per vsync, on a 165 Hz display:
  it measured the refresh rate and not the render cost, and it should not be quoted as a frame cost. It
  remains in the harness as the FIFO control, and as the reason `--novsync` exists.
- **The frame is geometry bound, not draw-call bound** -- the opposite of what this section first claimed.
  Holding the 182 draws fixed and removing the geometry takes the GPU from 0.08 ms to 0.02 ms, so a draw
  call costs a few hundredths of a microsecond and the 367k triangles cost the rest. The magnitude was the
  error: a 1024-chunk region of real terrain is a few hundred thousand triangles, not thirteen million, and
  **drawing terrain is not what a second renderer would struggle with** -- about 0.2 ms of GPU time for 16
  columns with no culling at all. Runs of this same region have read 0.08, 0.14 and 0.21 ms across builds
  and batches, so the hundredths are run-to-run noise; do not quote the last digit.
- **Triangles per chunk are not uniform.** min 2, average 2,016, max 5,116 across the 182 chunks that
  produced geometry with greedy on (an earlier span with greedy off: 2,048 / 2,405 / 6,144; the minimum 2 is
  a chunk whose entire surface merged into one quad). 733,924 vertices for 1,100,886 indices is two indices
  per vertex (four vertices per six), matching the headless pipeline test -- the first version of this
  section read the index counter as a vertex counter and concluded from it that the mesher shared no
  vertices.
- **The build is a mesher cost, not an upload cost.** 1024 chunks score in 1.3 s:

  | Region | generate | light | mesh | upload | Per chunk (mesh / upload) |
  |---|---|---|---|---|---|
  | 1024 chunks, 182 uploaded | 282 ms | 293 ms | 331 ms | 18 ms | 0.32 ms / 0.1 ms |
  | 64 chunks, 15 uploaded | 20 ms | 18 ms | 22 ms | 2 ms | 0.35 ms / 0.1 ms |

  Mesh is quoted per generated chunk (0.36 ms); per chunk that actually had geometry it is 2.0 ms. That is
  lower than the 5.0 ms the clipped span measured, and the reason is the span, not the code: this region is
  almost all air with a thin slab of surface through it, so quote the mesher only with the region beside it.
  Upload is 0.2 ms per surface, one batch for the region: the earlier 1.1 ms per surface was one staging
  buffer, one submit and one queue wait per surface, and batching them took the stage from 205 ms to 38. The
  batch is one staging buffer sized from what is being uploaded, one command buffer of copies, one submit,
  one wait, and one barrier from `TRANSFER_WRITE` to the vertex/index fetch -- a fence orders the transfer
  against the host but does not make it visible to the next submission. The memory is Vulkan Memory
  Allocator's: 182 surfaces, the depth image and the texture array suballocate from one device block and the
  staging buffer from one host block, where the first version made 185 separate `vkAllocateMemory` calls.
  Vulkan only guarantees 4,096 allocations per device, so that version could not have survived a real render
  distance even though 182 surfaces fit. The game also mixes the greedy modes,
  with near-player chunks unmerged, so none of these three numbers is the game's.
- **Light is real, and it takes both of the game's passes.** `propagate_sky_light` is a vertical column
  pass with no lateral spread, so a cell that is not under open sky reads zero however much sky is beside
  it. V1 runs that pass top-down over the held region and hands each chunk the region's own chunk above
  (`chunk_world_generate.cpp` passes the same thing from the chunk map), which makes the boundary the real
  one except at the region's top layer. The lateral settle then runs over the same region, which is the pass
  whose whole job is the cells the column pass cannot reach: 5 ms over the 31 chunks that recorded shade, 29
  of them changing light. It is the game's public entry point, so it takes the 3x3x3 band lock and marks
  meshes through `LightRemeshTarget` -- V1 passes a no-op target, because nothing is meshed yet when it runs.
  For that to work the region lives in the core's `ChunkMap` rather than a vector, which is also the first
  place V1 stops keeping its own copy of the world's storage. The mesher takes a face's light from the cell
  the face points *into*, not from the block itself. Over 733,924 vertices, `max(block, sky)` is min 1,
  average 248, max 255, with no zero-light vertex. The column pass costs 232 ms of the 288 in the light stage
  for
  1024 chunks, and that is the thorough end: the world calls it with `nullptr` when the chunk above is not
  generated yet and takes the all-air early-out instead.
- **Two things V1 still cannot price.** Chunks outside the region are `nullptr` neighbours, so the region's
  outer wall emits faces the game would not draw, which keeps these totals an upper bound on the geometry.
  And there is no far field: no LOD, no distance culling, no streaming, which is where the game spends its
  rendering effort beyond the near region. V1 says nothing about that cost.
- `--novalidation` exists because the validation layer is loaded in every other run, which inflates wall
  time and not GPU time. The 6.05 ms FIFO row and the `--novsync` rows before this batch were measured with
  it on: the 6.05 ms FIFO control and every `--novsync` run before this batch.
- These are V1's costs (no culling, no water, no lighting shader, no streaming), so they price a second
  renderer's frame and build, **not** the game's F3 line. V1 is not a Godot comparison.

- **Textures come from the game's own files, by the game's own indexing.** The layer order is
  `render::unique_texture_names` -- a sorted set -- walked exactly as `TextureArrayGenerator` walks it, so
  index `i` in V1 is layer `i` in the game's array. 19 of the 256 layers are decoded from
  `assets/textures/blocks` (237 keep the checker as the missing-texture signal), 42 blocks got their six face
  names, and 12 faces still resolve to layer 0 because their texture is absent -- `wood_top` among them, the
  one the game already warns about since the assets were moved. V1's block table is the seeded default, which
  carries no texture names, so the names are read from `data/block_definitions.json` without changing the
  block set: `initialize_default_blocks` is idempotent and V1 still builds the same 22 blocks it measured.

Verified by a captured frame (`PrintWindow` on the window, since a background process cannot raise itself):
the terrain shows grass on top and dirt on the sides at the atlas' own resolution, the tops are bright and
the side faces carry the directional shade, the sky is exactly the clear colour, and the horizon is
continuous. So the winding is right -- `VK_FRONT_FACE_CLOCKWISE` stays -- and the four-stream decode, the UV
stream, the material-layer byte and the light bytes all reach the shader. Both light passes ran when this
frame was captured, and the patches in the surface are dim rather than unlit -- the sky average is 248 of 255
over the region's 733,924 vertices, and the lateral settle is what lifted it. They are not missing geometry.

Not verified: **culling and streaming.** Both are absent by design, and the camera is a matrix rather than
the engine's `Camera3D`.

## Wave 4, the far field engine-free (2026-12-08)

`src/lod` joins the set `scons enginefree` holds. The grid had already moved its drawing behind
`render::RenderDevice` (L1, Wave 2); what was left was the four things that belong to the scene
rather than the grid -- the material, the clip disc pushed to the shader, the liquid layer, and the
camera whose far plane has to reach the horizon -- plus two probe readouts that returned
`godot::Dictionary`.

| ID | Result |
|---|---|
| L2 | `src/lod/lod_presenter.hpp` is the far field's whole view of the scene: `material_id(device)` (the device mints the id from the ShaderMaterial), `set_clip(const ClipDisc&)` and `set_water_layer`, both pushed on a change only because the grid owns that decision, and `ensure_far_plane`/`restore_far_plane`, which take the raise-and-restore policy out of the grid because only the scene can read the plane it starts at. The grid holds a `lod::Presenter*` instead of `set_owner(godot::Node*)`/`set_material(Ref<ShaderMaterial>)`, and the player position and the clip's last centre are `farlands::Vec3`. The engine's side of it is one implementation in `src/godot_bindings/` over the node and the material. |
| L3 | The two probe readouts are data, not an engine type: `lod::ColumnDebug` and `lod::WaterHeightsDebug` in `src/lod/lod_debug_types.hpp`, whose field names are the Dictionary keys, so a conversion cannot silently drop one. `src/lod/lod_grid_debug.cpp` fills them and `engine/voxel_engine_lod_grid.cpp` converts each to the same Dictionary the probes already read; `lod_grid_build.cpp` loses a `using namespace godot` that named nothing. `tools/check_engine_free.py` now holds `src/lod` with no allowed exceptions. |

No number belongs to this wave: it moves types across a seam and changes no arithmetic, so nothing
about the far field's fill rate, its merge cost or its look is claimed here. The batch's build, test
suite and gates are what carry it, and a frame is the game's.

## Wave 5, `src/engine` engine-free: the collision and player package (2026-12-08)

The plan is `src/engine` stripped of engine types, in dependency order: `CollisionResolver` and
`PlayerSim` first, then `ItemBodySolver` on top of them, then `VoxelEngineController` last
because its `Dictionary` readouts, its environment and its config are the parts that are not a
type swap. The adapter faces in `src/godot_bindings/` stay godot-typed and convert once inside
the method through `convert.hpp`, so a bound GDScript signature never changes.

| ID | Result |
|---|---|
| E1 | `collision_resolver.{hpp,cpp,_turned.cpp}` take and return `farlands::Vec3`/`Aabb`/`Mat3`. Two file-local helpers exist because the core has neither a `Vec3` index operator (the vanilla sweep is written per axis) nor `get_column` on a `Mat3`. |
| E2 | `player_controller.{hpp,cpp,_box.cpp}` are core-typed, and with that three `convert::` round trips disappear: the attacker position and the knockback direction are core values on both sides. The file no longer includes a godot header or `convert.hpp`. |
| E3 | `item_body_solver.cpp` turns its bodies with `farlands::Quat` arithmetic; `quat_product`/`quat_normalized` are file-local because the core's `Quat` carries a rotation and its inverse but no product. `Vec3` gained `lerp`, `abs`, `max` and `min`, the four `godot::Vector3` members `src/engine` called by name. |
| E4 | Eight test files moved to the core's types with no assertion, tolerance or case changed: 987 cases, 2,251,656 assertions, all passing. |

Still engine-typed in `src/engine`: `voxel_engine_controller.{hpp,cpp}` (the `Dictionary`
readouts, environment and config), `_environment.cpp`, `_lod_grid.cpp`, `_paste.cpp`,
`_report.cpp`. `tools/check_engine_free.py` does not hold `src/engine` yet -- it will when
those are converted, and the gate is the success condition rather than the build.

### What the controller package needs first, measured

The controller header is 76 lines of engine references, about half of them `godot::String` on
report getters, and the rest is not a type swap. Two things drag the engine into a header that
otherwise includes nothing of it:

| blocker | why a type swap does not fix it |
|---|---|
| `src/render/environment_controller.hpp` | held by value, and it carries `godot::Ref<godot::ShaderMaterial>`, `godot::Color` and `godot::Vector3` (~38 references). Its shader-lighting call is genuinely engine work, so it needs the `lod::Presenter` treatment: a core class for the values, a thin binding for the material. |
| `godot_bindings/lod_grid_presenter.hpp` | held by value too. The core seam already exists (`lod::Presenter`); the controller should hold `lod::Presenter*` and let the binding own the object, which is what Wave 4 built it for. |

Three of the controller's own files are engine *classes*, not types -- `voxel_engine_config.cpp`
reads through `FileAccess`, `voxel_engine_report.cpp` samples `RenderingServer` and
`bind_render_viewport` keeps a `Viewport*` -- so they belong in `src/godot_bindings/` as the
adapter, with `core/platform.hpp` (which already reads files) taking the config side. The
ten `Dictionary` readouts (paste, LOD grid, region spike) need structs in a core header with
one field per key, converted to `Dictionary` where the binding already builds it.

The order that keeps the tree green, because each step's callers move with it: environment
controller and its callers, then the presenter seam, then the controller's types and readouts
with `chunk_manager*` in the same batch, then `src/engine` added to the gate's `DIRS`.

## Expected movement

Coupled files, counted today rather than forecast: `grep -l godot src/*/*.cpp src/*/*.hpp` matches 395 files,
which includes every comment that mentions the engine and the whole of `src/godot_bindings/`; the gate that
matters is `scons enginefree`, which holds seven directories clean with no allowed exceptions --
`src/lod`, the far field and Wave 4's newest member, was removed whole after this was written
([lod-modes.md](../lod-modes.md)); `src/engine` took its place in the set. Within
`src/world` the count by godot header included is 5, down from 7 when `ChunkWorld` and `WorldUpdater` kept a
`godot::Node*` nothing read; by any mention of the engine it is 9, down from 11. The three that remain above
the stored-node removal -- `block_editor.hpp`, `day_night_cycle.hpp`, `player_light.hpp` -- hold `Vector3` and
`Color` values that are read, so they are a separate conversion, not dead weight.

## Wave 0, done (2026-12-07)

| ID | Result |
|---|---|
| F1 | `base_types.hpp` gained `Vec3i`, `Vec4`, `Mat3`, `Aabb` merge/grow/contains/intersects/xform, `Plane` normalized; `godot_bindings/convert.hpp` is the one conversion per type |
| F2 | `core/platform.hpp` (files, atomic write, dirs, mtime, clocks, env, argv) with a header-only std implementation and a Godot one installed beside the log sink |
| C1 | `json_file.hpp` gained a root-agnostic `read_json_document`; `tests/test_block_types_digest.cpp` pins the parse. Digests from pre-conversion code: `8d9e5c6299d8f011` (177 entries, array root) and `73842771fc07cd44` (18, object root). The three `.cpp` conversions need `block_types.hpp`, which was outside the package |
| C2 | `terrain_params.*` Godot-free and taking JSON text; seven TUs made independent of a transitive include. `crafting`/`item_registry` bodies and `json_config` deferred, one file per build |
| U1 | `src/ui/chat_line.hpp`: caret spans, quoted splits, completion, bounded history |
| U2 | `src/ui/settings_schema.hpp`: rows, clamping, share-code codec. Row table and per-category bit layouts still to fill |
| H1 | Counter probe dropped (two states exactly 16 objects/draw calls apart, one far-mode region, not hideable by name); `probes/run_baseline.sh` is the check instead |
