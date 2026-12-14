# What V1 is missing: a Godot-to-Vulkan review

`docs/migration-checklist.md` maps every feature to V1 and nearly every row says `done`. A `done`
row means the game's own rule is **called**, not that the picture, the behaviour or the speed is
the same. `docs/v1-gaps.md` collects the substitutes that were known when it was written. This page
is a fresh, wider pass: six readers, one area each, comparing the Godot files against `tools/vk` on
12 December, and keeping only what both sides of the code could show. It found three things no page
had.

The rows left open were re-checked against the code on 14 December: a row that now reads `closed`
or `not a gap` says what closed it, and the rows still open are the card sheen, the one residual on
the hand's shaped block, and the evidence rows (the save cross-check and the tooltip hover).

Read each row's kind as: **missing** (nothing does it), **closed** (fixed after this review, the row
says how), **substitute** (V1 draws or does something simpler), **unwired** (the rule and the drawing exist, no caller), **unproven** (the code exists, no
run or picture shows it). Size is `S` under a day, `M` a few days, `L` a week or more of one person.

## The five that matter most

1. **Block shapes were never loaded.** **Closed on 14 December**: `tools/vk/vk_blocks.cpp` now reads
   `data/block_shapes.json` and then `data/block_definitions.json` -- the order the extension's own
   bootstrap uses, and the definitions resolve each block's "shape" against that table. The run
   says `[v1] shapes: read data/block_shapes.json` and `[v1] blocks: 177 ... , 136 with their own
   shape`; with the file unread that count is zero.
2. **There was no fluid simulation.** **Closed on 14 December**: `tools/vk/vk_stream.cpp` builds the
   `FluidStateTable` from the block table after it loads and hands it to the updater, with the two
   edit listeners (`set_edit_listener`, and the POSTED `set_worker_edit_listener`) pointed at it, as
   `VoxelEngineController`'s constructor does. `--pond` now pours LIVE water, so a run shows the
   spread and the save: 46 states found, 311 cells poured, `0,250,6` holds `water_runoff_1` one
   cell outside the poured square, and a second run that pours nothing opens the flood from the
   edit maps (`218 settled`, water still at `-4,250,0`).
3. **No chunk mesh LOD and no region merging.** V1 never called `set_lod_distance`, so every chunk
   kept full detail and was its own drawable: 1,291 draws and 2.86 M triangles against the game's
   229 draws and 1.40 M. **Closed on 12 December** (`tools/vk/vk_stream_lod.cpp`): 171 draws,
   0.93 M triangles, a 0.63 ms still frame against the game's 0.83. The fill paid 10%. Numbers in
   `docs/godot-baseline.md`.
4. **Chunks reach the disk only at exit.** `save_state` (which flushes dirty chunks) is called from
   one place, the end of the run (`vk_scene_report.cpp`). The game flushes during play.
5. **The Skin and Block makers cannot paint.** Both pages draw and answer; the paint passes (brush,
   fill, box, undo, the galleries) are absent, so the two editors are demonstrations. **Closed on
   14 December**: both makers are screens now. The Skin Maker paints the head's front face through
   the painter's own rules and saves a real PNG through a new writer (`tools/vk/vk_png_write.*`),
   the block maker paints a block face and saves a texture pack, and the gallery's cards draw each
   saved skin as the game's player body. The Tools page opens all three makers (and the Liquid
   Lab, which is a screen too). Runs 184 to 190. The pointer path itself was not walked by a run:
   there is no way to press a mouse button headless, so what a pointer does on these pages is code
   and a hit test, not evidence.

## A. Correctness and data

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Block shapes table | `block_types_load.cpp:263-276` resolves every block's shape against `data/block_shapes.json` | done, 14 December: `vk_blocks.cpp` reads the shapes file first, then the definitions, and reports how many blocks ended up with their own geometry | closed | L |
| Fluid simulation | `src/fluids/`, rules in README; the sim's stats are read by the chunk manager | done, 14 December: `vk_stream.cpp` builds the state table and wires both edit listeners; `--pond` pours live water and `print_summary` reports the sim's ticks, writes, pending and settled cells | closed | L |
| Chunk flush during play | `world_updater.cpp:379-383` flushes every interval | done, 14 December: the play-time flush was in the path already -- `WorldUpdater::update` ends in `flush_dirty`, whose interval is `core/frame_budgets.hpp:364`'s 5 s -- and run 202 watched it write: with `--pond 2` the files in `user://chunks` went 1, 5, 6 while the process was still running and before `[v1] save:` printed, and the exit save made it 10 | closed | M |
| The core's log sink | the extension installs a sink; core errors print | done, 14 December: `main.cpp` installs the console sink before the first table, so a block naming an unknown shape prints `[v1] log error: ...` and a recipe naming an unknown block prints `WARNING: recipes.json entry 0: ...` | closed | S |

