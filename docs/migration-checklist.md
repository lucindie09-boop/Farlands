# Migration checklist: every feature of the Godot game, mapped to V1

The direction is V1, the standalone Vulkan client in `tools/vk`, in place of the Godot game
([docs/v1-plan.md](v1-plan.md)). This file is the map between them. One row is one feature of the
game, with the Godot files that own it, what V1 has of it today, and where the rule lives that both
sides share.

**Nothing here is dropped.** A row is never "not needed": the weakest state is `not started`, and the
latest a row can be scheduled is `last`, which means "wanted, but do it after the rest". Where a row
is `last` the note says why, and the owner decides. Moving a row's `when` forward is the whole of
making a feature due; it is never a new decision.

## How to read a row

| column | what it says |
|---|---|
| feature | one feature, in the game's own words. Rows are features, not files: a feature with five files is one row that names five. |
| Godot owner files (line counts) | the adapter files that own the feature today, with `wc -l` counts, so the size of the port is visible. |
| V1 state | `done` -- V1 has the feature. `partial` -- some of it is there and the row says which part is missing. `not started` -- nothing in `tools/vk` does this. |
| V1 files | the V1 file that does it, or `--` when there is none. The cell ends with `[present]` when the evidence is code I read, or `[run: <command>]` when a recorded run showed it. **`[present]` is not the same claim as `[run: ...]`**: the first says the code exists, the second says something was executed and printed. |
| engine-free rule exists | the `src/` path that holds the same rule with no engine in the link, so the port is a call and not a second implementation. `no -- lives in the adapter` means the rule is only in Godot-facing code today, so porting it means writing it once in an engine-free place first. |
| size | `S` under about 100 lines of owner code, `M` about 100 to 400, `L` over 400 or spread over many files. |
| depends on | other rows that have to be done first, by feature name, or `--`. |
| when | `now` -- a returning player can launch, pick a world, play, mine, craft, fight, save and quit; a row the loop cannot be walked without. `next` -- the following batch. `later` -- wanted, no date. `last` -- wanted, but it should be the final work, and the note says why. |

## What this file covers

| source | count | how it is accounted for |
|---|---|---|
| `src/godot_bindings` | 332 tracked files | every file is named in a row's Godot owner files cell |
| `assets/shaders` | 53 tracked files | 30 shaders, one row each, plus 23 `.uid` import sidecars that belong to the shader beside them |
| `assets/scenes` | 6 scenes | `menu_layer.tscn`, `tool_loader.tscn`, `tooltips.tscn`, `ui_scale.tscn`, `liquid_animator.tscn` and `block_icon_renderer.tscn`, named in their features' rows |
| `data/*.json` | 13 files | named in the rows that read them: `block_definitions`, `block_shapes`, `recipes`, `items`, `mobs`, `behaviors`, `loot_tables`, `biomes`, `vegetation`, `terrain_config`, `shaders`, `changelog`, `minecraft_blocks` |
| `GAME.md` | the tour | walked feature by feature; the features it does not mention are in the rows and in the notes at the end of each area |
| `docs/settings-menu.md`, `main-menu.md`, `ui.md`, `mob-plan.md` | the pages, the screens, the mob plan | every settings page and every chat command has its own row |

Areas, in this file's order: **Input** · **Entry and flow** · **World** · **Rendering** (with the
world and entity shaders) · **Post effects** (with the effect shaders) · **Mining** · **Liquids** ·
**Player** · **Mobs** · **Items** · **UI** · **Settings pages** · **Chat commands** ·
**Creation tools** · **Platform** · then **Debug screens and readouts**, which the game has and the
list above does not name. Notes under each area's table say why a row is scheduled where it is.

## Checking it

`py -3 tools/check_checklist.py` reads this file and prints any `src/godot_bindings` file, any
`assets/shaders` file, any scene in `assets/scenes` and any `data/*.json` file that no row names,
any row whose state, size or `when` word is not the vocabulary above, and any `tools/vk/` or `src/`
path a row names that does not exist. It prints nothing and exits 0 when the map is complete.
`--list` also prints the counts.

What this check does **not** check is whether a `done` row is true. That is what the `[run: ...]`
marker is for: a row that says `[present]` only has code behind it, and the row says so.



