**Not in any particular order, important things that will be done soon**

Ten worked-out UI ideas live in [possibility.md](possibility.md) - small, precise, felt-every-
second things (sound, hurt feedback, item tooltips, the hotbar name popup). They are ideas,
not tasks; move one in here when it gets picked up.



~~Block break animation + hardness values - careful: decide now if hardness gates break time,
since that changes the break-block code path~~

~~Player model animations - the body plays clips: `assets/animations/Idle.anim` standing and
`Run.anim` walking (re-homed by `scripts/clip_retarget.gd`); the `Idle_new`/`Walk` pair an
earlier attempt used is gone, so those two are the body's only clips~~

~~First-person viewmodel + items/blocks in hand~~

~~Isometric icon snapshots (bundle with #4, same render pipeline) - cache the icons, don't
re-render every frame~~

~~Punch animation~~

~~Phase 1 GDScript→C++ migration - port hot-path per-frame logic to native bindings:
BlockTextures (texture atlas), BlockOutline (node), ViewmodelMeshes (held item/block/sprite
meshes), ViewmodelPose (bob/sway/swing math), SkinPixels (pixel/noise helpers). SkinManager's
stateful autoload logic (persistent ImageTexture + debounced save + noise state machine) remains
GDScript for now~~

~~Spawnable dummy + combat calc + knockback - careful: sketch a minimal Entity base class first
so the dummy isn't thrown away later~~

~~Flesh out entity system (flow-field pathfinding, droppable item entities) - both decisions it
was waiting on are settled the other way: entities reuse the budgeted A* in `src/pathfinding/`
per agent rather than sharing one flow field (a goblin re-plans every few ticks), and a block
break drops real world items (now the native `DroppedItems` node, `src/godot_bindings/dropped_items*.cpp`) instead of insta-pickup. The goblin is
the entity that proves it: the player's own fixed-tick body, the planner, combat, a loot table~~

~~Dropped items want their own animation, not the shatter - built in two halves:
the native `DroppedItems` node is the item itself (a rigid body in the world, solved against the
voxels) and the native `UIIconThrow` (`src/godot_bindings/ui_icon_throw.cpp`) is the slot's art leaving the HUD whole, thrown, tumbling
and falling out of frame. `UIShatter` stayed the destruction effect and a thrown slot does not
also shatter (`Hotbar`, `_thrown_out`). Notes: [docs/gui-notes.md](docs/gui-notes.md), under
"A dropped item is NOT a shatter"~~

~~Crosshair/outline export codes (CS-style) - small, self-contained, slot in anytime; version
the code format so future options don't break old codes~~

LuaJIT modding API (custom models, block models, pathfinding access, explode, break/place,
structure placement, on\_break hooks) - the structure/schematic system this used to block on now
exists (`src/schematic/`: both build-file families, `data/minecraft_blocks.json`, `paste_plan`
and `BlockEditor::apply_paste`, driven in game by `/paste`), so structure placement has real
call sites to bind to rather than being new work; what is still missing is a decision on whether
a paste is moddable at all, and on what an `on\_break` hook sees now that drops, `crush_result`
and family collapse are separate steps

Far-field LOD, second mode - sample the world seed on a world-aligned grid and draw the
surface from the samples, so the horizon no longer costs a generated chunk each. The two
modes, the settings toggle, the seam and the staged order are worked out in
[docs/lod-modes.md](docs/lod-modes.md); the first task is its stage 1 measurement, which
changes no engine code.

GDScript is the remaining long-file problem: the C++ side is now capped at 500 lines
(`scons sizecheck`, CI-gated). The lab's 1,193-line script was the last of the debug tools to
go and is native now; `inventory.cpp`, `chat.cpp` and `crafting_table_menu.cpp` are each near or
past 900. The first-person hand has been ported end to end since this list was written
(`Viewmodel`, 1,214 lines of GDScript to native; 18.9 -> 10.2-11.8 us a step, 1.6-1.9x), and
the shader-effect stack after it (`ShaderOverlay`, 745 lines; 8.53/11.71 -> 1.48/3.23 us a
frame off/on), so both are off this list; and the cloud layer after that (`CloudLayer`, 414
lines; three-layer attach 1,246-1,252 -> 135.4-135.9 ms, scene step 1.74/1.77 -> 1.24-1.26 us). The settings
menu and the title screen went the same way after that (`SettingsMenu`, 5,444 lines of GDScript to
native `src/godot_bindings/settings_menu.cpp`; `TitleScreen`, 1,436 to `src/godot_bindings/title_screen.cpp`, with `src/godot_bindings/menu_layer.cpp`,
`src/godot_bindings/boot_scene.cpp` and `src/godot_bindings/ui_sheen.cpp` beside them), which is where the last 4,000-line script was. The
body's
scripted frames and the small UI scripts (hotbar) are what remain. Moving more of it into C++ for interaction performance is the old item; the cheaper
half is to give the guard a GDScript root so a 1,000-line script at least has to be split
deliberately