## B. Rendering

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Per-chunk distance LOD | `Main.tscn:199` `lod_distance = 6`; `mesh_manager_lifecycle.cpp:379-395` | set in `vk_stream_lod.cpp` (12 December), detail tiers live | closed | S |
| Region merging (4x4 mid, 8x8 far) | `mesh_manager_far.cpp:17-30`, `mesh_manager.hpp:294` | live: 171 drawables at rd 32, one a region | closed | S |
| LOD transition remesh | `mesh_manager.cpp:115-258`, 512 a frame cap | runs; it is why rd 8 costs 0.19 ms more than before | closed | S |
| MSAA 3D | `settings_menu_render_page.cpp:100-101` | done, 14 December: the scene target is multisampled with a resolve into the post chain's source, `Context::set_sample_count` clamps the row to what the device offers, and every pipeline follows the pass (run 177: `msaa: 4 samples`, five `pass: rebuilt` lines) | closed | M |
| Block-array mipmaps and bias | `chunk_manager_render.cpp:87`, live rebuild | done, 14 December: the array carries a 16/8/4/2/1 chain built the way `Image::generate_mipmaps` builds it, and the sampler's `maxLod` and `mipLodBias` are the two rows (run 176, 179) | closed | M |
| Texture and vertex compression | `chunk_manager_properties.cpp:389-390` | done, 14 December: the block and emissive arrays rebuild in BC1 when the row is on (run 178; 3 levels, since a block-compressed image may not go under 4x4). The vertex streams were already the packed layout the seam names, so the vertex half had nothing to toggle | closed | M |
| Water ordering | separate surface and material, sorted into the transparent pass | **re-checked 14 December**: closed. The water surfaces are their own list, drawn after the rest and sorted back to front by eye distance (`tools/vk/vk_render_device_draw.cpp:92-129`) | closed | S |
| World bend / horizon cull boxes | `update_world_cull` every frame at `chunk_manager.cpp:196` | wired 12 December: `place_eye` refreshes the boxes, `/squish` sets the bend, and the device now culls against the seam's box (158 drawn with the bend on, 128 without) | closed | M |
| World horizon curve | `world_horizon.gdshaderinc` | **stale row**: the curve is in `environment.glslinc`'s `horizon_world`, called by `chunk.vert:57` and `water.vert:35` beside `bend_world` (runs 163-165) | closed | M |
| Moon | `sky_controller.hpp:108-120` | not a gap: the game hands `moon_phase` to its sky and the sky's own GLSL (`src/render/sky_controller.hpp`, the moon block at 108-120) never reads it; V1's `sky.frag:23` says the same and does the same. Both draw the moon disc, neither draws a phase | closed | S |
| Textured sun and stars | `sky_controller.hpp:31-33, 101, 142` | **re-checked 14 December**: closed. `tools/vk/shaders/sky.frag` binds `sun_texture` and `star_texture` (bindings 0 and 1, lines 39-40) and samples both | closed | S |
| Held-item glow on the world | `voxel_shader.gdshader` takes the held light | **stale row**: `chunk.frag:112` joins `held_item_glow(v_world)` to the block and sky terms | closed | S |
| Liquid strip animation | `liquid_animator.cpp:73-76` pushes each frame | **stale row**: `vk_liquid_frames.cpp` steps each strip on a 20 Hz clock from `flush_uploads`, and now writes through `TextureArray::write_layer`, so the layer's mips move with the frame (run 181: `layer 35 frame 1 of 32`) | closed | M |
| Mob body shading | `body_batch.gdshader` | done, 14 December: each part takes the light of its OWN cell (`vk_mobs_shade.cpp`) and the game's squared-component face shade on its outward normal, instead of one tone a triangle (run 182). Closed 14 December: a part with uvs and a loaded PNG goes to the textured per-pixel pass (`vk_skin_pass.*`, `vk_mobs_draw.cpp:261`); the `.mtl` is still not read, and a model with no uv keeps one texel a triangle | closed | M |
| Item emission and rim | `item_shader.gdshader` + include | **not a gap**: `assets/shaders/item_lighting.gdshaderinc` has no rim and no specular; the game's item model is the cell's light, the face shade and the finish, which V1 has (`viewmodel.frag`, `vk_items.cpp`) | closed | S |
| Hurt vignette | `hurt_vignette.gdshader` | **re-checked 14 December**: closed. `tools/vk/vk_hud_hurt.cpp` draws the shader's own field -- `edge_power` 2.4, `wash` 0.22, 48 rim steps of quads with the shader's alpha at each radius | closed | S |
| Card sheen | `ui_sheen.gdshader` on each card | `add_sheen` defined, no caller (`vk_overlay_marks.cpp:341`) | unwired | S |
| Section shadow | `section_shadow.gdshader` per section | done, run 175: one plate a category in the UI batch (`vk_menu_shadow.cpp`), the `inventory_effects` rule as eight strips a side with the alpha carried across each band, placed off `clamped_scroll()`. `Overlay::add_section_shadow` (`vk_overlay_marks.cpp:368`) holds the same rule for the overlay's batch, which is built before the menu has a rect | closed | S |
| Painter's grids and pivot markers | three overlay shaders | **re-checked 14 December**: closed. `draw_skin_grid` is called by the Skin Maker (`vk_skin_paint.cpp:212`), `draw_block_grid` by the block painter and both galleries (`vk_block_painter.cpp:319`, `vk_block_gallery.cpp:172`, `vk_block_tools_gallery.cpp:153`), and `draw_pose_markers` by the debug marks and the pose clone (`vk_debug_marks.cpp:75`, `vk_pose_clone.cpp:50`) | closed | S |

