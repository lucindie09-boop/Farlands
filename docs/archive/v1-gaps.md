# V1's gaps: what still differs from the Godot game, and the plan

`docs/archive/migration-checklist.md` maps every feature of the Godot game to V1, and most of its rows say
`done`. A `done` row means the game's own rule is called, not that the picture, the sound or the
feel is the same: many rows say so in their own note ("flat quads, not the shader", "boxes, not
`player.glb`", "the preview is ... printed"). Those notes are the gaps. This page collects them in
one place, sorts them by kind, and gives the order to close them.

## The five kinds of gap

| kind | what it means | example |
|---|---|---|
| substitute | the rule is ported; V1 draws or plays something simpler | the screen wipe's squares fall in V1's own upright-column rule, not Godot's rigid-body solver |
| unwired | the rule and its caller exist; nothing calls it | `Overlay::add_sheen` has no card to draw on |
| unproved | the code exists; no run or picture shows it | the air row has no line in any run; no run hovers a tooltip |
| structural | V1's own layers lack something the engine gave for free | a second window backend (Android, and the unbuilt SDL3 backend) |
| leftover | the Godot extension is still in the tree and still builds | `scons extension`, `project.godot`, 300-plus adapter files |

The page was fact-checked against the code on 14 December 2026. Every row of sections A to D was
re-read; the rows that text had called open, and that the code already closed, were rewritten to
say so. What is left open is: the screen wipe's physics approximation, Android and the unbuilt SDL3
backend, the evidence items in section C, and the extension's retirement in P5. The card sheen is dropped:
the owner does not want it. Closed on 14 December from this list: the held block's own shape (both
hands), the third-person grip (an engine-free `src/render/player_grip.hpp` seats the held thing at
the arm's measured hand point), and the nav trace's `replans` count and reason word.

A substitute is not a defect on its own -- several were chosen for cost. What makes it a gap is
that the game showed something else, and a player can tell.

## A. What a player sees

Ordered by how much of the game's look it holds. Effort is `S` under about a day, `M` a few days,
`L` a week or more of one person's work.

| what differs | V1 today | the game | effort |
|---|---|---|---|
| Third-person body | **closed 14 December**: the clips are sampled. `tools/bake_player_animations.py` bakes `Idle.anim` and `Run.anim` into `src/render/player_animations.hpp` (32 phases, six parts), and `player_anim::part_pose` returns each part's turn from the run, the idle delta and the half run; `src/client/player/vk_player_body.cpp` draws it. The boxes and pivots are the baked glb, the walk blend, strike curve and head look are the game's numbers | `player.glb` with its clips played | M |
| Mob bodies | each triangle takes one texel of `Goblin.png` ONLY when the model has no uv or no PNG; a part with both goes to the textured pass (`src/client/makers/vk_skin_pass.*`, per pixel). The `.mtl` is not read | Godot's importer applies the PNG across every face | S |
| The hand | **closed 14 December**: the arm samples the player's skin atlas per pixel (`Viewmodel::set_skin`, binding 1 of the hand's own set, `src/ui/arm_sleeve_uv.hpp` for the sleeve islands and the game's `_flip_arm_mesh_uvs`), and a held item is an extruded sprite from the item layers (`src/client/ui/vk_item_art.*`) | the arm mesh with its skin, and a flat sprite for an item | M |
| Liquid faces | **closed 14 December**: `src/client/makers/vk_liquid_frames.cpp` steps each strip on a 20 Hz clock from the upload path and writes the layer, mips and all (`docs/archive/v1-missing.md`: run 181, `layer 35 frame 1 of 32`) | the animated strip, frame held in ticks | M |
| Cloud layer | **closed**: the game's own greedy mesh with a wall under every covered edge (`src/client/render/vk_clouds.cpp`, `41336 walls of 57192 quads`) | extruded four-block walls and the two upper layers | M |
| Far field beyond the clip | **closed 14 December**: the fill runs the far tier's own ACES tonemap and sRGB encode (`src/client/render/vk_far_hole_pass.cpp`, `far_hole_fill_colour`), so a fill fragment and a fogged tile write the same byte; the residual is the tile's lit albedo near the hole. It stays opt-in behind `--far-hole` | the fill in the far field's own colour | L |
| Anime ink | the picture's colour edges *and* the scene depth's jumps: the depth image is sampled by the chain now, so a silhouette against a flat sky inks (`src/client/render/vk_post.cpp`, `anime.frag`) | the game's own depth term, and the anime's cost on the frame report | S |
| Item lighting | **not a gap**: `assets/shaders/item_lighting.gdshaderinc` has no rim and no specular; the game's item model is the cell's light, the face shade and the finish, which V1 has (`src/client/render/vk_items.cpp`, `viewmodel.frag`) | both, from `item_lighting.gdshaderinc` | S |
| Screen wipe | closed 14 December, with a limit: the cover is now a falling pile of black squares (`src/ui/curtain_bodies.hpp` since run 275, drawn by `src/client/ui/vk_launcher_scrim.cpp`), covered when 90% is on screen and the top is still, then the lattice falls away in rows | a block lattice dropped with 2D physics | M |
| Thrown icon, heart shards | closed: the icon turns (`UiRenderer::add_icon_quad`, four given corners, runs 137-139); a heart shard has no angle because the game's own shards do not turn either (`src/godot_bindings/ui_shatter.hpp`) | rotated quads, and a shard angle in the rule | S |
| Settings page | **closed 14 December**: a shader's parameters are their own sub-page (`vk_menu_shaders.cpp`). The game's "cards" are its `FARLANDS_SETTINGS_RAIL` / `--settings-cards` preview (`settings_menu_state.cpp:141`), not its shipped page, so V1's plain page is the game's page | the preview card, and the shader's own sub-page | S |
| Render page | closed 14 December: MSAA, mipmaps, bias and compression all have hooks (`src/client/platform/vk_apply_render.cpp`), and MSAA is a pass rebuild rather than a restart | applied through Godot's project settings | -- |
| Makers | closed 14 December: the Skin Maker, the block maker and the Liquid Lab are screens that paint, save and load (`src/client/makers/vk_skin_maker.cpp`, `vk_block_maker.cpp`, `vk_liquid_screen.cpp`; runs 184-190). The pointer path is now walkable headless too: `--input` and `--pointer` inject timed keys, mouse buttons and pointer positions through `Window`, and run 210 clicks the pause column's Tools button | all three edit pixels | L |

The title screen's two picture defects -- the chat line across SETTINGS and QUIT, and the held
block and arm across the right-hand cards -- are closed: `Hud::title_up()` keeps both off while
the title is up, and `docs/archive/v1-runs.md` has the shot (runs 126 and 127).

The rest of P1's one-frame defects are closed, each with a run in `docs/archive/v1-runs.md` (128 to 133):
the F3 panel and the FPS counter take turns at the same corner (the code already did; the run
shows one readout), the reticle samples the frame behind it, the paste ghost draws its plan's
cells, and both Sky-page god-ray rows drive the pass. Two notes that were here are closed and
checked:

- **Liquid faces step.** `src/client/makers/vk_liquid_frames.cpp` advances each strip on its 20 Hz clock
  from the upload path and writes the layer, mips included (run 181).
- **The wand's ghost is drawn.** `src/client/player/vk_edit_use.cpp` anchors and places with the wand and
  `src/client/render/vk_debug_marks.cpp` draws the per-cell ghost; the only residual is that no page picks
  the build file.

## B. Rules that exist with no caller

Re-checked on 14 December against the code. One rule is still unwired; the rest of this table was
outdated.

| rule | file | what is missing |
|---|---|---|
| card sheen | `src/ui/sheen_math.hpp` | **dropped by the owner**: not wanted. `Overlay::add_sheen` stays defined and unused |
| section shadow | `src/ui/sheen_math.hpp` | the menu draws its own plates (`src/client/ui/vk_menu_shadow.cpp`); only `Overlay::add_section_shadow` has no caller |
| skin painter grid | `src/render/skin_uv_overlay.hpp` | closed: `draw_skin_grid` is called by `src/client/makers/vk_skin_paint.cpp` |
| block painter grid | `src/render/block_uv_overlay.hpp` | closed: `draw_block_grid` is called by `src/client/makers/vk_block_tools_gallery.cpp` |
| pivot markers | `src/render/pose_marker.hpp` | closed: `draw_pose_markers` is called by `src/client/render/vk_debug_marks.cpp` and `vk_pose_clone.cpp` |
| dummy body | `src/engine/dummy_knockback.hpp` | closed: `src/client/mobs/vk_dummy.*`, spawned from the dummy egg in `vk_edit_use.cpp` |
| tooltip | `src/ui/tooltip_box.hpp` | drawn (`vk_hud_overlay.cpp`); **evidence only**: no run hovers a row with the mouse |
| bobbing hand, held light | `src/client/player/vk_viewmodel.cpp` | code present (`bob_`, `glow_`); **evidence only**: no run has held a block that emits |
| the wand's ghost | `src/client/makers/vk_block_tools.cpp` | closed: `draw_wand_ghost` is called from `src/client/makers/vk_block_tools.cpp` and the wand input is in `vk_edit_use.cpp`; no page picks the build file yet |

## C. What no run or picture proves

A gap in the evidence is a gap: it is where a defect hides, and this list has found four that way
already.

- **The launch loop is half walked.** Steps 1 and 2 of the eight in `docs/launch-loop.md` were run
  by the owner. Mining, the inventory, the pause menu, a second start and the Godot side (3 to 8)
  have not been run by a person at the keyboard.
- **The health and air bars**: the health row now prints `[v1] health: ...` (`src/client/player/vk_player.cpp`),
  so only the air row has a picture and no `[v1] air` line.
- **The goblin on screen** has no run; the model, the parts and the swing are code plus a test.
- **Two bodies pushing** has never printed `pushed apart`: a body stops at the player first.
- **A body waking** has never been watched; the sleeping side has (the camera flew away).
- **The tooltip** has no hover run; its box is a rule with a printed size.
- **The save cross-check** proves V1's direction only; the other direction needs the Godot build
  (`docs/archive/save-cross-check.md`).
- **Phase 6's two Godot-side checks** have not run -- a V1 save opened in the game, and a fresh A/B
  baseline at the current commit. There is no Godot build on this machine: no `Godot*.exe` on any
  disk here, and the project folder is the only Farlands tree. Both wait for a machine that has it.
  V1's own half of Phase 6 did run: the play-time chunk flush is recorded as run 202.
- **`--press F3`** used to leave the panel shut: F3 is read straight off the window's key state, and
  the injected key never reached it. Closed in run 191: `ActionMap::virtual_key_down` is OR'd into
  that read, so `--press F3` prints `[v1] debug: panel open` and the picture of the run shows the
  panel. `--debug-screen` still opens it at startup.
- **A frame moves with the wall clock** (sun and clouds), so a picture pair needs `--clock` pinned
  or one process.
- **`--fps-cap` and `--shot`** were recorded as not working together. They do: run 192 with
  `--set fps_cap=2 --frames 10 --shot` exits 0 and writes the BMP, so the icon-throw shot can be
  slowed down instead of catching a fast arc.

## D. Structure: the parts V1 has to own

These are not rows in the checklist, because the engine supplied them and no adapter file holds
them.

| missing | what it blocks | first move |
|---|---|---|
| a glTF reader | the player body, its skin, its clips | closed 14 December: the bake route was chosen and done -- `tools/bake_player_model.py` writes `src/render/player_model.hpp` and `tools/bake_player_animations.py` writes `src/render/player_animations.hpp`; no runtime reader is needed |
| per-pixel texture in the overlay's triangle path | the mob skins' faces, which take one texel a triangle now | closed 14 December: `SkinPass` is the textured pass (`src/client/makers/vk_skin_pass.*`, `shaders/skin.frag`), and `src/client/mobs/vk_mobs_draw.cpp` sends a part with uv and PNG to it; only a part with neither falls back to one texel a triangle, and the `.mtl` is not read |
| an angle on a heart shard | the shards' own turn | not a gap: the game's own shards do not turn either (`src/godot_bindings/ui_shatter.hpp:76`: "at that size a square covers the same pixels at every angle"), so `src/ui/shatter_motion.hpp` matches it and the two builds draw the same shards |
| a lock counter | the P report's `Locks: -` row | done, run 144: `shard_lock_totals` counts the waits and the worst one, and the row reads `128 waits, 8121 us worst` |
| a reader for the engine's monitors | the `proc`, `ph`, `mem`, `objs` rows of the P page | closed: `src/client/platform/vk_monitor.hpp` reports `Proc` and `Mem`, printed by `src/client/render/vk_scene_report.cpp`, and the platform files are in `shared_sources` |
| per-body rows on the F3 mob page | debugging a crowd | done, run 144: one row a body, eight at most. The row says the body's index and its distance: the crowd keeps each body's name and state private |
| a second window backend | Android, and the SDL3 backend on any platform | Linux/X11 now builds and runs in the `v1-linux` CI job through GLFW's X11 backend (the source list and X11 headers live in `SConstruct` and `.github/workflows/build.yml`), including a strict-validated lavapipe smoke. **written 14 December, still not built**: `src/client/platform/vk_window_sdl.cpp` is the SDL3 backend of `src/client/platform/vk_window.hpp`. SConstruct compiles it instead of the GLFW file when `VK_WINDOW=sdl` is set (`SDL3_DIR`, default `C:/SDL3-devel-3.4.22-VC/SDL3-3.4.22`, must hold the SDL3 headers and the x64 SDL3 import library). It answers the same seam inside the game's own `main.cpp` (`SDL_MAIN_HANDLED`); a run needs `SDL3.dll` beside the exe or on `PATH`. Android still has not been built by any machine here |
| positional audio | a sound at its source | done, run 143: `Audio::play_at` sets the world position against the camera's ears, and the footfall and the block edits both play from their own place |
| a tree with no Godot in it | the point of the migration | open, and it is P5: `src/client/render/vk_clouds.cpp` included `godot_bindings/cloud_layer_internal.hpp` (a godot-cpp header) until 14 December; it now includes `render/cloud_layer_generation.hpp`, and no file in `src/client` includes a Godot header. `src/godot_bindings` itself is still in the tree and still builds |

No file in V1's link lives in the Godot directory any more. The last one was the cloud mask's
generator, and it moved to `src/render/cloud_layer_generation.cpp`: the hash it used to take from
godot-cpp is copied into it, and the mask came out byte-identical (`80196 of 262144 texels covered`,
`57192 quads`, `228768 vertices`). What is left of that file in `src/godot_bindings` is the mesh
half, which speaks in Godot vectors and leaves with the extension. One V1 file still reached into
it (`vk_clouds.cpp`, for the mask functions) until 14 December; that include is gone.

## The plan

Six phases, in the order the launch loop needs them. A phase ends only when its exit check is a run
or a picture at a pinned clock; a phase with no check is not done.

### P0 -- Walk the loop (evidence first, small)

Run the eight steps of `docs/launch-loop.md` at the keyboard, with
`bin/vulkan_v1_release.exe --launcher --player --edit`, and write the result into each row. Every
defect found becomes its own row in this page. Take the two title questions with it: the chat line
over SETTINGS/QUIT, and the hand over the cards.

Exit: steps 1 to 8 have a verdict, and the defects they found are listed in this page.

### P1 -- The visible defects (small, independent)

The rows a player can see in one frame, which is why they come before the model work: they make
every later picture honest.

- Title: draw the chat line and the hand only once the world is up, or move them off the rows.
- F3: one corner for SPECS and the FPS counter.
- Crosshair contrast: sample the frame behind the reticle, through the existing offscreen copy, and
  fall back to the block colour when no frame exists.
- Paste ghost: draw `paste_plan`'s cells as one box a cell, through the overlay. Done.
- Wand ghost: the plan's cells, not one box. Done in the drawing; the tool that would call it is
  P4's work.
- Liquid faces: the preset's first frame in the layer; the per-tick step stays open.
- Sky page: hook `godrays` and `godrays_quality`. Done.
- Settings page: the card preview, and the shader's parameters on their own sub-page. Moved to P4:
  it needs the menu's preview card, which is not a one-frame defect.

Exit: one shot a row, at `--clock` pinned, and a line that says what was drawn. Runs 128 to 133 are
that exit.

### P2 -- One model pipeline (large; the biggest single gap)

Two routes; pick one and write the reason beside it.

1. **Bake at build time.** A tool reads `assets/models/player.glb`, `assets/animations/Idle.anim`
   and `assets/animations/Run.anim`, and writes a V1 mesh plus a pose table. V1 keeps reading
   simple arrays. This matches the tree's habit (the pivots are already re-baked by a tool) and it
   costs no runtime parser. A clip change means a rebuild.
2. **Read at runtime.** A small glTF reader in `src/core` (positions, uvs, indices, nodes, weights),
   so a model file is data. Bigger, and it is the only route that lets a model change without a
   build.

Then, in either case: mob skins (parse `vt`, load the model's `.png`), the hand's arm mesh and the
flat item sprite, the grip from the measured bone offset, and the clip player that replaces the
weights-only blend.

Exit: a third-person shot beside the Godot game's, same pose, and a goblin shot with its own skin.

Done, in runs 134 to 136: the OBJ's `vt` is read and each triangle takes the texel of the model's
own PNG (the goblin picture is no longer one flat tint a part); `player.glb` is baked into
`src/render/player_model.hpp` by `tools/bake_player_model.py`, and the body draws its own six boxes
and pivots. The bake first read the glb at Blockbench's 16 units to the block, which made the body
2.0 blocks tall and put the neck and both shoulders at 1.5; the game draws the same model at
`Main.tscn`'s 0.05625 blocks a unit, so every joint is 0.9 of that. The bake now uses the game's
scale -- 1.8 blocks tall, hips 0.675, torso 1.0125, neck and shoulders 1.35, shoulders 0.309375
of a block out -- and `render/pose_marker.hpp` reads the same table instead of its own numbers.
Run 206 closed three box-level faults on top of that: the yaw turned a box the way Godot's basis
does, so the head looked away from the look ray and the pivot markers stood on the mirror side
(`vk_player_body_geometry.cpp` now turns the way `vk_mobs_head.hpp` and the camera measure yaw, and
the game's own chest twist and strike yaw enter it with their sign flipped); the head's `Turn` was
missing a field, so the hit's lean turned the head instead of leaning it; and the arms read the
classic 4-texel skin squares where `player.glb`'s arms are 3 wide, so a slim skin needs the 4+3+4+3
islands from 40 and the left arm's own at 32..45 (`vk_player_body_skin.cpp`, `core/skin_pixels.hpp`).
The pivots themselves were already the file's own. Still open, and named above: the two clips are not sampled (they are
Godot binary resources, so the pose stays `mob_rig`'s cosine), the mob's colour is one texel a
triangle, and the `.mtl` files are not read.

### P3 -- The two renderer capabilities (medium)

The rotated UI quad, then depth in the post chain. Both are small in code and large in reach: the
quad pays for the icon's spin, the shards and the curtain; the depth pays for the anime's ink and
for any pass after it.

Exit: two shots -- a turning thrown icon, an anime frame with an ink line -- and the anime's cost
in the frame report.

Done, in runs 137 to 139: the post chain reads the scene's depth (the scene pass ends in
`DEPTH_STENCIL_READ_ONLY_OPTIMAL`, the chain binds `scene_depth`, and `anime.frag` inks a depth
jump as well as a colour band), and the UI batch has a textured quad with four given corners, which
the thrown icon turns by the rule's angle. The anime's cost is measured: 600 frames of one fixed
view cost `gpu 0.11 ms` without the pass and `gpu 0.16 ms` with it.

Two limits: a still has not yet caught the thrown icon at a large angle (its arc is about 0.2 s,
though `--fps-cap` can slow a shot run now -- run 192), and the heart shards still do not turn
because the shard rule carries no angle.

### P4 -- The rest of the behaviour (medium)

The far-hole pass, the route's give-up, the loot run, positional audio with the footfall, the
debug readouts (lock counter, monitors, per-body rows), and the nav trace that is the one
`not started` row. Each is independent; run them as one parallel batch, one build.

Exit: a run per row, and the P page's `Locks:` row no longer a dash.

Done, in runs 140 to 145: the give-up is `RouteGiveup` (three seconds without closing the gap),
the loot errand plans a route to the pile and prints the ground it covered, the footfall fires on
each leg's plant and every sound plays from its own place, the `Locks` row counts the streamer's
waits, and `src/client/mobs/vk_nav_trace.*` is the trace that closes the one `not started` row. The batch
was five agents on disjoint files and one build found no error in any of them.

The limits as they stand after the 14 December check: the far-hole fill's colour now matches the
far tier (ACES tonemap and sRGB encode in `far_hole_fill_colour`), and it stays opt-in behind
`--far-hole`. `Proc` and `Mem` print their numbers (`src/client/platform/vk_monitor.hpp`). A body's F3 row has
its index and distance but not its name or state. The trace now prints its `replans` count and
reason word (closed 14 December, set in `src/client/mobs/vk_mob_fight.cpp`).

### P5 -- Retire the extension (the end, and only after P0 to P4)

Move the cloud mask out of `src/godot_bindings` first, then delete the scenes, `project.godot`, the
adapter tree and `scons extension`, and rewrite the pages that still describe Godot as the game.
Keep the Godot build alive until P0 step 8 and the second save direction are checked, because both
need it.

Exit: `scons` builds only V1 and the tests, `git grep godot::` is empty outside `godot-cpp`, and a
save written by the last Godot build still opens.

Started, in runs 147 to 150: the cloud mask's generator moved to `src/render`, so no file V1 links
lives in the Godot directory and the mask is byte-identical after the move (`80196 of 262144`
texels); the extension still builds. The two checks this phase waited on are now facts of a run: a
save the Godot build wrote opens in V1 (`opened world.meta version 3`, 5 edit maps), and a V1
session survives a quit and a reload (a pond of 41 cells written in one run reads back as 0 cells
to pour in the next). What neither run covers is your own walk of step 8 at the keyboard.

What is left is the part with no way back: deleting `src/godot_bindings` (332 tracked files),
`project.godot`, the scenes and the `scons extension` target. Thirty more files outside that
directory still name `godot_cpp` (`src/render/material_manager.*`, `src/mesh/mesh_manager_binding.cpp`,
`src/debug/system_stats_binding.hpp` and their neighbours), so the deletion is also an adapter
rewrite, not a `git rm` -- and after it the game exists only in git history.

## How a phase is run

The rules in `AGENTS.md` hold, and they matter more here than usual, because most phases are
several independent files:

- One agent a file set, disjoint, each told its exclusions; **no `scons`, no test run, no Godot, no
  git** in the agent. One build after the last agent, by the owner of the phase.
- Every phase ends with `scons gates`, `scons test` and the phase's run -- not with a report.
- A row in `docs/archive/migration-checklist.md` is updated in the same change as the code, and its note
  must not keep a sentence that says the substitute is still there. This page shrinks as that
  happens; a row leaves it only when its note no longer names a gap.
- `py -3 tools/check_checklist.py` still checks the map itself; nothing checks this page's length,
  so prune it when a phase closes.

## What this page is based on

The rows and their notes in `docs/archive/migration-checklist.md`, the "what is next" list in
`docs/archive/v1-plan.md`, the open items in `docs/archive/cutover-verification.md`, and a read of the V1 files
named above on 12 December. Four claims were checked in code while writing it: the post chain has
no depth, the UI batch has no rotated quad, the far-hole struct has a demo and no pass, and
`Audio::play` is called from the edit path and the audio demo and nowhere else -- so no footfall.
Four of those are closed: the chain reads depth, the batch turns a quad, the hole has a pass (its
colour is the open part), and the footfall plays from the feet.
