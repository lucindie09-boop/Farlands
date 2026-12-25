# Save cross-check: the game and V1 on one world

V1 and the Godot game are two front ends on one world code (`src/world/`). This document is
how that claim is checked on a save: a dump tool that links neither engine, three checks
that run without either game, and the two steps that need the Godot game itself.

Nothing here changes a save format, a codec or a rule. It reads what the writers already
write.

## What the game writes under `user://`, and what V1 does with it

`user://` is `%APPDATA%\Godot\app_userdata\Farlands\` on Windows and
`~/.local/share/godot/app_userdata/Farlands/` on Linux. V1 takes the same tree as an OS
path (`--user <dir>`).

| file | writer | V1 |
| --- | --- | --- |
| `chunks/world.meta` | `ChunkWorld::save_world_metadata`, `src/world/chunk_world_persistence.cpp` | **reads** at start and **writes** on quit, through the same function |
| `chunks/inventory.bin` | `ChunkWorld::save_inventory` (same file); the game calls it from `PlayerController::save_inventory`, `src/godot_bindings/player_controller_inventory.cpp` | **reads** and **writes** |
| `chunks/chunk_X_Y_Z.edit` (+ `.bak`, `.tmp`) | `ChunkWorld::write_edit_map_file_locked` (same file), bytes from `serialize_edit_map`, `src/core/edit_map.cpp` | **reads** and **writes**, through the same code |
| `chunks/cache/` | `src/world/terrain_cache.cpp` (the game's own regeneration cache) | writes its own; it is a cache, not edits, so a dump ignores it |
| `settings.cfg` | `src/godot_bindings/settings_menu_save.cpp` — the only writer | **ignores**: V1 has no settings file |
| `user://liquids/`, `user://blocks/`, `user://skins/`, `user://packs/`, and the profilers' logs and PNGs beside them | the makers, the texture-pack loader and the profilers in `src/godot_bindings/` | **ignores**: editor and debugging products, not world state |
| player position, health | **no writer on either side** | — |

**Findings, reported and not fixed here:**

1. **The player's position is not saved, by either side.** The game reads it from the
   player node at startup (`chunk_manager.cpp`, `set_player_position`) and keeps the spawn
   in `spawn_point_`, which is memory only. V1 spawns at its own camera height. So a world
   opens at the same place every time, and this is not a gap between the two, it is a gap
   in both.
2. **Health and hunger are not saved.** Same shape: `PlayerController` keeps them in
   memory.
3. **The inventory is saved by both sides** — the one piece of player state that crosses.
4. `settings.cfg` is Godot-only by design (`ConfigFile`, engine types). V1 has no
   equivalent and does not touch it.

## Format versions, and what each side does with one it does not know

| format | versions | unknown version |
| --- | --- | --- |
| `world.meta` | 1, 2, 3 (3 removed the dormant continentalness/ocean floats) | **both refuse**: `load_world_metadata` returns false. The game warns (`Failed to load world metadata, using current defaults`) and keeps going on `data/terrain_config.json`; V1 prints `[v1] save: world.meta did not load, the data files decide`. Neither rewrites the file, so a newer world is not clobbered by an older build — but neither generates the world the file describes either. |
| `chunk_X_Y_Z.edit` | 1 (u16 coordinate, 5 bits an axis), 2 (u32, 6 bits) | **both refuse**: `deserialize_edit_map` returns false for a version it does not know, and the `.edit` is treated as unreadable (the `.bak` is tried next). A file from the other chunk width is not misread as cells in the wrong place. |
| `inventory.bin` | 1 (no trailer), 2 (crc32 in a trailer) | **both refuse** an unknown version, and v2 refuses a wrong crc. The game's loader also refuses a whole file whose block ids this build does not register. |

## The tool

`tools/save_dump.cpp` is engine-free: no Vulkan, no Godot, no link to the engine.

```
g++ -std=c++17 -O2 -I. tools/save_dump.cpp -o save_dump
./save_dump <user dir>
```

It prints one sorted, path-free line per fact — `meta`, `inventory`, one `chunk` line and
one `edit` line per cell, then a `total`. Two files holding the same cells print the same
lines whatever order the writer stored them in, because the digest sorts the cells and
crcs the decoded entries, not the bytes. `tests/test_save_dump_format.cpp` pins that text.

## The fixture

`tools/fixtures/v1_save` is **V1-format, not game-written**: the bytes V1's own writers
produce (world.meta v3, an INVE v2 inventory, two version-1 edit files with five cells),
made by

```
python tools/make_save_fixture.py            # rewrites tools/fixtures/v1_save
```

It exists so the checks below run on any machine, with or without the game. A world the
Godot game wrote is the other half, and only the machine with the game can supply it.

## The three checks