## C. Gameplay

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| The dummy body | `dummy.cpp`, K spawns it, it blocks the break aim and is punchable | done, 14 December: `tools/vk/vk_dummy.cpp` is the game's figure -- the player model's six boxes, frozen -- and the dummy egg puts it down through the item-use path (`vk_edit_use.cpp:117`); it blocks the break aim (`vk_edit.cpp:189`) and takes the player's swings (`vk_edit.cpp:265`) [present] | closed | M |
| Item use kinds: dummy egg, goblin egg, fishing rod | `player_controller_interact.cpp:219-229`, `item_registry.hpp:75-83` | done, 14 December: the dispatch answers the dummy egg (the dummy body), the goblin egg (`Mobs::spawn_at`) and the rod's swap as well as `pour` and `fill` (`vk_edit_use.cpp:105-150`) [present] | closed | S |
| The wand tool | `wand.cpp`, two anchors and a ghost | **re-checked 14 December**: closed, with one residual. `vk_edit_use.cpp:68-83` anchors the ghost from a use press and `:183-188` places it on a left click, and `vk_debug_marks.cpp:37` draws it. Residual: no tools page picks the build file the wand writes | closed | S |
| Shift-click transfer | `inventory_input.cpp:73-85, 234` | done, run 172: shift takes the press edge in `vk_hud_input.cpp` (cell -> pack, output -> craft-all, slot -> the other range) and arms the drag, which moves every slot the pointer enters; the rule is `src/ui/inventory_quick_move.hpp`, the screen's half `vk_hud_shift.cpp` | S |
| Body clips and blend tree | `player_model_clips.cpp:153-171` | **re-checked 14 December**: closed. `tools/bake_player_animations.py` bakes `Run.anim` and `Idle.anim` into `src/render/player_animations.hpp`, and `player_anim::part_pose` returns each part's run pose, idle delta and half run; `vk_player_body.cpp:203` draws it | closed | M |
| Body wears the skin atlas | `player_model_skin.cpp:63` | **re-checked 14 December**: closed. Every box face samples its island of the skin atlas (`vk_player_body_skin.cpp`), with the four palette colours only on an unpainted face | closed | M |
| Head tracks the aim | `player_model.cpp:275` | done, 14 December: `ThirdPersonBody::update` takes the aim's pitch (`vk_player_body.hpp:48-56`) and the head turns about the neck by the game's `track_head_look` and `aim_pitch()` (`vk_player_body.cpp:274`) [present] | closed | S |
| Offhand item in the body's hand | `player_model_hands.cpp:165` | **not a gap**: `set_offhand` has no caller, and the game's player body never gets one either -- the only `hold_offhand` caller is the goblin's model (`goblin_model.cpp:158`); V1's mobs draw their own offhand flame (`vk_mobs_draw.cpp:239-245`) | closed | S |
| Inspect pose | `player_model_hands.cpp:318` | **not a gap**: the game's only caller is the goblin's loot (`goblin_loot.cpp:175`); V1 has the mob inspect (`vk_mob_loot_run.cpp:180`) and the player's own pose is unused on both sides | closed | S |
| Equip animation on a swap | `viewmodel.cpp:215`, 0.25 s ease | done: the equip clock and its ease are `vk_viewmodel.hpp:100-102` and `vk_viewmodel_pose.cpp:57` (`equip_`, `step_equip`, `dt / 0.25`), and a swap draws the old art first | closed | S |
| F12 pose adjuster | `viewmodel_hud.cpp:60` | done, 14 December: the arithmetic was there with no caller (`vk_viewmodel_pose.cpp`: toggle, mode cycle, seven fields, readout). `vk_hud_pose.cpp` is the caller -- F12 opens it, `B` cycles ARM/BLOCK/ITEM/ITEM2/ITEM3, the digits 1-7 pick a field and Up/Down move it -- and the HUD draws its two lines (`vk_hud_pose.cpp`). V1's keys are its own, because the game's letters are the walk keys. Runs 203 and 204 | closed | S |
| ITEM and ITEM3 poses | `viewmodel.hpp:225-227` | **re-checked 14 December**: closed. `Viewmodel::item_seat_z` lowers the seat's Z by the game's `kItem2ZDelta` -90 and `kItem3ZDelta` -40 (`vk_viewmodel_pose.cpp:25-47`) | closed | S |
| Hand: shaped block, item sprite, arm skin | `viewmodel_item.cpp:240,258`, `viewmodel_arm.cpp:130` | **re-checked 14 December**: the item is an extruded sprite from the item layers (`vk_viewmodel.cpp:157-160, 335-342`), and the arm wears the player's skin atlas per pixel (`Viewmodel::set_skin`, `vk_viewmodel_setup.cpp:343`, `src/ui/arm_sleeve_uv.hpp`), so both of those are closed. A block in hand is its own collision boxes (`tools/vk/vk_viewmodel.cpp` asks `get_collision_boxes`), so that is closed too | closed | S |
| Pose clone tool | `pose_clone_debug.hpp:17-19` | done, 14 December: `tools/vk/vk_pose_clone.*` is the body a clone needs -- a frozen copy of `ThirdPersonBody`'s pose with a bright cube at every rig joint (`render/pose_marker.hpp`) -- and the rules and rows are `ui/pose_clone_page.hpp`'s [present] | closed | M |

