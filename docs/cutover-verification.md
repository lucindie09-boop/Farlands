# Cut-over verification (brief 47)

Brief 47 is the last brief and the only one that cannot be closed by an agent alone: two of its
four parts need the Godot game and one needs the owner at the keyboard. This page says what each
part is, what has been run, and what is still open.

## 1. A save written by one build opens in the other

`tools/save_cross_check.py` runs the three checks that need no Godot: the digest is a function of
the files, V1's round trip on a copy, and V1's own edit surviving. The two directions that need
the game are written out in `docs/save-cross-check.md`.

**State: one check fails.** Check a passes (two dumps of the fixture are identical). Check c
passes (V1's pond is the only change). Check b fails: a run with no input writes twelve cells of
`surface_water` (block 5) at `y` 285 to 289 around `x` -2, `z` -2, so the save V1 did not edit is
not byte-identical after the run. The cells are the liquid simulation's own writes, which go
through `BlockEditor::place_block` and are therefore persisted. Either the simulation must not
run without input, or the check must accept simulated liquid as an edit; that is a decision, not
a fix, and it is open.

## 2. The comparison with the Godot baseline

`docs/godot-baseline.md` holds the game's numbers at the same pixel count. V1's side is the same page's
"The two engines, side by side" section, which holds both columns.

**State: recorded, not re-taken.** The figures are from commit `7aa9b510`. A re-take needs a
window and the same machine, so it belongs with the playthrough below.

## 3. The performance gate

`scons timings` compares boot, fill, settle and flight against the ceilings in
`timings_baseline.txt`.

**State: to run with the playthrough.** It needs a GPU and a window, so it is not part of
`scons gates`.

## 4. The G4 playthrough

The eight launch-loop steps, in order, with the flag or key that reaches each. `docs/launch-loop.md`
is regenerated from the checklist and lists them; this is the script to follow.

| # | Step | How to reach it |
|---|------|-----------------|
| 1 | Start the client and see the title | `bin/vulkan_v1_release.exe` |
| 2 | Open the world and stand on the ground | the title's Play, or `--stream` |
| 3 | Walk, look and jump | W A S D, the mouse, Space |
| 4 | Break a block and place one | left click, right click |
| 5 | Open the inventory and move an item | E, then drag |
| 6 | Open the pause menu and change a setting | Escape, then the menu's rows |
| 7 | Quit and start again: the edits and the inventory are there | Escape, Quit, then start again |
| 8 | Open the same world in the Godot game | the game's own executable, same `user://` |

A step is complete when it does what the row says with no blocking defect open. Write the result
into `docs/launch-loop.md`'s row, not into this page.

## What is left

- The liquid-simulation decision in part 1.
- Parts 2, 3 and 4, which need the owner's window session.
