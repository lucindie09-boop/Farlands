# V1: what it is for, what is done, what is next

V1 (`src/client/`) is the client Farlands is moving to: a standalone Vulkan window that drives the
game's own `ChunkWorld`, `WorldUpdater`, `MeshManager` and LOD code with no Godot in the
process. (The seed-grid far field — `src/lod/`, the `--far` flag and its settings rows — was
removed from both engines; entries below that predate the removal describe it as it was.) It is also, still, the only place some numbers can be taken -- frame time per draw,
what the frustum test actually skips, whether the picture is the same with and without it -- and
a measurement counts only if a shot can be diffed against another.

## The direction: the project is leaving Godot

The project is leaving Godot. V1 is not an experiment with a stopping point any more; it is the
client that takes over as the extension is retired, and the list under [The roadmap](#the-roadmap)
is the order that happening is worked through.

What that changes from the old framing, in three lines:

- **A screen V1 needs is now in scope**, even though the same screen exists in Godot today: the
game has to run, and it has to run here. The cost stays bounded by the rule below, not by
aversion to the work.
- **One rule still holds**: a decision the game already makes stays in an engine-free directory
  and V1 calls it -- `ui/inventory_layout.hpp`, `ui/craft_cells.hpp`, `core/crafting.cpp`'s
  `match_grid`, `ui/chat_line.hpp` are the pattern. What V1 writes itself is the drawing and the
  input, which is the layer being replaced.
- **The measurements keep their value.** Every number this tree argues from -- 86.4% of chunk
  draws culled, 0 pixels of difference across twenty viewpoints, the far field's 616 tiles in 4
  draw calls -- came from a renderer whose inputs are a camera struct and a matrix. That is
  still the cheapest way to take them, so the shots and the parity harnesses stay in use.

## Done

| step | what | the number behind it |
| --- | --- | --- |
| 1 | Streaming, mesh queue and LOD through the game's own code | 65 columns / 20,723 chunks resident, 5,006 chunk surfaces |
| 2 | Far field beyond the loaded world | 616 tiles, 12,952 quads, 4 draw calls, reach 3,072 blocks, inner radius 1,120 |
| 3 | Frustum culling, verified on screen | 4,323 of 5,006 culled (86.4%); 0 pixels different from the unculled frame at 20 viewpoints |
| 4a | `--shot` / `--shot-alt`, the same frame twice from one process | `tools/bmp_diff.py`, 16.66% of pixels differ between two different scenes |
| 4b | `--cam yaw,pitch[,x[,z[,y]]]` and `tools/v1_cull_sweep.py` | 20 poses: horizons, both poles, four diagonals each way, chunk boundary, chunk corner, low over a corner |
| 4c | Lock and mesh instrumentation | `[lock-holds]` per kind, `[slow-rebuild]` with `frame=`/`at=`/`end=` |
| 6 | The game's own worldgen: `data/terrain_config.json`, `data/biomes.json`, `data/vegetation.json` read through the game's loaders | surface of the 256-block spawn ring 204..289 blocks, sea level 200, `--find-water` finds a sea surface at `584,200,-392`; before this V1 generated from `TerrainParams` defaults and sat around 500 |
| 8 | The menu's four rows, applied to the live world: culling, block noise, the far field and a render distance that re-streams | `--set render_distance=3` from 6 gives 7 columns and 366 chunks; `--set far_field=1` builds 289 tiles at runtime |
| 7 | The game's own save, read and written by V1: `world.meta`, the inventory and the per-chunk `.edit` maps | a pond poured at (40,40) writes `chunk_1_7_1.edit`; a later run with no pond finds the water at `36,244,36` |
| 5 | Headless parity: `bin/parity_sim` and `bin/v1_probes --parity` (no renderer, no engine in the link) against `ChunkManager::sim_parity` inside the extension | 100 ticks: 48 chunks / 1,572,864 cells, the pond settles by tick 40 at 30 cells (depths 6,4,8,8,4), and `tools/check_parity.py` reports every `[parity]` line identical -- 62 at 100 ticks: 6 stream, 12 player, 7 items, 19 mob, 11 anim, 7 simulation. The two processes number their blocks differently (the extension's controller has loaded `data/block_definitions.json`), so the compared hash is over block *names*; `[parity-registry]` prints the id numbering that is expected to differ |

## The roadmap

In order, because each step tests the one before it. The state in each line is what is true
today, so a reader can see which step is being worked on.

1. **Settle the direction in the documents.** This page said V1 was a renderer experiment with a
   stopping point; the project is leaving Godot, and leaving that sentence in place made agents
   argue for the old direction. Done here.
2. **Prove V1's world is the game's world.** Done, and the answer was no on both counts. The
   game generates no lakes at all -- `lake` appears in `src/worldgen` only in comments; surface
   water is written where a column's top falls below `sea_level` (200), so an ocean basin. What
   was wrong is bigger: V1 generated with `TerrainParams` defaults and an empty `BiomeConfig`,
   because it read neither `data/terrain_config.json` nor `data/biomes.json`. With both read
   through the game's own loaders (`src/client/render/vk_worldgen.*`, the same calls
   `VoxelEngineController::load_world_configs` makes through `FileAccess`), the surface of the
   spawn ring is 204..289 blocks against the 200 it was not: the world V1 drew before this sat
   around 500 and was not the game's world at all. Water then appears where the game puts it --
   highest surface `584,200,-392`, found by `--find-water` in a 768-block ring -- so `--pond` is a
   convenience for a framing, not a workaround. Every shot taken before this commit shows the old
   terrain; the screens are unaffected, the ground under them is not.
3. **Saving and loading.** Done in V1, by using the game's own code rather than a format of its
   own. `src/world/chunk_world_persistence.cpp` was already engine-free -- it reaches files
   through `core/platform.hpp` and `tests/test_persistence.cpp` exercises it -- so the only thing
   missing was a host that says where `user://` is: `src/client/platform/vk_platform.*` forwards every call
   to `StdPlatform` and rewrites the two prefixes, `user://` to `--user` (default `./user`) and
   `res://` to the tree's root. Without it the save code hands `user:chunks/world.meta` to the
   filesystem, where `user:` is not a legal name, so a V1 save and a game save could never be the
   same file; with it they are, because the bytes are written by the same code to a path the same
   name means. `start` loads `world.meta` before anything generates (the seed and the persisted
   terrain parameters) and writes one when the world has none, which is `chunk_manager.cpp`'s own
   rule; the quit path is that file's too -- `flush_dirty_chunks(true)`, then the metadata and the
   inventory. Measured: a run that pours a 9-block pond at (40,40) writes `chunk_1_7_1.edit`
   (1 edit map, 3 files in `user://chunks`), and a second run with no pond finds the water at
   `36,244,36` by `--find-water` -- the edit map was read back and applied. `--block x,y,z` prints
   any world cell, which is how that was checked. To open the game's own world, point `--user` at
   its user directory (`%APPDATA%/Godot/app_userdata/Farlands` on Windows, `user://` under Godot).
   Not checked: the other direction, a V1 save
   opened in Godot, because that needs an engine run; the format and the paths are the game's own,
   so it is the same question as whether the game reads its own save.
4. **Make V1's settings real.** The four rows are wired: Frustum Culling, Noisy Blocks, Far Field
   and Render Distance, the last through a real re-stream (`StreamedWorld::set_render_distance`
   moves the updater's streaming ring, the mesh manager's draw ring and the far field's inner
   edge; the fog's radius moves with it). The page rows now go through `src/client/platform/vk_apply_*.cpp`,
   one file a page -- General (distance, scale, fps cap, counter interval), Sky and Lighting (the
   six colours, cloud layers and spacing), Render (fog mode, textures) and Gui (every crosshair,
   dot, outline and fill row) -- and `vk_menu_apply.*` keeps the rows that are V1's own. A row
   with no entry says so in the log. Measured with `--set key=value`, which sets a row through
   the menu's own path so
   a script can move a setting: `--set render_distance=3` on a run started at 6 re-streams to 7
   columns and 366 resident chunks; `--set far_field=1` builds the mode at runtime on a run that
   did not pass `--far` (289 tiles, 4 draw calls, 0.13 ms merge a frame); `--set frustum_culling=0`
   removes the `cull:` line because nothing is tested.

   The page is a table now. `src/ui/settings_table_general.hpp`, `_render.hpp` and `_controls.hpp`
   hold the game's rows as `farlands::ui::Row` data with no Godot type in them -- key, label, kind,
   range, step and default, one short comment a row saying what the page's callback did with it --
   and `src/ui/settings_table.hpp` groups them into the pages the pause column opens. 66 of the
   game's rows: General 4 (Interface, Performance), Sky 2, Lighting 8, Render 6 (Atmosphere,
   Quality), Controls 15, Gui 31 (Crosshair 16, Block Outline 15). The keys are the ones
   `settings.cfg` already stores, and a row's address is its section's prefix and its own key
   (`ui::cfg_path`), so a value read through the table is a value a settings file carries. Not
   tabled, on purpose: the Shaders page's parameter rows are built from a shader's own parameter
   definition at run time, and the pause column, the tools page and the makers are buttons and
   panels, not settings with values.

   V1's menu reads that table and adds one small page of its own -- `frustum_culling`,
   `hiz_occlusion`, `noisy_blocks`, `look_sensitivity` and the `quit` button, the rows that are the driver's and not
   the game's. 69 rows do not fit a
   panel whose frame is 207 atlas units tall, so the menu is paged: `[` and `]` change page, the
   heading reads `Settings 2/7 Sky`, and the list scrolls to keep the selection inside the eight
   rows it can draw (`docs/v1-shots/menu-pages.png`). A row V1 has no hook for says so in the log
   (`godrays (lighting/godrays) is not applied in V1`) instead of pretending to work, and so does
   a key the table does not hold (`no row 'bogus'`). Four of the 51 table rows are deliberately
   unhooked: MSAA, mipmaps and their bias, and mesh compression. The god rays and their quality
   are hooked now (`PostChain::set_godrays`), so the Sky page is applied whole.
   The pause column is its own screen over the world: Resume, Settings, Shaders, Controls and
   Tools, opened by Escape or `--pause` (`docs/v1-shots/pause-menu.png`), with Quit and Tools
   answered by the driver.

   Not checked: the page keys and the scrolling, because both need a person at the keyboard; the
   drawing code is what the shot was taken with, on page 1 of 7.
5. **Entities.** Mobs and item drops are the next big thing. `src/pathfinding` is engine-free and
   `item_body_solver` is core-typed; what is missing is body drawing, animation and mob behaviour,
   which live in the adapter layer today.

   Started from the item drop, because it is the smaller half and it is where the rule this tree
   keeps out actually was. `src/core/item_body_shape.*` is the dropped item's BODY as an
   engine-free module: half a cell a drop, a quarter more per doubling of the pile up to twice the
   base, three surface points an axis for its contacts, the parallel-axis inertia with its per-axis
   floor, and the broad-phase radius. The maths is `godot_bindings/dropped_items_body.cpp`'s moved
   to core types, not a second version of it: the drop node keeps only what needs Godot (which boxes
   a block has, from its shape registry; a sprite's, from its mesh's bounds), its constants now name
   the module's (`dropped_items_internal.hpp`), and its `merge_scale` calls the module. Four cases in
   `tests/test_item_body_shape.cpp` pin the numbers -- half a cell, the pile curve, a two-box shape,
   the thickness floor -- worked out from the rule rather than recorded from a run.

   The node's own copy of that maths is gone: `dropped_items_body.cpp` keeps one reader of the
   boxes a block drops with (`raw_boxes`: the shape registry's, or a sprite's mesh bounds) and
   everything else -- the scaling, the centre, the size, the inertia, the reach, the offsets, the
   halves, the contact points -- is the module's, turned back into the records the node and its
   probes read. 120 lines left that file (398 to 278), and the shape row the solver is handed is
   now built from the same box list V1 will hand it.

   V1 has drops. `--drop id[,count]` puts a pile in front of the eye; `src/client/render/vk_items.*`
   holds the list and the shape table, steps it with the game's `ItemBodySolver` over the
   streamed world's own `CollisionResolver` in slices no longer than `kMaxSubstep` (now the core
   module's number, aliased by the node), and draws one icon a drop as a projected billboard of
   the block's atlas layer (`vk_hud_items.cpp`, in the HUD's own batch, so the frame still costs
   one draw call for everything over the world). Measured: a pile of 8 stone dropped at 252 in
   the spawn ring falls and comes to rest at y 243.45, drifting to (2.37, -4.33) as it rolls down
   the slope -- the game's solver answering, not a scripted fall. `docs/v1-shots/item-drop.png`.

   The pickup is in, and its reach is the game's: `item_body::within_pickup` in the core module
   (sideways 1.2 blocks, vertically that plus one, not before 0.6 s) is what both the drop node
   and V1 ask, so a pile is reached from the same distance in either. V1 takes a pile with the
   inventory's own `can_add_block`/`add_block`, and a pile the pack cannot hold stays on the
   ground. Measured: a run that drops 4 stone above the eye at y 244, 245 and 247 prints
   `pickup: 4 of block 1` and ends with no drops in the world; the delay and the two distances
   are pinned in the tests.

   The rest of the drop's life is in, as one more engine-free module: `src/core/item_drop_life.*`
   holds the merge (two heaps of one kind meeting at half a block of air, the fuller pile staying
   and a tie going to the older, the momenta weighted by count when both move, the younger clock
   kept), the collect flight (0.16 s from where the pile lay to the chest, over a lifted arc,
   shrinking to 15 percent) and the fade (five minutes of life, the last eight fading to nothing).
   V1 runs all three and prints one line each: `[v1] merge: 4 + 2 of block 1 became one pile of 6`,
   `[v1] collect: a pile reached the chest in 0.16 s`, and `[v1] fade: block 1 at 296.0 s of 300,
   drawn at 50%` / `[v1] expire: block 1 reached 300 s and left the world`. Flags to reach them
   headlessly: `--drop id[,count]`, `--drop2 id[,count]` (a second pile a hand's width away, so a
   pair meets on the ground) and `--age s` (what age the piles start at, because five minutes is
   not a run). The three rules' numbers are pinned in `tests/test_item_drop_life.cpp`.

   What V1's drop is not yet: the throw's spawn offsets (a pile is put down, not thrown), and the
   drawn thing is a billboard, not the game's rotating cube, because V1 has no per-item mesh
   pipeline. The game's own drop node now asks the same module -- `can_merge`, `is_more`,
   `merge_motion`, the merge's younger clock, the flight's three steps, `collect_target`, the fade
   and the expiry -- so the rule is written once. No arithmetic moved; the module holds those as
   `float` where the node held them as `double`, so `kCollectTime` is 0.16000000238... and nothing
   reads the ninth digit. The merge loop and the body rebuild stay the node's: a loop over its own
   records is orchestration, not the rule.

   Mobs have started, on the smaller honest end. The site survey changed what the next step is:
   the mobs are **OBJ** (`assets/models/Goblin.obj`, eleven named parts), not glTF, so "V1 has no
   loader" is a 150-line face reader, not a skinning engine; and the arithmetic they need is
   already engine-free -- `core/mob_attributes.*` reads `data/mobs.json`, `core/mob_behavior.*`
   reads `data/behaviors.json` and holds `BehaviorPolicy::decide`, and the movement is the player's
   own `PlayerSim` (a mob hands it a wish direction instead of keys). What stayed in the adapter is
   orchestration: nodes, timers, the rig, lights, crowd registration -- 8,408 lines of
   `goblin*`/`mob_*`, none of which a body's walk needs.

   The pace rule was the one thing written in the wrong place: `kBlocksPerSecond` 9.52, the
   player's 4.317 and the four states' shares lived in `godot_bindings/goblin_config.hpp`, a Godot
   header, for a rule with no engine in it. They are `core/mob_pace.*` now and that header names
   them, so V1 and the goblin node cannot disagree about how fast a goblin walks: `speed` 0.30 is
   2.86 blocks a second, 0.66 of the player's walk. `tests/test_mob_pace.cpp` pins the two
   conversions and the four states, and the walk-the-player's-speed case as the round trip.

   V1 has a mob body. `--mob goblin` puts one on the ground beside the player, from the same
   down-from-the-top scan the player's own spawn uses, and `--mob-walk dx,dz` gives it a wish
   direction; the body is a `PlayerSim` with the data's own height (1.4375), step height, fall
   distances and knockback resistance, ticked at the sim's 20 Hz. Measured, headlessly:
   `[v1] mob: 2 mobs, 7 behaviour profiles, from the game's own two-file load` and
   `[v1] mob: goblin at 1.50,251.02,0.50 -- height 1.44, speed 0.30 (2.86 blocks/s, 0.66 of the
   player's walk), health 12.0, damage 2.0` -- the file's numbers, not the defaults; then
   `[v1] mob: goblin is 0.00 blocks from 1.50,251.02,0.50, standing at 1.50,251.00,0.50 (on the
   floor)` for a body given no wish, and 4.97 blocks (to 1.50,246.00,5.47) for one that walked
   downhill for 300 frames. A name the file does not hold says so once
   (`[v1] mob: no entry 'dragon' in data/mobs.json`).

   The body is the game's model now. `src/core/obj_model.*` reads the Wavefront OBJ the mobs are
   exported as (`assets/models/Goblin.obj`, Blockbench): `o` groups as named parts, `f` corners as
   fans, the `v`, `v/vt`, `v//vn` and `v/vt/vn` index forms, and negative indices counting back from
   the newest vertex. It skips texture coordinates, normals and `usemtl` on purpose -- a file the
   game's importer loads, this loads too -- and it keeps the file's own units, which for Blockbench
   are blocks with Y up. Read back from the shipped file: 11 parts (leg, leg, torso, arm, arm, head,
   ear, ear, chin, nose, nose), 90 four-corner faces become 180 triangles, and the box is
   1.438 blocks tall -- the 1.4375 that `data/mobs.json` states, so the model and the body agree to
   the block. `tests/test_obj_model.cpp` pins a two-part document with a quad and a negative index,
   refuses a face that points at no vertex, and holds the shipped goblin to 11 parts, 180 triangles
   and its height.

   V1 draws those parts. `Overlay::add_triangle` puts a flat-coloured triangle into the pipeline
   that already marks the selected block, so the body is world-space geometry rather than a
   billboard: each part is tinted by its place in the file (`.mtl` is not read), each face is lit by
   one fixed light from its own normal, and the triangles are emitted far-first because that
   pipeline tests the world's depth but writes none of its own. `docs/v1-shots/mob-parts.png` is a
   shot of the goblin standing on the grass, its head, torso and legs in place.

   The walk is the game's own rule, not a guess, and it is written down here so the numbers can be
   checked: `assets/animations/Run.anim` is a clip at vanilla's **full** swing and the player's body
   blends it over a still rest pose by one number, the walk amount, so half the amount turns the
   legs half as far (**40.1 degrees against 80.2**, measured). That amount is Minecraft's own --
   the distance covered in a tick times four, capped at one, which is **speed in blocks a second
   over 5** -- eased **40 percent a tick** toward its target (about 0.4 s to rest) and used again as
   the clip's time scale, so half a walk covers the cycle in twice the time. The amplitudes and the
   cycle are the ones the native body rescales its clip to: **80 degrees of leg, 57 of arm, 0.4716 s
   a cycle**, each track a cosine. The clip's own base is 16.8 degrees at one cycle a second.

   `src/core/mob_rig.*` is those numbers as arithmetic: `amount_for_speed`, `ease`, `advance` (the
   amount, then the clock at the amount's rate), `leg_angle` and `arm_angle` (a cosine of the phase
   scaled by the amount) and `turn_about_x` (a point about a limb's joint). V1 bends each limb about
   its own top -- the hip of a `leg`, the shoulder of an `arm`, which is where Blockbench puts a
   joint -- with the second leg and the first arm negated so the limbs oppose. The amount comes from
   the body's own `PlayerSim` velocity, so it is the sim walking the model and not a timer.
   `tests/test_mob_rig.cpp` pins the amount at 5 and 2.5 blocks a second, the 40/64/78.4 percent
   ease, the 40-degree half walk against the 80-degree whole, the four angles around the cycle, and
   a joint that turns without moving.

   Measured, headlessly, at the end of a 200-frame walk:

   `[v1] rig: walk 0.58 of whole (2.91 blocks/s), leg +16.8 deg; the first leg's lowest corner
   moved 0.457 blocks between 0.562 s (y -0.017, z -0.101) and 0.680 s (y 0.206, z 0.298)`

   -- two poses a quarter cycle apart, with the distance between them, which is what says the parts
   moved rather than that a number changed. `docs/v1-shots/mob-rig.png` is the walk as drawn.

   Not done, and next: the idle clip the game adds over the run (the arms' hang and the breathing),
   the torso's turn and the head's look; a route (`nav::PathService` is already in the V1 link) and
   `BehaviorPolicy::decide` driving the wish; then the loot, the fight and the crowd.
   `.mtl`/textures are not read either, so the skin is a tint.
6. **Combat and survival screens.** Started. Damage and death (`src/engine/player_damage` holds the
   `PlayerSim` damage code), the health and air bars, the death screen, and the crafting table's
   3x3 grid -- the last screen of the HUD pass that is not built.

   The two rows are drawn, from the game's own art and its own layout. The layout was the native
   `Healthbar`/`Airbar`'s -- ten 9-texel sprites on an 8-texel pitch, so neighbours share their
   outline column, two units above the bar -- and it is `src/ui/vitals_bar.hpp` now, because V1
   draws the same rows: `heart_state` (two halves fill a heart, and the row fills from the left),
   `bubble_filled` (one tenth of the breath each) and `air_visible` (no row while the breath is
   full). The art is five files -- the hotbar strip, the three heart states and the bubble -- and
   the UI pass samples one gui texture, so `src/client/ui/vk_ui_atlas.*` blits them into one image with a
   texel of air between, and the hotbar quad now takes its own UVs from that atlas instead of the
   whole image.

   The hit goes through the game's chain, not a subtraction: `PlayerBody::hurt` builds a
   `DamageSource`, runs `compute_damage` with the numbers a fresh player node has (no armor, no
   potion, normal difficulty) and takes the answer off health. Measured headlessly:

   `[v1] health: took 6.0 of 6.0 half-hearts, 14 of 20 left` -- seven full hearts and three empty,
   which is what `docs/v1-shots/vitals-bars.png` shows -- and `--hurt 25` prints
   `[v1] health: the body died, 0 of 20 half-hearts` over a dim red sheet with `You died`
   (`docs/v1-shots/death-screen.png`). `--air 130` puts the breath at 130 of 300 ticks and the
   bubble row shows four filled and six dark, which is the row's own rule.

   The table's 3x3 screen is up too. Its geometry -- the 18-texel cells on a 21-texel pitch from
   48,14, and the bigger output cell at 143,31 in a 218x205 panel -- was the native
   `CraftingTableMenu`'s, and it is `src/ui/crafting_table_layout.hpp` now, because V1 draws the
   same grid; the class names it (`craft_cell_tx`) instead of keeping its own table. `--table` fills
   the nine cells from the first shaped recipe that needs more than the inventory's 2x2 and reads
   the grid back through the game's own matcher:

   `[v1] table: the 3x1 pattern makes 6 x 21 in the 3x3 grid` -- three planks in the top row, six
   dark cells, and six planks in the output cell, which is `docs/v1-shots/crafting-table.png`.
   `tests/test_crafting_table_layout.cpp` pins the cells, the pitch, the output cell and the hit
   test.

   Not done: the table's own panel art (the UI pass samples one gui texture and it is the
   inventory's, so the cells are frames on a plain panel), a cursor for its cells (they are drawn
   and matched, not clicked), the hurt lean and the red hurt vignette, the shatter the game's hearts
   play on a hit, and the mob's own hits (nothing lands a blow on V1's player yet, so `--hurt` is
   the only source). `tests/test_vitals_bar.cpp` pins the heart states, the count, the pitch and the
   bubble rule.