## D. Editors

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Skin painter | `skin_preview_paint.cpp:126,161,203`, undo `skin_preview.hpp:71` | done, 14 December: `vk_skin_maker.cpp` is the page -- the head's front face as a texel canvas painted through `vk_skin_paint.cpp`'s press/drag/release, eight swatches, the seven rows of `ui/skin_maker_page.hpp`, and Save writing `user/skins/<name>.png` with the new `vk_png_write.cpp`, read back by `load_body_skin` (run 184) | closed | L |
| Block painter | `block_preview_paint.cpp:114-321` | done, 14 December: `vk_block_painter.cpp` seeds the picked block's own texture, paints it with the shared draw/fill/box/undo rules, draws the cube from the painted image, and saves a texture pack (`user://packs/v1paint/`) that load reads back (run 185) | closed | L |
| Liquid Texture Lab as a screen | `liquid_texture_lab_ui.cpp:67`, live push `liquid_texture_lab_live.cpp:46,124` | done, 14 December: `vk_liquid_screen.cpp` draws the panel at `ui/liquid_lab_panel.hpp`'s placements, 21 sliders, three checks and three option rows, regenerates on the game's 0.12 s debounce, and shows LIVE, TILED 3x3 and SHEET plus eight thumbnails. Save writes the strip and its sidecar; Live answers by width (run 186, and the picture of run 189) | closed | L |
| Skin gallery | `settings_menu_maker_gallery.cpp:162` | done, 14 December: the Skin Maker's gallery draws each saved skin as the game's player body (`draw_skin_body`), and a click loads it (the skin picture of run 187) | closed | M |
| Block gallery cards | `settings_menu_maker_blocks.cpp:152` | done, 14 December: the cards, their hit test and the preview are the block maker's screen, opened from the Tools page (run 188) | closed | S |
| Skin preview as a 3D body | `skin_preview.hpp:36,50-52` | done in the maker's gallery, 14 December: a saved skin is drawn as the body. The plain HUD `--skin-preview` still draws the 8x8 face | closed | S |
| The Tools page as a screen | `settings_menu_pages.cpp:264` | done, 14 December: `vk_tools_screen.cpp` draws the four rows of `ui/tools_page.hpp`, opens a maker on a press, and a maker's Escape returns to the page (run 190) | closed | S |

