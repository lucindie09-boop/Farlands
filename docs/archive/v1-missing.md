# What V1 is missing: a Godot-to-Vulkan review

`docs/archive/migration-checklist.md` maps every feature to V1 and nearly every row says `done`. A `done`
row means the game's own rule is **called**, not that the picture, the behaviour or the speed is
the same. `docs/archive/v1-gaps.md` collects the substitutes that were known when it was written. This page
is a fresh, wider pass: six readers, one area each, comparing the Godot files against `src/client` on
12 December, and keeping only what both sides of the code could show. It found three things no page
had. A second pass on 15 December -- four readers over the rebuilt viewmodel, the chat and hotbar,
the mob/drop/combat path and movement -- added section F; the user's own report of weak sway and no
dynamic light on the hand is the first two rows there. A third pass the same day -- eight readers,
one per subsystem, digging past the shared-core shortcuts -- added section G. A follow-up sweep of
`project.godot`'s input map against `vk_actions.hpp` added the debug-key rows there: V1 binds only
the 15 gameplay actions and the F3 screen, while the game also answers G, P, L, F3+B and F3+H and
middle-click for the wand. The S-sized rows and the viewmodel's own gaps were then fixed on
15 December -- spawn column, bucket fill source, sun scatter tint, tooltip colours, the mob
timing constants, the debug keys, the death double-burst, and the body's cell light -- and each
closed row says what closed it.

The rows left open were re-checked against the code on 14 December: a row that now reads `closed`
or `not a gap` says what closed it, and the rows still open are the substitutes (particles, the
title curtain, the pause column, the nav services) and the evidence rows (the save cross-check
and the tooltip hover). The 15 December pass closed the craft wheel and table gather along with
the whole crafting-table pointer port, and later that day the wand picker menu.

Read each row's kind as: **missing** (nothing does it), **closed** (fixed after this review, the row
says how), **substitute** (V1 draws or does something simpler), **unwired** (the rule and the drawing exist, no caller), **unproven** (the code exists, no
run or picture shows it). Size is `S` under a day, `M` a few days, `L` a week or more of one person.

## The five that matter most

1. **Block shapes were never loaded.** **Closed on 14 December**: `src/client/render/vk_blocks.cpp` now reads
   `data/block_shapes.json` and then `data/block_definitions.json` -- the order the extension's own
   bootstrap uses, and the definitions resolve each block's "shape" against that table. The run
   says `[v1] shapes: read data/block_shapes.json` and `[v1] blocks: 177 ... , 136 with their own
   shape`; with the file unread that count is zero.
2. **There was no fluid simulation.** **Closed on 14 December**: `src/client/render/vk_stream.cpp` builds the
   `FluidStateTable` from the block table after it loads and hands it to the updater, with the two
   edit listeners (`set_edit_listener`, and the POSTED `set_worker_edit_listener`) pointed at it, as
   `VoxelEngineController`'s constructor does. `--pond` now pours LIVE water, so a run shows the
   spread and the save: 46 states found, 311 cells poured, `0,250,6` holds `water_runoff_1` one
   cell outside the poured square, and a second run that pours nothing opens the flood from the
   edit maps (`218 settled`, water still at `-4,250,0`).
3. **No chunk mesh LOD and no region merging.** V1 never called `set_lod_distance`, so every chunk
   kept full detail and was its own drawable: 1,291 draws and 2.86 M triangles against the game's
   229 draws and 1.40 M. **Closed on 12 December** (`src/client/render/vk_stream_lod.cpp`): 171 draws,
   0.93 M triangles, a 0.63 ms still frame against the game's 0.83. The fill paid 10%. Numbers in
   `docs/archive/godot-baseline.md`.
4. **Chunks reach the disk only at exit.** `save_state` (which flushes dirty chunks) is called from
   one place, the end of the run (`vk_scene_report.cpp`). The game flushes during play.