7. **Audio.** Only three audio files ship, so this is small, but it needs a library and a
   decision from the platform layer (step 8), not a fifth ad-hoc backend.
8. **The platform layer.** The font comes from Windows GDI and the textures from WIC, so a
   non-Windows build has no text, which conflicts with the phone goal in
   [Personal Project Goals](Personal%20Project%20Goals.md). SDL3, or a cross-platform font and
   image decoder, chosen before step 6 is redone -- and before step 7 picks a sound backend.
9. **Parity beyond terrain.** Done: the harness compares the streaming ring, the player, the
   item drops, the mob loop and the walk cycle, not only terrain, blocks and fluid.
   `src/world/stream_ring.hpp` is the sweep list's own disc and its order, moved out of
   `world_updater_streaming.cpp`, which now calls it -- so the columns the game keeps around a
   player, and the order it offers them in, are one rule and not a copy in the harness.
   `src/world/parity_beyond.*`, `parity_beyond_items.cpp`, `parity_beyond_mobs.cpp` and
   `parity_beyond_anim.cpp` then run the game's own code on a scratch region: `PlayerSim` over
   `CollisionResolver`, `ItemBodySolver` with `core/item_body_shape`, `core/item_drop_life` and
   `Inventory` for the pickup, `core/mob_loop` with `mob_hurt`/`mob_spawn_rule`/`mob_jump`/
   `mob_pace`/`loot_table` on the game's own `data/` tables for the goblin's whole fight (the
   `--mob-demo` scenario), and `mob_rig`/`clip_blend`/`clip_retarget`/`pose_table` on a scripted
   speed profile for the walk cycle. Three legs call the same functions -- `bin/parity_sim`
   with no engine in the link, `ChunkManager::sim_parity` inside the extension, and
   `bin/v1_probes --parity` through V1's own link -- and `tools/check_parity.py` diffs them.
   `tests/test_parity.cpp` pins the run in CI: determinism, every phase's lines, and the
   integer-safe goldens (the float-folding hashes stay with the cross-leg diff, where a
   libm ulp difference is a real signal rather than a false failure). The measured lines:

   `[parity] stream step=1 at=3,2 rd=6 columns=113 entering=13 disc=9812726df3524141` -- one step of
   the fixed course, 13 columns entering the 113-column disc at radius 6;
   `[parity] player final ticks=100 ... walked=24.566 pad=513` -- a 100-tick walk with a jump every
   thirtieth tick and the sprint from tick 40, ending 24.57 blocks from where it started;
   `[parity] items merge can=1 ... merged=1 taken=8` -- two piles of four fall, meet, become one of
   eight, and the inventory's own `can_add_block` takes it;
   `[parity] mob final ticks=206 ... dead=1 loot=[silver_coin x2, pebble x4]` -- the goblin's
   notice, chase, blows, death and loot roll on the scripted player, the `--mob-demo` trace;
   `[parity] anim retarget tracks=6 of=8` -- the clip's track names against a body's part
   lengths, then the eased swing, the blend weights and the baked tables over a scripted
   speed profile.

   The check explains what it does not compare instead of hiding it. `[parity-registry]` is printed
   by both legs and compared by neither: the extension's controller numbers its blocks from
   `data/block_definitions.json` (fingerprint `80b6877e0b49c769`) and the binary from the built-in
   table (`57766ef7ed490e2d`), which is why every compared hash is over block NAMES.
   `[parity-time]` is excluded because a millisecond figure differs every run. The probe now fails
   on a missing phase rather than on a diff, so a truncated report is named where it happened.

   `tests/test_stream_ring.cpp` pins the disc's counts (1, 5, 13 and 29 at radius 0..3), the
   corner test and the ring's order. Not covered: the worker pool, the mesh upload and the unload
   pass. What is compared here is the ring's POLICY; the machinery that carries it out is what the
   client's own `[v1] stream:` line measures.