## E. Settings, evidence and plumbing

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Crosshair and outline share codes | `settings_menu_codec.cpp:47,84,138,172` | done, runs 171 and 175: `vk_menu_codes.cpp` keeps the game's byte layout and base32, so both codes round-trip (`FC-` 26 bytes, `FO-` 30); the heading's export and import are live, export prints the code, import reads the search field or `--code` | M |
| Shader stack's saved state | `settings_menu_save.cpp:90-112` writes `[shaders]` and restores it | done, 14 December: `ui/shaders_page.hpp`'s `format_cfg`/`parse_cfg` hold the game's shape (a `[shaders]` header, `key=value` a line, a switch by its row key and a param as `<id>_<key>`), `vk_menu_shaders.cpp` saves and restores the page's 52 rows, the save appends the block and the load reads it on the first frame. Runs 193 and 194 | closed | M |
| The makers' three rows in `settings.cfg` | `settings_menu_save.cpp:86-88` writes `gui/skin_dark_mode`, `gui/skin_noise` and `gui/block_noise` with the table | done, 14 December: `ui/v1_settings_table.hpp`'s `kMakerRows` adds the three rows under `[gui]`, so the store, the parser and the write carry them; the Skin Maker's dark mode and the block maker's noise have hooks (`vk_apply_maker.cpp`) and the screens' changes mark the file dirty (`vk_maker_rows.cpp`). `gui/skin_noise` is stored and left for the game's own slider, and `print_not_applied` says so: 53 of 54 stored rows have a hook. Runs 198-201 | closed | S |
| Rebinds shared with the game | `settings_menu_save.cpp:113-116` uses `settings.cfg` | **re-checked 14 December**: closed. The bindings live in `user://settings.cfg` under `[controls]` (`vk_actions.hpp:412-417`); `v1_controls.cfg` is only a one-time import | closed | S |
| MSAA, mipmaps, bias, compression stored and applied | `settings_menu_save.cpp:74-86` | done, 14 December: all four rows have a hook in `vk_apply_render.cpp` and reach the live Context and block arrays (runs 176-179) | closed | M |
| P report's Proc and Mem | `system_stats.hpp` samples both | done, run 175: the platform halves are in `shared_sources`, `platform_working_set_bytes` is new, and `vk_monitor.hpp` reports the change over a 500 ms interval on the page and over 100 ms at the end of a run (`Proc: 82 %`, `Mem: 607 MB`) | S |
| Save cross-check, other direction | V1 opens the game's save (run 149) | the game has not opened V1's (`docs/save-cross-check.md`) | unproven | S |
| `--nocull` on `--stream` | -- | closed 12 December: the loop passed a hard-coded `true` to `draw_full_frame` every frame, which overrode the flag. At rd 32 the pair is now 482 draws against 171 | closed | S |

## What is not missing

Checked and present, so a reader does not go looking: audio (the game has none; V1's miniaudio and
three clips are its own), the cloud layer (now the game's own mesh with walls, three layers), all
four fog modes, the far field's merged grid (`src/lod`, `--far`), buried-chunk culling, upload dedup
by content hash, incremental partial remesh, the inventory and the 3x3 crafting table, mining with
tool speed, buckets' pour and fill, mob behaviours, item merge/pickup/throw, death and respawn, the
compass, chat with completion, the death screen, the tooltip, the search and section rail, the
favourite-page rows, the pause menu, the boot phases, the texture pack reader and the skin reader.

## How this was made, and what it does not prove

Six read-only readers, one area each, each told to keep only rows with a file and line on both sides
or an explicit "nothing does this in `tools/vk`" with its search. Nothing was built or run for this
page, so every row is a reading of code, not a measurement -- the one exception is the LOD row,
whose frame and draw counts come from `docs/godot-baseline.md`'s runs on 12 December.

What it cannot see: a gap where both sides have code that does the same thing differently, and a
substitute that looks right until it is on screen. `docs/v1-gaps.md`'s evidence lists (what no run or
picture proves, and the half-walked launch loop) still stand and are not repeated here.
