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
  engine holds the extension DLL). See [AGENTS.md](../AGENTS.md#working-with-subagents).
- **One owner per file.** The package lists do not overlap. Off limits to agents: `base_types.hpp`
  (frozen after F1), `SConstruct`, `tools/check_engine_free.py`, the count lines in `AGENTS.md` /
  `ARCHITECTURE.md` / `README.md` / `CONTRIBUTING.md`, and `voxel_engine_controller.*` (498/500
  lines, E3 only). The orchestrator runs `check_docs.py --fix` once per merge.
- **Definition of done for every package:** plain `scons` (not only `scons test`) when it touches an
  extension-only file; `scons test`; all gates; `probes/run_baseline.sh` (benchmark `--check` and
  the worldgen digest `5008077255956043704`); no file over 500 lines; the agent reports files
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

V1: a bare Vulkan window drawing through the device, then a short decision memo with the measured
costs.

## Expected movement

Coupled files, 83 at the time of writing: about 73 after Wave 0 (with the core gate extended),
about 40 after Wave 1, about 20 after Wave 2, with those remaining being legitimate adapters.
These are estimates.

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
