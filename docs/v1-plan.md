# V1: what it is for, what is done, what is next

V1 (`tools/vk/`) is a second renderer for Farlands: a standalone Vulkan window that drives the
game's own `ChunkWorld`, `WorldUpdater`, `MeshManager` and `lod` code with no Godot in the
process. It exists to measure the parts of the engine that the extension cannot measure on its
own -- frame time per draw, what the frustum test actually skips, whether the picture is the
same with and without it -- and to keep that measurement honest by making it diffable.

## The decision: a renderer experiment, with a stopping point

V1 stays a renderer experiment. It does not head toward a playable game unless and until the
project decides to leave Godot, and that decision is not mine to make. The reasons:

- **The renderer is where V1 pays for itself.** Every number this tree argues from -- 86.4% of
  chunk draws culled, 0 pixels of difference between culled and unculled frames across twenty
  viewpoints, the far field's 616 tiles in 4 draw calls -- comes from a renderer whose inputs
  are a camera struct and a matrix. In Godot the same measurement is a plugin, a scene and a
  headless run, and the frame time includes a node tree V1 does not have.
- **A playable V1 re-implements what already works.** Input, HUD, inventory and the GUI are not
  what is being converted; they are Godot's strong half. Building them again in V1 would not
  tell anyone whether the simulation is engine-free.
- **The claim worth proving is smaller than a game.** "The simulation runs without Godot" is
  settled by a headless binary that steps `src/world` for 10,000 ticks and compares block hashes
  against the extension -- a fraction of the work of a playable client, and reusable by any
  future renderer.

## Done