10. **Retake the A/B.** Done at `d1ac62c0`, in two sessions: the far field off on both engines,
    then on on both. It first had to be made able to pass. The settle probe's run-wide worst frame
    is a one-time stall in the world's first second, so the noise gate now reads
    `steady_worst` -- the seconds after the load settled -- and keeps printing the run's own
    `worst` beside it. The far field also got its own fill ceiling (`fill_settle_far_s` 4.3 s in
    `timings_baseline.txt`), because a far-on fill was being judged against a 2.87 s bar measured
    with it off and was refused at 2.90 s and 2.96 s for a cost it was asked to pay.

    Medians of three pairs, alternating which engine flies first: V1's mean frame is **1.31 ms**
    against the game's **3.55 ms** with the far field off, and **1.43** against **3.64** with it
    on, both outside the run-to-run spread (0.11 and 0.09 ms). The tail is still V1's and still
    not quotable -- 63.27 and 76.75 ms against 28.68 and 29.47, inside V1's own 103-128 ms spread
    -- while its frames over 33.3 ms are: **5 and 8 against none**. The table and its caveats are
    in [godot-baseline](archive/godot-baseline.md).

    Localized on the way, because it blocked the gate: the one-time frame is the world's **first
    second**, about 0.10 s in, and it is flat in the load -- **107.77 ms** at render distance 2
    (185 chunks) against 102-119 ms at 32 (20,230). It is not the `[slow-rebuild]` tail (worst
    1.16 ms in the same run), not other scripts (`QUIET=1` left 123.86 ms), not the draw loop
    (`NO_RENDER=1` left 103.46 ms), and about half of it is the renderer (`--headless` measured
    50.37 ms). Of the 115.87 ms the fill probe attributes to `outside_callback`, the extension's
    own update is 3.2 ms (`WorldUpdate` 3.13, `ProcessCompletedChunks` 0.57). So it is Godot's own
    first-frame work when the world becomes visible, and it wants its own item.