```
python tools/save_cross_check.py             # all three, on the fixture
python tools/save_cross_check.py --skip-v1   # check a only (no GPU, no V1 binary)
```

- **a. the digest is a function of the files**: two dumps of the fixture are identical.
- **b. V1 round trip**: copy the fixture, run V1 headless on the copy
  (`--user <copy> --stream --chunks 8 --frames 900`), dump again. The edits, the inventory
  and the metadata must be identical, or the differing lines are listed. V1 opens the world,
  generates from the saved seed, and writes metadata and inventory back on quit. The settings
  file is not part of that contract: both builds write `settings.cfg` on every quit
  (`SettingsMenu::_exit_tree` on the game's side), so the dump's `settings=` flag is not
  compared.
- **c. a scripted edit survives**: run V1 on another copy with `--pond 2 --cam 0,-45`, which
  writes through the game's own `BlockEditor::place_block`. The dump must differ only in
  edit cells, all of them inside the pond's box around the camera column, and the
  fixture's own five cells must still be there. The script prints the cells it saw.

Last run on this machine, all three passed: `2 dumps identical`, `V1 read the save and
wrote it back with no change`, `47 cells changed, all within |x|,|z| <= 3`.

## The two directions only the Godot game can settle

### (i) V1 on a world the game wrote

1. In the game, play a little: break and place some blocks, put a few stacks in the hotbar
   and the bag, then quit. That writes `%APPDATA%\Godot\app_userdata\Farlands\chunks\`.
2. Copy that whole `chunks` folder into a fresh directory, keeping its name:

   ```
   mkdir C:\work\game-world
   xcopy /E /I "%APPDATA%\Godot\app_userdata\Farlands\chunks" C:\work\game-world\chunks
   ```

3. Dump it, so the "before" is on record:

   ```
   cd C:\Users\lucin\Documents\Farlands
   save_dump.exe C:\work\game-world > C:\work\game-world-before.txt
   ```

4. Run V1 on a copy of it (V1 may write, so keep the original):

   ```
   xcopy /E /I C:\work\game-world C:\work\game-world-v1
   bin\vulkan_v1_release.exe --novsync --novalidation --user C:\work\game-world-v1 `
       --stream --chunks 8 --frames 900
   save_dump.exe C:\work\game-world-v1 > C:\work\game-world-after.txt
   diff C:\work\game-world-before.txt C:\work\game-world-after.txt
   ```

   The log lines to read: `[v1] save: opened world.meta version 3` and
   `[v1] save: N edit maps`. The diff must be empty. If it is not, the lines say which
   side disagrees: a `meta` line is a terrain parameter V1 did not round trip, a `chunk`
   or `edit` line is an edit V1 decoded differently.

   The script does the same steps when you hand it the directory:
   `python tools/save_cross_check.py --fixture C:\work\game-world`.

### (ii) The game opens the world V1 edited

1. Make that V1-edited copy and keep it:

   ```
   xcopy /E /I C:\work\game-world C:\work\game-world-v1edit
   bin\vulkan_v1_release.exe --novsync --novalidation --user C:\work\game-world-v1edit `
       --stream --chunks 8 --frames 900 --pond 2 --cam 0,-45
   save_dump.exe C:\work\game-world-v1edit > C:\work\v1edited-before.txt
   ```

   The pond is a square of still water around the camera column, at the surface, written
   through the game's own editor. Note the `edit` lines: those are the cells the game must
   show.

2. The game has no switch for its user directory, so swap the folder and put it back:

   ```
   ren "%APPDATA%\Godot\app_userdata\Farlands\chunks" chunks.backup
   xcopy /E /I C:\work\game-world-v1edit\chunks "%APPDATA%\Godot\app_userdata\Farlands\chunks"
   ```

3. Start the game, walk to the pond (it is at world 0,0 — the spawn column), look at it,
   break one of its cells, then quit. A cell you break there is proof in both directions:
   the game read V1's water and then wrote its own edit on top.

4. Restore the saved folder, and dump what the game left behind first:

   ```
   save_dump.exe "%APPDATA%\Godot\app_userdata\Farlands" > C:\work\v1edited-after.txt
   rmdir /S /Q "%APPDATA%\Godot\app_userdata\Farlands\chunks"
   ren "%APPDATA%\Godot\app_userdata\Farlands\chunks.backup" chunks
   diff C:\work\v1edited-before.txt C:\work\v1edited-after.txt
   ```

   Expected in the diff: your one broken cell (and, if the game rewrites the file, its
   cells in a different order — which the digest does not show, because it sorts). Nothing
   else. A missing `chunk` line means the game dropped V1's edit file; a changed `meta`
   line means the game wrote terrain parameters V1 had not.

Two things stay outside this document: the game's own performance with a V1-growing world,
and any player state beyond the inventory — see finding 1, which is a gap in both builds.