| step | what | the number behind it |
| --- | --- | --- |
| 1 | Streaming, mesh queue and LOD through the game's own code | 65 columns / 20,723 chunks resident, 5,006 chunk surfaces |
| 2 | Far field beyond the loaded world | 616 tiles, 12,952 quads, 4 draw calls, reach 3,072 blocks, inner radius 1,120 |
| 3 | Frustum culling, verified on screen | 4,323 of 5,006 culled (86.4%); 0 pixels different from the unculled frame at 20 viewpoints |
| 4a | `--shot` / `--shot-alt`, the same frame twice from one process | `tools/bmp_diff.py`, 16.66% of pixels differ between two different scenes |
| 4b | `--cam yaw,pitch[,x[,z[,y]]]` and `tools/v1_cull_sweep.py` | 20 poses: horizons, both poles, four diagonals each way, chunk boundary, chunk corner, low over a corner |
| 4c | Lock and mesh instrumentation | `[lock-holds]` per kind, `[slow-rebuild]` with `frame=`/`at=`/`end=` |
| 5 | Headless simulation parity: `bin/parity_sim` (no renderer, no engine in the link) against `ChunkManager::sim_parity` inside the extension | 100 ticks: 48 chunks / 1,572,864 cells, the pond settles by tick 40 at 30 cells (depths 6,4,8,8,4), and `tools/check_parity.py` reports **7 lines identical**. The two processes number their blocks differently (the extension's controller has loaded `data/block_definitions.json`), so the compared hash is over block *names*; `[parity-registry]` prints the id numbering that is expected to differ |

## Left, as a renderer

1. **The far-field edge and the water, on screen.** The far field is never frustum-tested by
   design, so the sweep above says nothing about it, and nobody has looked at its seam. Water is
   the same: no test distinguishes its surface from the sky by colour. Both need a capture taken
   from a viewpoint that puts them in the middle of the frame -- not a new code path.
2. **The tail: `[slow-rebuild]` 23 ms waits.** This is "step 5" and it is unpaid. A clean rebuild
   waits 23 ms behind a worker's 27-key shared band, with the writer holding nothing long
   (`[lock-holds]`: 0.78 ms max). Cut the band before editing the lock: add a mesher-versus-tail
   split timer, because releasing the band before the pack/hash tail has no number behind it yet.
3. **A trustworthy A/B against Godot.** `tools/check_timings.py --compare` runs a noise gate
   first and has never passed it here (settle worst 113-208 ms against its own 8 ms ceiling). The
   tail figures in [godot-baseline](godot-baseline.md) stay provisional until it does.
4. **FPS and input polish.** Not started, not promised.

## What a playable V1 would need

Only worth starting if the project decides to leave Godot. In order, because each step tests the
previous one:

1. **Headless parity first.** Done for terrain, blocks and fluid (row 5 above). Still open: the
   streaming, the player, mobs and items, which the extension drives from its own frame loop and
   worker pool and which no headless run has compared yet.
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
3a. **Renderer completeness.** Started: the frame environment (`tools/vk/vk_environment.*`) is the
   game's own `DayNightCycle` and `render::fog_end`/`fog_scatter`, pushed as one 144-byte block;
   the chunk shader now runs the game's fog chain (four modes, height fog, horizon band, turbidity
   haze, sun scatter, aerial perspective, desaturation and grade) and the sky is a new full-screen
   pass (`tools/vk/vk_sky.*`, `shaders/sky.*`) with the game's horizon-to-zenith grade, the sun's
   glow and its disc, and stars. A sun-straight-up shot reads (69,149,227) against the hand-worked
   ACES value (74,148,229), and the horizon fades into the sky's own colour. Block noise is ported
   whole from `block_noise.gdshaderinc` (`--noise`, 0..100 on the makers' scale); `--noise 25`
   against `--noise 0` differs on 40.9% of the frame's pixels. The water surface is ported from
   `voxel_shader_water.gdshader` as a second material (`tools/vk/vk_water.*`, `shaders/water.*`):
   the texture flow, the liquid's grain, the sky light with no AO, the shimmer, the sun's glint,
   the shared fog include (`shaders/fog.glslinc`, now one copy for both materials) and the game's
   alpha with its shoreline fade, blended and with depth write on. The world this build generates
   has no surface water within 30,000 blocks of spawn (37,249 columns of a 768-block ring, none
   liquid), so `--pond` pours a still lake through the editor's own write path to shoot.
   The second texture array is the emissive one: layer 0 black, then one layer per distinct
   `emissive_textures` name, decoded from the same directory, with the index resolved onto
   `BlockType::emissive_texture_indices` so the mesher's byte names a real layer, and the
   chunk shader adds it where the game does (after the desaturation, before the grade). No
   picture changes from it: the shipped art has one emissive file (`torch_emit.png`), whose
   blocks (`light_torch*`) are not in this build's block table, and the four `light_*_emit`
   names have no file at all. The clouds are `tools/vk/vk_clouds.*` on `shaders/clouds.*`:
   the mask is `CloudLayerDetail::cloud_values` and friends, linked from
   `src/godot_bindings/cloud_layer_generation.cpp` (its only engine use is a header-only
   hash), and 80,196 of its 262,144 texels are cloud. Not ported there: the four-block
   extrusion and its walls (`build_cloud_mesh`) and the two upper layers.
4. **HUD and inventory**, which is the largest genuinely new surface, and the point at which V1
   stops being a measurement tool. Started: the 2D renderer (`tools/vk/vk_ui.*`, split into the
   batch builder and `vk_ui_device.cpp`) batches every quad of a frame into one draw call from
   three sources -- a solid fill, a layer of the block array (an item's icon) and a glyph of the
   font atlas -- with the phase's own ortho. The font is `assets/fonts/munro.ttf`, built at
   runtime through GDI's `GetGlyphOutline(GGO_GRAY8_BITMAP)` for ASCII 32..126, 95 glyphs at
   16 px; a non-Windows build gets a stub and no text. On top of that the hotbar
   (`tools/vk/vk_hud.*`): `assets/textures/gui/hotbar.png` (nine 20-unit cells), the game's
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
   `data/block_definitions.json` through the game's own loader (`tools/vk/vk_blocks.*`), once,
   before the texture array is built -- the array's layer indices come from that table, so
   loading it late left the icons pointing at the wrong art. Against the game's table, 23 of
   the 43 recipes load (the rest name items, which V1 does not have) and four planks in the
   2x2 grid preview a crafting table. The two steps that read a grid -- find the recipe,
   deduct one craft -- moved into `core/crafting.cpp` as `match_grid` and `consume_grid`, and
   the Godot node now calls them instead of carrying its own copies.

   Then the chat (`tools/vk/vk_chat.*`): T opens the box and a slash opens it with the slash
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

   Then the pause menu (`tools/vk/vk_menu.*`): Escape opens and closes it, Up and Down
   move the selection, Left and Right change the value, and the rows are
   `farlands::ui::Row`s so a value is clamped and snapped by the schema's own
   `clamp_to_row` -- the arithmetic the game's settings page uses. The list is V1's, and
   that is a departure worth stating: the game builds its own pages out of Godot buttons
   and sliders with callbacks (`src/godot_bindings/settings_menu_pages*.cpp`), so there is
   no engine-free table to read, and a row nothing honours would be a setting the player
   can change that nothing can see. Four rows are listed because V1 has a knob behind each:
   Render Distance (the run's own `--chunks`), Frustum Culling, Noisy Blocks and Far Field.
   The values are held by the screen and not yet applied to the renderer -- that wiring is
   the next step, and Render Distance needs a re-stream, not a flag. Measured in
   `docs/v1-shots/menu.png`: the panel with two sections, the selected row framed, and
   "Render Distance 13" on a run started with `--chunks 13`.

   Still to build: applying the menu's values to the renderer, and the crafting table's
   3x3 screen. Measured in
   `docs/v1-shots/inventory-crafting.png`: the panel, the pack with a stack in it, the
   hotbar row, the 2x2 grid with four planks and the crafting table in the output box.
5. Fluids and pathfinding come along for free only if step 1 held: both are already engine-free
   directories and are exercised by the test binary today.

## Working rules for this directory

A change here is measured or it is not made: same-session numbers, one significant figure on
frames, and a diff for anything that claims "the picture is unchanged". `scons v1release` is the
only build that compiles `tools/vk`; `scons` and `scons test` do not.