## Input

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| The window and the clock: one native window, its events, the monotonic clock everything stamps a time with | `platform_godot.cpp 268`, `platform_godot.hpp 14` | done | `tools/vk/vk_window.hpp` + `tools/vk/vk_window_glfw.cpp` own the window, poll, size, key/mouse state, cursor capture with its look deltas and `now()`; `tools/vk/vk_scene.cpp` runs the loop [run: bin/vulkan_v1_release.exe --stream --frames 60 prints `ran 60 frames` stamped on the window's own `now()`] | `src/core/platform.hpp` (clock and env), the window itself is not core | M | -- | now |
| Looking and the camera: mouse look with a captured mouse, arrow-key look, pitch clamp, first/third person switch | `player_controller_input.cpp 281`, `player_controller.cpp 472` | done | `tools/vk/vk_look.cpp` (`update_capture`, `apply_mouse_look` through `src/core/look.hpp`), `tools/vk/vk_window.hpp` (captured cursor, raw motion), `tools/vk/vk_camera.cpp` (`update_look`: arrow keys at 1.5 rad/s, pitch clamp); third person is `Camera::third_person_view` + `apply_third_person` (4 blocks back on the look ray, 0.25 steps, pulled in before a solid cell) and the `toggle_third_person` action is read in `tools/vk/vk_hud_input.cpp`; the aim ray stays the eye's (`--third-person` asks for it in a scripted run) [run: bin/vulkan_v1_release.exe --stream --player --third-person --frames 30 prints `[v1] camera: third person, up to 4 blocks back`] | `src/core/look.hpp` | M | input seam (`tools/vk/vk_window.hpp`) | now |
| Input actions and their defaults: move, jump, sprint, sneak, two clicks, fly toggle, inventory, drop, chat, third person | `player_controller_input.cpp 281` | done | `tools/vk/vk_actions.hpp` (`ActionMap`: the game's fourteen actions plus V1's nine hotbar slots, one binding each, its defaults and the refuse-a-conflict rule), `tools/vk/vk_actions.cpp` (`user://v1_controls.cfg`, load and save), `tools/vk/vk_player.cpp`, `tools/vk/vk_edit.cpp` and `tools/vk/vk_hud.cpp` read actions and not raw keys; `--bind`, `--press` and the Controls page rebind them; `drop_item` and `toggle_third_person` are read by `tools/vk/vk_hud_input.cpp` (a drop request and a view toggle). The game's `settings.cfg` is not read: V1 owns this file [present] | `no -- lives in the adapter` | M | settings: key binds page | now |
| Inventory input: hover, left/right click, move a stack, split, drop | `inventory_input.cpp 424`, `inventory_craft.cpp 276` | done | `tools/vk/vk_hud_input.cpp` (`click_slot`, `take_output`, `craft_` cells through `src/ui/craft_cells.hpp`): hover, left click, right-click split into the carried stack (`hand_`), the result cell and the drop path -- `Q` drops one from the selected bar slot, `Ctrl+Q` the stack, and over an open pack the hovered slot; `Hud::request_drop` clears the slot and the driver spawns the pile [run: bin/vulkan_v1_release.exe --stream --player --press Q --frames 60 prints `[v1] drop: slot 0 x1 (block 1)` and `[v1] drops: 1 in the world`] | `src/ui/craft_cells.hpp`, `src/core/inventory.hpp` | M | inventory screen | now |

## Entry and flow

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Boot scene: start the engine, load the world on a thread behind the title, in five phases | `boot_scene.cpp 153`, `boot_scene.hpp 65` | done | `src/ui/boot_phase.hpp` names the game's five phases and their order; the title reports them through `Launcher::set_boot_phase` and `set_world_ready`, and `tools/vk/vk_scene_title.cpp` (`report_boot_phase`) reads them from the streamer's own counters, so the world is generated on the game's worker pool behind the title rather than on a second thread [run: bin/vulkan_v1_release.exe --stream --launcher --frames 90 prints `[v1] boot: GENERATING TERRAIN 3/5`, `LIGHTING CHUNKS 4/5`, `BUILDING MESHES 5/5` and `READY 5/5`] | `src/ui/boot_phase.hpp` | M | The menu layer, title screen | now |
| Menu layer: the title's state, the covered/revealed transition, and the one player gate (scene `menu_layer.tscn`) | `menu_layer.cpp 349`, `menu_layer.hpp 104` | done | `tools/vk/vk_launcher.cpp` holds the title's own state, its one player gate (PLAY) and `set_cover`/`cover`; PLAY closes the title and `tools/vk/vk_scene_title.cpp` (`advance_title_cover`) eases one full-screen page from 1 to 0 over 0.30 s, so the world arrives through it. The game's block-lattice curtain is not ported -- this is a plain page [run: bin/vulkan_v1.exe --launcher-demo prints the reveal as `[v1] launcher: reveal 1.00 0.50 0.00`] | no -- lives in the adapter | L | Boot scene, title screen, `ui_block_curtain` | now |
| Title screen: wordmark, the five action rows, the footer seed and the right-hand card frames, one of them the `data/changelog.json` update log | `title_screen.cpp 499`, `title_screen.hpp 226`, `title_screen_rows.cpp 290`, `title_screen_internal.hpp 146` | done | `tools/vk/vk_launcher.cpp` draws the wordmark, the five rows, the footer and the right-hand rail; `tools/vk/vk_launcher_cards.cpp` draws the profile, friends and patch cards at one art pixel per pixel, and `src/ui/changelog.*` parses `data/changelog.json` into the patch card [run: bin/vulkan_v1_release.exe --stream --launcher --cam 0,700,0 --clock 1 --frames 8 --shot; two runs wrote the same bytes; log: `[v1] changelog: 5 entries, v0.1`] [picture: `docs/v1-shots/title.png`] | `src/ui/changelog.cpp` | L | Menu layer | now |
| Title screen drawing: the plate's grid, the wind that lifts squares, the row textures and the cards' contents | `title_screen_draw.cpp 290`, `title_screen_scrim.cpp 178` | not started | -- | no -- lives in the adapter | L | Title screen | later |
| Title screen layout: every number that depends on the window, resolved in interface units | `title_screen_layout.cpp 334` | done | `src/ui/launcher_state.hpp` (`compute_layout`: margin 40, column 200, row 20/5, first row 140, footer gap) resolves the left column from the window, and `src/ui/launcher_cards.hpp` the right rail (240-wide cards, 8 gap, dropped whole when the window is narrow or short) [present] [picture: `docs/v1-shots/title.png` shows both columns at 1152x648] | `src/ui/launcher_cards.hpp` | M | Title screen | now |
| World list page: SINGLEPLAYER opens the saves this install has, with age and seed | `title_screen.cpp 499`, `title_screen.hpp 226`, `title_screen_rows.cpp 290` (page 2 of the same screen) | done | `src/ui/launcher_state.hpp` opens the list on SINGLEPLAYER with the save row, its age and the seed footer, and BACK/Escape return; `tools/vk/vk_options.cpp --user` opens any save directory [run: bin/vulkan_v1.exe --launcher-demo prints `press-worlds screen=worlds` with one save row] | `src/ui/launcher_state.hpp` | M | Title screen, the save format | now |
| Card sheen: a node that is one travelling band of light on a card's face | `ui_sheen.cpp 64`, `ui_sheen.hpp 46` | not started | -- | no -- lives in the adapter | S | `ui_sheen.gdshader`, title screen | last |

## World

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| The engine's config reads: `data/terrain_config.json`, `data/biomes.json`, `data/vegetation.json`, `data/recipes.json`, `data/mobs.json` and `data/loot_tables.json` through `FileAccess` | `voxel_engine_config_godot.cpp 141` | done | `tools/vk/vk_worldgen.cpp` reads the same JSON through the game's own loaders [run: the spawn ring's surface is 204..289 blocks, docs/v1-plan.md step 2; `[v1] worldgen: seed 12345, sea level 200`] | `src/worldgen/biome_config.hpp`, `src/worldgen/vegetation_config.hpp` | M | -- | now |
| Chunk storage, generation and streaming (the world host) | `chunk_manager.cpp 500`, `chunk_manager.hpp 500` | done | `tools/vk/vk_stream.cpp` `StreamedWorld` wires `ChunkWorld` + `WorldUpdater` + `MeshManager`; `tools/vk/vk_scene.cpp` drives it per frame `[run: --stream --chunks 8 reports 2,449 chunks resident]` | `src/world/chunk_world.cpp`, `src/world/world_updater.cpp`, `src/mesh/mesh_manager.cpp` | L | world generation | now |
| World API: read a cell, write a cell, persist it | `chunk_manager_world_api.cpp 498` | done | `tools/vk/vk_stream.cpp` `block_editor()` returns the game's `BlockEditor`; `tools/vk/vk_edit.cpp` calls `place_block`/`raycast_from_ray` `[run: --player-demo --edit prints block 3 -> 0 at 0,240,-21]` | `src/world/block_editor.cpp`, `src/world/block_editor_raycast.cpp` | L | chunk storage | now |
| Render surfaces handed to the renderer | `chunk_manager_render.cpp 255` | done | `tools/vk/vk_render_device.cpp` implements the seam; `tools/vk/vk_stream.cpp` uploads as meshes arrive `[run: --stream prints "N surfaces, N draw calls"]` | `src/render/render_device.hpp`, `src/mesh/mesh_manager_upload.cpp` | M | chunk storage | now |
| World environment: the sun, sky, fog and their nodes | `chunk_manager_render.cpp 255` (the `WorldEnvironment`/sun half) | done | `tools/vk/vk_environment.cpp` (day/night, fog), `tools/vk/vk_sky.cpp` (the sky pass) `[run: every shot has the graded sky; --novalidation --shot]` | `src/world/day_night_cycle.hpp`, `src/render/fog_math.hpp` | M | -- | now |
| Dropped items' physics inside the world | `chunk_manager_item_physics.cpp 284` | done | `tools/vk/vk_items.cpp` steps the game's `item_body` solver and pairs, then draws the billboards `[run: --drop 3,8 prints the flight and the landing]` | `src/engine/item_body_state.hpp`, `src/engine/item_body_solver.hpp`, `src/engine/item_pair_solver.hpp` | M | world API | now |
| The parity hook the extension exposes | `chunk_manager_parity.cpp 30` | done | `src/world/sim_parity.cpp`, `tools/parity_sim.cpp` (the engine-free leg) `[run: tools/check_parity.py reports 27 lines identical]` | `src/world/sim_parity.cpp` | S | chunk storage | next |
| Schematic paste, preview and undo, with its completion handshake | `chunk_manager_schematic.cpp 340` | not started | -- (the rule is ready: `src/schematic/paste_plan.cpp` and `src/world/block_editor_paste.cpp` are linked into the tests) | `src/schematic/paste_plan.cpp` | M | schematic files, world API | later |
| Biome lookup at a point and the nearest-biome search | `biome_search.cpp 47`, `biome_search.hpp 48` | done | `src/worldgen/biome_search.*` holds the search rule; `tools/vk/vk_worldgen.cpp` (`biome_at`, `nearest_biome`, `print_*`) answers both. `--biome x,z` and `--nearest-biome <name>` print them headless (test_biome_search) [run: `bin/vulkan_v1_release.exe --biome 100,200` prints `[v1] biome: plains at 100,200`; `--nearest-biome plains` prints `[v1] biome: nearest plains at -164,-160, 164 blocks (1035 probes)`] | `src/worldgen/chunk_generator.cpp` (`find_nearest_biome`), `src/worldgen/biome_search_config.hpp` | S | world generation | next |
| The GDScript API surface over the controller | `chunk_manager_properties.cpp 402` | not started | -- | no -- lives in the adapter | S | -- | last |
| Block registry: `data/block_definitions.json`, `data/block_shapes.json`, `data/minecraft_blocks.json` and its lookup | `block_manager.cpp 319`, `block_manager.hpp 134` | done | `tools/vk/vk_blocks.cpp` loads the same file through the game's parser `[run: "[v1] blocks: 177 from data/block_definitions.json"]` | `src/core/block_types.cpp`, `src/core/block_types_load.cpp` | M | -- | now |
| Block texture array: layer per face picture | `block_textures.cpp 186`, `block_textures.hpp 65` | done | `tools/vk/vk_texture.cpp` (the array), `tools/vk/vk_texture_sources.cpp` (which layer is which PNG, decoded by stb_image) `[run: "[v1] textures: 256 layers at 16 px, 38 from assets/textures/blocks"]` | no -- lives in the adapter (`src/render/texture_array_generator.cpp` needs `godot::String`; V1 maps those names in `vk_texture_sources.cpp`) | M | block registry | now |
| Chunk border lines (debug) | `chunk_borders.cpp 212`, `chunk_borders.hpp 75` | not started | -- | no -- lives in the adapter | S | chunk storage | last |
| Entity hitbox boxes (debug) | `hitbox_overlay.cpp 209`, `hitbox_overlay.hpp 76` | not started | -- | no -- lives in the adapter | S | mobs, player | last |
| Cloud mask generation (the 512x512 tile) | `cloud_layer_generation.cpp 120` | done | `tools/vk/vk_clouds.cpp` links this file itself and builds the same mask from the same seed `[run: "[v1] clouds: 80196 of 262144 texels covered at 512 px"]` | `src/godot_bindings/cloud_layer_generation.cpp` -- engine-free in fact: its only godot-cpp use is a header-only hash, which is why V1 can link it | S | -- | now |
| The cloud layer: upload, shader and extruded walls | `cloud_layer.cpp 371`, `cloud_layer.hpp 111`, `cloud_layer_internal.hpp 69`, `cloud_layer_mesh.cpp 137` | done | `tools/vk/vk_clouds.cpp` draws `render/clouds`' mesh -- the greedy cover and a wall under every covered edge that meets open sky -- in one indexed draw per layer (41336 walls of 57192 quads) [run: `[v1] clouds: 80196 covered, 57192 quads (41336 walls), 228768 vertices`] | no -- lives in the adapter | M | cloud mask | next |
| Schematic files on disk (`.schem`, `.schematic`, `.nbt`) | `schematic_files.cpp 118`, `schematic_files.hpp 48` | not started | -- | `src/schematic/schematic_reader.cpp`, `src/schematic/nbt_reader.cpp` | M | -- | later |

## Rendering

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Item material lighting: the world's light state pushed into an item's own material | `environment_shader_lighting.hpp 60` | partial | `tools/vk/vk_pipeline.cpp` and `tools/vk/vk_environment.cpp` light the chunk and sky passes; a dropped item is drawn as an atlas quad, so no item material is lit [present] | `src/render/environment_controller.hpp` | S | `item_shader.gdshader` | later |
| The camera the mesh layer takes: inverse transform, inverse projection, the rust-belt far-hole struct | `far_hole_camera.hpp 46` | partial | `tools/vk/vk_camera.cpp` builds V1's own view-projection and `tools/vk/vk_edit.cpp` casts the aim ray from it; the far-hole pass itself is not ported [present] | `src/mesh/mesh_far_holes.hpp` | S | -- | later |
| The far field's Godot half: its material, the edge clip and the camera's far plane | `lod_grid_presenter.cpp 97`, `lod_grid_presenter.hpp 65` | done | `tools/vk/vk_lod_presenter.cpp` implements the same three answers for V1 [run: `--far` builds 361 tiles, 4,941 quads, 4 draw calls, 30,096 vertices; docs/v1-plan.md step 2] | `src/lod/lod_presenter.hpp` | M | The far field | now |
| Render seam probe: build one surface both ways and compare what the engine holds | `render_seam_probe.cpp 231`, `render_seam_probe.hpp 32` | partial | The same question is answered for V1 by `tools/parity_sim.cpp` and `src/world/parity_beyond.cpp` (block names and 27 identical lines), not by a surface-array diff [run: `tools/check_parity.py`] | no -- lives in the adapter | S | -- | last |
| The one render device a world makes | `render_services.cpp 28`, `render_services.hpp 47` | done | `tools/vk/vk_render_device.cpp` implements `render::RenderDevice` and `tools/vk/vk_scene.cpp` owns exactly one for the run [run: every `--shot` run draws through it] | `src/render/render_device.hpp` | S | -- | now |
| Inventory block icons: 16x16 art sampled from the array | `block_icon_art.cpp 97`, `block_icon_art.hpp 40` | done | `tools/vk/vk_ui.cpp` and `tools/vk/vk_hud_inventory.cpp` draw `farlands::ui::block_icon_art::icon_box` from the array `[run: the hotbar in every shot shows the block art and the counts]` | `src/ui/block_icon_art.hpp` | S | block texture array | now |
| Render seam: mesh and drawable handles, the index+generation slot table, frame-thread rule | `render_device_godot.cpp 401`, `render_device_godot.hpp 152` | done | `tools/vk/vk_render_device.cpp` implements the same interface on Vulkan, with its own slot table and the same handle rule [run: every `--stream` run draws through it, docs/v1-plan.md step 1] | `src/render/render_device.hpp` | L | chunk meshing, the frame loop | now |
| Surface upload from the chunk layout streams | `render_device_godot_surface.cpp 158`, `render_device_godot_surface.hpp 37` | done | `tools/vk/vk_render_device_upload.cpp` builds the vertex input from `kChunkStream*` and uploads one-shot through a staging buffer [run: `--stream` draws the meshes the game's mesher built] | `src/mesh/mesh_streams.hpp` | M | render seam | now |
| Frame report: the viewport's timings and the engine's own monitors | `render_stats_source_godot.cpp 152`, `render_stats_source_godot.hpp 39` | partial | `tools/vk/vk_scene_report.cpp` and the device's own counters print `1s:` and `ran` lines; the game's report screens and its monitors have no V1 reader [present] | `src/engine/render_stats_source.hpp` | M | debug screens | later |
| (shader) `voxel_shader.gdshader` -- the terrain material: sky light, AO, block noise, fog, the material switches | `assets/shaders/voxel_shader.gdshader 401` | done | `tools/vk/shaders/chunk.vert`, `chunk.frag`, `environment.glslinc`, `fog.glslinc`, `vk_pipeline.cpp` [run: all terrain shots, docs/v1-plan.md step 9] | `no -- lives in the shader (GLSL, ported to tools/vk/shaders)` | L | block texture array, environment buffer | now |
| (shader) `voxel_shader_water.gdshader` -- the water material: flow, grain, sky light with no AO, shimmer, the sun's glint | `assets/shaders/voxel_shader_water.gdshader 438` | done | `tools/vk/shaders/water.frag`, `water.vert`, `vk_water.cpp` as the device's second material [run: `--pond`, docs/v1-plan.md step 9] | `no -- lives in the shader (GLSL, ported to tools/vk/shaders)` | L | liquid surface, environment buffer | now |
| (shader) `lod_grid.gdshader` -- the far field's tiles, their merge and the horizon's clip | `assets/shaders/lod_grid.gdshader 249` | done | `tools/vk/shaders/lod.vert`, `lod.frag`, `vk_lod_pipeline.cpp`, `vk_lod_presenter.cpp` [run: `--far`, `[v1] far: 361 tiles, 4941 quads`] | `no -- lives in the shader (GLSL, ported to tools/vk/shaders)` | L | far field | now |
| (shader) `clouds.gdshader` -- the cloud sheet's coverage and its fade | `assets/shaders/clouds.gdshader 37` | done | `tools/vk/shaders/clouds.vert`, `clouds.frag`, `vk_clouds.cpp` [run: clouds in every sky shot] | `no -- lives in the shader (GLSL, ported to tools/vk/shaders)` | S | cloud layer generation | now |
| (shader) `block_noise.gdshaderinc` -- the block makers' grain, shared by terrain and water | `assets/shaders/block_noise.gdshaderinc 82` | done | `tools/vk/shaders/block_noise.glslinc`, included by `chunk.frag` and `water.frag` [run: `--set noisy_blocks=...`, docs/v1-plan.md step 8] | `no -- lives in the shader (GLSL, ported to tools/vk/shaders)` | S | terrain and water materials | now |
| (shader) `world_horizon.gdshaderinc` -- the horizon-to-zenith grade and the sun's scatter | `assets/shaders/world_horizon.gdshaderinc 100` | done | `tools/vk/shaders/sky.vert`, `sky.frag`, `vk_sky.cpp` as a full-screen pass [run: every shot's sky] | `no -- lives in the shader (GLSL, ported to tools/vk/shaders)` | M | environment buffer | now |
| (shader) `body_shader.gdshader` -- a mob's skinned body | `assets/shaders/body_shader.gdshader 23` | partial | `tools/vk/vk_mobs.cpp` (`draw_parts`) draws the model's own triangles from the `.obj` with a flat tint per part and the limb swing; no skin texture, no skinning [run: `--mob goblin`] | `no -- lives in the shader (GLSL, no V1 port)` | S | mob model, skin | later |
| (shader) `body_batch.gdshader` -- many bodies in one draw | `assets/shaders/body_batch.gdshader 17` | not started | none; V1 hands every part triangle to the overlay, one batch per frame, with no instancing [present] | `no -- lives in the shader (GLSL, no V1 port)` | S | body shader | later |
| (shader) `item_lighting.gdshaderinc` -- item shading: the light an item takes, in hand and on the ground | `assets/shaders/item_lighting.gdshaderinc 225` | partial | `tools/vk/vk_hud_items.cpp` draws a drop as one atlas quad; `tools/vk/vk_items.cpp` steps the drop's physics. The lighting model is not there [run: `--drop`] | `no -- lives in the shader (GLSL, no V1 port)` | M | dropped items, viewmodel | later |
| (shader) `item_shader.gdshader` -- the item material that calls the lighting include | `assets/shaders/item_shader.gdshader 8` | partial | same as `item_lighting`: `tools/vk/vk_hud_items.cpp` draws the quad, without the material [run: `--drop`] | `no -- lives in the shader (GLSL, no V1 port)` | S | item lighting | later |
| (shader) `viewmodel_shader.gdshader` -- the first-person hand and the held item | `assets/shaders/viewmodel_shader.gdshader 7` | not started | none; `grep -rln viewmodel tools/vk` is empty, V1 draws no first-person model [present] | `no -- lives in the shader (GLSL, no V1 port)` | S | viewmodel | later |
| (shader) `skin_uv_overlay.gdshader` -- the skin painter's UV overlay | `assets/shaders/skin_uv_overlay.gdshader 29` | not started | none [present] | `no -- lives in the shader (GLSL, no V1 port)` | S | skin maker | last |
| (shader) `block_uv_overlay.gdshader` -- the block painter's UV overlay | `assets/shaders/block_uv_overlay.gdshader 25` | not started | none [present] | `no -- lives in the shader (GLSL, no V1 port)` | S | block painter | last |
| (shader) `pose_pivot_marker.gdshader` -- the pivot debug markers on a rig | `assets/shaders/pose_pivot_marker.gdshader 12` | not started | none; V1 has no rig debug view [present] | `no -- lives in the shader (GLSL, no V1 port)` | S | rig and pose tooling | last |
| (shader) `world_bend.gdshaderinc` -- the curved-world bend applied to the world materials | `assets/shaders/world_bend.gdshaderinc 118` | not started | none; V1's `chunk.frag` has no bend term [present] | `no -- lives in the shader (GLSL, no V1 port)` | M | terrain, water, clouds | last |

## Post effects

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Blur chain: the downsample and blur passes the post effects are built on | `blur_chain.cpp 255`, `blur_chain.hpp 108` | not started | none; no post-effect pass exists in V1 (`ls tools/vk` has no blur) [present] | `no -- lives in the adapter` | M | post effects (screen-effect stack) | later |
| The screen-effect stack: the registry of `data/shaders.json`, its public API and one node per effect | `shader_overlay.cpp 408`, `shader_overlay.hpp 167`, `shader_overlay_internal.hpp 11` | done | `src/render/screen_effects.*` is the registry for `data/shaders.json` (the six kinds, the pass depths) and the stack's API -- add, remove, enable, strength, the enabled order -- with test_screen_effects; no renderer walks it yet | `data/shaders.json` is the registry; the node is the adapter | L | The five kinds below, the settings Shaders page | next |
| The five kinds: a screen pass, a world pass, a previous-frame pass, a world-material effect, a camera effect | `shader_overlay_layers.cpp 164` | not started | -- | no -- lives in the adapter | L | The screen-effect stack | later |
| The frame walk: order, back-buffer copies, the two history viewports, the vertex effects | `shader_overlay_process.cpp 188` | not started | -- | no -- lives in the adapter | L | The five kinds | later |
| Camera jitter: an effect with no shader, writing and taking back the camera's own offset | `shader_overlay_process.cpp 188` (the camera kind) | not started | -- | no -- lives in the adapter | S | The frame walk | later |
| God rays, driven: the sun projected to screen space, faded at the horizon and behind the camera | `godrays_overlay.cpp 124`, `godrays_overlay.hpp 64` | not started | -- | `src/ui/godrays_math.hpp` | M | `godrays.gdshader`, the day/night clock | later |
| `anime.gdshader 253`: the world's own picture drawn as an anime frame | -- (shader only) | not started | -- | no -- the pass is the adapter's | L | The screen-effect stack | last |
| `blur.gdshader 68`: the upsample half of the dual-Kawase screen blur | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | `blur_downsample.gdshader` (the chain itself is the blur-chain row) | later |
| `blur_downsample.gdshader 64`: the 5-tap downsample half of the same chain | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | The screen-effect stack | later |
| `crosshair_contrast.gdshader 34`: the reticle turned to whatever is behind it | -- (shader only) | done | `src/render/crosshair_contrast.hpp` is the shader's rule (test_crosshair_contrast) and `tools/vk/vk_crosshair_target.*` takes the aimed block's face layers' mean, feeds `set_crosshair_background` and prints it [run: `--stream --player --cam 0,-60,0,0,260 --edit --frames 120` prints `[v1] crosshair: leaves rgb 0.79 0.35 0.22, 0.43 luminance`] -- the colour is the block's, not the frame behind it | no -- the pass is the adapter's | S | The crosshair | next |
| `crt.gdshader 327`: the picture integrated down to a 240-line set, with its mask and its bend | -- (shader only) | not started | -- | no -- the pass is the adapter's | L | The screen-effect stack | later |
| `godrays.gdshader 128`: radial scatter from the sun's screen position, bounded | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | The god rays driver | later |
| `grain.gdshader 89`: static over the picture, hashed per screen-pixel cell | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | The screen-effect stack | later |
| `hurt_vignette.gdshader 32`: the red edge on a hit and the low-health beat | -- (shader only) | done | `tools/vk/vk_hud_hurt.cpp` draws the edge as five flat bands a side, the hurt window and the low-health beat the stronger of the two, in `docs/v1-shots/hurt.png` [run: `--stream --player --hurt 16 --frames 60 --shot` at health 4, and the sides read red] -- flat quads, not the shader | no -- the pass is the adapter's | S | The hurt overlay | next |
| `inventory_shadow.gdshader 35`: the soft halo behind the inventory panel | -- (shader only) | not started | `tools/vk/vk_hud_inventory.cpp` draws the panel on flat quads, no shadow [present] | no -- the pass is the adapter's | S | The inventory screen | later |
| `inventory_vignette.gdshader 34`: the darkening behind the open inventory | -- (shader only) | not started | `tools/vk/vk_hud_inventory.cpp` draws no backdrop [present] | no -- the pass is the adapter's | S | The inventory screen | later |
| `invert.gdshader 27`: the picture's colours inverted | -- (shader only) | not started | -- | no -- the pass is the adapter's | S | The screen-effect stack | last |
| `phosphor.gdshader 108`: the trail, from the previous frame's own viewport | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | The two history viewports | later |
| `section_shadow.gdshader 44`: one settings section's shadow, measured inside a scrolling rect | -- (shader only) | not started | `tools/vk/vk_menu.cpp` draws rows without a shadow [present] | no -- the pass is the adapter's | S | The settings screens | last |
| `sepia.gdshader 63`: the picture graded to a photograph brown | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | The screen-effect stack | last |
| `ui_sheen.gdshader 112`: a wide warped mottled band sweeping across a card's face | -- (shader only) | not started | -- | no -- the pass is the adapter's | M | The card sheen node | last |

## Mining

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Selected block's outline | `block_outline.cpp 333`, `block_outline.hpp 135`, `block_outline_builder.cpp 77`, `block_outline_builder.hpp 26` | done | `tools/vk/vk_overlay.cpp` builds the box from `src/render/block_outline_mesh.hpp` and draws it after the world [present] -- no run prints its size | `src/render/block_outline_mesh.cpp` | M | world API, aim ray | now |
| Ten-stage break animation over the block | `block_break_overlay.cpp 172`, `block_break_overlay.hpp 69` | done | `tools/vk/vk_overlay_crack.cpp` draws the game's ten pictures over the aimed block as the progress climbs, and the stage is the same `MiningState` the break advances [run: bin/vulkan_v1.exe --mine-demo stone,cactus_pickaxe,120 prints the stages to `stage 1/10` and breaks at 30 ticks] -- the quads' size is still unchecked against the game's picture | no -- lives in the adapter | M | mining (hardness, tool tiers) | now |
| Break chips (one particle burst per broken block) | `block_break_particles.cpp 148`, `block_break_particles.hpp 77` | not started | -- | no -- lives in the adapter | S | break animation | later |
| Hold-to-break: the break curve, its progress, the crack stage, the punch cooldown's mining half | `player_controller_interact.cpp 418`, `player_controller_internal.hpp 89`, `player_controller.cpp 472` | done | holding the left button mines through the game's `BlockEditor`: `src/core/mining_progress.hpp` (`mine_tick`, the ten stages, the tool's speed) and `tools/vk/vk_edit.cpp`; the crack is `tools/vk/vk_overlay_crack.cpp`; the punch cooldown's mining half is `core/mob_loop.hpp`'s `kPunchInterval` -- with a mob under the crosshair the swing lands every 0.5 s and the block behind it is left whole [run: bin/vulkan_v1.exe --mine-demo stone,cactus_pickaxe,120] | `src/core/mining_progress.hpp`, `src/core/mob_loop.hpp` | L | block targeting, block break overlay | now |

## Liquids

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Bucket: pour and fill at the aim point | `player_controller_place.cpp 373` | not started | -- | `no -- lives in the adapter` | M | place path, liquids | later |
| Liquid texture animation: a per-liquid strip, frame hold in game ticks, the loop rule, the saved strip in `user://liquids` (scene `liquid_animator.tscn`) | `liquid_animator.cpp 316`, `liquid_animator.hpp 105` | not started | -- | `src/render/liquid_texture.hpp` | L | texture array upload, liquid generator | later |
| Procedural liquid textures: the water, lava and acid presets, the settings schema and its clamps | `liquid_texture_gen.cpp 190`, `liquid_texture_gen.hpp 43` | not started | -- | `src/render/liquid_texture.hpp`, `src/render/liquid_texture_settings.hpp` | M | -- | later |
| Liquid Texture Lab, the generator half: its panel state, the strip files, generation, the live push into the world | `liquid_texture_lab.cpp 401`, `liquid_texture_lab.hpp 270`, `liquid_texture_lab_files.cpp 356`, `liquid_texture_lab_generate.cpp 177`, `liquid_texture_lab_internal.hpp 88`, `liquid_texture_lab_live.cpp 250` | not started | -- | `src/render/liquid_texture.hpp` | L | liquid generator, animation | last |
| Liquid Texture Lab, the widget half: the slider panel and its layout | `liquid_texture_lab_panel.cpp 321`, `liquid_texture_lab_ui.cpp 360` | not started | -- | `no -- lives in the adapter` | L | liquid lab core, settings widgets | last |

## Player

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Player body: gravity, walk, sprint, sneak, jump, step-up, swim and sink, fall damage, 20 Hz tick with an interpolated eye | `player_controller.cpp 472`, `player_controller.hpp 302` | done | `tools/vk/vk_player.cpp` (`PlayerBody` wraps `PlayerSim`, spawns on the column's top solid cell, feeds it a `PlayerInput`); `src/engine/player_controller.hpp` is the class itself [run: bin/vulkan_v1_release.exe --stream --player --player-demo --frames 240 -- the body walked 5.74 blocks and its eye is 1.62 above the feet] | `src/engine/player_controller.hpp` | L | world collision resolver | now |
| Fly mode: `toggle_fly_mode`, the free camera, its own speed | `player_controller_input.cpp 281`, `player_controller.hpp 302` | done | `tools/vk/vk_scene.cpp` (`free_fly`, `F` key), `tools/vk/vk_camera.cpp` (`update_camera`, 24/120 blocks a second) [run: bin/vulkan_v1_release.exe --stream --fly --frames 120 -- flew 24.7 blocks in 0.77 s, 32.0 blocks/s] | `src/engine/player_controller.hpp` | S | player body | now |
| Item use: a held item's `use` action from `data/items.json` on right click | `player_controller_interact.cpp 418` | not started | -- | `src/core/item_registry.hpp` | M | item registry, place path | later |
| The held item's own light | `player_controller_interact.cpp 418` | not started | -- | `no -- lives in the adapter` | S | held mesh | later |
| Place block: the aim test, the merge rules (slab on slab, stairs, snow), the mud variant, the cell-hits-body refusal | `player_controller_place.cpp 373`, `player_controller.cpp 472` | done | `src/world/block_placement.*` is the game's placement decision as plain values -- the held offer's face variant, the slab merge and half split, the stair's rotation, the wall's thickening -- and both the Godot adapter (`src/godot_bindings/player_controller_place.cpp`) and `tools/vk/vk_edit.cpp` call it; `BlockEditor::place_block` still decides the mud variant and the write; the body test runs on the resolved cell [run: bin/vulkan_v1_release.exe --stream --player --player-demo --edit --frames 420 prints `[v1] edit: placed ... wrote 1`] | `src/world/block_placement.cpp` | L | block targeting, editor | now |
| Player signals: place/punch strikes, hand swap, break, damaged, died, respawned, wand clicks, spawn egg | `player_controller_signals.cpp 47`, `player_controller.hpp 302` | not started | -- | `no -- lives in the adapter` | S | -- | later |
| Inventory glue on the node: hotbar accessors, craft from the 2x2 grid, texture pack switching, the menu-open flags, inventory save/load | `player_controller_inventory.cpp 278`, `player_controller.hpp 302` | done | `tools/vk/vk_hud_inventory.cpp`, `tools/vk/vk_hud_crafting.cpp`, `tools/vk/vk_stream.cpp` (`load_inventory`, `save_state`), and the texture pack: `src/render/texture_pack_files.*` lists `user://packs` and resolves a face, `tools/vk/vk_texture_sources.cpp` prefers it over `assets/textures/blocks`, and `--texturepack <name>` asks for one [run: bin/vulkan_v1_release.exe --stream --user <dir> --texturepack demo --frames 8 prints `[v1] texturepack: demo, 1 faces resolved`] | `src/core/inventory.hpp`, `src/core/crafting.hpp`, `src/render/texture_pack_files.cpp` | L | inventory UI, crafting table | now |
| The node rebuilding its missing `Player/PlayerModel` child | `player_controller_body.cpp 53` | not started | -- | `no -- lives in the adapter` | S | third-person model | last |
| Third-person body: the rig's pivots (chest, shoulders, neck), `player.glb`, the body material | `player_model.cpp 311`, `player_model.hpp 372`, `player_model_rig.cpp 232`, `player_model_internal.hpp 70` | not started | -- | `no -- lives in the adapter` | L | model pipeline (glTF load), skin | later |
| Animation clips and the blend tree: the retargeted library, idle/walk/run blending, time scale | `player_model_clips.cpp 285` | not started | -- | `no -- lives in the adapter` | L | third-person body, clip retargeting | later |
| Held meshes in the hand: a block's own boxes, or an item's flat sprite | `player_model_held_mesh.cpp 69`, `player_model_hands.cpp 448` | not started | -- | `no -- lives in the adapter` | M | third-person body, item poses | later |
| Hands and the third-person strike: the hotbar-fed main hand, the measured grip, the swing | `player_model_hands.cpp 448` | not started | -- | `no -- lives in the adapter` | M | clips, held mesh | later |
| Walk pose and its baked pose tables, for the batched crowd pass | `player_model_pose.cpp 342` | not started | -- | `no -- lives in the adapter` | L | third-person body | later |
| Skin: the body albedo, the material, the Skin Maker's image operations | `player_model_skin.cpp 299`, `player_model.hpp 372` | not started | -- | `no -- lives in the adapter` | L | third-person body | last |
| The model's ClassDB surface: methods, signals, properties for GDScript | `player_model_bindings.cpp 246` | not started | -- | `no -- lives in the adapter` | S | -- | last |
| Health bar: 20 half-hearts from the game's 9x9 art, laid out by the shared rule | `healthbar.cpp 230`, `healthbar.hpp 101` | done | `tools/vk/vk_hud.cpp` (`draw_vitals`) over `src/ui/vitals_bar.hpp` [present: `--stream --hurt 25` runs to completion and writes no line about the bar, so nothing here is a recorded measurement -- the picture is `docs/v1-shots/vitals-bars.png`] | `src/ui/vitals_bar.hpp` | M | HUD renderer | now |
| Air bar: the breath row, bubbles filled by ticks of air | `airbar.cpp 149`, `airbar.hpp 66` | done | `tools/vk/vk_hud.cpp` (`draw_vitals`), `--air N` on the command line [present: `--stream --air 120` runs to completion and writes no line about the bubbles; the picture is `docs/v1-shots/vitals-bars.png`] | `src/ui/vitals_bar.hpp` | S | HUD renderer, breath in `PlayerSim` | now |
| Hurt overlay: the red edge that flashes on a hit, the heartbeat under low health | `hurt_overlay.cpp 98`, `hurt_overlay.hpp 56` | not started | -- | `src/ui/hurt_beat.hpp` | M | health bar, damage signals | next |
| Death screen: a dim red sheet, `You died!`, a Respawn button | `death_screen.cpp 142`, `death_screen.hpp 50` | done | `tools/vk/vk_hud_death.cpp`: the dim sheet, the `You died!` line and the Respawn button, with hover, Enter and click, drawn from `tools/vk/vk_hud.cpp` (`draw_vitals` at zero health), which also hides the bar and the name behind it [run: bin/vulkan_v1_release.exe --stream --player --hurt 25 --cam 0,700,0 --clock 1 --frames 8 --shot; two runs wrote the same bytes] [picture: `docs/v1-shots/death-respawn.png`] | `no -- lives in the adapter` | S | respawn | now |
| Respawn: full health, back to the captured spawn, the `respawned` signal | `death_screen.cpp 142`, `player_controller.hpp 302` | done | `tools/vk/vk_player.cpp`: the spawn point is captured when the body is placed, a body at zero health goes dead (it stops moving and prints one line) and `respawn()` puts it back at full health, the inventory untouched as the game's own death keeps it; the death sheet's Respawn button and `--respawn-after N` both set the same request (`Hud::take_respawn_requested`, `tools/vk/vk_scene.cpp`) [run: bin/vulkan_v1_release.exe --stream --player --hurt 25 --respawn-after 10 --frames 200 -- "respawned at 0.50,251.02,0.50, 20 of 20 half-hearts, 1 respawn"] [run: bin/vulkan_v1.exe --mob-demo -- "death: 4 blows of 6.0 ... respawned at 0.00,1.00,0.00 with 20.0, inventory kept"] [run: bin/vulkan_v1.exe --stream --player --cam 40,300,40 --mob goblin --frames 12000 -- 131 blows landed, 100 refused by the window, the body died and respawned twice] | `src/engine/player_controller.hpp` | S | death screen | now |
| Compass: the eight-direction letter top-centre, re-read ten times a second, the four menu flags | `compass_hud.cpp 123`, `compass_hud.hpp 56` | not started | -- | `no -- lives in the adapter` | S | HUD renderer | later |

## Mobs

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Mob stats from `data/mobs.json` | `mobs.cpp 65`, `mobs.hpp 36` | done | `tools/vk/vk_mobs.cpp`: loads both files through `load_mob_config`, prints each mob's numbers [run: --mob goblin] | `src/core/mob_attributes.*` (loader + registry, built into the test binary) | M | -- | now |
| Behaviour profiles from `data/behaviors.json` | `mob_behaviors.cpp 279`, `mob_behaviors.hpp 70`, `goblin_behavior.cpp 171` | done | `tools/vk/vk_mobs.cpp`: loads via `load_mob_config`; the goblin's profile is what its tick reads [run: --mob-demo] | `src/core/mob_behavior*` (parse, validate, policy) | M | Mob stats | now |
| The pace rule: blocks a second from `speed` | `goblin_config.hpp 193` | done | `tools/vk/vk_mobs.cpp` calls `mob_pace::move_speed` and `speed_multiplier` per state [run: --mob goblin]; pinned by `tests/test_mob_pace.cpp` | `src/core/mob_pace.*` (the node header now only names it) | S | -- | now |
| A mob body on the 20 Hz sim | `mob_body.cpp 168`, `mob_body.hpp 145`, `goblin_body.cpp 273`, `goblin_ground.cpp 300` | done | `tools/vk/vk_mobs.cpp`: a `PlayerSim` with the data's height 1.44, step height, fall distance and knockback resistance, ticked at 20 Hz [run: --mob goblin --mob-walk] | `src/engine/player_controller.hpp` (one sim for the player and every body) | L | The pace rule | now |
| Placing a body on the ground, and a goblin turning up on its own | `goblin_spawn.cpp 386`, `goblin_spawn.hpp 134` | done | `Mobs::set_timed_spawn` is off by default (D3), so the game's world has no goblin until `--mob` or `--mob-spawn` [run: `--stream --mob goblin` prints `timed spawn off -- one body from --mob, none arrives by itself`; adding `--mob-spawn` prints `on -- one every 200 ticks, 4 at most`] | `no -- the scan is written in tools/vk/vk_mobs.cpp` (the player's own is in `src/engine`) | M | A mob body | now |
| Idle: a stroll along a planned route | `goblin_think.cpp 448` | done | `src/core/mob_stroll.hpp` holds the roll, the reach and the rest (test_mob_stroll); `vk_mob_fight.cpp` plans and walks the stroll. Not shown in a run: the roll is 1/120 a tick, so a short run does not raise one | `src/core/mob_behavior_policy.*` | L | Route planning | now |
| Anger, chase and flee, and a blow that has a consequence | `goblin_think.cpp 448`, `goblin_frame.cpp 209` | done | `tools/vk/vk_mob_fight.cpp`: notice, chase, press, a blow every 20 ticks through `PlayerBody::hurt`, which now opens the game's own 20-tick hurt window and runs armor (`src/core/mob_hurt.hpp`) [run: --mob-demo]; note below | `src/core/mob_behavior_policy.*` (decision), `src/core/mob_loop.*`, pinned by `tests/test_mob_loop.cpp` | L | Idle stroll, Route planning | now |
| Route planning: A*, replan, give up after three seconds | `goblin_plan.cpp 213` | done | `tools/vk/vk_mob_route.cpp`: the chase builds the game's `NavField` over the streamed map, replans once a second, walks its waypoints [run: --mob-demo] -- no A*, no three-second give-up | `src/pathfinding/nav_field.*`, `src/pathfinding/block_class.hpp` (block to cell) | M | -- | now |
| One route drain shared by every poller | `nav_route_cache.cpp 164`, `nav_route_cache.hpp 38` | not started | -- | `no -- the cache exists to share one Godot job-queue drain` | S | Route planning | last |
| Movement: steering, step-up, jumps, swimming | `goblin_move.cpp 468` | done | `src/core/mob_swim.hpp` holds the stroke, the float and the shore numbers (test_mob_swim); the wet tick in `vk_mob_fight.cpp` presses the stroke and prints `swimming at ...`. No run has put a body in water yet | `src/engine/player_controller.hpp` (the step, jump and swim rules) | L | Route planning | now |
| The per-frame order of a live mob | `goblin_frame.cpp 209` | done | `tools/vk/vk_mobs.cpp`: a 20 Hz accumulator runs `mob_loop::step`, then the body's `PlayerSim` ticks [run: --mob-demo] -- no sleep or crowd poll | `src/core/mob_loop.*` (the tick, as `Fight`), pinned by `tests/test_mob_loop.cpp` | M | Anger, chase and flee | now |
| Sleep tiers: a parked body wakes when the player arrives | `goblin_sleep.cpp 201`, `mob_sleep.cpp 228`, `mob_sleep.hpp 88` | not started | -- | `src/engine/sleep_policy.*` | L | Crowd poll | later |
| The crowd node: one poll, the asleep budget, separation dispatch | `mob_crowd.cpp 382`, `mob_crowd.hpp 164`, `mob_crowd_solve.cpp 78` | not started | -- | `src/engine/sleep_policy.*`, `src/pathfinding/nav_field_service.*` | L | Sleep tiers | later |
| Body against body: the push solve | `bodies.cpp 361`, `bodies.hpp 155` | not started | -- (no body pushes another yet) | `src/engine/entity_push.*` | M | Crowd poll | later |
| One instanced draw for a crowd | `body_batch.cpp 143`, `body_batch.hpp 151`, `body_batch_slots.cpp 243`, `goblin_model_batch.cpp 354` | not started | -- (V1 emits one body's triangles per frame into the overlay batch) | `no -- MultiMesh and per-instance custom data are the adapter's` | L | The goblin's own model | later |
| Baked walk and run pose tables for a crowd | `body_pose.cpp 116`, `body_pose_frame.cpp 457`, `body_pose_internal.hpp 229` | not started | -- | `src/core/mob_rig.*` (the swing angles, not the tables) | L | One instanced draw | later |
| Clip retargeting onto the body's rig | `clip_retarget.cpp 287`, `clip_retarget.hpp 143` | not started | -- | `no -- Animation resources do not exist outside the engine` | M | Baked poses | last |
| Looting: walk to a pile, take one, keep a tool, throw the rest back | `goblin_loot.cpp 321` | done | `Mobs::take_loot` and `src/core/mob_loot.hpp` take, keep a tool, keep a torch in the offhand and throw the rest back (test_mob_loot); the pile must settle first, which is the game's own age gate [run: `--mob-loot-demo` prints `looted 1 stone`, `throws the stone back`, `taken 1, main hand 0, offhand 0 -- the pile was reached`, exit 0] | `src/engine/item_body_solver.*` (the pile's body), `src/core/inventory.hpp` (the take) | L | Route planning | next |
| Equipment dice and the offhand torch | `mob_equipment.cpp 58`, `mob_equipment.hpp 46` | done | `src/core/mob_equipment.hpp` rolls the offhand (test_mob_equipment) and `Mobs::set_forced_offhand_roll` lets a run fix the dice [run: `--stream --mob goblin --mob-roll 0.1` prints `offhand roll 0.100 (forced) of 0.25 for torch -- carries it`] | `no -- lives in the adapter` (the roll is taken as an argument, so a probe can pin it) | S | Mob stats | next |
| Carried torches light the world | `mob_lights.cpp 93`, `mob_lights.hpp 102`, `mob_lights_gather.cpp 264`, `mob_lights_internal.hpp 53` | not started | -- | `src/render/entity_lights.hpp` | L | Equipment dice | later |
| Loot on death from `data/loot_tables.json` | `loot_tables.cpp 55`, `loot_tables.hpp 33`, `goblin_loot.cpp 321` | done | a dead body's kit and its loot table go into the drops at its feet (`Mobs::finish_death`) [run: `--stream --mob goblin --mob-kill` prints `goblin died at 3.50,245.02,0.50 -- 2 loot drops`, `leaves silver_coin x2`, `leaves pebble x4`] | `src/core/loot_table.*` (table, dice), `src/core/mob_loop.*` (`loot_table_for`) | S | Mob stats | next |
| The goblin node and the state its probes read | `goblin.cpp 304`, `goblin.hpp 416`, `goblin_properties.cpp 294`, `goblin_members.hpp 165`, `goblin_state_fields.hpp 118`, `goblin_internal.hpp 69`, `goblin_sim_view.hpp 167` | not started | -- | `no -- lives in the adapter` (a V1 mob is not a node) | L | A mob body | last |
| The goblin's own model: six parts, limb swing | `goblin_model.cpp 291`, `goblin_model.hpp 204`, `goblin_model_rig.cpp 259`, `goblin_model_internal.hpp 132` | partial | `tools/vk/vk_mobs.cpp`: parses `assets/models/Goblin.obj`, draws its parts as world triangles, turns legs and arms about their joints [present] -- no run has put a goblin on screen, and there is no skin texture, only a tint | `src/core/obj_model.*` (parse), `src/core/mob_rig.*` (swing) | L | A mob body | now |
| The zombie | `zombie_model.cpp 39`, `zombie_model.hpp 33` | done | `tools/vk/vk_mobs.cpp` loads `zombie.obj` for a `zombie` and its `data/mobs.json` numbers drive the sim [run: `--stream --mob zombie` prints `[v1] mob: zombie.obj -- 6 parts, 72 triangles, 2.000 blocks tall` and `zombie at 3.50,245.02,0.50 -- height 2.00, speed 0.23 (2.19 blocks/s, 0.51 of the player's walk), health 20.0, damage 3.0`] | `src/core/mob_attributes.*`, `data/mobs.json`, `assets/models/zombie.obj` | M | The goblin's own model, Anger and chase | next |
| The training dummy | `dummy.cpp 163`, `dummy.hpp 146` | not started | -- | `no -- the adapter's own clone` (vanilla knockback, gravity and drag) | M | A mob body | last |
| The navigation trace and its dev overlay | `nav_trace.cpp 213`, `nav_trace.hpp 143`, `nav_trace_internal.hpp 64`, `nav_trace_player.cpp 141`, `nav_trace_session.cpp 219` | not started | -- | `src/pathfinding/nav_view.*` | M | Route planning | last |
| Held-item poses from `data/items.json` | `item_poses.cpp 115`, `item_poses.hpp 43` | not started | -- | `no -- returns Godot transforms for two hands` | S | The viewmodel | last |

V1's goblin loop, in one place (`--mob-demo` is the run that shows it). The body notices the
player inside its aggro range and rolls the anger window its entry asks for; it chases along the
game's own `NavField`, replanned once a second, and presses at the target no route reaches; it
swings once every 20 ticks, and that blow goes through `PlayerBody::hurt`, which is what the HUD's
health row reads. A player's swing reaches it through `vk_edit`'s interaction path at the punch's
3-block reach. Its death rolls `data/loot_tables.json` on the mob's own name and leaves V1's piles.
Not ported: the route give-up after three seconds, the jump and the steer, the hurt window and
armor, and the body's walk to its loot. How the goblin looks and how the fight feels cannot be
checked on this machine -- no window run exists here.

## Items

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Tool loader: the `tool` block of `data/items.json` into tool items, their durability and use (scene `tool_loader.tscn`) | `tool_loader.cpp 338`, `tool_loader.hpp 68` | not started | `--` (V1 places blocks only; tools are not in `data/block_definitions.json`) | no -- lives in the adapter | M | items, mining | later |
| A dropped item: spawn, body, gravity, the ground it lands on | `dropped_items.cpp 378`, `dropped_items.hpp 183`, `dropped_items_body.cpp 277`, `dropped_items_internal.hpp 82` | done | `tools/vk/vk_items.cpp`, `tools/vk/vk_hud_items.cpp` (billboards), the game's own solver `src/engine/item_body_solver.hpp` [run: `--drop`, `docs/v1-shots/item-drop.png`] | `src/engine/item_body_solver.hpp` | L | world collision, block icon art | now |
| Two piles that meet merge; a pile underfoot goes into the pack; pickup reach | `dropped_items_merge.cpp 376` | done | `tools/vk/vk_items.cpp` (`merge`, `take_near`) [run: `--drop2` prints the merge and the pickup] | `src/engine/item_body_solver.hpp` | M | dropped item | now |

## UI

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Crosshair: the span geometry the reticle is drawn from | `crosshair.cpp 155`, `crosshair.hpp 158`, `crosshair_draw.cpp 91` | done | `tools/vk/vk_overlay_marks.cpp` (`add_crosshair`, `push_crosshair_quad`) builds the game's own spans through `crosshair_shape`, and every Gui-page row is applied by `tools/vk/vk_apply_gui.cpp` (enabled, colour, length, thickness, spacing, rotation, contrast, the dot and the outline/fill families) [run: bin/vulkan_v1_release.exe --stream --set cross_length=15 --set outline_thickness=0.2 --frames 8 --shot] | `src/render/crosshair_shape.hpp` | M | settings: crosshair page | now |
| Crosshair settings binding and the shape preview | `crosshair_bindings.cpp 106`, `crosshair_preview.cpp 145`, `crosshair_preview.hpp 50` | not started | none; `grep -rn "cross_" tools/vk` finds no settings reader [present] | `src/render/crosshair_shape.hpp` | M | settings: crosshair page, UI preview | later |
| Hotbar: nine slots, selection frame, scale with the screen | `hotbar.cpp 466`, `hotbar.hpp 137`, `hotbar_draw.cpp 275`, `hotbar_internal.hpp 35` | done | `tools/vk/vk_hud.cpp` (`draw_inventory`: the bar, the frame, `scale_ = 3.0f`), `tools/vk/vk_ui.cpp` [run: `docs/v1-shots/hud-hotbar.png`] | no -- lives in the adapter (the atlas is `assets/textures/gui/hotbar.png`) | M | block icon art, UI art | now |
| Held item's name over the bar | `item_names.cpp 84`, `item_names.hpp 45` | done | `tools/vk/vk_hud.cpp` draws the title-cased name from `src/ui/item_names.cpp`, linked into V1 [run: "Stone" in `docs/v1-shots/hud-hotbar.png`] | `src/ui/item_names.hpp` | S | hotbar | now |
| Inventory screen: 36 slots, the 2x2 grid, the hand stack, the panel's geometry | `inventory.cpp 412`, `inventory.hpp 234`, `inventory_draw.cpp 216`, `inventory_slots.cpp 184`, `inventory_internal.hpp 121` | done | `tools/vk/vk_hud_inventory.cpp`, `tools/vk/vk_hud.cpp` (`panel_geometry`, `draw_slot_contents`), `src/ui/inventory_layout.hpp` for the hit test [run: `--inventory`, `docs/v1-shots/inventory-crafting.png`] | `src/ui/inventory_layout.hpp`, `src/core/inventory.hpp` | L | hotbar, item names, UI art | now |
| Craft preview from the 2x2 grid (result cell, one result into the hand) | `inventory_preview.cpp 178`, `inventory_craft.cpp 276` | done | `tools/vk/vk_hud.cpp` (`craft_preview`, `take_output`), `src/ui/craft_cells.hpp` [run: `docs/v1-shots/inventory-crafting.png` shows the grid and the output] | `src/ui/craft_cells.hpp`, `src/ui/crafting_table_layout.hpp` | M | recipes data, inventory input | now |
| Crafting table screen: the 3x3 grid, its slots, its output | `crafting_table_menu.cpp 414`, `crafting_table_menu.hpp 233`, `crafting_table_menu_craft.cpp 241`, `crafting_table_menu_draw.cpp 287`, `crafting_table_menu_slots.cpp 422` | done | `tools/vk/vk_hud_crafting.cpp` (`open_table`, `draw_table`), `src/ui/crafting_table_layout.hpp` [run: `--table`, `docs/v1-shots/crafting-table.png`] | `src/ui/crafting_table_layout.hpp`, `src/ui/craft_cells.hpp` | L | craft preview, UI art | now |
| Tooltips on a hovered row or slot (scene `tooltips.tscn`) | `tooltips.cpp 198`, `tooltips.hpp 72` | not started | `--` | no -- lives in the adapter | M | inventory screen, settings rows | later |
| Viewmodel root: the hand rig, its state and its transform | `viewmodel.cpp 340`, `viewmodel.hpp 233`, `viewmodel_internal.hpp 49` | not started | `--` | no -- lives in the adapter | L | player model, viewmodel meshes | later |
| The arm and its skin | `viewmodel_arm.cpp 167` | not started | `--` | no -- lives in the adapter | M | viewmodel root, skin manager | later |
| The held block or item in the hand | `viewmodel_item.cpp 365`, `viewmodel_meshes.cpp 99`, `viewmodel_meshes.hpp 33` | not started | `--` | no -- lives in the adapter | L | hotbar selection, block icon mesh | later |
| Swing and use poses | `viewmodel_pose.cpp 89`, `viewmodel_pose.hpp 59` | not started | `--` | no -- lives in the adapter | M | viewmodel root, mining | later |
| Viewmodel lighting: the hand shaded by the block light it stands in | `viewmodel_light.cpp 62` | not started | `--` | no -- lives in the adapter | S | viewmodel root, lighting | later |
| The viewmodel's HUD half: hurt shake, the hand's own overlay | `viewmodel_hud.cpp 269` | not started | `--` | no -- lives in the adapter | M | viewmodel root, hurt overlay | later |
| Skin manager: which skin a body wears, its file, its palette | `skin_manager.cpp 274`, `skin_manager.hpp 149` | not started | `--` | no -- lives in the adapter | M | player model, mob bodies | later |
| Skin pixels: the atlas's rectangles and the face layout | `skin_pixels.cpp 120`, `skin_pixels.hpp 36` | not started | `--` | no -- lives in the adapter | S | skin manager | later |
| Skin preview: the 2D portrait the maker and the menu draw, and its paint pass | `skin_preview.cpp 419`, `skin_preview.hpp 145`, `skin_preview_paint.cpp 285` | not started | `--` | no -- lives in the adapter | L | skin pixels, UI art | later |
| UI art: the panel, button and frame atlas and its nine-slice rules | `ui_art.cpp 283`, `ui_art.hpp 68` | done | `src/ui/ui_art.hpp` is the nine-slice rule with a test; `tools/vk/vk_ui_atlas.cpp` loads `effect_background.png` and `button_square.png` into the gui atlas beside the hotbar, the hearts and the cards, each with its cap as a fraction of its own image, and `tools/vk/vk_menu_widgets.cpp` draws the panel as nine textured quads (a flat frame stays as the fallback when the image is missing) [shot: `docs/v1-shots/menu.png` shows the game's panel art with its frame] | no -- lives in the adapter | M | UI atlas | now |
| UI scale: one screen scale for every panel (scene `ui_scale.tscn`) | `ui_scale.cpp 35`, `ui_scale.hpp 61` | done | `src/ui/ui_scale.hpp` is the game's rule and `tools/vk/vk_hud.cpp` sets `scale_ = ui_scale::screen_scale(height, choice)` (test_ui_scale), so one scale serves every panel | no -- lives in the adapter | S | none | next |
| Block curtain: the screen wipe that hides a world change | `ui_block_curtain.cpp 276`, `ui_block_curtain.hpp 183`, `ui_block_curtain_draw.cpp 53`, `ui_block_curtain_internal.hpp 112`, `ui_block_curtain_measure.cpp 442`, `ui_block_curtain_world.cpp 204` | not started | `--` | no -- lives in the adapter | L | UI art, world | later |
| UI shatter: an icon or panel breaking apart when it is consumed | `ui_shatter.cpp 168`, `ui_shatter.hpp 143`, `ui_shatter_internal.hpp 34`, `ui_shatter_motion.cpp 227` | not started | `--` | no -- lives in the adapter | M | UI art | later |
| Icon throw: the icon that leaves the hand when an item is used | `ui_icon_throw.cpp 134`, `ui_icon_throw.hpp 63` | not started | `--` | no -- lives in the adapter | M | dropped items, UI art | later |
| Chat box: the log, the history, the input line, the four colours, the fade after a line | `chat.cpp 370`, `chat.hpp 182`, `chat_internal.hpp 98`, `chat_draw.cpp 218` | done | `tools/vk/vk_chat.cpp`, `tools/vk/vk_hud_chat.cpp`, `src/ui/chat_line.hpp` for history and words [run: `--chat`, `docs/v1-shots/chat.png`] | `src/ui/chat_line.hpp` | L | UI art, the clock | now |
| Tab completion and the candidate cycle | `chat_complete.cpp 392` | done | `tools/vk/vk_chat.cpp` (`complete`), `src/ui/chat_line.hpp` (`candidates`) [present] | `src/ui/chat_line.hpp` | M | chat box | now |
| Biome names in chat (the word `/locatebiome` answers with) | `chat_biome.cpp 133` | not started | `--` (`/locatebiome` is not in V1) | no -- lives in the adapter | S | `/locatebiome`, biome search | later |

## Settings pages

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Pause menu: Resume, Settings, Shaders, Controls, Tools over the dimmed world | `settings_menu_pages.cpp 264` | done | `tools/vk/vk_menu.cpp` (`ScreenMode::kPause`, the five rows in `kPauseRows`) over `tools/vk/vk_menu_draw.cpp` and `tools/vk/vk_hud_input.cpp`, opened by `--pause` (`Hud::startup_screens`) or Escape; Resume closes it, Settings opens General (page 0), Shaders opens V1's lighting page (the game's per-shader list is its own row), Controls the bindings page, and Quit/Tools are answered by the driver (`Menu::take_pause_action`) [run: bin/vulkan_v1_release.exe --stream --pause --cam 0,700,0 --clock 1 --frames 8 --shot; two runs wrote the same bytes] [picture: `docs/v1-shots/pause-menu.png`] | `no -- lives in the adapter` | M | UI art, settings page | now |
| The settings page itself: the title band, the scrolling body, the footer, the flat page and the card preview | `settings_menu_pages.cpp 264`, `settings_menu_frame.cpp 460` | done | `vk_menu_draw.cpp` and `vk_menu_widgets.cpp` draw the title band, the section band, the framed body, the rows as their controls, the footer hints and a scrollbar; `vk_menu_pointer.cpp` scrolls the body and clips its rows [shot: `--stream --menu --frames 40 --shot` in `docs/v1-shots/menu.png` shows `Settings . 1/8 General`, `< 2 / 4 >`, sliders and the footer] -- the card preview is not drawn | `src/ui/settings_table.hpp` | L | UI art, UI scale | now |
| General page (render distance, the game's general rows) | `settings_menu_pages_general.cpp 196` | done | `tools/vk/vk_menu.cpp` lists the rows; all four are hooked in `tools/vk/vk_apply_general.cpp`: `distance` moves the streamer's ring and the fog, `scale` the HUD's interface scale, `fps_cap` the frame limiter, `fps_counter_interval` the HUD's readout object (the F3 readout itself is Brief 22) [run: bin/vulkan_v1_release.exe --settings-demo -- "prediction 3 rows, 3 applied ... matches"] [run: bin/vulkan_v1_release.exe --stream --set fps_cap=30 --frames 60 -- "settings: fps cap 30"] [run: bin/vulkan_v1.exe --ui-demo] | `src/ui/settings_table_general.hpp` | M | settings page | now |
| Sky page | `settings_menu_pages_sections.cpp 376` | partial | `tools/vk/vk_menu.cpp` lists the ten rows; the six sky/cloud colours and the two cloud numbers are hooked in `tools/vk/vk_apply_lighting.cpp` (the environment mixes day and night, `tools/vk/vk_environment.cpp`, and the cloud pass draws `cloud_layers` at `cloud_layer_spacing`); `godrays` and `godrays_quality` still have no hook and print "not applied in V1" (`print_not_applied` in `tools/vk/vk_apply.cpp`) [run: bin/vulkan_v1_release.exe --stream --set day_zenith_color=1,0,0,1 --frames 8 -- "settings: day_zenith_color 1.000,0.000,0.000"] [run: bin/vulkan_v1.exe --settings-demo] | `src/ui/settings_table_general.hpp` | M | settings page, environment | next |
| Lighting page | `settings_menu_pages_sections.cpp 376` | done | `tools/vk/vk_menu.cpp` lists the eight rows; all are hooked in `tools/vk/vk_apply_lighting.cpp`: the four sky colours feed `tools/vk/vk_environment.cpp`'s day/night mix, the two cloud colours the cloud pass, and `cloud_layers`/`cloud_layer_spacing` the loop in `tools/vk/vk_clouds.cpp` [run: bin/vulkan_v1_release.exe --stream --set cloud_layers=2 --set cloud_layer_spacing=128 --frames 8 -- "settings: cloud layers 2", "settings: cloud layer spacing 128 blocks"] [run: bin/vulkan_v1_release.exe --settings-demo -- cloud_layers "applied in V1"] | `src/ui/settings_table_general.hpp` | M | settings page, lighting | next |
| Render page (the graphics rows: fog, clouds, far field, shadows) | `settings_menu_graphics.cpp 427`, `settings_menu_render.cpp 476`, `settings_menu_render_page.cpp 329` | partial | `tools/vk/vk_menu.cpp` lists the rows; culling, block noise and the far field are applied (`tools/vk/vk_menu_apply.cpp`), `fog_mode` (the fog shader's branch) and `textures_enabled` (the generator's checker) are hooked in `tools/vk/vk_apply_render.cpp` over `tools/vk/vk_environment.cpp` and `tools/vk/shaders/chunk.frag`, and `msaa_3d`, `mipmaps_enabled`, `mipmap_bias` and `compression_enabled` have no hook on purpose (a sample count is a restart, the mip chain is fixed at load) and say so [run: bin/vulkan_v1_release.exe --stream --set fog_mode=0 --set textures_enabled=0 --frames 30 -- "settings: fog mode 0", "settings: textures off"] [run: `--set far_field=1`, `--set culling`] | `src/ui/settings_table_render.hpp` | L | settings page, rendering | now |
| Controls page: 15 rebindable actions, capture, reset all | `settings_menu_controls.cpp 347` | done | `tools/vk/vk_actions.hpp` (the action map, its defaults, the conflict rule), `tools/vk/vk_hud.cpp` (arm a row, capture the next key or button), `tools/vk/vk_menu.cpp` (one row an action, plus Reset All), `tools/vk/vk_actions.cpp` (`user://v1_controls.cfg`); 23 rows: the game's fourteen and V1's nine hotbar slots [present] | `src/ui/settings_table_controls.hpp` | M | input seam, settings save | next |
| Gui page: the crosshair and the block outline, with their previews | `settings_menu_graphics_page.cpp 175`, `settings_menu_pages_sections.cpp 376` | done | `tools/vk/vk_overlay.cpp` and `tools/vk/vk_overlay_marks.cpp` draw the game's reticle, dot and outline/fill through `src/render/crosshair_shape.cpp`; every page row is hooked in `tools/vk/vk_apply_gui.cpp` (enabled, colour, length, thickness, opacity, spacing, rotation, contrast, the dot, the outline and fill families and their pulses) [run: bin/vulkan_v1_release.exe --stream --set cross_length=15 --set outline_thickness=0.2 --frames 8 -- "settings: cross_length", "settings: outline_thickness"] [run: crosshair in every shot] | `src/ui/settings_table_controls.hpp`, `src/render/crosshair_shape.hpp` | M | settings page, overlay | next |
| Shaders page: one entry per shader, its on/off and its parameters | `settings_menu_pages_settings.cpp 433`, `settings_menu_codec_shaders.cpp 138` | not started | `--` (V1 reads no `data/shaders.json`) | no -- lives in the adapter | L | shaders, settings save | later |
| Tools page: the buttons that open the makers and spawn a mob | `settings_menu_pages.cpp 264` | not started | `--` | no -- lives in the adapter | S | pause menu, makers | later |
| Skin maker page: the skin gallery, the palette, the paint pass | `settings_menu_maker.cpp 389`, `settings_menu_maker_gallery.cpp 482`, `settings_menu_palette.cpp 242` | not started | `--` | no -- lives in the adapter | L | skin preview, UI art | last |
| Block maker page: the block gallery, the block's rows, its callbacks | `settings_menu_maker.cpp 389`, `settings_menu_maker_blocks.cpp 474`, `settings_menu_maker_callbacks.cpp 226` | not started | `--` | no -- lives in the adapter | L | block preview, UI art | last |
| Every row of the table kept between runs, and the apply-hook table that says which rows a run honours | `settings_menu_save.cpp 259` | done | `src/ui/v1_settings_table.hpp` reads and writes every settable row of `src/ui/settings_table.hpp` in `user://v1_settings.cfg` (`section/key=value`, one atomic write, one message a bad line), the run saves it beside V1's four keys, and `tools/vk/vk_apply_*.cpp` names the hook a page's row drives or reports it as not applied -- 45 of the 51 table rows have a hook, and the six without one (god rays and quality, MSAA, mipmaps and bias, compression) are deliberate and named on their pages [run: bin/vulkan_v1_release.exe --settings-demo ("3 rows, 3 applied, 0 not applied -- matches")] [run: bin/vulkan_v1.exe --stream --set distance=16 --frames 4, then the same run again: "render distance 16 chunks" from the saved row] | `src/ui/v1_settings_table.hpp` | M | row table | now |
| The row table: one row's kind, label, range, default, value | `settings_menu_rows.cpp 390`, `settings_menu_rows_widgets.cpp 243` | partial | `tools/vk/vk_menu.cpp` walks `src/ui/settings_table.hpp` rows (`RowKind`, `page_row`) and keeps the values itself [present] | `src/ui/settings_schema.hpp`, `src/ui/settings_table.hpp` | L | settings page | now |
| The widgets behind a row: toggle, slider, choice, colour, spin box, button | `settings_menu_widgets.cpp 220` | done | a choice row draws `< option >`, a number row a slider with a knob, and a spin box its framed value (`tools/vk/vk_menu_widgets.cpp`); a toggle is a box at the row's right end -- the atlas's square button with a knob that sits left for off and right for on, no word (`tools/vk/vk_widgets.cpp`) [shot: `docs/v1-shots/menu-toggle.png` shows Frustum Culling on and Far Field off] | `src/ui/settings_schema.hpp` | M | row table, UI art | now |
| Section jumps: the side rail that scrolls to a section | `settings_menu_frame_jumps.cpp 367` | not started | `--` | no -- lives in the adapter | M | settings page | later |
| Search over the rows | `settings_menu_frame_search.cpp 209` | not started | `--` | no -- lives in the adapter | M | row table | later |
| The codec: a row's value as the string `settings.cfg` stores (bits, shaders, world) | `settings_menu_codec.cpp 329`, `settings_menu_codec_bits.cpp 133`, `settings_menu_codec_world.cpp 244` | done | `src/ui/settings_codec.hpp` is the row's string in both directions for the bit, choice and world families, with the shared clamped reader (test_settings_codec) | no -- lives in the adapter | L | row table | next |
| `settings.cfg` itself: the one writer, the loader, the defaults it falls back to | `settings_menu_save.cpp 259` | done | `src/ui/settings_cfg.hpp` writes `user://settings.cfg`, reads it, imports `v1_settings.cfg` once and falls back to the defaults (test_settings_cfg) [run: `--settings-demo` prints `wrote user/.../settings.cfg, ok`, `read back 3 rows`, `imported 3 rows`, `second open read settings.cfg (the import happens once)`] | no -- lives in the adapter | M | codec | next |
| Settings state: the live values, `build_page`'s cache, the helpers | `settings_menu_state.cpp 271`, `settings_menu_util.cpp 83`, `settings_menu_internal.hpp 59` | partial | `tools/vk/vk_menu.cpp` (`values_`, `page_row_at`) holds its own state and cache [present] | `src/ui/settings_table.hpp` | M | row table | now |
| The settings host class: the node, its properties, its page keys, and the development scaffolding the `.inc` files carry | `settings_menu.cpp 403`, `settings_menu.hpp 494`, `settings_menu_dev_codec.inc 1`, `settings_menu_dev_core.inc 12`, `settings_menu_dev_frame.inc 11`, `settings_menu_dev_graphics.inc 99`, `settings_menu_dev_maker.inc 22`, `settings_menu_dev_pages.inc 60`, `settings_menu_dev_widgets.inc 19` | partial | `tools/vk/vk_menu.cpp` is V1's whole menu: no node, no scene page, the same six game pages, a Vulkan page and a V1 Controls page [present] | `src/ui/settings_table.hpp` | L | settings page | now |

## Chat commands

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Command dispatch and the `/help` list | `chat_commands.cpp 431` | done | `tools/vk/vk_chat.cpp` runs nine commands, and the argument parse is `src/ui/chat_command.hpp` (test_chat_command), so a refusal keeps the game's wording [run: `--chat-line /help` prints `/help /give /tp /coords /fly /summon /clearchat /clearinv /version`] | no -- lives in the adapter | L | chat box | next |
| `/help` -- list the commands | `chat_commands.cpp 431` | done | `tools/vk/vk_chat.cpp` (`kCommands`, `run_command`) lists exactly the nine commands it can run [run: `--chat-line /help`] | no -- lives in the adapter | S | command dispatch | now |
| `/give <block> [count]` | `chat_commands.cpp 431` | done | `tools/vk/vk_chat.cpp` (`/give`, through `Inventory::add_block`) [run: `--chat` demo says "Gave 8 oak_planks"] | `src/core/inventory.hpp` | S | inventory | now |
| `/tp <x> <y> <z> [yaw] [pitch]` | `chat_commands.cpp 431` | done | `/tp` goes through `ChatHooks::teleport` (`tools/vk/vk_scene_session.cpp`), `PlayerBody::teleport` and the camera, with yaw and pitch clamped [run: `--chat-line "/tp 8 90 8 45 10"` prints `Teleported to 8.00,91.62,8.00 (yaw 45.0, pitch 10.0)`] | `src/engine/player_controller.hpp` | S | player body | next |
| `/coords` -- the position and look as a `/tp` line | `chat_commands.cpp 431` | done | The same hooks' `position()` prints the block and the look [run: `--chat-line /coords` prints `0.00,300.00,0.00 (yaw 0.0, pitch -20.0)`] | `src/engine/player_controller.hpp` | S | `/tp` | next |
| `/up [distance]` -- rise and put glass under the feet | `chat_commands.cpp 431` | not started | `--` | `src/world/block_editor.hpp` | S | player body, block editor | later |
| `/fly [speed]` -- toggle flight | `chat_commands.cpp 431` | done | `ChatHooks::fly` flips the free camera; a speed number is answered rather than applied [run: `--chat-line /fly` prints `Walking`] | no -- lives in the adapter | M | player body | next |
| `/time set` / `/time speed` | `chat_commands.cpp 431`, `chat_commands_world.cpp 307` | not started | `--` | `src/world/day_night_cycle.hpp` | S | environment | later |
| `/locatebiome <biome>` | `chat_commands.cpp 431`, `chat_commands_world.cpp 307`, `chat_biome.cpp 133` | not started | `--` | `src/worldgen/chunk_generator.hpp` (the biome sampling the search walks) | M | worldgen, chat biome names | later |
| `/summon <mob> [amount]` | `chat_commands.cpp 431`, `chat_commands_world.cpp 307` | done | `ChatHooks::summon` calls `Mobs::spawn_at` once per body [run: `--chat-line "/summon goblin 2"` prints `Summoned 2 goblin`, then two `[v1] mob: goblin turns up at ...` lines] | `src/core/mob_behavior.hpp` | M | mobs | next |
| `/clearmobs` | `chat_commands.cpp 431`, `chat_commands_world.cpp 307` | not started | `--` | `src/core/chunk_map.hpp` | S | mobs | later |
| `/paste <file> [flags]`, `/paste undo`, `/paste list` | `chat_commands.cpp 431`, `chat_commands_paste.cpp 206` | not started | `--` | `src/schematic/*` (schematic reader and paste) | L | schematic reader, block editor | later |
| `/squish` -- the depth/scale gag on the world | `chat_commands.cpp 431`, `chat_commands_world.cpp 307` | not started | `--` | no -- lives in the adapter | S | rendering | last |
| `/genstats` -- generation timings | `chat_commands.cpp 431`, `chat_commands_genstats.cpp 202` | not started | `--` (V1 prints its own `stages:` line per fill, not the command) | `src/core/performance_timer.hpp` | M | world streaming | later |
| `/texturepack [name]` -- list or activate a pack | `chat_commands.cpp 431` | not started | `--` (V1 reads `assets/textures/blocks` directly) | no -- lives in the adapter | M | texture loading | later |
| `/clearchat` | `chat_commands.cpp 431` | done | `tools/vk/vk_chat.cpp` (`clear_log`) [present] | `src/ui/chat_line.hpp` | S | chat box | now |
| `/clearinv` | `chat_commands.cpp 431` | done | `tools/vk/vk_chat.cpp` (`inventory.clear()`) [present] | `src/core/inventory.hpp` | S | inventory | now |
| `/version` | `chat_commands.cpp 431` | done | `tools/vk/vk_chat.cpp` (`/version` line) [present] | no -- lives in the adapter | S | chat box | now |
| `/testicons` -- render every block icon to `user://` | `chat_commands.cpp 431` | not started | `--` (V1's `--shot` captures a frame, not an icon sheet) | no -- lives in the adapter | S | block icon renderer | last |

## Creation tools

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| Offscreen 3D icon renderer (a turning cube per icon, scene `block_icon_renderer.tscn`) | `block_icon_mesh.cpp 192`, `block_icon_renderer.cpp 375`, `block_icon_renderer.hpp 107` | not started | -- | no -- lives in the adapter | M | block icons | later |
| Block preview mesh and gallery (the Maker's cube) | `block_preview.cpp 433`, `block_preview.hpp 149`, `block_preview_paint.cpp 341` | not started | -- | no -- lives in the adapter | M | block texture array | later |
| Creation wand: menu, anchored ghost, confirmed paste | `wand.cpp 231`, `wand.hpp 181`, `wand_ghost.cpp 319`, `wand_internal.hpp 99`, `wand_menu.cpp 396` | not started | none; `grep -rln wand tools/vk` is empty [present] | `no -- lives in the adapter` (the plan comes from `ChunkManager.preview_schematic`) | L | schematic paste, build-file list, chat `/paste` | later |

## Platform

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| `user://` and `res://`: the save directory, the tree root, env and argv | `platform_godot.cpp 268`, `platform_godot.hpp 14` | done | `tools/vk/vk_platform.cpp` rewrites both prefixes; a run prints `[v1] platform: user:// -> user, res:// -> .` [run: docs/v1-plan.md step 3, a pond writes `chunk_1_7_1.edit` and a later run finds it] | `src/core/platform.hpp` | M | -- | now |
| The extension's entry: registering every class and warming the core at load | `register_types.cpp 228`, `register_types.hpp 5` | not started | `tools/vk/main.cpp` is V1's entry instead: it loads the block table, makes the window and calls `run`. There is nothing to register, because there is no engine | no -- lives in the adapter | S | The window and the clock | last |
| One log sink every core file writes through | `godot_log_sink.cpp 50`, `godot_log_sink.hpp 17` | not started | V1 prints with `std::fprintf` from `tools/vk/vk_scene_report.cpp`; no `farlands::LogSink` is installed, so a core warning still reaches stderr by another road | no -- lives in the adapter | S | The extension's entry | last |
| Cached scene nodes, held as instance IDs so a freed node cannot dangle | `cached_node.hpp 51` | not started | V1 holds the objects it owns directly and has no scene tree to be rebuilt under it | no -- lives in the adapter | S | -- | last |
| A node put into a Variant without becoming `true` | `variant_util.hpp 35` | not started | V1 has no Variants; it passes pointers and structs | no -- lives in the adapter | S | -- | last |
| The boundary between core types and the engine's | `convert.hpp 108` | not started | V1 links `src/core` and the world code directly, so there is no boundary to cross | `src/core/base_types.hpp` | S | -- | last |

## Debug screens and readouts

| feature | Godot owner files (line counts) | V1 state | V1 files | engine-free rule exists | size | depends on | when |
|---|---|---|---|---|---|---|---
| F3 screen: GENERAL, PERFORMANCE and SPECS, recomposed once a tick | `debug_screen.cpp 215`, `debug_screen.hpp 227`, `debug_screen_sections.cpp 239`, `debug_screen_readings.cpp 270`, `debug_screen_tick.cpp 63`, `debug_screen_internal.hpp 77`, `debug_format.hpp 34` | done | `tools/vk/vk_hud_debug.cpp` draws GENERAL, PERFORMANCE and SPECS in `src/ui/debug_screen.hpp`'s order (test_debug_screen), fed once a frame by `tools/vk/vk_scene_session.cpp` [run: `--stream --frames 60 --debug-screen --shot` shows `Chunks: 9 chunks, 35 surfaces`, `Frame: 33.33 ms`, `Draws: 35`; shot `docs/v1-shots/debug-screen.png`] | no -- lives in the adapter | L | -- | next |
| F3 mob page: the crowd's frame, its split, the torch gather, the sleep policy | `debug_screen_mobs.cpp 319` | partial | `tools/vk/vk_mobs.cpp` prints one summary line at the end of a run, no per-body rows [run: `[v1] mobs:` line] | no -- lives in the adapter | M | F3 screen, the mobs | later |
| P: the engine's own performance report page, mirrored into columns | `debug_screen_report.cpp 353`, `engine_report_dictionaries.hpp 287` | not started | V1's equivalent is the `[lock-holds]` and `[slow-rebuild]` lines `tools/vk/vk_scene_report.cpp` prints [present] | no -- lives in the adapter | L | F3 screen | later |
| The physics tick's bracket: two markers at the ends of the callback order | `debug_tick_marker.cpp 38`, `debug_tick_marker.hpp 51` | not started | V1 counts sim ticks (`tools/vk/vk_player.cpp`), which is the tick count and not the time inside it [present] | no -- lives in the adapter | S | F3 screen | later |
| The FPS readout, as a label that counts its own frames | `fps_counter.cpp 68`, `fps_counter.hpp 53` | done | `Hud::frame_tick` counts frames over `fps_counter_interval_` and `Hud::draw_fps_counter` draws `N fps` at the top right while F3 is closed [run: the same scene without `--debug-screen` shows `29 fps`] | no -- lives in the adapter | S | F3 screen | next |
| Spike logger: `/spikes` on, one line per spike into `user://spikes.log`, a summary on off | `spike_logger.cpp 165`, `spike_logger.hpp 54` | partial | `[v1] hitches:` and `[v1] [slow-rebuild]` name the slow frames on the console and keep no log file [run: `hitches: 0 of 1400 frames over 16.7 ms`] | no -- lives in the adapter | M | F3 screen | later |
| Pose clone tool: a frozen clone of the player model with pivot markers, plus the path debug | `pose_clone_debug.cpp 379`, `pose_clone_debug.hpp 95` | not started | -- | `src/pathfinding` (the route planner it draws) | L | The nav route cache, the dummy body | later |

## Notes

### World, mining and blocks

Everything that owns the world, the block table, the block art and the marks drawn over a block.
The streaming half of the chunk manager is one feature; the pieces built only to serve the GDScript
side are separate rows and say so.

|---|---|---|---|---|---|---|---|

**Notes**

* `block_outline_builder` and `block_outline` are one feature in two files by design: the builder is
  the geometry, the node is the scene-tree wrapper. V1 keeps the geometry and drops the wrapper.
* `chunk_manager_render.cpp` is two rows on purpose. Its render-surface half is V1's device seam;
  its environment half is the day/night and fog code. They can be split into separate files in the
  Godot tree without touching either row.
* Features GAME.md's tour does not mention but the code has: chunk border lines
  (`chunk_borders.cpp`), entity hitbox boxes (`hitbox_overlay.cpp`), the offscreen 3D icon renderer
  (`block_icon_renderer.cpp`), and the block preview gallery (`block_preview.cpp`).
* `biome_search.cpp` is the Maya/answer pair for `/locatebiome`: the command row lives with the chat
  commands, this row is the search itself.
* Why `last`, and why those `later`s:
  * the GDScript API surface (`chunk_manager_properties.cpp`) is a delegation layer: V1 calls
    `src/world` and `src/engine` directly, so porting it would rebuild a surface nothing calls.
  * chunk border lines and hitbox boxes are debug visuals. The run's own `N columns, N chunks`
    line and the mob report lines answer the same questions, so they are wanted but last.
  * the offscreen 3D icon renderer and the block preview gallery both belong with the Block Maker
    page, which is a later step; the 2D icons already fill the slots.
* Why the break animation is `now`: mining is in the launch loop, and the ten-stage cracks are
  the only feedback a break has. Break chips are `later` because they are a look on top of it.
* Why the cloud layer is `next` and not `done`: `CloudLayerDetail::build_cloud_mesh`'s extruded
  walls are the missing piece; V1 draws the same mask as one flat sheet at the game's cloud height.

### Rendering, the crosshair, creation tools and the world/entity shaders

The Godot render device is the adapter behind `render/render_device.hpp`; V1 answers the same
interface with Vulkan. The shader rows below are the thirty shader sources in `assets/shaders` (the
other twenty-three files there are `.uid` import sidecars, one beside each shader). V1's equivalents
live in `tools/vk/shaders/` and are named in each row.

|---|---|---|---|---|---|---|---|

### Post effects

|---|---|---|---|---|---|---|---|

**Notes.** `anime`, `invert`, `sepia` and `section_shadow` are marked `last` because they are look changes nobody has asked V1 for yet, not because anyone dropped them: if the owner wants them, the row is the work. The title screen's three cards (profile, friends, update log) are drawn by `title_screen_draw.cpp` and built by `title_screen_rows.cpp`, whose friends card says `MULTIPLAYER IS NOT IN THIS BUILD`; they are part of the title rows above rather than a feature of their own. `blur_chain.cpp` sits in another part's file list and is named here because it is the chain this row's two shaders end in.

### Player, vitals and liquids

The player is the part V1 has moved most of. The body's physics never had a Godot line in it: `PlayerSim` lives in `src/engine/player_controller.hpp`, so V1 links the same class the node ticks. What V1 does not have is everything that hangs off the node rather than the body -- the captured mouse, the hold-to-break curve, the third-person model and its clips, the hurt overlay, the compass, and the whole liquid texture pipeline.

|---|---|---|---|---|---|---|---|

Notes.

- **The third-person model is the largest gap in this area.** V1 stands a body and gives it an eye; nothing draws it, so the four model rows plus the clips, the hands, the held mesh, the pose tables and the skin are one block of work -- about 2,400 lines of Godot across those files, plus the 246-line bindings surface -- not five small ones. `GAME.md` shows third person as a feature, and there is no row here that says V1 has it.
- **Two rows are `last` because they are tools, not game**: the Skin Maker and the Liquid Texture Lab. A port can ship without either, and the owner decides. The bindings row is `last` because V1 has no scripting layer at all -- an API for GDScript ports nothing.
- **What `GAME.md` does not mention, but the code has:** the air/breath row (`airbar.cpp`; the word "breath" appears nowhere in the tour), the hurt overlay's heartbeat under low health (`hurt_overlay.cpp`), the crack stages on a block being hit (`player_controller_interact.cpp`), the held item's own light, the bucketing of liquids (`player_controller_place.cpp`), and the node's body-rebuild path (`player_controller_body.cpp`). The tour also says nothing about the pose tables a batched goblin crowd reads (`player_model_pose.cpp`). It does mention third person, the compass, the Liquid Texture Lab and the Skin Maker.
- **Nothing here claims a run that did not happen.** The body, the fly camera, the health bar, the air bar and the death sheet have recorded runs (`--player`, `--player-demo`, `--hurt 25`, `--air 130`, all in `docs/v1-plan.md`). The rest is `[present]` only where a file exists; a `not started` row has no V1 file at all.

### Mobs

Twenty-seven rows over 66 files. Every row names the files it owns; the same file may appear in
two rows when two features share it, and every file on this area's list appears at least once.

|---|---|---|---|---|---|---|---|

Notes.

- No row is "drop". Two rows are marked `last` because nothing in V1 needs them: clip
  retargeting (V1 has no `Animation` to retarget, and the swing is arithmetic in
  `src/core/mob_rig.*`), and the goblin's node surface (`goblin_properties`,
  `goblin_state_fields`, `goblin_sim_view`), which exists so probes and scripts can read a node's
  private state -- a V1 mob has no node, and its numbers are printed instead. The owner may move
  either of them up.
- `--mob <name>` walks a body beside the player with a wish direction of its own. It is the whole of
  V1's mob work so far: no behaviour, no route, no loot, no crowd. The numbers in the two runs
  recorded in `docs/v1-plan.md` are the data file's, so "partial" means the body and the data, not
  the mob.
- The behaviour, planning, looting and sleep rules already exist without Godot: `src/core/mob_behavior*`,
  `src/pathfinding/nav_field*`, `src/core/loot_table.*`, `src/engine/sleep_policy.*` and
  `src/engine/entity_push.*` all build into the test binary, and five test files pin them. So the
  mobile half of this area is mostly wiring, not porting -- which is why the sizes are L and the
  work is `now` rather than `last`.
- What GAME.md does not mention, and the code has: the sleep tiering and the crowd's awake budget
  (`mob_sleep.*`, `mob_crowd.*`, `src/engine/sleep_policy.*`), the shared route cache
  (`nav_route_cache.*`), the baked pose tables that make the instanced crowd cheap
  (`body_pose*`), clip retargeting (`clip_retarget.*`), the two handed-pose readers
  (`item_poses.*`), the navigation trace probes (`nav_trace*`), and `goblin_sim_view.hpp`, the
  read-only window a probe uses to see a body's sim. GAME.md does mention the flow field, the
  instanced rig, the loot run, the offhand torch and the data-driven stats.

## Why the `last` rows are last

`last` is a scheduling word: the row is wanted, and it should be the final work. The rows whose
reason is not already in their area's notes:

| row | why last |
|---|---|
| Skin: the body albedo, the material, the Skin Maker's image operations | The skin maker is a creator tool, and nothing in V1 draws a body yet, so there is no surface for a skin to land on. |
| The model's ClassDB surface: methods, signals, properties for GDScript | The bindings exist for scripts that are retired with the engine; nothing calls them from V1. |
| Liquid Texture Lab, both halves | An authoring tool for the liquid atlas; the owner decides whether V1 ships one, and nothing else waits on it. |
| Skin maker page, Block maker page | Content tools for one artist each, real work, and no other row depends on them. |
| `/squish` | A gag that changes the world's depth and scale; the owner may want it, so it stays in the list marked last rather than removed. |
| `/testicons` | A tool for checking that every block icon renders; useful to a maker, not to a player. |
| `anime`, `invert`, `sepia`, `section_shadow`, `ui_sheen`, `skin_uv_overlay`, `block_uv_overlay`, `pose_pivot_marker`, `world_bend` shaders | Look changes and painter/rig debug overlays: each is a whole pass or a tool of its own, and none is needed for the game to be playable. |
| The screen-effect stack's single-effect shaders that are only reachable through it | They come last with the stack they belong to; the stack itself is `next`. |