5. **The Skin and Block makers cannot paint.** Both pages draw and answer; the paint passes (brush,
   fill, box, undo, the galleries) are absent, so the two editors are demonstrations. **Closed on
   14 December**: both makers are screens now. The Skin Maker paints the head's front face through
   the painter's own rules and saves a real PNG through a new writer (`src/client/makers/vk_png_write.*`),
   the block maker paints a block face and saves a texture pack, and the gallery's cards draw each
   saved skin as the game's player body. The Tools page opens all three makers (and the Liquid
   Lab, which is a screen too). Runs 184 to 190. The pointer path can now be driven headless:
   `--input` and `--pointer` inject timed key, mouse-button and pointer events through `Window`,
   and run 210 clicks the pause column's Tools button through the menu's hit test.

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
| Water ordering | separate surface and material, sorted into the transparent pass | **re-checked 14 December**: closed. The water surfaces are their own list, drawn after the rest and sorted back to front by eye distance (`src/client/render/vk_render_device_draw.cpp:92-129`) | closed | S |
| World bend / horizon cull boxes | `update_world_cull` every frame at `chunk_manager.cpp:196` | wired 12 December: `place_eye` refreshes the boxes, `/squish` sets the bend, and the device now culls against the seam's box (158 drawn with the bend on, 128 without) | closed | M |
| World horizon curve | `world_horizon.gdshaderinc` | **stale row**: the curve is in `environment.glslinc`'s `horizon_world`, called by `chunk.vert:57` and `water.vert:35` beside `bend_world` (runs 163-165) | closed | M |
| Moon | `sky_controller.hpp:108-120` | not a gap: the game hands `moon_phase` to its sky and the sky's own GLSL (`src/render/sky_controller.hpp`, the moon block at 108-120) never reads it; V1's `sky.frag:23` says the same and does the same. Both draw the moon disc, neither draws a phase | closed | S |
| Textured sun and stars | `sky_controller.hpp:31-33, 101, 142` | **re-checked 14 December**: closed. `src/client/render/shaders/sky.frag` binds `sun_texture` and `star_texture` (bindings 0 and 1, lines 39-40) and samples both | closed | S |
| Held-item glow on the world | `voxel_shader.gdshader` takes the held light | **stale row**: `chunk.frag:112` joins `held_item_glow(v_world)` to the block and sky terms | closed | S |
| Liquid strip animation | `liquid_animator.cpp:73-76` pushes each frame | **stale row**: `vk_liquid_frames.cpp` steps each strip on a 20 Hz clock from `flush_uploads`, and now writes through `TextureArray::write_layer`, so the layer's mips move with the frame (run 181: `layer 35 frame 1 of 32`) | closed | M |
| Mob body shading | `body_batch.gdshader` | done, 14 December: each part takes the light of its OWN cell (`vk_mobs_shade.cpp`) and the game's squared-component face shade on its outward normal, instead of one tone a triangle (run 182). Closed 14 December: a part with uvs and a loaded PNG goes to the textured per-pixel pass (`vk_skin_pass.*`, `vk_mobs_draw.cpp:261`); the `.mtl` is still not read, and a model with no uv keeps one texel a triangle. Residual found 15 December and closed the same day: the textured pass now runs the full `item_lighting.gdshaderinc` in `skin.frag` (cell light per primitive, sky warmth, player and entity lights, darkness floor, grade) -- see the body-lighting rows in section G | closed | M |
| Item emission and rim | `item_shader.gdshader` + include | **not a gap**: `assets/shaders/item_lighting.gdshaderinc` has no rim and no specular; the game's item model is the cell's light, the face shade and the finish, which V1 has (`viewmodel.frag`, `vk_items.cpp`) | closed | S |
| Hurt vignette | `hurt_vignette.gdshader` | **re-checked 14 December**: closed. `src/client/ui/vk_hud_hurt.cpp` draws the shader's own field -- `edge_power` 2.4, `wash` 0.22, 48 rim steps of quads with the shader's alpha at each radius | closed | S |
| Card sheen | `ui_sheen.gdshader` on each card | done: the band slices are pushed through the UI batch by `sheen_ring`/`sheen_strip` in `vk_launcher_cards.cpp` (ring-only, the game's own card treatment); `Overlay::add_sheen` is the overlay-batch twin and stays uncalled | not a gap | S |
| Section shadow | `section_shadow.gdshader` per section | done, run 175: one plate a category in the UI batch (`vk_menu_shadow.cpp`), the `inventory_effects` rule as eight strips a side with the alpha carried across each band, placed off `clamped_scroll()`. `Overlay::add_section_shadow` (`vk_overlay_marks.cpp:368`) holds the same rule for the overlay's batch, which is built before the menu has a rect | closed | S |
| Painter's grids and pivot markers | three overlay shaders | **re-checked 14 December**: closed. `draw_skin_grid` is called by the Skin Maker (`vk_skin_paint.cpp:212`), `draw_block_grid` by the galleries (`vk_block_tools_gallery.cpp`), and `draw_pose_markers` by the debug marks and the pose clone (`vk_debug_marks.cpp:75`, `vk_pose_clone.cpp:50`) | closed | S |

## C. Gameplay

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| The dummy body | `dummy.cpp`, K spawns it, it blocks the break aim and is punchable | done, 14 December: `src/client/mobs/vk_dummy.cpp` is the game's figure -- the player model's six boxes, frozen -- and the dummy egg puts it down through the item-use path (`vk_edit_use.cpp:117`); it blocks the break aim (`vk_edit.cpp:189`) and takes the player's swings (`vk_edit.cpp:265`) [present] | closed | M |
| Item use kinds: dummy egg, goblin egg, fishing rod | `player_controller_interact.cpp:219-229`, `item_registry.hpp:75-83` | done, 14 December: the dispatch answers the dummy egg (the dummy body), the goblin egg (`Mobs::spawn_at`) and the rod's swap as well as `pour` and `fill` (`vk_edit_use.cpp:105-150`) [present] | closed | S |
| The wand tool | `wand.cpp`, two anchors and a ghost | **re-checked 14 December**: closed, with one residual. `vk_edit_use.cpp:68-83` anchors the ghost from a use press and `:183-188` places it on a left click, and `vk_debug_marks.cpp:37` draws it. Residual closed 15 December: the wand picker menu (`vk_hud_wand.cpp`/`vk_hud_wand_input.cpp`) picks the build file | closed | S |
| Shift-click transfer | `inventory_input.cpp:73-85, 234` | done, run 172: shift takes the press edge in `vk_hud_input.cpp` (cell -> pack, output -> craft-all, slot -> the other range) and arms the drag, which moves every slot the pointer enters; the rule is `src/ui/inventory_quick_move.hpp`, the screen's half `vk_hud_shift.cpp` | S |
| Body clips and blend tree | `player_model_clips.cpp:153-171` | **re-checked 14 December**: closed. `tools/bake_player_animations.py` bakes `Run.anim` and `Idle.anim` into `src/render/player_animations.hpp`, and `player_anim::part_pose` returns each part's run pose, idle delta and half run; `vk_player_body.cpp:203` draws it | closed | M |
| Body wears the skin atlas | `player_model_skin.cpp:63` | **re-checked 14 December**: closed. Every box face samples its island of the skin atlas (`vk_player_body_skin.cpp`), with the four palette colours only on an unpainted face | closed | M |
| Head tracks the aim | `player_model.cpp:275` | done, 14 December: `ThirdPersonBody::update` takes the aim's pitch (`vk_player_body.hpp:48-56`) and the head turns about the neck by the game's `track_head_look` and `aim_pitch()` (`vk_player_body.cpp:274`) [present] | closed | S |
| Offhand item in the body's hand | `player_model_hands.cpp:165` | **not a gap**: `set_offhand` has no caller, and the game's player body never gets one either -- the only `hold_offhand` caller is the goblin's model (`goblin_model.cpp:158`); V1's mobs draw their own offhand flame (`vk_mobs_draw.cpp:239-245`) | closed | S |
| Inspect pose | `player_model_hands.cpp:318` | **not a gap**: the game's only caller is the goblin's loot (`goblin_loot.cpp:175`); V1 has the mob inspect (`vk_mob_loot_run.cpp:180`) and the player's own pose is unused on both sides | closed | S |
| Equip animation on a swap | `viewmodel.cpp:215`, 0.25 s ease | done: the equip clock and its ease are `vk_viewmodel.hpp:100-102` and `vk_viewmodel_pose.cpp:57` (`equip_`, `step_equip`, `dt / 0.25`), and a swap draws the old art first; the swap's own instant half landed too -- `note_instant_swap`/`instant_swap_` is `instant_swap_slot_`, so a rod's cast changes the held item with no equip (`vk_viewmodel.cpp`, `vk_scene_hand.cpp`) | closed | S |
| F12 pose adjuster | `viewmodel_hud.cpp:60` | done, 14 December: the arithmetic was there with no caller (`vk_viewmodel_pose.cpp`: toggle, mode cycle, seven fields, readout). `vk_hud_pose.cpp` is the caller -- F12 opens it, `B` cycles ARM/BLOCK/ITEM/ITEM2/ITEM3, the digits 1-7 pick a field and Up/Down move it -- and the HUD draws its two lines (`vk_hud_pose.cpp`). V1's keys are its own, because the game's letters are the walk keys. Runs 203 and 204 | closed | S |
| ITEM and ITEM3 poses | `viewmodel.hpp:225-227` | **re-checked 14 December**: closed. `Viewmodel::item_seat_z` lowers the seat's Z by the game's `kItem2ZDelta` -90 and `kItem3ZDelta` -40 (`vk_viewmodel_pose.cpp:25-47`) | closed | S |
| Hand: shaped block, item sprite, arm skin | `viewmodel_item.cpp:240,258`, `viewmodel_arm.cpp:130` | **re-checked 14 December**: the item is an extruded sprite from the item layers (`vk_viewmodel.cpp:157-160, 335-342`), and the arm wears the player's skin atlas per pixel (`Viewmodel::set_skin`, `vk_viewmodel_setup.cpp:343`, `src/ui/arm_sleeve_uv.hpp`), so both of those are closed. A block in hand is its own collision boxes (`src/client/player/vk_viewmodel.cpp` asks `get_collision_boxes`), so that is closed too | closed | S |
| Pose clone tool | `pose_clone_debug.hpp:17-19` | done, 14 December: `src/client/player/vk_pose_clone.*` is the body a clone needs -- a frozen copy of `ThirdPersonBody`'s pose with a bright cube at every rig joint (`render/pose_marker.hpp`) -- and the rules and rows are `ui/pose_clone_page.hpp`'s [present] | closed | M |

## D. Editors

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Skin painter | `skin_preview_paint.cpp:126,161,203`, undo `skin_preview.hpp:71` | done, 14 December: `vk_skin_maker.cpp` is the page -- the head's front face as a texel canvas painted through `vk_skin_paint.cpp`'s press/drag/release, eight swatches, the seven rows of `ui/skin_maker_page.hpp`, and Save writing `user/skins/<name>.png` with the new `vk_png_write.cpp`, read back by `load_body_skin` (run 184) | closed | L |
| Block painter | `block_preview_paint.cpp:114-321` | done, 22 December: `vk_block_maker.cpp` restyled to the game's page -- the lit cube preview (`vk_block_cube.cpp`), the shared picker and button column, `user/blocks/<name>.png` plus its noise sidecar, and the spinning-card LOAD dialog; the earlier texture-pack painter was replaced (run 185 superseded) | closed | L |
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
| Save cross-check, other direction | V1 opens the game's save (run 149) | the game has not opened V1's (`docs/archive/save-cross-check.md`) | unproven | S |
| `--nocull` on `--stream` | -- | closed 12 December: the loop passed a hard-coded `true` to `draw_full_frame` every frame, which overrode the flag. At rd 32 the pair is now 482 draws against 171 | closed | S |

## F. The 15 December pass: viewmodel, chat, fly

A second, narrower pass after the viewmodel rebuild: four readers over the hand, the HUD's chat and
hotbar, the mob/drop/combat path and the movement/camera code. The mob, drop and combat audit found
the shared core modules (`mob_loop.cpp`, `item_drop_life.cpp`, `loot_table.cpp`, `mining.hpp`) on
both sides and no difference worth a row. What it did find:

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Sway input units | `viewmodel_hud.cpp:180` feeds the viewmodel `get_relative()`'s raw pixels; `core/viewmodel_math.cpp:50-59` scales them 0.018/0.0135/0.006 | was fed yaw/pitch radians out of `apply_mouse_look` -- post-sensitivity angles, orders too small, the stiff feel reported 15 December. Closed: `vk_look.cpp`'s `apply_mouse_look` returns the consumed `Window::LookDelta` and `vk_scene_hand.cpp` hands the viewmodel pixels | closed | S |
| Held-item lighting | `assets/shaders/item_lighting.gdshaderinc`: sky-light warmth, the player's own light (position, radius, intensity, colour) with quadratic falloff, up to four entity lights, and the item fade | closed 15 December: `vk_environment` carries the same rows to a second descriptor set, `viewmodel.frag` ports the include (block light, sky warmth, player-light falloff, entity-light max, face shade, darkness floor, saturation/contrast), and the eye's packed light word eases in over `kLightEaseTime` | closed | M |
| Swap punch | `viewmodel.cpp:257` `on_item_swapped` calls `punch()` when a self-swapping item changes slot | closed 15 December: the swap use sets `EditInput::swapped` (`vk_edit_use.cpp`), and `vk_scene_hand.cpp` answers the press edge with `punch()` where every other use keeps `place()` -- the game's `item_swapped`/`block_placed` split; the hotbar's quiet half landed with it (`note_slot_swap`/`pop_.quiet_*` is `state_swap_slot_`: no pop, no name re-announce) and the swap keeps the stack's count like `swap_held_item` | closed | S |
| Chat link clicks | `chat_draw.cpp:33-66` keeps `click_spots_`/`copy_spots_`: clicking a coordinate teleports, clicking a line copies it | closed 15 December: `ChatMessage` carries the game's `spot`/`copy` pair, `draw_chat` records each linked line's rect (`vk_hud_chat.cpp`), the open chat's left press hit-tests copies then spots (`vk_hud_input.cpp`, `chat_pointer`), `Window::set_clipboard` exists on both backends, and `/coords`, `/tp` and `/locatebiome` answers now match the game's wording (the `/coords` copy is the bare `/tp` line; the biome spot carries the search's surface height) | closed | M |
| Spent-stack shatter | `inventory_craft.cpp:265`, `inventory_slots.cpp:111`, `crafting_table_menu_craft.cpp:230` burst the pixels of an icon a craft or move spent | closed 15 December: `vk_icon_art` rebuilds each id's 16x16 icon on the CPU (item sprite layer, or `block_icon::icon_faces` rasterized with the kLit colour math), `shatter_motion` shards now carry a per-shard `UIShatterSurface::box` (flat floor + side walls), `track_slot_spends` diffs all 36 slots like `track_slots` (0.3 quiet inside panels, 1.0 on the bar and in craft grids, thrown stacks suppressed via `spend_thrown_`), and both craft paths spend their drained cells and dead preview (`spend_craft_icon`/`spend_table_icon`). `take_output` also refreshes `preview_` per craft now, which the game's take loop always did | closed | M |
| Fly speed | `player_controller.hpp:240` `fly_speed_ = 10.0`, `/fly` multiplies it (`chat_commands.cpp:300-312`), and `player_controller_input.cpp:74` applies no sprint term | fixed 15 December: `Camera::fly_speed` defaults to 10 and `update_camera` steps `fly_speed * dt` on the normalized direction (no sprint term), and `hooks.fly` answers "Flying"/"Walking", sets `10 * speed` with the game's "Flight enabled (speed: Nx)" / "Fly speed set to Nx (was Mx)" replies, and rejects non-positive speeds with "Speed must be a positive number." | closed | S |
| Hotbar keys | the game reads `KEY_1`..`KEY_9` in code (`vk_actions.hpp:58` notes it) | V1 routes the digits through bindable actions (`vk_actions.hpp:73-108`, `vk_hud_input.cpp:187`), so they rebind like everything else | substitute | S |
| Caret blink and ghost pulse | `chat.cpp:106` `caret_blink_interval(0.5)`; the ghost's `pulse_alpha` in `_process` | `vk_hud_chat.cpp:124-131` pulses the ghost on the same rule and blinks the caret half a second each way (`fmod(now_, 1.0) < 0.5`) | not a gap | S |
| Inventory hover highlight | `inventory.cpp:38-45` builds hover textures for slot, craft cell and output | `vk_hud_inventory.cpp:387-395` lights the hovered slot and craft cell with `art_slot_hover`/`art_craft_hover`/`art_out_hover` | not a gap | S |
| Hurt shake | the game's viewmodel takes no hurt input at all | `vk_viewmodel.cpp:175-232` `set_hurt` only prints once -- no pose reads it, so both sides show no shake | not a gap | S |

## G. The 15 December deep pass: eight readers, one subsystem each

A wider net after section F, in two waves the same day: eight readers over player physics, block
interaction, lighting/sky, meshing, inventory and crafting, mobs, audio/settings/menus and
worldgen/streaming/save, then four more over the HUD's vitals and overlays, the window and the
settings pages row by row, the boot/pause/death flow and the long tail of small systems -- each
compared file by file past the shared-core shortcuts the first pass leaned on. A closing sweep
enumerated every engine-free module in `src/` against `src/client` references and every `data/*.json`
against its loader on both sides. Most of the engine-free core is genuinely shared
(`PlayerSim`, `mining.hpp`, `mining_progress.hpp`, `block_placement.cpp`, `item_drop_life.hpp`,
`block_editor_raycast.cpp`, `DayNightCycle`, `fog_math.hpp`, `CloudLayerDetail`, the chunk generator,
the save format), so the real gaps are the places V1 re-implements or skips.

| gap | the game | V1 today | kind | size |
|---|---|---|---|---|
| Spawn column | `player_controller_input.cpp:30-43` scans the (0,0) column top-down and spawns the player on it | done, 15 December: `vk_player.cpp` spawns on the game's (0,0) column with the feet position the game computes, not the camera's XZ | closed | S |
| Bucket fill source | `player_controller_place.cpp:186` fills only from a SOURCE fluid: `is_fluid_state()`, `fluid_depth == 0`, not `fluid_falling` | done, 15 December: `fill_bucket` (`vk_edit_items.cpp`) tries the hit cell then the place cell for a depth-0, non-falling fluid, resolves kind to item before emptying, and checks room before taking -- the game's `fill_bucket_at_aim` | closed | S |
| Crafting wheel transfers | `inventory_craft.cpp:149-184` and `crafting_table_menu_craft.cpp:113-158`: the wheel over a craft cell pushes/pulls one unit between the cell and the inventory zones (hotbar first, then main) | done, 15 December: `wheel_craft` (`vk_hud_inventory.cpp`) and `table_wheel_cell` (`vk_hud_crafting_input.cpp`) both move one unit cell<->zones through `inv_zone_add`; shift on a craft cell now fills hotbar-then-pack via `craft_stack_plan` (`vk_hud_internal.hpp`) on both screens | closed | M |
| Craft-table double-click gather | `crafting_table_menu_slots.cpp:161-166` collects every matching stack on a double-click | done, 15 December: `table_collect_all` sweeps the 36 slots then the nine cells into the hand. The port surfaced more: the table's clicks never ran at all (`handle_keys` returned on `!open_` while `open_table` clears it), its 36 inventory slots were drawn by the panel art but neither drawn with items nor hit-tested, shift-click output did not craft-all, right-click output did not craft, and a drag re-entering a slot did not re-fire | closed | S |
| Tooltip colours | `inventory_input.cpp:405-424` wraps the name, the "When in main hand" note and the stat line in three BBCode colours (`kTooltipName`/`kTooltipNote`/`kTooltipStat`) | done, 15 December: `tooltip_lines_of`/`draw_tooltip` (`vk_hud_overlay.cpp`) carry a per-line colour, the name white, the note grey and the stat line the game's blue | closed | S |
| Sun colour tint | `sky_controller.hpp:25,103-109` tints the sun disc cream-to-orange by elevation and multiplies the sun texel by it | done, 15 December: `environment.glslinc`'s `sun_warmth` carries `get_sun_color()` into `fog.glslinc`'s scatter. The disc itself needs nothing -- the game's `sun_color` uniform is dead in `sky.frag` on both sides | closed | S |
| Day/night horizon split | `sky_controller.hpp:27-28,77-81,281-283` keeps `day_horizon_color` and `night_horizon_color` as separate uniforms the shader blends | fixed 15 December: `FrameEnvironment` gained `day_horizon_color`/`night_horizon_color` fed from `DayNightCycle`'s own getters, and `sky.frag` blends the two skies exactly as `SKY_SHADER_SRC` does; `horizon_color` stays the blended value the fog uses | closed | S |
| Break chips | `block_break_particles.cpp:74-112`: 16 textured chips per break, the block's own side texture, lit by the cell's light through the item shader, with damping, rotate-Y and a shrink curve | fixed 15 December: chips ride `SkinPass` (`vk_break_chips.cpp`) -- the block's `texture_indices[0]` side layer (items their sprite), `mob_shade::face_shade` per face and the cell light the pass reads, `CPUParticles3D`'s own motion (emission box 0.45, 85-degree up cone, speed 1.4-2.6, gravity -18 before damping, linear speed bleed 0.6-1.6, scale roll 0.6-1.1 under the held-then-falling shrink curve). The game's `ROTATE_Y` spins nothing -- its angle params are all zero -- and a no-texture block sheds nothing, as `material_for`'s null does. Residual: the game pins `item_light` to the break cell; the pass lights each chip where it is | closed | M |
| Mob spawn ticking | `drive`'s `name.empty()` early return skipped the whole frame for any body not from `--mob`: egg, `/summon` and G-key mobs spawned but never ticked, planned or moved | fixed 15 December: the return is now `bodies_.empty() && name.empty()` (`vk_mobs_drive.cpp`), so existing bodies always reach the decision loop and the crowd pass | closed | S |
| Timed mob spawn | no automatic spawning: mobs arrive only by hand, `/summon`, or an egg (`goblin_spawn.cpp`) | not a gap, checked 15 December: `timed_spawn_` defaults off and only `--mob-spawn` sets it (`vk_options.cpp:214`, `vk_mobs_drive.cpp:143`); a default run spawns nothing on its own, as the game | not a gap | S |
| Mob timing constants | `goblin_config.hpp`: loot scan every 5 ticks (:78), hunt visibility every 10 (:81), loot errand deadline 200 (:89), near-miss 20 (:90), loot ignore 200 at 2.0 reach (:91-93), chase give-up on an empty route after 60 (:113), chase repath random 4-11 (:100-101) | done, 15 December: the constants live in `vk_mob_route.hpp`, the clocks in `vk_mobs.hpp` (`loot_scans_` et al), the chase repath rolls 4-11, and `vk_mob_loot_run.cpp`/`vk_items_loot.cpp` carry the deadline, near-miss and ignore rules | closed | M |
| Mob idle behaviours | `goblin_think.cpp`: glance and watch systems with their own timers (:82-100), flee scatter `randf_range(-0.45, 0.45)` (:363), body sway (:36-37), water-aware route retention (:258-270) | fixed 15 December: `update_look` (`vk_mobs_drive.cpp`) now runs the game's whole look state machine -- fight > inspect/loot > watch (0.0025/tick inside 4 blocks, 20-40 tick holds) > walk look (2 blocks along the wish, 0.3927 droop, `sin(sway)*0.14` swing, sway a turn per 44 ticks) > glance (1/120 a tick idle, 20-40 tick holds, points 1.5-6 off, -1.4..0.6 up) -- with the body's own turn dragged after the head inside `kBodyMaxYaw` when the route is empty; `step_body` (`vk_mob_fight.cpp`) keeps the route while the body swims, drops it on dry land with a wet target (`in_liquid` on the player's feet), skips replan asks while either side is wet, and the flee wish is the away vector scattered ±0.45 re-rolled on the 4-11 repath clock. Residual: the game's `run_away` also paths to `flee_radius` through `walk_to`; V1 steers straight | closed | M |
| Mob crowd budgets | the crowd field's escalating path budget and the sleep-policy knobs | done, 15 December: `kAwakeBudget` is the game's `kSleepBudget` 24; the cutoff re-ranks on the game's 12-run (0.2 s) cadence against a held answer; distances are 3D from the player feet, speed the full tick-velocity length; `run_sleep` runs on an accumulated 60 Hz clock so the eight wake slots are per physics frame, not per rendered frame; the chase's `chase_ms_` escalation lands on the field's node cap (`chase_search_scale` 1-8x, `vk_mob_fight.cpp`/`vk_mob_route.cpp`). `kRoutesPerFrame = 2` stays V1's own throttle -- the game plans on a worker and has no per-frame cap | closed | S |
| F3 debug combos | `chunk_borders.cpp:54-57` (F3+B), `hitbox_overlay.cpp:50-53` (F3+H): the action stays bound to the bare letter and the overlay itself requires F3 held and `MOUSE_MODE_CAPTURED` | done, 15 December: `Hud::handle_debug_key` (`vk_hud_debug.cpp:86-112`) edges B/H/P every frame and toggles the marks only with F3 held and the mouse captured; the launch flags seed the state (`vk_scene.cpp:300`) | closed | S |
| P report-page toggle | `debug_screen.cpp:78-87`: P toggles the REPORT page only while the F3 screen is open, consumed even with the mouse released; closed by default and closed again when F3 closes (:159) | done, 15 December: `debug_report_on_` flips only on a P edge while `debug_open_` and the mouse is captured, and F3's close resets it (`vk_hud_debug.cpp:66-96`) | closed | S |
| Pose-clone path keys | `pose_clone_debug.cpp:65-77`: P (F3 up) plans a worker-thread route through `NavRouteCache`, L toggles the waypoint markers; P with F3 held belongs to the report page | done, 15 December: `vk_pose_clone.cpp` carries `plan_path`/`toggle_path_waypoints`/`has_path`/`path_truncated` on the synchronous `plan_route` + `PathSmoother` (same engine-free pathfinding core the mobs use, printed with the game's `Path:` stats line and `kPathColour*` colours), and `update_pose_clone_keys` in `vk_scene_hand.hpp` runs the game's key table -- P plans while F3 is up (with F3 held it stays the report-page toggle), L toggles the waypoints, K opens the clone on the Tools-page path | closed | M |
| G goblin spawn key | `tool_loader.cpp:198-207`: G opens the goblin tool and spawns on the aimed block while the world is driven (same spawn the goblin egg's signal reaches, :168-175) | done, 15 December: `Key::kG` is in the enum and both window backends, and `vk_scene.cpp:374-392` edges it every frame and drops a goblin in the aim's place cell while no screen is up | closed | S |
| Wand middle click | `project.godot:73-76` binds `wand_menu` to mouse button 3; `player_controller_input.cpp:235` emits the signal only while the wand is held | done, 15 December: `MouseButton::kMiddle` exists and both backends map button 3 (`vk_keys.hpp:99`, `vk_window_glfw.cpp`, `vk_window_sdl.cpp`). The menu it would open is still the wand-picker row below | closed | S |
| Death heart burst | `healthbar.cpp:186-203`: death is just health reaching 0, so the same `shatter()` throws each heart's freed red texels once -- about 340 px of red art | done, 15 December: `burst_hearts` is gone; `shatter_hearts` on the killing blow is the single burst, the freed-mask texels of every heart that emptied | closed | S |
| Arrow-key look | the game has none; arrows only walk chat history | `vk_camera.cpp:274-293` turns the view on the arrows (a testing convenience for uncaptured runs) | not a gap | S |
| Ambient light uniforms | `day_night_cycle.hpp:134-155` feeds Godot's `ambient_light_energy`/`ambient_light_color` | V1 has no ambient term; the sky-light rows cover the same ground in the shaders | not a gap | S |
| LOD fog distance | `lod_grid.gdshader:242` (deleted with the far field) fades on Euclidean view-space distance | `lod.frag:175` uses view-axis depth -- a deliberate V1 choice (no camera position in the stream), cosmetic at the band's corners | not a gap | S |
| Mob draw path | `goblin_model_batch.cpp` draws mobs as GPU instances | `vk_mobs_draw.cpp` collects triangles on the CPU per frame | substitute | S |
| Audio | the game defines three sounds and plays none (`sound_events.hpp:6`) | V1's miniaudio path plays place/break/step -- an extra, already listed under "What is not missing" | not a gap | S |
| Bindable actions | 15 actions; hotbar digits are hardcoded (`settings_menu_controls.cpp:34-49`) | 23 actions including `hotbar_1`..`hotbar_9`, same `settings.cfg` `[controls]` format | not a gap | S |
| Title-to-world curtain | `menu_layer.cpp:201-207` plays `UIBlockCurtain`'s physics block cascade on PLAY -- cover, hand the world over, reveal (`ui_block_curtain.cpp` and its split files) | fixed earlier, verified 15 December: `vk_launcher_scrim.cpp` runs the game's own lattice (`ui/curtain_math.hpp`, twelve columns, bottom-row-first reveal, `kHoldTime`/`kRevealGuard`) over a falling-square pile (`ui/curtain_bodies.hpp` since run 275), raised by `set_cover` on PLAY and drawn every frame | closed | M |
| Pause entry | `settings_menu.cpp:301-327`: Escape opens the settings menu itself | not a gap, checked 15 December: `SettingsMenu::open()` lands on `show_page("pause")` (`settings_menu_state.cpp:144-149`) -- the game's own five-entry pause column, which V1's `kPauseRows` already matches in order and content; `vk_hud_input.cpp:66-109` ports the same screen-stack Escape rule, back-to-pause navigation and overlay ownership | not a gap | S |
| Boot warmup | `boot_scene.cpp:26-104` phases the boot and warms the goblin behind the title | fixed 15 December: the world already streams behind the title (`vk_launcher.hpp`), so the load-hiding half needs nothing; `vk_scene.cpp` now calls `mobs.load()` before the first frame -- the registries and Goblin.obj parse the game warms, paid up front rather than on the first spawn's tick | closed | S |
| Vsync default | `project.godot:34` `vsync_mode=0` -- off | fixed 15 December: `Options::vsync` defaults false (mailbox present mode, the game's off); `--vsync` is the opt-in and `--novsync` still parses | closed | S |
| Wand picker UI | `wand_menu.cpp` (396 lines): tabs, card grid, file picker for schematics and build tools | fixed 15 December: `vk_hud_wand.cpp` draws the panel, TOOLS/SCHEMATICS tabs, the card grid and the file list on the game's own constants (`wand_internal.hpp`); `vk_hud_wand_input.cpp` takes the pointer -- card pick arms `WandTool::set_file`, a file row picks it, Escape pops through `ScreenStack`'s new `kWand`. The middle-mouse edge lives in `vk_scene_hand.cpp` gated on the wand in hand, and movement keys are suppressed while it is up (`DriveOptions::ui_open`) | closed | M |
| Nav plan cache | `nav_route_cache.cpp`: finished plans cached 120 frames with found/truncated/budget metadata, max 512 | not a gap on its own, checked 15 December: the table is a mailbox for ASYNC plan results (`poll_paths` drains once a frame so goblins and the overlay each take their own); V1's `plan_route` answers its caller synchronously, so there is no queue to fill -- the residual is the planner row below | not a gap | M |
| Nav trace detail | `nav_trace.cpp`, `nav_trace_player.cpp`, `nav_trace_session.cpp`: player feet tracking, the 3x3 column map, plan_asked/answered drops | fixed 15 December: `vk_nav_trace.cpp` gained the session recorder -- enabled on the first live body like `install_trace`, ASK/PLAN event lines at all four `plan_route` sites (chase/idle/loot x2), the player's step lines with the 3x3 column-top map on the game's own clocks, the once-a-second sample of the nearest bodies' state words, the route-drops tally, and `<user>/nav_trace.txt` written at exit with the game's banner and tails. Residuals: no job ids or ms/expansion metrics (V1's planner is synchronous and bounds nodes, not clock), no provenance header, drops counted only at the chase give-up | closed | M |
| Block icon art | `block_icon_renderer.cpp`: a 3D viewport pre-renders each block, lit, into an atlas | `vk_block_icon.hpp` draws the three faces as lit 2D quads -- faster, same isometric read | substitute | S |
| Mob path planner | `goblin_plan.cpp:39-45` asks `request_path` -> `path_service` -> `pathfinder` (A* over the move graph) + `path_smoother` (string-pull), on a worker, answers claimed through `nav_route_cache`; crowds of 12+ share one `NavFieldService` field (`nav_field_service.hpp`) | `vk_mob_route.cpp:99-111` builds a private `NavField` (bounded Dijkstra) per mob per replan, synchronously on the frame thread, throttled by `kRoutesPerFrame = 2` -- a different planner, no smoothing, no worker, no route cache, no shared crowd field | substitute | L |
| F3 readings wired | `debug_screen_readings.cpp`: Time as HH:MM from `day_time`, Speed in blocks/s, CPU%/GPU% usage, VRAM and Memory lines | done, 15 December: `feed_debug` (`vk_scene_session.cpp:448`) fills time (HH:MM from `day_time`), biome (cached per column via `StreamedWorld::biome_name_at`), seed, workers, speed (camera travel over wall clock), CPU% and Memory from `ProcessMonitor::read`; the VRAM row stays a dash -- no counter on this side | closed | S |
| Third-person body lighting | `player_model_pose.cpp:335`, `player_model_hands.cpp:65,315` call `apply_item_lighting` -- the body and its held item run the full `item_lighting.gdshaderinc` model | done, 15 December: `SkinPass` reads the cell's packed word per primitive (`light_at`, `vk_skin_pass.cpp`) and `skin.frag` runs the game's whole model -- block light, sky warmth term, player glow, entity lights, darkness floor, grade -- with the face shade folded into the vertex colour from the outward normal (`vk_player_body_geometry.cpp`, `mob_shade::face_shade`) | closed | M |
| Body-side dynamic lights | `body_batch.cpp:119`, `dropped_items.cpp:367`, `goblin_model_batch.cpp:211`, `block_break_particles.cpp:83` all take `apply_item_lighting`: player light, entity lights, sky warmth, darkness floor, saturation/contrast | done, 15 December for bodies, drops and the player's held item: `skin.frag` is `item_lighting.gdshaderinc` verbatim and every textured primitive gets the cell word plus the frame environment, so a carried torch and the player's glow reach them all (`vk_drops_draw.cpp`, `vk_mobs_draw.cpp` shed their baked light). Residual closed 15 December: break chips take the same pass (`vk_break_chips.cpp`), so the player's glow and carried torches reach them too | closed | M |

Verified identical, so not rows: every mining constant (hardness, tool tier/class, crack stages,
drops), every placement rule (face offer, body collision, slab/stair merge, pour target), the 10.0
reach and 3.0 punch reach, the raycast itself, item merge/pickup/lifetime, the day/night cycle, fog
math and modes, clouds, star/sun textures, the brightness curve at every consumer, LOD tiers and the
skirt ring, greedy meshing, AO, shape resolution, terrain seed-to-block parity, chunk streaming
order and budgets, and the v3 save format end to end. The ACES tonemap "difference" is not one: the
game's shader defines `aces_tonemap` and never calls it either.

The second wave verified, row by row: all 66 game settings rows match default and range (V1 adds a
Vulkan page and the nine hotbar binds on top, and writes the same `settings.cfg`); the health bar,
air bubbles, hotbar, ten crack stages, compass, FPS counter, hurt vignette and ui scale all match;
the title screen's five rows, the world list, the two-press quit and the death screen match; the
shader stack is present (`data/shaders.json` drives `vk_post_shaders`, the N-key Screen Blur toggle
is `vk_panel_blur.cpp`, the Shaders page carries the game's 52 rows); the gameplay crosshair is
drawn (`build_crosshair_marks` + `flush_crosshair_marks` every frame); mob lights, equipment, the
zombie model, loot tables, spike logging, schematic formats and the liquid lab all have equivalents.
Neither side has screenshots, window-mode switching or a volume slider, so those are not gaps. The
module sweep found every engine-free header either shared transitively (terrain cache, install and
light profiles, mesh queue, squish, item body/pair solvers, mob equipment, loot tables, ui scale,
skin pixels) or a Godot-side adapter with a V1 counterpart (environment controller, material and
texture-pack managers, lod surface, render stats). Every `data/*.json` has a reader on both
sides, and the gameplay tables (blocks, items, recipes, mobs, biomes, loot) go through the same
shared loaders, so their fields cannot drift; the shader registry and changelog are each read by
both sides' own parsers of the same file.

## What is not missing

Checked and present, so a reader does not go looking: audio (the game has none; V1's miniaudio and
three clips are its own), the cloud layer (now the game's own mesh with walls, three layers), all
four fog modes, buried-chunk culling, upload dedup
by content hash, incremental partial remesh, the inventory and the 3x3 crafting table, mining with
tool speed, buckets' pour and fill, mob behaviours, item merge/pickup/throw, death and respawn, the
compass, chat with completion, the death screen, the tooltip, the search and section rail, the
favourite-page rows, the pause menu, the boot phases, the texture pack reader and the skin reader.

## How this was made, and what it does not prove

Six read-only readers, one area each, each told to keep only rows with a file and line on both sides
or an explicit "nothing does this in `src/client`" with its search; section F is four more readers on
15 December, every row re-checked against the code before it was written (the caret, the ghost pulse,
the hover highlight and the crosshair all looked like gaps to a reader and are not); section G is
twelve readers on 15 December in two waves, one area each, also read-only -- and two of their
"missing" claims (the gameplay crosshair, the shader stack's N-key blur) were checked against the
code and are not gaps. Nothing was
built or run for this page, so every row is a reading of code, not a measurement -- the exceptions
are the LOD row, whose frame and draw counts come from `docs/archive/godot-baseline.md`'s runs on
12 December, and the sway row, which was fixed and built on 15 December.

What it cannot see: a gap where both sides have code that does the same thing differently, and a
substitute that looks right until it is on screen. `docs/archive/v1-gaps.md`'s evidence lists (what no run or
picture proves, and the half-walked launch loop) still stand and are not repeated here.