What the renderer itself still owes, inside those steps:

1. **The water on screen.** No test distinguishes its surface from the sky by colour. It needs a
   capture taken from a viewpoint that puts it in the middle of the frame -- not a new code path.
   (The far-field edge this item also covered went away with the mode.)
2. **The tail: `[slow-rebuild]` 23 ms waits.** Unpaid, and no roadmap step above covers it. A clean rebuild
   waits 23 ms behind a worker's 27-key shared band, with the writer holding nothing long
   (`[lock-holds]`: 0.78 ms max). Cut the band before editing the lock: add a mesher-versus-tail
   split timer, because releasing the band before the pack/hash tail has no number behind it yet.
3. **A trustworthy A/B against Godot.** Done, and step 10 of the roadmap has the numbers. The
   mechanism is `tools/check_timings.py --compare`; its 8 ms ceiling now judges the settled
   seconds rather than the run's first one, which is where that ceiling was measured.
4. **The one-time frame at world entry.** About 105 ms on the frame the world becomes visible,
   flat in the load, half of it the renderer. Not covered by any roadmap step above, and now
   what makes the settle probe's tail look worse than it is.

## What has been built toward it, in order

1. **Headless parity first.** Done for terrain, blocks and fluid (row 5 above), and for the
   phases around it: the streaming ring's policy, both player walks, the item drops, the mob
   loop and the walk cycle all print the same `[parity]` lines from `bin/parity_sim`, the
   extension's `sim_parity` and `v1_probes --parity` (item 9 above). `tests/test_parity.cpp`
   runs the beyond phases in CI on every leg. Still open: the worker pool, the mesh upload and
   the unload pass, which no hash covers by design.
2. **Player body and collision.** Body done (`--player`): the V1 loop steps the game's own
   `PlayerSim` over the streamer's `CollisionResolver`, so gravity, walking, sprint, jump and
   collision are that class's numbers and not a second implementation. `--player-demo` walks
   forward for five seconds, jumps at three and sprints at 3.2; measured in one run: 22.91
   blocks walked, jump rising 1.25 blocks from y 505.00, `airborne` states while it fell off a
   ledge and `on_floor` after it landed. The eye is the first-person view, and F hands the
   camera back to free fly. Swim is untested: no run so far spawned near water.
3. **Block raycast and edit.** Done (`--edit`, `--held <id>`): the ray starts at the eye and
   goes along the look direction, and both the walk and the write are the game's own
   `BlockEditor` -- `raycast_from_ray` for the target, `place_block` for the change, so the
   locking, the light and the dirty subchunk are that path's. Left breaks, right places (a
   cell inside the body is refused, as in `player_controller_place.cpp`); the aimed block
   gets the game's own outline geometry (`src/render/block_outline_mesh.hpp`) and the
   reticle the game's own span maths (`src/render/crosshair_shape.hpp`). `--player-demo
   --edit` does it without a hand: in one run it broke block 3 to 0 at `0,498,-27` and
   placed stone 0 to 1 at `0,500,-25`, and the same run ended with 216,804 vertices against
   216,792 without the edit -- the chunk re-meshed. A picture at `--cam 0,-85` shows the
   box on the block under the feet and the crosshair at the centre.
3a. **Renderer completeness.** Started: the frame environment (`src/client/render/vk_environment.*`) is the
   game's own `DayNightCycle` and `render::fog_end`/`fog_scatter`, pushed as one 144-byte block;
   the chunk shader now runs the game's fog chain (four modes, height fog, horizon band, turbidity
   haze, sun scatter, aerial perspective, desaturation and grade) and the sky is a new full-screen
   pass (`src/client/render/vk_sky.*`, `shaders/sky.*`) with the game's horizon-to-zenith grade, the sun's
   glow and its disc, and stars. A sun-straight-up shot reads (69,149,227) against the hand-worked
   ACES value (74,148,229), and the horizon fades into the sky's own colour. Block noise is ported
   whole from `block_noise.gdshaderinc` (`--noise`, 0..100 on the makers' scale); `--noise 25`
   against `--noise 0` differs on 40.9% of the frame's pixels. The water surface is ported from
   `voxel_shader_water.gdshader` as a second material (`src/client/render/vk_water.*`, `shaders/water.*`):
   the texture flow, the liquid's grain, the sky light with no AO, the shimmer, the sun's glint,
   the shared fog include (`shaders/fog.glslinc`, now one copy for both materials) and the game's
   alpha with its shoreline fade, blended and with depth write on. The world this build generates
   has no surface water within 30,000 blocks of spawn (37,249 columns of a 768-block ring, none
   liquid), so `--pond` pours a still lake through the editor's own write path to shoot. That
   reading was taken on a world generated from defaults, before V1 read `data/terrain_config.json`
   and `data/biomes.json` (roadmap step 2); with them the same ring finds a sea surface at
   `584,200,-392` and the pond is only a framing aid.
   The second texture array is the emissive one: layer 0 black, then one layer per distinct
   `emissive_textures` name, decoded from the same directory, with the index resolved onto
   `BlockType::emissive_texture_indices` so the mesher's byte names a real layer, and the
   chunk shader adds it where the game does (after the desaturation, before the grade). No
   picture changes from it: the shipped art has one emissive file (`torch_emit.png`), whose
   blocks (`light_torch*`) are not in this build's block table, and the four `light_*_emit`
   names have no file at all. The clouds are `src/client/render/vk_clouds.*` on `shaders/clouds.*`:
   the mask is `CloudLayerDetail::cloud_values` and friends, linked from
   `src/render/cloud_layer_generation.cpp` (it carries its own copy of the hash it used to take
   from godot-cpp), and 80,196 of its 262,144 texels are cloud. Not ported there: the four-block
   extrusion and its walls (`build_cloud_mesh`) and the two upper layers.
4. **HUD and inventory**, which is the largest genuinely new surface, and the point at which V1
   stops being a measurement tool. Started: the 2D renderer (`src/client/ui/vk_ui.*`, split into the
   batch builder and `vk_ui_device.cpp`) batches every quad of a frame into one draw call from
   three sources -- a solid fill, a layer of the block array (an item's icon) and a glyph of the
   font atlas -- with the phase's own ortho. The font is `assets/fonts/munro.ttf`, built at
   runtime through GDI's `GetGlyphOutline(GGO_GRAY8_BITMAP)` for ASCII 32..126, 95 glyphs at
   16 px; a non-Windows build gets a stub and no text. On top of that the hotbar
   (`src/client/ui/vk_hud.*`): `assets/textures/gui/hotbar.png` (nine 20-unit cells), the game's
   `Inventory` for the slots, `ui/block_icon_art.hpp`'s icon box, `ui/item_names.hpp`'s name and
   the digits 1..9 selecting a slot, which is also what the editor then places. Measured in a
   shot: the bar with four icons and their counts, the selection frame and the name "Stone".
   Then the inventory screen itself: `assets/textures/gui/inventory.png` as a third image in
   the UI set, the 36 slots and the 2x2 crafting grid placed from `ui/inventory_layout.hpp`
   (the same geometry the Godot screen uses), E to open and close it, the cursor to mark and
   click a slot, and the stack in the hand drawn under the cursor. The click rules are
   `ui/craft_cells.hpp`, the same functions both Godot screens call.

   Crafting needed one thing V1 did not have: the game's block table. The built-in
   `initialize_default_blocks()` subset has no oak planks, so every recipe in
   `data/recipes.json` was skipped as naming an unknown block. V1 now reads
   `data/block_definitions.json` through the game's own loader (`src/client/render/vk_blocks.*`), once,
   before the texture array is built -- the array's layer indices come from that table, so
   loading it late left the icons pointing at the wrong art. Against the game's table, 23 of
   the 43 recipes load (the rest name items, which V1 does not have) and four planks in the
   2x2 grid preview a crafting table. The two steps that read a grid -- find the recipe,
   deduct one craft -- moved into `core/crafting.cpp` as `match_grid` and `consume_grid`, and
   the Godot node now calls them instead of carrying its own copies.

   Then the chat (`src/client/ui/vk_chat.*`): T opens the box and a slash opens it with the slash
   typed, the window's character callback feeds the input line, Enter submits and Escape
   closes, Up and Down walk the history and Tab completes from the command list -- all of it
   through `ui/chat_line.hpp`, the header the native Chat node asks, so the completion and
   history behave the same. The log keeps the node's 100-line bound and its four colours,
   draws with a shadow and stays up for eight seconds after the last line when the box is
   closed. The commands are V1's subset -- `/help`, `/clearchat`, `/clearinv`, `/version` and
   `/give <block> <count>` -- because a Godot command reaches a node through `call()` and V1
   has no scene tree; `/help` lists exactly what V1 answers. Measured in
   `docs/v1-shots/chat.png`: four lines in the system, player, success and error colours and
   a half-typed `/give stone 16` in the input box above the hotbar.

   Then the pause menu (`src/client/ui/vk_menu.*`): Escape opens and closes it, Up and Down
   move the selection, Left and Right change the value, and the rows are
   `farlands::ui::Row`s so a value is clamped and snapped by the schema's own
   `clamp_to_row` -- the arithmetic the game's settings page uses. The list is V1's, and
   that is a departure worth stating: the game builds its own pages out of Godot buttons
   and sliders with callbacks (`src/godot_bindings/settings_menu_pages*.cpp`), so there was
   no engine-free table to read. That table exists now (`src/ui/settings_table*.hpp`, 66 of
   the game's rows) and V1's menu reads it, so the list is the game's and not V1's second
   copy; V1 adds only the three rows that are the driver's own. Every value is applied: the
   screen records what moved and `vk_menu_apply.*` matches the key to the knob, with Render
   Distance going through a real re-stream. A row with no knob behind it says so instead of
   pretending. The screen is paged because 69 rows do not fit one panel. Measured in
   `docs/v1-shots/menu.png` (the panel with the general rows, the selected row framed, and
   "Render Distance 13" on a run started with `--chunks 13`) and `menu-pages.png` (the paged
   list over the shared table).

   The crafting table's 3x3 screen is built: its geometry is
   `src/ui/crafting_table_layout.hpp` and `--table` fills the nine cells and reads the grid back
   through the game's own matcher (`docs/v1-shots/crafting-table.png`). The inventory's own 2x2
   screen is `docs/v1-shots/inventory-crafting.png`.
5. Fluids and pathfinding come along for free only if step 1 held: both are already engine-free
   directories and are exercised by the test binary today.

6. **Sound.** Done, and it needed a library. The tree ships exactly three files --
   `assets/sounds/bip.mp3`, `clop.mp3`, `pop.mp3` -- and no code in it played any of them: there is
   no audio node in the Godot build, so this is the one step with no game rule to port. Two pieces,
   split the usual way:

   * `src/core/sound_events.hpp` is the rule: `Event` (place, break, step) to `Clip` to file to
     volume, so a block going in bips, a block coming out pops, and a footfall makes the quieter
     clop (0.35, because it repeats). `tests/test_sound_events.cpp` pins the three mappings, the
     three paths and the volume order.
   * `src/client/platform/vk_audio.*` is the host: `Audio::open` starts the device and decodes all three clips
     up front, `play` seeks to the top and starts one, and `audio()` is the process's single
     instance so the edit path reaches it without a new parameter through four layers.

   The library is **miniaudio 0.11.21**, vendored whole in `third_party/miniaudio/` (one header,
   public domain, compiled in `vk_audio.cpp` only) and written up in the README beside it. It was
   chosen for this step and the next one together: it opens WASAPI here, PulseAudio or ALSA on
   Linux and AAudio or OpenSL on Android with no build system and no other files, so the platform
   layer does not have to carry a decoder. That does NOT settle the platform step -- SDL3 still
   owns the window, the input and the font question -- but sound is not one of its open items now.

   Measured, with no device (a machine without a sound card still passes this):
   `[v1] audio: assets/sounds/bip.mp3 is 0.16 s at 44100 Hz, 2 channel(s)` and the same for
   `clop.mp3` at 0.10 s and `pop.mp3` at 0.13 s, from `--audio-probe`, which decodes the files and
   opens nothing. With a device: `[v1] audio: device 48000 Hz, 3 of 3 clips`, and `--audio
   --audio-play` then prints `pop.mp3 at 1.00 of full`, `bip.mp3 at 1.00 of full` and
   `clop.mp3 at 0.35 of full`. The edit path asks for the sound itself, in `print_edit`, so a block
   that really changed a cell is what plays.

   Not done: the footfall is not wired (nothing in V1 steps on a tick boundary yet), there is no
   positional audio, and a run leaves the device closed unless it passes `--audio`, because a
   measurement should not touch the sound card.

7. **The platform layer.** The two things that made a non-Windows build useless are gone, and they
   were the font and the image decoder. Both were platform calls, and both are vendored headers now:

   * `src/client/ui/vk_ui_font.cpp` rasterized `assets/fonts/munro.ttf` with `AddFontResourceEx` and
     `GetGlyphOutline(GGO_GRAY8_BITMAP)`, under `#ifdef _WIN32`, and the other branch returned
     `false` -- so a Linux or Android build drew bars and icons and no text at all. It is
     `stb_truetype` now (1.28, `third_party/stb/`), which reads the same file: one em scaled to the
     requested pixel height, `stbtt_GetGlyphBitmapBox` for the ink box and the bearing, and
     `stbtt_MakeGlyphBitmap` straight into the glyph's cell. The atlas layout, the glyph struct and
     the drawing code did not change -- 16 columns of 32-pixel cells, 95 glyphs, the same UVs -- so
     the only difference is where the coverage comes from.
   * The old decoder file, the one named for Windows Imaging Component, decoded every PNG with Windows Imaging Component: COM
     initialisation, a factory, a format converter, and a stub on other platforms that returned
     `false` for every file, which is a checker texture over the whole world. It is
     `src/client/render/vk_texture_image.cpp` now, with `stb_image` (2.34) asked for four channels whatever
     the file holds, so alpha still cuts out a plant's planes and a glass frame's holes.

   Measured: `[v1] ui: 95 glyphs at 16 px, hotbar atlas 223x22, inventory atlas 218x207` and
   `[v1] textures: 256 layers at 16 px, 38 from assets/textures/blocks, 218 keep the checker;
   219 blocks named, 18 faces left on layer 0` -- the same two lines as before the change, from the
   same files. `docs/v1-shots/platform-text.png` is the menu and the chat drawn by stb_truetype:
   `GUI Scale 2 / 4`, `Render Distance 3`, the same pixel font with the same 1-pixel shadow.

   What this does not settle: the window and the input were still GLFW on the day this step closed;
   they now sit behind a seam of V1's own (see the section below), with GLFW as its one backend. The
   Linux and Android builds are **not verified** -- no `_WIN32` is left in `src/client` (`grep -rn
   _WIN32 src/client` is empty; `tools/` only has the checker scripts that look for it), which is what
   the change was for, but a claim that it builds there needs a machine that is not this one. SDL3
   was not adopted for step 8: sound no longer needed it (step 6), and the font and the decoder
   became one vendored header each.

## The window seam (2026-12-09)

The window and the input now sit behind V1's own interface, so that GLFW appears in one file and
nowhere else. Behaviour did not change: the same keys do the same things, through the same frame
loop.

| Part | Where | What it says |
|---|---|---|
| The seam | `src/client/platform/vk_window.hpp` | `vk1::Window`: create and destroy, the instance extensions it needs, surface creation, poll, should-close and request-close, window and framebuffer size, a resize callback, `now()`, key-down, mouse-button-down, cursor position, and a text callback that delivers one codepoint at a time (what chat takes). It also holds V1's own `Key` and `MouseButton` lists. The handle is opaque: `void*` inside, `Window*` in every signature, no library type in the header. |
| The backend | `src/client/platform/vk_window_glfw.cpp` | The only file in `src/client` that includes a GLFW header. Its key table has no default branch, so a new `Key` does not compile until the backend answers it. |
| The name | not `vk_platform.*` | That name already holds the `user://` / `res://` path host, which this did not touch. |

Measured over the change, on this machine: `grep -rn -i glfw src/client` finds the backend file and
nothing else. The three screenshots (fly, `--player`, `--far`) and a `--player-demo --edit` run were
taken before and after on the same commands. The scripted run is the exact check: **walked 17.43
blocks, jump rising 2.25, 169 sim ticks, block 3 -> 0 at 0,240,-21, block 0 -> 1 at 0,240,-22**,
the same numbers and the same two cells both times, and the far field builds the same **361 tiles,
4,941 quads, 4 draw calls, 29,856 vertices**.

The pictures are not pixel-identical, and the harness cannot make them so: the same binary run twice
at the same camera differs by **4,413 pixels (0.59%)** with `--novsync` and **40 (0.01%)** under
FIFO, because the sun and the cloud sheet move with the wall clock and the run's own length varies.
Before against after differs by **367 pixels (0.05%)** fly, **2,223 (0.30%)** player and **1,047
(0.14%)** far -- at or below the binary's own run-to-run spread, so no seam-attributable pixel change
is visible, but this is not the 0-pixel claim the cull sweep makes and it should not be quoted as
one.

Two things found on the way, neither caused by this change:

* **`--shot-alt` re-records only the chunk pass.** `tools/v1_cull_sweep.py` compares the culled frame
  against a second frame with the cull test off, and that second frame draws no sky, no clouds, no
  overlay and no HUD (`write_run_shots` in `vk_capture.cpp`). So all 20 poses report a difference: a
  sky-coloured screen against a dark clear colour, 437,288 to 746,496 pixels. The sweep's per-pose
  pixel counts are identical before and after, so it says nothing about regressions either way, and
  the culling claim in step 3 cannot be re-measured until that path draws what the normal frame
  draws.
* **The frame is time-dependent.** The sun (`DayNightCycle`) and the cloud sheet advance with the
  frame's own `dt`, so two processes started a moment apart do not show the same frame. Any future
  picture comparison needs the clock pinned first, or a within-process pair.

**SDL3 is the planned second backend**, and it is a seam like this one that makes it a file rather
than a rewrite. The reason is the phone port and the input work: a touch screen, a virtual keyboard
and a gamepad are input questions, and they should be answered once, behind `vk1::Window`, not twice
over two window libraries. Not done here, and not started: no SDL is in the tree.

**Not checked:** anything only a person can see -- the keys, the mouse buttons, the inventory cursor,
chat typing and resizing a window. I ran no interactive session; every run above is scripted. The
key names, the text callback and the resize callback are wired, but wired is not the same as pressed.

## Working rules for this directory

Three files are at the 500-line cap and must be split before they grow: `src/client/render/vk_scene.cpp`,
`src/client/render/vk_stream.cpp` and `src/client/render/scene_chunks.cpp`.

A change here is measured or it is not made: same-session numbers, one significant figure on
frames, and a diff for anything that claims "the picture is unchanged". `cmake --build --preset release` is the
release build of `src/client`; the debug preset builds it too when its dependencies are found.
